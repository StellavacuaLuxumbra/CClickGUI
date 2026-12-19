// CClickGUI 绘图基元（GPU）：Direct2D 圆角矩形 / 描边 / 柔和投影 +
// DirectWrite 高质量抗锯齿文字（含 CJK 回退），全部绘制到预乘 Alpha 表面。

#include "Internal.h"
#include "Util.h"
#include "Rhi.h"

#include <map>
#include <tuple>

namespace cgui {
namespace detail {
namespace draw {

using cgui::detail::ctx;
using namespace cgui::detail::util;

// ----------------------------------------------------------------------------
// 内部：颜色 / 画刷 / 文字格式缓存
// ----------------------------------------------------------------------------
namespace {

// 直通 ARGB → D2D 预乘颜色
[[nodiscard]] D2D1_COLOR_F toColorF(unsigned int col) {
	float a = CG_A(col) / 255.0f;
	float r = CG_R(col) / 255.0f, g = CG_G(col) / 255.0f, b = CG_B(col) / 255.0f;
	return D2D1::ColorF(r * a, g * a, b * a, a);
}

// 直通 ARGB → D2D 矩形（c_rect 为闭区间，D2D 为左闭右开）
[[nodiscard]] D2D1_RECT_F toRectF(const c_rect& r) {
	return D2D1::RectF((FLOAT)r.l, (FLOAT)r.t, (FLOAT)r.r + 1.0f, (FLOAT)r.b + 1.0f);
}

// 与逻辑裁剪区（ctx().clipRect）求交后同步 D2D 裁剪。
// 这样列表滚动、展开动画、Toast 等可以真正裁掉溢出的绘制。
[[nodiscard]] bool syncDrawClip(const c_rect& r) {
	const c_rect& cl = ctx().clipRect;
	c_rect out;
	out.l = std::max(r.l, cl.l);
	out.t = std::max(r.t, cl.t);
	out.r = std::min(r.r, cl.r);
	out.b = std::min(r.b, cl.b);
	if (out.r < out.l || out.b < out.t) return false;
	rhi::syncClip(out);
	return true;
}

ID2D1RenderTarget* s_brushRt = nullptr;
std::map<unsigned int, ID2D1SolidColorBrush*> s_brushes;

// 画刷缓存（渲染目标重建后自动清空）
[[nodiscard]] ID2D1SolidColorBrush* brush(unsigned int col) {
	ID2D1RenderTarget* rt = rhi::d2d();
	if (!rt) return nullptr;
	if (rt != s_brushRt) {
		for (auto& kv : s_brushes) kv.second->Release();
		s_brushes.clear();
		s_brushRt = rt;
	}
	auto it = s_brushes.find(col);
	if (it != s_brushes.end()) return it->second;
	ID2D1SolidColorBrush* b = nullptr;
	rt->CreateSolidColorBrush(toColorF(col), &b);
	if (b && s_brushes.size() > 512) {
		for (auto& kv : s_brushes) kv.second->Release();
		s_brushes.clear();
	}
	if (b) s_brushes[col] = b;
	return b;
}

// 文字格式缓存：键 = (字体名, 字号, 字重)，最多保留 40 个
using FmtKey = std::tuple<std::wstring, int, int>;
IDWriteFactory* s_fmtFactory = nullptr;
std::map<FmtKey, IDWriteTextFormat*> s_fmts;

void clearFormats() {
	for (auto& kv : s_fmts) if (kv.second) kv.second->Release();
	s_fmts.clear();
	s_fmtFactory = nullptr;
}

[[nodiscard]] IDWriteTextFormat* textFormat(int fontSize, int weight) {
	IDWriteFactory* dw = rhi::dwrite();
	if (!dw) return nullptr;
	if (dw != s_fmtFactory) { clearFormats(); s_fmtFactory = dw; }
	FmtKey key = std::make_tuple(fontNameW(), fontSize, weight);
	auto it = s_fmts.find(key);
	if (it != s_fmts.end()) return it->second;
	IDWriteTextFormat* fmt = nullptr;
	DWRITE_FONT_WEIGHT dwWeight = DWRITE_FONT_WEIGHT_NORMAL;
	if (weight >= FW_BOLD) dwWeight = DWRITE_FONT_WEIGHT_BOLD;
	else if (weight >= 600) dwWeight = DWRITE_FONT_WEIGHT_SEMI_BOLD;
	if (SUCCEEDED(dw->CreateTextFormat(std::get<0>(key).c_str(), nullptr,
		dwWeight,
		DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
		(FLOAT)fontSize, L"", &fmt))) {
		if (s_fmts.size() >= 40) {
			auto oldest = s_fmts.begin();
			if (oldest->second) oldest->second->Release();
			s_fmts.erase(oldest);
		}
		s_fmts[key] = fmt;
	}
	return fmt;
}

// 对齐标志 → DWrite 对齐
[[nodiscard]] DWRITE_TEXT_ALIGNMENT textAlign(unsigned int align) {
	if ((align & ALIGN_LEFT) == ALIGN_LEFT) return DWRITE_TEXT_ALIGNMENT_LEADING;
	if ((align & ALIGN_RIGHT) == ALIGN_RIGHT) return DWRITE_TEXT_ALIGNMENT_TRAILING;
	return DWRITE_TEXT_ALIGNMENT_CENTER;
}
[[nodiscard]] DWRITE_PARAGRAPH_ALIGNMENT paragraphAlign(unsigned int align) {
	if ((align & ALIGN_TOP) == ALIGN_TOP) return DWRITE_PARAGRAPH_ALIGNMENT_NEAR;
	if ((align & ALIGN_BOTTOM) == ALIGN_BOTTOM) return DWRITE_PARAGRAPH_ALIGNMENT_FAR;
	return DWRITE_PARAGRAPH_ALIGNMENT_CENTER;
}

// 创建单段文字布局（wrapping/裁剪由参数控制）
[[nodiscard]] IDWriteTextLayout* makeLayout(const std::string& text, int fontSize, int weight,
	int w, int h, bool wrap, bool ellipsis, unsigned int align) {
	IDWriteFactory* dw = rhi::dwrite();
	IDWriteTextFormat* fmt = textFormat(fontSize, weight);
	if (!dw || !fmt) return nullptr;
	std::wstring ws = toWide(text);
	IDWriteTextLayout* layout = nullptr;
	if (FAILED(dw->CreateTextLayout(ws.c_str(), (UINT32)ws.size(), fmt,
		(FLOAT)w, (FLOAT)h, &layout))) return nullptr;
	layout->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
	if (ellipsis) {
		DWRITE_TRIMMING trim = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
		layout->SetTrimming(&trim, nullptr);
	}
	layout->SetTextAlignment(textAlign(align));
	layout->SetParagraphAlignment(paragraphAlign(align));
	return layout;
}

} // anonymous namespace

// ----------------------------------------------------------------------------
// 文字
// ----------------------------------------------------------------------------
void drawText(c_rect r, const std::string& text, unsigned int color, unsigned int align, int fontSize, int weight) {
	if (text.empty() || r.width() <= 0 || r.height() <= 0) return;
	ID2D1RenderTarget* rt = rhi::d2d();
	if (!rt) return;
	if (!syncDrawClip(r)) return;
	IDWriteTextLayout* layout = makeLayout(text, fontSize, weight, r.width(), r.height(), false, true, align);
	if (!layout) return;
	ID2D1SolidColorBrush* b = brush(color);
	if (b) rt->DrawTextLayout(D2D1::Point2F((FLOAT)r.l, (FLOAT)r.t), layout, b, D2D1_DRAW_TEXT_OPTIONS_NONE);
	layout->Release();
}

// DWrite 换行测量：返回指定宽度下文本占用的行数（Toast 尺寸自适应用）
int measureWrappedLines(const std::string& text, int fontPx, int widthPx) {
	if (text.empty() || widthPx <= 0) return 1;
	IDWriteTextLayout* layout = makeLayout(text, fontPx, FW_NORMAL, widthPx, 100000, true, false, ALIGN_LEFT | ALIGN_TOP);
	if (!layout) return 1;
	UINT32 lines = 0;
	layout->GetLineMetrics(nullptr, 0, &lines);
	layout->Release();
	return std::max(1u, lines);
}

// DWrite 单行文本宽度测量：搜索框光标定位等场景必须与实际排版一致
int measureTextWidth(const std::string& text, int fontPx, int weight) {
	if (text.empty()) return 0;
	int h = std::max(8, fontPx * 3);
	IDWriteTextLayout* layout = makeLayout(text, fontPx, weight, 100000, h, false, false, ALIGN_LEFT | ALIGN_TOP);
	if (!layout) return 0;
	DWRITE_TEXT_METRICS tm{};
	int w = 0;
	if (SUCCEEDED(layout->GetMetrics(&tm)))
		w = (int)std::lround(tm.widthIncludingTrailingWhitespace);
	layout->Release();
	return w;
}

// ----------------------------------------------------------------------------
// 几何基元
// ----------------------------------------------------------------------------
void putPixel(int x, int y, unsigned int col) {
	if (!rhi::d2d()) return;
	c_rect r(x, y, 1, 1);
	fillRect(r, col);
}

void fillRect(c_rect r, unsigned int col) {
	ID2D1RenderTarget* rt = rhi::d2d();
	if (!rt || r.width() <= 0 || r.height() <= 0) return;
	if (!syncDrawClip(r)) return;
	ID2D1SolidColorBrush* b = brush(col);
	if (b) rt->FillRectangle(toRectF(r), b);
}

void drawRect(c_rect r, unsigned int col, int w) {
	if (w <= 0) return;
	fillRect(c_rect(r.l, r.t, r.width(), w), col);
	fillRect(c_rect(r.l, r.b - w + 1, r.width(), w), col);
	fillRect(c_rect(r.l, r.t + w, w, std::max(0, r.height() - 2 * w)), col);
	fillRect(c_rect(r.r - w + 1, r.t + w, w, std::max(0, r.height() - 2 * w)), col);
}

// 直线（用于图标放大镜手柄 / 箭头 / 关闭叉号）
void drawLine(float x1, float y1, float x2, float y2, unsigned int col, float thickness) {
	ID2D1RenderTarget* rt = rhi::d2d();
	if (!rt) return;
	if (thickness < 1.0f) thickness = 1.0f;
	c_rect box((int)std::min(x1, x2) - 2, (int)std::min(y1, y2) - 2,
		(int)std::fabs(x2 - x1) + 5, (int)std::fabs(y2 - y1) + 5);
	if (!syncDrawClip(box)) return;
	ID2D1SolidColorBrush* b = brush(col);
	if (!b) return;
	rt->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), b, thickness, nullptr);
}

void drawRoundRect(c_rect r, int rad, unsigned int col) {
	ID2D1RenderTarget* rt = rhi::d2d();
	if (!rt || r.width() <= 0 || r.height() <= 0) return;
	if (!syncDrawClip(r)) return;
	ID2D1SolidColorBrush* b = brush(col);
	if (!b) return;
	if (rad <= 1) { rt->FillRectangle(toRectF(r), b); return; }
	float radius = (float)std::min(rad, std::min(r.width(), r.height()) / 2);
	rt->FillRoundedRectangle(D2D1::RoundedRect(toRectF(r), radius, radius), b);
}

// ----------------------------------------------------------------------------
// 渐变填充圆角矩形（面板 / 卡片 / 滑条等现代样式）
// ----------------------------------------------------------------------------
namespace {

struct GradKey {
	unsigned int top, bottom;
	bool vertical;
	[[nodiscard]] bool operator<(const GradKey& o) const {
		if (top != o.top) return top < o.top;
		if (bottom != o.bottom) return bottom < o.bottom;
		return vertical < o.vertical;
	}
};

ID2D1RenderTarget* s_gradRt = nullptr;
std::map<GradKey, ID2D1LinearGradientBrush*> s_gradients;

[[nodiscard]] ID2D1LinearGradientBrush* gradientBrush(const c_rect& r, unsigned int topColor, unsigned int bottomColor, bool vertical) {
	ID2D1RenderTarget* rt = rhi::d2d();
	if (!rt) return nullptr;
	if (rt != s_gradRt) {
		for (auto& kv : s_gradients) kv.second->Release();
		s_gradients.clear();
		s_gradRt = rt;
	}
	GradKey key{ topColor, bottomColor, vertical };
	auto it = s_gradients.find(key);
	if (it != s_gradients.end()) return it->second;

	D2D1_GRADIENT_STOP stops[2] = {
		{ 0.0f, toColorF(topColor) },
		{ 1.0f, toColorF(bottomColor) },
	};
	ID2D1GradientStopCollection* collection = nullptr;
	if (FAILED(rt->CreateGradientStopCollection(stops, 2, &collection)) || !collection) return nullptr;
	ID2D1LinearGradientBrush* b = nullptr;
	D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES props = vertical
		? D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.0f, 0.0f), D2D1::Point2F(0.0f, 1.0f))
		: D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.0f, 0.0f), D2D1::Point2F(1.0f, 0.0f));
	HRESULT hr = rt->CreateLinearGradientBrush(props, collection, &b);
	collection->Release();
	if (FAILED(hr) || !b) return nullptr;
	if (s_gradients.size() > 64) {
		for (auto& kv : s_gradients) kv.second->Release();
		s_gradients.clear();
	}
	s_gradients[key] = b;
	return b;
}

} // anonymous namespace

void drawRoundRectGradient(c_rect r, int rad, unsigned int topColor, unsigned int bottomColor, bool vertical) {
	ID2D1RenderTarget* rt = rhi::d2d();
	if (!rt || r.width() <= 0 || r.height() <= 0) return;
	if (!syncDrawClip(r)) return;
	ID2D1LinearGradientBrush* b = gradientBrush(r, topColor, bottomColor, vertical);
	if (!b) return;
	// 渐变坐标映射到目标矩形：起点 = (l,t)，终点按方向
	D2D1_POINT_2F p0 = D2D1::Point2F((FLOAT)r.l, (FLOAT)r.t);
	D2D1_POINT_2F p1 = vertical
		? D2D1::Point2F((FLOAT)r.l, (FLOAT)r.b + 1.0f)
		: D2D1::Point2F((FLOAT)r.r + 1.0f, (FLOAT)r.t);
	b->SetStartPoint(p0);
	b->SetEndPoint(p1);
	if (rad <= 1) { rt->FillRectangle(toRectF(r), b); return; }
	float radius = (float)std::min(rad, std::min(r.width(), r.height()) / 2);
	rt->FillRoundedRectangle(D2D1::RoundedRect(toRectF(r), radius, radius), b);
}

void strokeRoundRect(c_rect r, int rad, float thickness, unsigned int col) {
	ID2D1RenderTarget* rt = rhi::d2d();
	if (!rt || r.width() <= 0 || r.height() <= 0) return;
	c_rect box(r.l - 2, r.t - 2, r.width() + 4, r.height() + 4);
	if (!syncDrawClip(box)) return;
	ID2D1SolidColorBrush* b = brush(col);
	if (!b) return;
	if (thickness < 1.0f) thickness = 1.0f;
	if (rad <= 1) {
		D2D1_RECT_F rc = { (FLOAT)r.l + thickness * 0.5f, (FLOAT)r.t + thickness * 0.5f,
			(FLOAT)r.r + 1.0f - thickness * 0.5f, (FLOAT)r.b + 1.0f - thickness * 0.5f };
		rt->DrawRectangle(rc, b, thickness, nullptr);
		return;
	}
	float radius = (float)std::min(rad, std::min(r.width(), r.height()) / 2);
	rt->DrawRoundedRectangle(D2D1::RoundedRect(toRectF(r), radius, radius), b, thickness, nullptr);
}

// 柔和投影：多层向外扩散的圆角描边环（不再填充面板内部，避免压暗半透明背景）
void drawSoftShadow(c_rect r, int rad, int blur, unsigned int col) {
	if (blur <= 0) return;
	const unsigned int baseA = CG_A(col);
	if (baseA == 0) return;
	const unsigned int rgb = col & 0x00FFFFFFu;
	const int N = 10;
	const int ring = std::max(1, (int)((float)blur / (float)N * 1.5f + 0.5f));
	for (int i = N; i >= 1; --i) {
		float t = (float)i / (float)N;
		float k = 1.0f - t;
		float alpha = (float)baseA * k * k * 0.85f;
		if (alpha < 1.0f) continue;
		int inflate = (int)((float)blur * t + 0.5f);
		c_rect r2(r.l - inflate, r.t - inflate, r.width() + inflate * 2, r.height() + inflate * 2);
		strokeRoundRect(r2, rad + inflate, (float)ring, rgb | ((unsigned int)alpha << 24));
	}
}

void drawRoundedIconBox(c_rect iconRc, int radius, unsigned int iconBg, const std::string& ch, int chFont, unsigned int chColor) {
	drawRoundRect(iconRc, radius, iconBg);
	drawText(iconRc, ch, chColor, ALIGN_HCENTER | ALIGN_VCENTER, chFont, FW_BOLD);
}

// ----------------------------------------------------------------------------
// Toast 内容切换交叉淡入淡出（新 / 旧标题与正文按 contentT 插值透明度）
// ----------------------------------------------------------------------------
void drawFadingText2(int x, int y, int w, int h,
	float ctEase, float progressEase, unsigned int baseTextColor,
	const std::string& prevTitle, const std::string& prevMsg,
	const std::string& title, const std::string& msg,
	int fontTitle, int fontMsg,
	bool expandedNow, bool expandedPrev,
	int linePadY, int titlePadYTop,
	bool multiLineMsg, int* outMsgLines) {
	float oldA = 1.0f - ctEase;
	float newA = ctEase;
	unsigned int oldTx = rgbaScaleAlpha(baseTextColor, progressEase * std::max(0.0f, oldA));
	unsigned int newTx = rgbaScaleAlpha(baseTextColor, progressEase * std::max(0.0f, newA));
	int titleH2 = expandedPrev ? (int)(fontTitle * 1.56f + 0.5f) : (h - std::max(6, titlePadYTop));
	int titleH = expandedNow ? (int)(fontTitle * 1.56f + 0.5f) : (h - std::max(6, titlePadYTop));
	int tY = y + titlePadYTop;
	int mY = y + (fontTitle > 0 ? (int)(fontTitle * 1.35f + 0.5f) : 0) + linePadY;
	auto drawLine = [&](c_rect r, const std::string& txt, unsigned int col, int sz, int wgt, bool mline) {
		if (txt.empty() || r.width() <= 0 || r.height() <= 0) return;
		IDWriteTextLayout* layout = makeLayout(txt, sz, wgt, r.width(), r.height(), mline, !mline,
			ALIGN_LEFT | ALIGN_VCENTER);
		if (!layout) return;
		ID2D1RenderTarget* rt = rhi::d2d();
		ID2D1SolidColorBrush* b = rt ? brush(col) : nullptr;
		if (rt && b) {
			if (syncDrawClip(r))
				rt->DrawTextLayout(D2D1::Point2F((FLOAT)r.l, (FLOAT)r.t), layout, b, D2D1_DRAW_TEXT_OPTIONS_NONE);
		}
		if (mline && outMsgLines && layout) {
			UINT32 lines = 0;
			layout->GetLineMetrics(nullptr, 0, &lines);
			*outMsgLines = (int)lines;
		}
		layout->Release();
	};
	if (oldA > 0.01f && !prevTitle.empty()) {
		drawLine(c_rect(x, tY, w, titleH2), prevTitle, oldTx, fontTitle, FW_BOLD, false);
		if (expandedPrev && !prevMsg.empty()) {
			drawLine(c_rect(x, mY, w, h - (mY - y)), prevMsg, oldTx, fontMsg, FW_NORMAL, multiLineMsg);
		}
	}
	if (newA > 0.01f) {
		drawLine(c_rect(x, tY, w, titleH), title, newTx, fontTitle, FW_BOLD, false);
		if (expandedNow && !msg.empty()) {
			drawLine(c_rect(x, mY, w, h - (mY - y)), msg, newTx, fontMsg, FW_NORMAL, multiLineMsg);
		}
	}
}

// ----------------------------------------------------------------------------
// 开关滑块
// ----------------------------------------------------------------------------
void drawToggle(c_rect r, float onFrac, unsigned int borderCol) {
	float t = std::clamp(onFrac, 0.0f, 1.0f);
	float e = easeOutCubic(t);
	unsigned int onBg = CG_RGB(48, 200, 120);
	unsigned int offBg = CG_RGB(70, 70, 78);
	unsigned int back = rgbaLerp(offBg, onBg, e);
	drawRoundRect(r, r.height() / 2, back);
	int knob = r.height() - 8;
	int xL = r.l + 4;
	int xR = r.r - knob - 4;
	int x = xL + (int)((float)(xR - xL) * e + 0.5f);
	drawRoundRect(c_rect(x, r.t + 4, knob, knob), knob / 2, CG_RGB(255, 255, 255));
	strokeRoundRect(r, r.height() / 2, 1.0f, borderCol);
}

// ----------------------------------------------------------------------------
// 命中区域注册（与当前裁剪区有交集才有效）
// ----------------------------------------------------------------------------
void addHit(int type, c_rect rect, Feature* f, Setting* s, int dir, int tid, const std::string& page) {
	if (!ctx().clipRect.contains(rect.l, rect.t) && !ctx().clipRect.contains(rect.r, rect.b)) {
		bool overlap = false;
		if (ctx().clipRect.contains(rect.l, rect.t)) overlap = true;
		else if (ctx().clipRect.contains(rect.r, rect.t)) overlap = true;
		else if (ctx().clipRect.contains(rect.l, rect.b)) overlap = true;
		else if (ctx().clipRect.contains(rect.r, rect.b)) overlap = true;
		else {
			if (rect.contains(ctx().clipRect.l, ctx().clipRect.t) ||
				rect.contains(ctx().clipRect.r, ctx().clipRect.b)) overlap = true;
		}
		if (!overlap) return;
	}
	GuiContext::Hit h; h.type = (GuiContext::Hit::Type)type; h.rect = rect; h.feat = f; h.set = s; h.dir = dir; h.toastId = tid; h.pageName = page; h.optionIndex = -1;
	ctx().hits.push_back(h);
}

} // namespace draw
} // namespace detail
} // namespace cgui
