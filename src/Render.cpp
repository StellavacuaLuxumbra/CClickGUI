// CClickGUI 渲染核心（NOVA 设计语言）：
//   侧栏品牌 / 分类滑轨导航 / 大标题工作区 / 搜索胶囊 / 模块卡片 /
//   玻璃质感设置井 / 渐变滑条 / 底部状态栏 / 同风格 Toast 与浮层。
//
// 布局由 computeLayout() 统一计算，渲染与输入命中共用，避免两套常量漂移。

#include "Internal.h"
#include "Util.h"

#include <cctype>
#include <cmath>
#include <cstdio>

namespace cgui {
namespace detail {

using namespace cgui::detail::util;
using namespace cgui::detail::draw;
using cgui::searchText;

namespace {

// ----------------------------------------------------------------------------
// NOVA 调色板
// ----------------------------------------------------------------------------
constexpr unsigned int kAccent  = CG_RGB(139, 123, 255);   // 默认主紫（仅用于功能图标调色板）
constexpr unsigned int kCyan    = CG_RGB(85, 217, 255);
constexpr unsigned int kGreen   = CG_RGB(74, 222, 128);
constexpr unsigned int kAmber   = CG_RGB(255, 196, 107);
constexpr unsigned int kPink    = CG_RGB(255, 122, 184);
constexpr unsigned int kBaseText  = CG_RGB(244, 245, 251);
constexpr unsigned int kBaseSub   = CG_RGB(150, 157, 176);
constexpr unsigned int kBaseFaint = CG_RGB(98, 106, 126);
constexpr unsigned int kPalette[] = { kAccent, kCyan, kGreen, kAmber, kPink, CG_RGB(167, 139, 250) };

inline int P(float s, float v) { return (int)std::lround(v * s); }
inline unsigned int fade(unsigned int col, float a) {
	return rgbaScaleAlpha(col, std::clamp(a, 0.0f, 1.0f));
}
inline unsigned int withAlpha(unsigned int col, int a) {
	return (col & 0x00FFFFFFu) | ((unsigned int)std::clamp(a, 0, 255) << 24);
}
// 皮肤系统：显示模式 / 圆角倍率 / 第二强调色 / 面板玻璃底 / 卡片表面底
inline GuiStyleMode skinModeOf(const UIStyle& st) {
	return st.custom ? st.guiStyleMode : GuiStyleMode::Glass;
}
inline GuiStyleMode curSkinMode() { return skinModeOf(ctx().style); }
inline bool skinIsFrost() { return curSkinMode() == GuiStyleMode::Frost; }
inline bool skinIsPixel() { return curSkinMode() == GuiStyleMode::Pixel; }
inline bool skinIsNeon() { return curSkinMode() == GuiStyleMode::Neon; }
inline bool skinIsMinimal() { return curSkinMode() == GuiStyleMode::Minimal; }
inline bool skinIsVelvet() { return curSkinMode() == GuiStyleMode::Velvet; }

inline float skinRadiusScale(const UIStyle& st) {
	return st.custom ? std::clamp(st.guiRadiusScale, 0.0f, 1.6f) : 1.0f;
}
inline int R(float s, float v) {
	const UIStyle& st = ctx().style;
	GuiStyleMode m = skinModeOf(st);
	if (m == GuiStyleMode::Pixel) return 0;
	if (m == GuiStyleMode::Neon) return std::max(1, (int)std::lround(std::min(v, 2.5f) * s));
	if (m == GuiStyleMode::Minimal) return std::max(1, (int)std::lround(v * s * 0.28f));
	return std::max(1, (int)std::lround(v * s * skinRadiusScale(st)));
}
inline unsigned int skinAccent2(unsigned int accent, const UIStyle& st) {
	return (st.custom && st.guiAccent2) ? st.guiAccent2 : rgbaLerp(accent, CG_RGB(80, 170, 255), 0.42f);
}
inline unsigned int skinPanelTint(const UIStyle& st) {
	return (st.custom && st.guiPanelTint) ? st.guiPanelTint : CG_RGB(6, 7, 12);
}
inline unsigned int skinSurfaceTint(const UIStyle& st) {
	return (st.custom && st.guiSurfaceTint) ? st.guiSurfaceTint : CG_RGB(37, 39, 54);
}

// 文字色随显示模式切换：霜白为深色文字，MC像素为偏暖的浅色
inline unsigned int uiText() {
	const UIStyle& st = ctx().style;
	if (skinModeOf(st) == GuiStyleMode::Frost) return CG_RGB(20, 30, 46);
	return (st.custom && st.guiText) ? withAlpha(st.guiText, 255) : kBaseText;
}
inline unsigned int uiSub() {
	GuiStyleMode m = curSkinMode();
	if (m == GuiStyleMode::Frost) return CG_RGB(74, 92, 118);
	if (m == GuiStyleMode::Pixel) return CG_RGB(198, 198, 188);
	return kBaseSub;
}
inline unsigned int uiFaint() {
	GuiStyleMode m = curSkinMode();
	if (m == GuiStyleMode::Frost) return CG_RGB(116, 134, 160);
	if (m == GuiStyleMode::Pixel) return CG_RGB(148, 148, 140);
	return kBaseFaint;
}
inline unsigned int binaryAccent(unsigned int accent) { return (accent & 0x00FFFFFFu) | 0xFF000000u; }
// 强调色背景上的文字色：亮色（如霜白模式）改用深色字保证对比度
inline unsigned int onAccentText(unsigned int accent) {
	int lum = (CG_R(accent) * 299 + CG_G(accent) * 587 + CG_B(accent) * 114) / 1000;
	return lum > 172 ? CG_RGB(18, 24, 34) : CG_RGB(255, 255, 255);
}
// 浅色表面上用作文字 / 数值的强调色：霜白模式自动压暗保证可读
inline unsigned int accentInk(unsigned int accent) {
	unsigned int c = binaryAccent(accent);
	if (skinIsFrost()) return rgbaLerp(c, CG_RGB(18, 44, 86), 0.38f);
	return c;
}
inline unsigned int rowHoverTint() {
	if (skinIsFrost()) return CG_ARGB(20, 30, 50, 85);
	if (skinIsMinimal()) return CG_ARGB(12, 255, 255, 255);
	return CG_ARGB(16, 255, 255, 255);
}
inline unsigned int valueChipBg() {
	GuiStyleMode m = curSkinMode();
	if (m == GuiStyleMode::Frost) return CG_ARGB(28, 40, 70, 110);
	if (m == GuiStyleMode::Pixel) return CG_ARGB(235, 30, 32, 40);
	if (m == GuiStyleMode::Minimal) return CG_ARGB(28, 255, 255, 255);
	return CG_ARGB(150, 255, 255, 255);
}
// 滑条视觉值：拖动时 uiValue 连续跟随鼠标（显示两位假精度小数），
// 实际模块值仍由 step 量化；外部修改实际值时自动重置视觉。
inline void syncSliderVisual(Setting& st) {
	float actual = (st.type == SettingType::Int) ? (float)st.asInt() : st.asFloat();
	if (!st.uiSmooth || std::fabs(st.uiLastActual - actual) > 1e-4f) {
		st.uiValue = actual;
		st.uiLastActual = actual;
		st.uiSmooth = true;
	}
	float lo = std::min(st.minVal, st.maxVal);
	float hi = std::max(st.minVal, st.maxVal);
	st.uiValue = std::clamp(st.uiValue, lo, hi);
}
inline float sliderVisualFraction(Setting& st) {
	syncSliderVisual(st);
	if (st.maxVal <= st.minVal) return 0.0f;
	return std::clamp((st.uiValue - st.minVal) / (st.maxVal - st.minVal), 0.0f, 1.0f);
}
inline std::string sliderDisplayText(Setting& st) {
	syncSliderVisual(st);
	float v = (std::fabs(st.uiValue) < 0.0005f) ? 0.0f : st.uiValue;
	char buf[32];
	std::snprintf(buf, sizeof(buf), "%.2f", (double)v);
	return buf;
}

// ----------------------------------------------------------------------------
// 显示模式辅助：投影 / 纹理 / 像素斜面 / 设置井 / 搜索框 / 下拉框 / 滑条
// ----------------------------------------------------------------------------
inline void skinShadow(c_rect r, int rad, int blur, unsigned int col, float ease, unsigned int accent) {
	GuiStyleMode m = curSkinMode();
	if (m == GuiStyleMode::Minimal) return;
	if (m == GuiStyleMode::Pixel) {
		int off = std::max(3, blur / 5);
		drawRoundRect(c_rect(r.l + off, r.t + off, r.width(), r.height()), 0, fade(CG_ARGB(150, 0, 0, 0), ease));
		return;
	}
	if (m == GuiStyleMode::Neon) {
		drawSoftShadow(r, rad, blur, fade(rgbaScaleAlpha(accent, 0.58f), ease));
		drawSoftShadow(r, rad, std::max(2, blur / 2), fade(CG_ARGB(160, 0, 0, 0), ease));
		return;
	}
	if (m == GuiStyleMode::Velvet) {
		drawSoftShadow(r, rad, blur, col);
		drawSoftShadow(r, rad, std::max(2, blur / 2), fade(rgbaScaleAlpha(accent, 0.22f), ease));
		return;
	}
	drawSoftShadow(r, rad, blur, col);
}

inline void drawScanlines(c_rect r, float ease, float s, unsigned int color, int alpha) {
	int step = std::max(3, P(s, 4));
	int l = r.l + 2, w = std::max(0, r.width() - 4);
	unsigned int col = fade(withAlpha(color, alpha), ease);
	for (int y = r.t + 2; y < r.b - 1; y += step)
		fillRect(c_rect(l, y, w, 1), col);
}

inline void drawPixelTexture(c_rect r, float ease, float s, unsigned int color, int alpha) {
	int block = std::max(4, P(s, 8));
	int step = block * 2;
	int inset = std::max(4, P(s, 4));
	unsigned int col = fade(withAlpha(color, alpha), ease);
	for (int y = r.t + inset, row = 0; y + block <= r.b - inset; y += block, ++row) {
		int x0 = r.l + inset + ((row & 1) ? block : 0);
		for (int x = x0; x + block <= r.r - inset; x += step)
			fillRect(c_rect(x, y, block, block), col);
	}
}

// MC 像素风：方块填充 + 黑色粗描边 + 斜面高光 / 阴影
inline void drawPixelFrame(c_rect r, float ease, float s, unsigned int fillTop, unsigned int fillBot, unsigned int accent, bool active) {
	drawRoundRectGradient(r, 0, fade(fillTop, ease), fade(fillBot, ease), true);
	int bw = std::max(2, P(s, 3));
	drawRect(r, fade(CG_ARGB(242, 8, 8, 10), ease), bw);
	int ix = r.l + bw, iy = r.t + bw, iw = r.width() - bw * 2, ih = r.height() - bw * 2;
	if (iw > 4 && ih > 4) {
		int th = std::max(1, P(s, 2));
		unsigned int light = fade(CG_ARGB(118, 255, 255, 255), ease);
		unsigned int dark = fade(CG_ARGB(118, 0, 0, 0), ease);
		fillRect(c_rect(ix, iy, iw, th), light);
		fillRect(c_rect(ix, iy, th, ih), light);
		fillRect(c_rect(ix, iy + ih - th, iw, th), dark);
		fillRect(c_rect(ix + iw - th, iy, th, ih), dark);
		if (active) {
			int inset = th + std::max(2, P(s, 3));
			if (iw - inset * 2 > 2 && ih - inset * 2 > 2)
				strokeRoundRect(c_rect(ix + inset, iy + inset, iw - inset * 2, ih - inset * 2), 0,
					std::max(1.0f, s), fade(rgbaScaleAlpha(accent, 0.55f), ease));
		}
	}
}

inline void drawSettingWell(c_rect well, float s, float ease) {
	GuiStyleMode m = curSkinMode();
	unsigned int pt = skinPanelTint(ctx().style);
	unsigned int accent = ctx().style.guiAccent;
	int rad = R(s, 14);
	if (m == GuiStyleMode::Pixel) {
		drawPixelFrame(well, ease, s,
			withAlpha(rgbaScaleRgb(pt, 0.88f), 236), withAlpha(rgbaScaleRgb(pt, 0.60f), 236), accent, false);
		return;
	}
	if (m == GuiStyleMode::Minimal) {
		drawRoundRect(well, rad, fade(withAlpha(rgbaScaleRgb(pt, 0.95f), 235), ease));
		strokeRoundRect(well, rad, 1.0f, fade(CG_ARGB(46, 255, 255, 255), ease));
		return;
	}
	if (m == GuiStyleMode::Neon) {
		drawRoundRect(well, rad, fade(withAlpha(rgbaScaleRgb(pt, 0.9f), 232), ease));
		strokeRoundRect(well, rad, std::max(1.0f, s), fade(rgbaScaleAlpha(accent, 0.48f), ease));
		return;
	}
	if (m == GuiStyleMode::Frost) {
		drawRoundRect(well, rad, fade(withAlpha(rgbaScaleRgb(pt, 0.88f), 130), ease));
		strokeRoundRect(well, rad, 1.0f, fade(CG_ARGB(52, 40, 60, 95), ease));
		return;
	}
	drawRoundRect(well, rad, fade(withAlpha(rgbaScaleRgb(pt, 0.9f), 118), ease));
	strokeRoundRect(well, rad, m == GuiStyleMode::Velvet ? 1.6f : 1.0f,
		fade(m == GuiStyleMode::Velvet ? rgbaScaleAlpha(accent, 0.42f) : CG_ARGB(24, 255, 255, 255), ease));
}

inline void drawSearchBoxChrome(c_rect sb, bool focus, bool hover, float ease, float s,
	unsigned int accent, unsigned int accent2) {
	(void)accent2;
	GuiStyleMode m = curSkinMode();
	unsigned int surf = skinSurfaceTint(ctx().style);
	unsigned int pt = skinPanelTint(ctx().style);
	int rad = R(s, 11);
	if (m == GuiStyleMode::Pixel) {
		drawPixelFrame(sb, ease, s,
			withAlpha(rgbaScaleRgb(pt, 0.82f), 250), withAlpha(rgbaScaleRgb(pt, 0.58f), 250), accent, focus);
		return;
	}
	if (m == GuiStyleMode::Minimal) {
		drawRoundRect(sb, rad, fade(withAlpha(rgbaScaleRgb(pt, 1.15f), 238), ease));
		strokeRoundRect(sb, rad, 1.0f, fade(focus ? accent : CG_ARGB(52, 255, 255, 255), ease));
		return;
	}
	if (m == GuiStyleMode::Neon) {
		drawRoundRect(sb, rad, fade(CG_ARGB(236, 4, 5, 12), ease));
		strokeRoundRect(sb, rad, std::max(1.0f, s), fade(focus ? accent : rgbaScaleAlpha(accent, 0.45f), ease));
		if (focus) drawSoftShadow(sb, rad, P(s, 10), fade(rgbaScaleAlpha(accent, 0.35f), ease));
		return;
	}
	if (m == GuiStyleMode::Frost) {
		drawRoundRect(sb, rad, fade(withAlpha(surf, 246), ease));
		strokeRoundRect(sb, rad, 1.0f, fade(focus ? accent : CG_ARGB(78, 50, 70, 100), ease));
		if (focus) strokeRoundRect(c_rect(sb.l - 2, sb.t - 2, sb.width() + 4, sb.height() + 4), R(s, 13), 1.0f, fade(rgbaScaleAlpha(accent, 0.35f), ease));
		return;
	}
	drawRoundRectGradient(sb, rad,
		fade(hover ? CG_ARGB(236, 24, 27, 40) : CG_ARGB(220, 15, 17, 27), ease),
		fade(CG_ARGB(224, 9, 10, 17), ease), true);
	strokeRoundRect(sb, rad, 1.0f,
		fade(focus ? rgbaScaleAlpha(accent, 0.68f) : CG_ARGB(32, 255, 255, 255), ease));
	if (focus) strokeRoundRect(c_rect(sb.l - 2, sb.t - 2, sb.width() + 4, sb.height() + 4), R(s, 13), 1.0f, fade(rgbaScaleAlpha(accent, 0.20f), ease));
}

inline void drawSelectBoxChrome(c_rect box, bool open, bool hover, float ease, float s, unsigned int accent) {
	GuiStyleMode m = curSkinMode();
	unsigned int surf = skinSurfaceTint(ctx().style);
	int rad = R(s, 8);
	if (m == GuiStyleMode::Pixel) {
		unsigned int top = open ? rgbaLerp(withAlpha(rgbaScaleRgb(surf, 0.92f), 246), accent, 0.22f)
			: withAlpha(rgbaScaleRgb(surf, 0.95f), 246);
		unsigned int bot = open ? rgbaLerp(withAlpha(rgbaScaleRgb(surf, 0.62f), 246), accent, 0.12f)
			: withAlpha(rgbaScaleRgb(surf, 0.65f), 246);
		drawPixelFrame(box, ease, s, top, bot, accent, open);
		return;
	}
	if (m == GuiStyleMode::Minimal) {
		drawRoundRect(box, rad, fade(withAlpha(rgbaScaleRgb(surf, 0.95f), 235), ease));
		strokeRoundRect(box, rad, 1.0f, fade(open ? accent : CG_ARGB(48, 255, 255, 255), ease));
		return;
	}
	if (m == GuiStyleMode::Neon) {
		drawRoundRect(box, rad, fade(CG_ARGB(240, 5, 6, 14), ease));
		strokeRoundRect(box, rad, std::max(1.0f, s), fade(open ? accent : rgbaScaleAlpha(accent, 0.45f), ease));
		if (open) drawSoftShadow(box, rad, P(s, 8), fade(rgbaScaleAlpha(accent, 0.30f), ease));
		return;
	}
	if (m == GuiStyleMode::Frost) {
		drawRoundRect(box, rad, fade(withAlpha(surf, 248), ease));
		strokeRoundRect(box, rad, 1.0f, fade(open ? accent : CG_ARGB(72, 50, 70, 100), ease));
		return;
	}
	drawRoundRectGradient(box, rad,
		fade(open ? rgbaScaleAlpha(accent, 0.40f) : (hover ? CG_ARGB(26, 255, 255, 255) : CG_ARGB(15, 255, 255, 255)), ease),
		fade(CG_ARGB(8, 255, 255, 255), ease), true);
	strokeRoundRect(box, rad, m == GuiStyleMode::Velvet ? 1.6f : 1.0f,
		fade(open ? rgbaScaleAlpha(accent, 0.55f)
			: (m == GuiStyleMode::Velvet ? rgbaScaleAlpha(accent, 0.32f) : CG_ARGB(28, 255, 255, 255)), ease));
}

inline void drawSliderVisual(c_rect track, float frac, unsigned int accent, unsigned int accent2,
	float ease, float s, bool compact) {
	GuiStyleMode m = curSkinMode();
	int trackH = track.height();
	int fillW = (int)((float)track.width() * frac + 0.5f);
	int knobR = compact ? P(s, 4) : P(s, 5);
	int knobCX = track.l + (int)((float)(track.width() - 1) * frac + 0.5f);
	int midY = track.t + trackH / 2;

	if (m == GuiStyleMode::Pixel) {
		int bw = std::max(2, P(s, 2));
		drawRect(track, fade(CG_ARGB(242, 6, 6, 8), ease), bw);
		c_rect inner(track.l + bw, track.t + bw, track.width() - bw * 2, trackH - bw * 2);
		if (inner.width() > 0 && inner.height() > 0)
			fillRect(inner, fade(CG_ARGB(238, 30, 32, 40), ease));
		if (fillW > bw * 2 && inner.width() > 0 && inner.height() > 0) {
			c_rect fill(inner.l, inner.t, std::min(inner.width(), std::max(0, fillW - bw)), inner.height());
			fillRect(fill, fade(accent, ease));
			int th = std::max(1, P(s, 1));
			fillRect(c_rect(fill.l, fill.t, fill.width(), th), fade(CG_ARGB(110, 255, 255, 255), ease));
			fillRect(c_rect(fill.l, fill.b - th + 1, fill.width(), th), fade(CG_ARGB(110, 0, 0, 0), ease));
		}
		int kr = knobR + P(s, 2);
		c_rect knob(knobCX - kr, midY - kr, kr * 2, kr * 2);
		drawRoundRect(knob, 0, fade(CG_RGB(232, 232, 224), ease));
		drawRect(knob, fade(CG_ARGB(246, 8, 8, 10), ease), bw);
		int th = std::max(1, P(s, 1));
		int in = bw + P(s, 1);
		fillRect(c_rect(knob.l + in, knob.t + in, std::max(0, knob.width() - in * 2), th), fade(CG_ARGB(200, 255, 255, 255), ease));
		fillRect(c_rect(knob.l + in, knob.t + in, th, std::max(0, knob.height() - in * 2)), fade(CG_ARGB(200, 255, 255, 255), ease));
		fillRect(c_rect(knob.l + in, knob.b - in - th + 1, std::max(0, knob.width() - in * 2), th), fade(CG_ARGB(150, 0, 0, 0), ease));
		fillRect(c_rect(knob.r - in - th + 1, knob.t + in, th, std::max(0, knob.height() - in * 2)), fade(CG_ARGB(150, 0, 0, 0), ease));
		int cs = std::max(2, P(s, 3));
		fillRect(c_rect(knobCX - cs / 2, midY - cs / 2, cs, cs), fade(accent, ease));
		return;
	}
	if (m == GuiStyleMode::Minimal) {
		drawRoundRect(track, 0, fade(CG_ARGB(86, 255, 255, 255), ease));
		if (fillW > 0) drawRoundRect(c_rect(track.l, track.t, fillW, trackH), 0, fade(accent, ease));
		int kr = compact ? P(s, 3) : P(s, 4);
		int kh = kr * 2 + P(s, 4);
		c_rect knob(knobCX - kr, midY - kh / 2, kr * 2, kh);
		drawRoundRect(knob, 0, fade(accent, ease));
		return;
	}
	if (m == GuiStyleMode::Neon) {
		drawRoundRect(track, trackH / 2, fade(CG_ARGB(236, 4, 5, 12), ease));
		strokeRoundRect(track, trackH / 2, 1.0f, fade(rgbaScaleAlpha(accent, 0.42f), ease));
		if (fillW > 1) {
			c_rect fill(track.l, track.t, fillW, trackH);
			drawSoftShadow(fill, trackH / 2, P(s, 8), fade(rgbaScaleAlpha(accent, 0.46f), ease));
			drawRoundRectGradient(fill, trackH / 2, fade(CG_RGB(255, 255, 255), ease * 0.9f), fade(accent2, ease), false);
		}
		c_rect knob(knobCX - knobR, midY - knobR, knobR * 2, knobR * 2);
		drawSoftShadow(knob, knobR, P(s, 7), fade(rgbaScaleAlpha(accent, 0.65f), ease));
		drawRoundRect(knob, knobR, fade(CG_RGB(255, 255, 255), ease));
		return;
	}
	if (m == GuiStyleMode::Frost) {
		drawRoundRect(track, trackH / 2, fade(CG_ARGB(60, 40, 60, 95), ease));
		if (fillW > trackH) {
			drawRoundRectGradient(c_rect(track.l, track.t, fillW, trackH), trackH / 2,
				fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.20f), ease), fade(accent2, ease), false);
		}
		c_rect knob(knobCX - knobR, midY - knobR, knobR * 2, knobR * 2);
		drawSoftShadow(knob, knobR, P(s, 6), fade(CG_ARGB(65, 30, 50, 80), ease));
		drawRoundRect(knob, knobR, fade(CG_RGB(255, 255, 255), ease));
		strokeRoundRect(knob, knobR, 1.5f, fade(accent, ease));
		return;
	}
	// 流光 / 丝绒：渐变滑条
	drawRoundRect(track, trackH / 2, fade(CG_ARGB(150, 255, 255, 255), ease));
	if (fillW > trackH) {
		drawRoundRectGradient(c_rect(track.l, track.t, fillW, trackH), trackH / 2,
			fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.18f), ease), fade(accent2, ease), false);
	}
	c_rect knob(knobCX - knobR, midY - knobR, knobR * 2, knobR * 2);
	drawRoundRect(knob, knobR, fade(CG_RGB(255, 255, 255), ease));
	strokeRoundRect(knob, knobR, m == GuiStyleMode::Velvet ? 1.6f : 1.0f, fade(rgbaScaleAlpha(accent, 0.6f), ease));
}

// ----------------------------------------------------------------------------
// 小型识别工具
// ----------------------------------------------------------------------------
unsigned int hashName(const std::string& s) {
	unsigned int h = 2166136261u;
	for (unsigned char c : s) { h ^= c; h *= 16777619u; }
	return h;
}
unsigned int accentForName(const std::string& name) {
	return kPalette[hashName(name) % (sizeof(kPalette) / sizeof(kPalette[0]))];
}
unsigned int accentForCategory(size_t index) {
	return kPalette[index % (sizeof(kPalette) / sizeof(kPalette[0]))];
}

// 图标字：ASCII 取前 2 个字母（大写），中文取第一个 UTF-8 字符
std::string glyphOf(const std::string& name) {
	if (name.empty()) return "?";
	unsigned char first = (unsigned char)name[0];
	if (first < 0x80) {
		std::string out;
		for (char ch : name) {
			if (out.size() >= 2) break;
			if (ch == ' ') continue;
			out.push_back((char)std::toupper((unsigned char)ch));
		}
		return out.empty() ? "?" : out;
	}
	size_t n = 1;
	while (n < name.size() && ((unsigned char)name[n] & 0xC0) == 0x80) ++n;
	return name.substr(0, n);
}

bool isHiddenSetting(const Setting& st) { return !st.name.empty() && st.name[0] == '_'; }
bool isHotkeySetting(const std::string& n) {
	return n == "HotkeyVK" || n == "HotkeyAlt" || n == "HotkeyCtrl" ||
	       n == "HotkeyShift" || n == "ShortcutText";
}
bool isColorSetting(const Setting& st) {
	return st.type == SettingType::Int &&
		(st.name.find("色") != std::string::npos || st.name.find("RGB") != std::string::npos ||
		 st.name.find("颜色") != std::string::npos || st.name.find("color") != std::string::npos ||
		 st.name.find("Color") != std::string::npos);
}
bool isSliderSetting(const Setting& st) {
	return (st.type == SettingType::Int || st.type == SettingType::Float) && !isColorSetting(st);
}
int settingRowHeight(const Setting& st, float s) {
	return isSliderSetting(st) ? P(s, 46) : P(s, 34);
}
std::string formatHex(int rgb) {
	char buf[16];
	std::snprintf(buf, sizeof(buf), "#%06X", rgb & 0xFFFFFF);
	return buf;
}
std::string prettyShortcut(const std::string& text) {
	std::string out;
	for (char ch : text) {
		if (ch == '+') out += " + ";
		else out.push_back(ch);
	}
	return out;
}

// ----------------------------------------------------------------------------
// 绘制辅助
// ----------------------------------------------------------------------------
void drawSearchGlyph(int cx, int cy, int r, unsigned int col, float alpha) {
	unsigned int c = fade(col, alpha);
	strokeRoundRect(c_rect(cx - r, cy - r, r * 2 + 1, r * 2 + 1), r, 1.25f, c);
	drawLine((float)cx + r * 0.55f, (float)cy + r * 0.55f,
		(float)cx + r * 1.35f, (float)cy + r * 1.35f, c, 1.4f);
}

void drawChevron(int cx, int cy, int d, bool open, unsigned int col, float alpha) {
	unsigned int c = fade(col, alpha);
	int oy = open ? -1 : 1;
	drawLine((float)(cx - d), (float)(cy - oy * d / 2), (float)cx, (float)(cy + oy * d), c, 1.45f);
	drawLine((float)cx, (float)(cy + oy * d), (float)(cx + d), (float)(cy - oy * d / 2), c, 1.45f);
}

// 12 点活动环：按比例点亮圆点，作为头部统计的现代仪表
void drawActivityRing(c_rect rc, float ratio, unsigned int accent, float alpha, float s) {
	constexpr float kPi = 3.14159265358979f;
	int dots = 12;
	int dot = std::max(2, P(s, 2.1f));
	float cx = (float)rc.l + (float)rc.width() * 0.5f;
	float cy = (float)rc.t + (float)rc.height() * 0.5f;
	float radius = std::min((float)rc.width(), (float)rc.height()) * 0.5f - (float)dot * 0.5f;
	ratio = std::clamp(ratio, 0.0f, 1.0f);
	int lit = (int)std::lround(ratio * (float)dots);
	for (int i = 0; i < dots; ++i) {
		float ang = -kPi * 0.5f + (float)i * (2.0f * kPi / (float)dots);
		int x = (int)std::lround(cx + std::cos(ang) * radius);
		int y = (int)std::lround(cy + std::sin(ang) * radius);
		unsigned int col = (i < lit) ? accent : CG_ARGB(255, 255, 255, 32);
		drawRoundRect(c_rect(x - dot / 2, y - dot / 2, dot, dot), dot / 2,
			fade(col, alpha * (i < lit ? 1.0f : 0.9f)));
	}
}

void drawSwitch(c_rect r, float frac, unsigned int accent, float alpha) {
	float e = easeOutCubic(std::clamp(frac, 0.0f, 1.0f));
	GuiStyleMode m = curSkinMode();
	if (m == GuiStyleMode::Pixel) {
		int bw = 2;
		drawRect(r, fade(CG_ARGB(244, 8, 8, 10), alpha), bw);
		c_rect inner(r.l + bw, r.t + bw, r.width() - bw * 2, r.height() - bw * 2);
		unsigned int bg = e > 0.05f ? rgbaLerp(rgbaScaleRgb(accent, 0.55f), accent, e) : CG_RGB(46, 48, 56);
		if (inner.width() > 0 && inner.height() > 0) {
			drawRoundRect(inner, 0, fade(bg, alpha));
			int th = std::max(1, inner.height() / 6);
			fillRect(c_rect(inner.l, inner.t, inner.width(), th), fade(CG_ARGB(95, 0, 0, 0), alpha));
			fillRect(c_rect(inner.l, inner.t, th, inner.height()), fade(CG_ARGB(95, 0, 0, 0), alpha));
			fillRect(c_rect(inner.l, inner.b - th + 1, inner.width(), th), fade(CG_ARGB(85, 255, 255, 255), alpha));
		}
		int knob = r.height() - 4;
		int x = r.l + 2 + (int)((float)(r.width() - knob - 4) * e + 0.5f);
		c_rect kr(x, r.t + 2, knob, knob);
		drawRoundRect(kr, 0, fade(CG_RGB(232, 232, 224), alpha));
		drawRect(kr, fade(CG_ARGB(246, 8, 8, 10), alpha), bw);
		int th = std::max(1, knob / 6);
		fillRect(c_rect(kr.l + bw, kr.t + bw, knob - bw * 2, th), fade(CG_ARGB(190, 255, 255, 255), alpha));
		fillRect(c_rect(kr.l + bw, kr.t + bw, th, knob - bw * 2), fade(CG_ARGB(190, 255, 255, 255), alpha));
		fillRect(c_rect(kr.l + bw, kr.b - bw - th + 1, knob - bw * 2, th), fade(CG_ARGB(140, 0, 0, 0), alpha));
		return;
	}
	if (m == GuiStyleMode::Minimal) {
		drawRoundRect(r, 0, fade(CG_ARGB(72, 255, 255, 255), alpha));
		if (e > 0.01f) drawRoundRect(r, 0, fade(rgbaScaleAlpha(accent, 0.88f), alpha * e));
		strokeRoundRect(r, 0, 1.0f, fade(CG_ARGB(96, 255, 255, 255), alpha));
		int knob = r.height() - 4;
		int x = r.l + 2 + (int)((float)(r.width() - knob - 4) * e + 0.5f);
		c_rect kr(x, r.t + 2, knob, knob);
		drawRoundRect(kr, 0, fade(e > 0.5f ? CG_RGB(248, 248, 250) : CG_RGB(190, 192, 200), alpha));
		return;
	}
	if (m == GuiStyleMode::Neon) {
		int rad = R(1.0f, 6.0f);
		drawRoundRect(r, rad, fade(CG_ARGB(238, 4, 5, 12), alpha));
		strokeRoundRect(r, rad, std::max(1.0f, r.height() * 0.05f), fade(rgbaScaleAlpha(accent, e > 0.05f ? 0.95f : 0.40f), alpha));
		if (e > 0.01f) {
			drawSoftShadow(r, rad, std::max(4, r.height() / 2), fade(rgbaScaleAlpha(accent, 0.45f * e), alpha));
			drawRoundRectGradient(r, rad,
				fade(CG_RGB(255, 255, 255), alpha * e * 0.85f), fade(accent, alpha * e), true);
		}
		int knob = r.height() - 6;
		int x = r.l + 3 + (int)((float)(r.width() - knob - 6) * e + 0.5f);
		c_rect kr(x, r.t + 3, knob, knob);
		drawRoundRect(kr, rad, fade(CG_RGB(255, 255, 255), alpha));
		return;
	}
	if (m == GuiStyleMode::Frost) {
		int rad = r.height() / 2;
		drawRoundRect(r, rad, fade(CG_ARGB(72, 40, 60, 95), alpha));
		if (e > 0.01f) {
			drawRoundRectGradient(r, rad,
				fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.14f), alpha * e),
				fade(accent, alpha * e), true);
		}
		strokeRoundRect(r, rad, 1.0f, fade(e > 0.05f ? rgbaScaleAlpha(accent, 0.55f) : CG_ARGB(80, 50, 70, 100), alpha));
		int knob = r.height() - 6;
		int x = r.l + 3 + (int)((float)(r.width() - knob - 6) * e + 0.5f);
		c_rect kr(x, r.t + 3, knob, knob);
		drawSoftShadow(kr, knob / 2, P(1.0f, 4), fade(CG_ARGB(55, 30, 50, 80), alpha));
		drawRoundRect(kr, knob / 2, fade(CG_RGB(255, 255, 255), alpha));
		strokeRoundRect(kr, knob / 2, 1.0f, fade(rgbaScaleAlpha(accent, 0.55f), alpha));
		return;
	}
	// 流光 / 丝绒：胶囊开关
	int rad = r.height() / 2;
	drawRoundRect(r, rad, fade(CG_ARGB(26, 255, 255, 255), alpha));
	if (e > 0.01f) {
		drawRoundRectGradient(r, rad,
			fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.14f), alpha * e),
			fade(accent, alpha * e), true);
	}
	strokeRoundRect(r, rad, m == GuiStyleMode::Velvet ? 1.6f : 1.0f,
		fade(m == GuiStyleMode::Velvet ? rgbaScaleAlpha(accent, 0.55f) : CG_ARGB(36, 255, 255, 255), alpha));
	int knob = r.height() - 6;
	int x = r.l + 3 + (int)((float)(r.width() - knob - 6) * e + 0.5f);
	c_rect kr(x, r.t + 3, knob, knob);
	drawRoundRect(kr, knob / 2, fade(CG_RGB(246, 247, 251), alpha));
	strokeRoundRect(kr, knob / 2, 1.0f, fade(CG_ARGB(60, 255, 255, 255), alpha));
}

void drawLogoBg(c_rect r, float s, float ease, unsigned int accent, unsigned int accent2, float baseRad) {
	GuiStyleMode m = curSkinMode();
	int rad = R(s, baseRad);
	if (m == GuiStyleMode::Pixel) {
		drawPixelFrame(r, ease, s,
			rgbaLerp(accent, CG_RGB(255, 255, 255), 0.18f), rgbaScaleRgb(accent, 0.58f), accent, false);
		return;
	}
	if (m == GuiStyleMode::Minimal) {
		drawRoundRect(r, rad, fade(CG_ARGB(22, 255, 255, 255), ease));
		strokeRoundRect(r, rad, 1.5f, fade(accent, ease));
		return;
	}
	if (m == GuiStyleMode::Neon) {
		drawRoundRect(r, rad, fade(CG_ARGB(242, 6, 8, 18), ease));
		strokeRoundRect(r, rad, std::max(1.0f, s), fade(accent, ease));
		drawSoftShadow(r, rad, P(s, 10), fade(rgbaScaleAlpha(accent, 0.45f), ease));
		return;
	}
	drawRoundRectGradient(r, rad,
		fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.16f), ease), fade(accent2, ease), true);
	strokeRoundRect(r, rad, m == GuiStyleMode::Velvet ? 2.0f : 1.0f,
		fade(m == GuiStyleMode::Velvet ? rgbaScaleAlpha(accent, 0.65f) : CG_ARGB(70, 255, 255, 255), ease));
	if (m == GuiStyleMode::Velvet && r.width() > 8 && r.height() > 8) {
		strokeRoundRect(c_rect(r.l + 3, r.t + 3, r.width() - 6, r.height() - 6), rad, 1.0f,
			fade(CG_ARGB(60, 255, 255, 255), ease));
	}
}

void drawKeycap(c_rect r, const std::string& text, float s, float alpha) {
	GuiStyleMode m = curSkinMode();
	int rad = R(s, 5.0f);
	unsigned int accent = ctx().style.guiAccent;
	if (m == GuiStyleMode::Pixel) {
		drawPixelFrame(r, alpha, s, CG_ARGB(245, 48, 50, 60), CG_ARGB(245, 30, 32, 40), accent, false);
	} else if (m == GuiStyleMode::Minimal) {
		drawRoundRect(r, rad, fade(CG_ARGB(26, 255, 255, 255), alpha));
		strokeRoundRect(r, rad, 1.0f, fade(CG_ARGB(64, 255, 255, 255), alpha));
	} else if (m == GuiStyleMode::Neon) {
		drawRoundRect(r, rad, fade(CG_ARGB(238, 4, 5, 12), alpha));
		strokeRoundRect(r, rad, 1.0f, fade(rgbaScaleAlpha(accent, 0.55f), alpha));
	} else if (m == GuiStyleMode::Frost) {
		drawRoundRectGradient(r, rad, fade(CG_RGB(255, 255, 255), alpha), fade(CG_RGB(228, 236, 247), alpha), true);
		strokeRoundRect(r, rad, 1.0f, fade(CG_ARGB(96, 50, 70, 100), alpha));
	} else {
		drawRoundRectGradient(r, rad,
			fade(CG_ARGB(28, 255, 255, 255), alpha),
			fade(CG_ARGB(10, 255, 255, 255), alpha), true);
		strokeRoundRect(r, rad, m == GuiStyleMode::Velvet ? 1.5f : 1.0f,
			fade(m == GuiStyleMode::Velvet ? rgbaScaleAlpha(accent, 0.45f) : CG_ARGB(34, 255, 255, 255), alpha));
	}
	unsigned int keyText = uiText();
	if (m != GuiStyleMode::Frost && m != GuiStyleMode::Pixel) keyText = CG_RGB(214, 218, 232);
	drawText(r, text, fade(keyText, alpha), ALIGN_HCENTER | ALIGN_VCENTER,
		std::max(7, P(s, 8.5f)), 600);
}

void drawEmptyState(const GuiLayout& L, float s, float ease, unsigned int accent,
	const std::string& title, const std::string& sub) {
	int cx = L.listClip.l + L.listClip.width() / 2;
	int cy = L.listClip.t + L.listClip.height() / 2 - P(s, 20);
	int orb = P(s, 50);
	c_rect orbRc(cx - orb / 2, cy - orb / 2, orb, orb);
	drawRoundRectGradient(orbRc, P(s, 17),
		fade(CG_ARGB(18, 255, 255, 255), ease),
		fade(rgbaScaleAlpha(accent, 0.12f), ease), true);
	strokeRoundRect(orbRc, P(s, 17), 1.0f, fade(rgbaScaleAlpha(accent, 0.28f), ease));
	drawSearchGlyph(cx, cy, P(s, 8), accent, ease * 0.9f);
	drawText(c_rect(cx - P(s, 180), cy + P(s, 36), P(s, 360), P(s, 20)),
		title, fade(uiText(), ease), ALIGN_HCENTER | ALIGN_VCENTER, std::max(9, P(s, 11.5f)), 600);
	drawText(c_rect(cx - P(s, 180), cy + P(s, 56), P(s, 360), P(s, 18)),
		sub, fade(uiSub(), ease), ALIGN_HCENTER | ALIGN_VCENTER, std::max(8, P(s, 9.5f)));
}

} // anonymous namespace

// ============================================================================
// 统一布局（渲染 / 输入命中 / 滚动共用）
// ============================================================================
GuiLayout computeLayout() {
	GuiContext& c = ctx();
	GuiLayout L;
	float ease = easeOutCubic(c.guiAnim);
	float styleS = std::max(0.5f, c.style.guiScale) * std::max(0.5f, c.systemScale);
	float springT = std::clamp(c.guiAnim, 0.0f, 1.0f);
	float pop = 0.90f + 0.10f * ease + 0.02f * std::sin(springT * 3.14159265358979f);
	float s = styleS * pop;
	L.s = s;
	L.openEase = ease;

	int maxW = std::max(360, c.w - (int)(64.0f * styleS));
	int maxH = std::max(300, c.h - (int)(64.0f * styleS));
	int w = std::min((int)(900.0f * styleS), maxW);
	int h = std::min((int)(620.0f * styleS), maxH);
	w = (int)((float)w * pop + 0.5f);
	h = (int)((float)h * pop + 0.5f);
	int x = (c.w - w) / 2 + (int)((float)c.panelOffsetX * pop);
	int y = (c.h - h) / 2 + (int)((float)c.panelOffsetY * pop);
	x = std::clamp(x, -w + P(s, 90), c.w - P(s, 90));
	y = std::clamp(y, -h + P(s, 60), c.h - P(s, 60));

	L.panel.set(x, y, w, h);
	L.radius = (float)R(s, 26);

	int sideW = P(s, 224);
	if (sideW > w * 38 / 100) sideW = w * 38 / 100;
	sideW = std::max(P(s, 150), sideW);
	L.sidebar.set(x, y, sideW, h);
	L.main.set(x + sideW, y, w - sideW, h);

	int pad = P(s, 26);
	L.brand.set(x + P(s, 20), y + P(s, 22),
		std::max(P(s, 100), sideW - P(s, 40)), P(s, 44));

	L.closeBtn.set(L.main.r - pad - P(s, 34) + 1, y + P(s, 24), P(s, 34), P(s, 34));
	L.modeBtn.set(L.closeBtn.l - P(s, 8) - P(s, 34) + 1, y + P(s, 24), P(s, 34), P(s, 34));
	int searchW = P(s, 216);
	searchW = std::min(searchW, std::max(P(s, 130), L.main.width() * 38 / 100));
	int searchH = P(s, 36);
	L.searchBox.set(L.modeBtn.l - P(s, 10) - searchW + 1, y + P(s, 24), searchW, searchH);
	L.header.set(L.main.l, y, L.main.width(), P(s, 112));

	L.navX = x + P(s, 20);
	L.navW = std::max(P(s, 110), sideW - P(s, 40));
	L.navTop = y + P(s, 118);
	L.navItemH = P(s, 44);
	L.navGap = P(s, 5);
	int footCardH = P(s, 40);
	int footCardY = y + h - P(s, 18) - footCardH;
	L.navClip.set(L.navX, L.navTop, L.navW + P(s, 6),
		std::max(P(s, 36), footCardY - P(s, 14) - L.navTop));

	L.footerY = y + h - P(s, 34);
	L.listX = L.main.l + pad;
	L.listW = std::max(P(s, 120), L.main.width() - pad * 2 - P(s, 8));
	L.listTop = y + P(s, 143);
	int listBottom = L.footerY - P(s, 6);
	L.listClip.set(L.listX, L.listTop, L.listW, std::max(P(s, 40), listBottom - L.listTop));
	return L;
}

namespace render {

// ----------------------------------------------------------------------------
// 包围盒
// ----------------------------------------------------------------------------
static void unionRect(c_rect& a, const c_rect& b) {
	if (rectIsEmpty(b)) return;
	if (rectIsEmpty(a)) { a = b; return; }
	a.l = std::min(a.l, b.l); a.t = std::min(a.t, b.t);
	a.r = std::max(a.r, b.r); a.b = std::max(a.b, b.b);
}
static c_rect inflateRect(const c_rect& r, int n) {
	return c_rect(r.l - n, r.t - n, r.width() + n * 2, r.height() + n * 2);
}
static c_rect intersectRect(const c_rect& a, const c_rect& b) {
	c_rect r;
	r.l = std::max(a.l, b.l); r.t = std::max(a.t, b.t);
	r.r = std::min(a.r, b.r); r.b = std::min(a.b, b.b);
	if (r.r < r.l || r.b < r.t) return c_rect(0, 0, 0, 0);
	return r;
}

// ----------------------------------------------------------------------------
// 搜索过滤（名称 / 描述 / 设置项 / 分类）
// ----------------------------------------------------------------------------
bool featureMatchesSearch(Feature* f, const std::string& query) {
	if (!f) return false;
	if (query.empty()) return true;
	std::string hay = f->name + " " + f->desc + " " + f->category;
	for (const auto& st : f->settings) hay += " " + st.name + " " + st.desc;
	std::string ql = query;
	auto lowerAscii = [](std::string& s) {
		for (char& ch : s) {
			unsigned char uc = (unsigned char)ch;
			if (uc < 0x80) ch = (char)std::tolower(uc);
		}
	};
	lowerAscii(hay);
	lowerAscii(ql);
	return hay.find(ql) != std::string::npos;
}

// ----------------------------------------------------------------------------
// 分页页签（设置井顶部）
// ----------------------------------------------------------------------------
void renderPageTabs(Feature* f, int x, int y, int w, const ThemeColor& tc, float s) {
	auto pages = f->getPages();
	if (pages.empty()) return;
	if (f->currentPage.empty()) f->currentPage = pages[0];
	int tabH = P(s, 25);
	int pad = P(s, 3);
	int tabW = P(s, 54);
	int gap = P(s, 3);
	int barW = (int)pages.size() * tabW + (int)(pages.size() - 1) * gap + pad * 2;
	if (barW > w) barW = w;
	c_rect bar(x, y, barW, tabH + pad * 2);
	GuiStyleMode pm = curSkinMode();
	int barRad = R(s, 9);
	if (pm == GuiStyleMode::Pixel) {
		drawRoundRect(bar, 0, CG_ARGB(244, 30, 32, 40));
		drawRect(bar, CG_ARGB(242, 8, 8, 10), std::max(2, P(s, 2)));
	} else if (pm == GuiStyleMode::Frost) {
		drawRoundRect(bar, barRad, CG_ARGB(36, 40, 60, 95));
		strokeRoundRect(bar, barRad, 1.0f, CG_ARGB(60, 50, 70, 100));
	} else {
		drawRoundRect(bar, barRad, pm == GuiStyleMode::Neon ? CG_ARGB(220, 4, 5, 12) : CG_ARGB(72, 3, 4, 8));
		strokeRoundRect(bar, barRad, 1.0f, pm == GuiStyleMode::Neon ? rgbaScaleAlpha(tc.accent, 0.45f) : CG_ARGB(22, 255, 255, 255));
	}
	for (size_t i = 0; i < pages.size(); ++i) {
		c_rect tab(x + pad + (int)i * (tabW + gap), y + pad, tabW, tabH);
		if (tab.r > bar.r - pad) break;
		bool selected = (pages[i] == f->currentPage);
		int tabRad = R(s, 7);
		if (selected) {
			if (pm == GuiStyleMode::Pixel) {
				drawPixelFrame(tab, 0.9f, s,
					rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.18f), rgbaScaleRgb(tc.accent, 0.62f), tc.accent, false);
			} else if (pm == GuiStyleMode::Minimal) {
				drawRoundRect(tab, tabRad, fade(rgbaScaleAlpha(tc.accent, 0.28f), 0.9f));
				strokeRoundRect(tab, tabRad, 1.0f, fade(tc.accent, 0.9f));
			} else {
				drawRoundRectGradient(tab, tabRad,
					fade(rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.18f), 0.9f),
					fade(tc.accent, 0.9f), true);
				strokeRoundRect(tab, tabRad, pm == GuiStyleMode::Velvet ? 1.6f : 1.0f,
					fade(CG_ARGB(60, 255, 255, 255), 0.9f));
			}
		}
		unsigned int tabText = selected ? onAccentText(tc.accent) : uiSub();
		drawText(c_rect(tab.l + 3, tab.t, tab.width() - 6, tab.height()), pages[i],
			tabText, ALIGN_HCENTER | ALIGN_VCENTER, std::max(8, P(s, 9.5f)), selected ? 600 : 400);
		addHit(GuiContext::Hit::PageSelect, tab, f, nullptr, 1, 0, pages[i]);
	}
}

// ----------------------------------------------------------------------------
// 与 renderFeatureRow 完全一致的高度测量（滚动 / 虚拟化 / 点击换算共用）
// ----------------------------------------------------------------------------
int measureFeatureHeight(Feature* f, int w, float s, const std::string& searchFilter) {
	if (!f) return 0;
	if (!searchFilter.empty() && !featureMatchesSearch(f, searchFilter)) return 0;
	int total = P(s, 68);
	float exp = easeOutCubic(f->expandAnim);
	if (exp <= 0.001f) return total;

	auto pages = f->getPages();
	int pagesH = pages.empty() ? 0 : P(s, 34);
	bool shortcut = false;
	int settingsH = 0;
	for (const auto& st : f->settings) {
		if (isHiddenSetting(st)) continue;
		if (!st.page.empty() && st.page != f->currentPage) continue;
		if (isHotkeySetting(st.name)) shortcut = true;
		else settingsH += settingRowHeight(st, s);
	}
	if (shortcut) settingsH += P(s, 34);
	int wellH = (pagesH > 0 || settingsH > 0) ? pagesH + settingsH + P(s, 12) : 0;
	int childrenH = 0;
	for (auto* child : f->children) childrenH += measureFeatureHeight(child, w, s, "");
	int contentH = wellH + (wellH > 0 ? P(s, 6) : 0) + childrenH;
	return total + (int)((float)contentH * exp + 0.5f);
}

// ----------------------------------------------------------------------------
// 功能卡片（递归渲染子功能）
// ----------------------------------------------------------------------------
int renderFeatureRow(Feature* f, int x, int y, int w, int indent,
	const ThemeColor& tc, const std::string& searchFilter, float s) {
	if (!f) return 0;
	if (!searchFilter.empty() && !featureMatchesSearch(f, searchFilter)) return 0;

	GuiContext& c = ctx();
	int rowH = P(s, 60);
	int stride = P(s, 68);
	if (w - indent < P(s, 140)) return 0;
	c_rect row(x + indent, y, w - indent, rowH);
	bool hover = row.contains(c.mouseX, c.mouseY) && c.clipRect.contains(c.mouseX, c.mouseY);
	bool enabled = f->enabled.load();
	unsigned int accent = accentForName(f->name);
	unsigned int themeAccent2 = skinAccent2(tc.accent, c.style);
	float ease = c.guiAnim > 0.001f ? easeOutCubic(c.guiAnim) : 1.0f;
	if (hover) c.hoveredDesc = f->desc.empty() ? "点击开关启用模块" : f->desc;

	// 卡片底（跟随显示模式：MC 像素方块 / 极简平面 / 霓虹描边 / 霜白浅色 ...）
	unsigned int surf = skinSurfaceTint(c.style);
	int rowRad = R(s, 16);
	GuiStyleMode rowMode = curSkinMode();
	if (rowMode == GuiStyleMode::Pixel) {
		unsigned int top = enabled ? rgbaLerp(withAlpha(rgbaScaleRgb(surf, 1.08f), 246), accent, 0.10f)
			: withAlpha(rgbaScaleRgb(surf, 1.08f), 246);
		unsigned int bot = enabled ? rgbaLerp(withAlpha(rgbaScaleRgb(surf, 0.62f), 246), accent, 0.04f)
			: withAlpha(rgbaScaleRgb(surf, 0.62f), 246);
		if (hover) {
			top = rgbaLerp(top, CG_RGB(255, 255, 255), 0.12f);
			bot = rgbaLerp(bot, CG_RGB(255, 255, 255), 0.07f);
		}
		drawPixelFrame(row, ease, s, top, bot, accent, enabled);
	} else if (rowMode == GuiStyleMode::Minimal) {
		unsigned int fill = enabled ? rgbaLerp(withAlpha(rgbaScaleRgb(surf, 0.86f), 235), accent, 0.08f)
			: withAlpha(rgbaScaleRgb(surf, 0.86f), 235);
		if (hover) fill = rgbaLerp(fill, CG_RGB(255, 255, 255), 0.06f);
		drawRoundRect(row, rowRad, fade(fill, ease));
		strokeRoundRect(row, rowRad, 1.0f,
			fade(enabled ? rgbaScaleAlpha(accent, 0.58f) : CG_ARGB(40, 255, 255, 255), ease));
	} else {
		unsigned int topBase = withAlpha(surf, rowMode == GuiStyleMode::Neon ? 235 : 220);
		unsigned int botBase = withAlpha(rgbaScaleRgb(surf, 0.68f), rowMode == GuiStyleMode::Neon ? 242 : 228);
		unsigned int topCol = enabled ? rgbaLerp(topBase, accent, 0.10f) : topBase;
		unsigned int botCol = enabled ? rgbaLerp(botBase, accent, 0.04f) : botBase;
		if (hover) {
			topCol = rgbaLerp(topCol, withAlpha(rgbaScaleRgb(surf, 1.55f), 244), 0.24f);
			botCol = rgbaLerp(botCol, withAlpha(rgbaScaleRgb(surf, 1.25f), 244), 0.16f);
		}
		if (rowMode == GuiStyleMode::Neon && enabled)
			drawSoftShadow(row, rowRad, P(s, 12), fade(rgbaScaleAlpha(accent, 0.32f), ease));
		drawRoundRectGradient(row, rowRad, fade(topCol, ease), fade(botCol, ease), true);
		fillRect(c_rect(row.l + rowRad, row.t + 1, std::max(0, row.width() - rowRad * 2), 1),
			fade(CG_ARGB(rowMode == GuiStyleMode::Frost ? 110 : 20, 255, 255, 255), ease));
		unsigned int borderCol = enabled
			? rgbaScaleAlpha(accent, rowMode == GuiStyleMode::Neon ? 0.85f : (rowMode == GuiStyleMode::Velvet ? 0.42f : 0.24f))
			: (rowMode == GuiStyleMode::Frost ? CG_ARGB(70, 50, 70, 100)
				: (rowMode == GuiStyleMode::Neon ? rgbaScaleAlpha(accent, 0.32f) : CG_ARGB(30, 255, 255, 255)));
		strokeRoundRect(row, rowRad, rowMode == GuiStyleMode::Neon ? 1.8f : (rowMode == GuiStyleMode::Velvet ? 1.5f : 1.0f),
			fade(borderCol, ease));
	}

	// 启用状态左侧光条
	if (enabled) {
		if (rowMode == GuiStyleMode::Pixel) {
			c_rect bar(row.l + P(s, 3), row.t + P(s, 7), P(s, 4), row.height() - P(s, 14));
			fillRect(bar, fade(accent, ease));
			drawRect(bar, fade(CG_ARGB(220, 8, 8, 10), ease), std::max(1, P(s, 1)));
		} else if (rowMode == GuiStyleMode::Minimal) {
			fillRect(c_rect(row.l + 1, row.t + P(s, 4), P(s, 2), row.height() - P(s, 8)),
				fade(accent, ease));
		} else {
			c_rect bar(row.l, row.t + P(s, 14), P(s, 2), row.height() - P(s, 28));
			drawRoundRect(bar, R(s, 1), fade(accent, ease * 0.95f));
			if (rowMode != GuiStyleMode::Frost)
				drawRoundRect(inflateRect(bar, P(s, 1)), R(s, 2), fade(accent, ease * 0.10f));
		}
	}

	// 图标块
	int iconSize = P(s, 38);
	c_rect icon(row.l + P(s, 12), row.t + (row.height() - iconSize) / 2, iconSize, iconSize);
	if (rowMode == GuiStyleMode::Pixel) {
		drawPixelFrame(icon, ease, s,
			rgbaLerp(withAlpha(rgbaScaleRgb(surf, 1.0f), 245), accent, enabled ? 0.30f : 0.16f),
			rgbaLerp(withAlpha(rgbaScaleRgb(surf, 0.60f), 245), accent, enabled ? 0.16f : 0.08f),
			accent, false);
	} else if (rowMode == GuiStyleMode::Minimal) {
		drawRoundRect(icon, R(s, 12), fade(enabled ? rgbaScaleAlpha(accent, 0.22f) : CG_ARGB(18, 255, 255, 255), ease));
		strokeRoundRect(icon, R(s, 12), 1.0f, fade(enabled ? rgbaScaleAlpha(accent, 0.68f) : CG_ARGB(40, 255, 255, 255), ease));
	} else {
		drawRoundRectGradient(icon, R(s, 12),
			fade(rgbaScaleAlpha(accent, enabled ? 0.30f : 0.17f), ease),
			fade(rgbaScaleAlpha(accent, enabled ? 0.13f : 0.08f), ease), true);
		strokeRoundRect(icon, R(s, 12), rowMode == GuiStyleMode::Neon ? 1.6f : 1.0f,
			fade(rgbaScaleAlpha(accent, enabled ? (rowMode == GuiStyleMode::Neon ? 0.90f : 0.34f) : 0.20f), ease));
		if (rowMode == GuiStyleMode::Neon && enabled)
			drawSoftShadow(icon, R(s, 12), P(s, 8), fade(rgbaScaleAlpha(accent, 0.35f), ease));
	}
	std::string glyph = glyphOf(f->name);
	drawText(icon, glyph, fade(rowMode == GuiStyleMode::Frost ? accentInk(accent) : accent, ease),
		ALIGN_HCENTER | ALIGN_VCENTER,
		glyph.size() > 2 ? std::max(8, P(s, 9.5f)) : std::max(9, P(s, 13)), 700);

	// 右侧控件
	bool hasSettings = !f->getPages().empty() || !f->children.empty();
	if (!hasSettings) {
		for (const auto& st : f->settings) {
			if (isHiddenSetting(st)) continue;
			if (!st.page.empty() && st.page != f->currentPage) continue;
			hasSettings = true;
			break;
		}
	}
	int right = row.r - P(s, 12);
	c_rect chev;
	if (hasSettings) {
		chev.set(right - P(s, 27) + 1, row.t + (row.height() - P(s, 27)) / 2, P(s, 27), P(s, 27));
		right = chev.l - P(s, 8);
	}
	c_rect sw(right - P(s, 38) + 1, row.t + (row.height() - P(s, 20)) / 2, P(s, 38), P(s, 20));
	right = sw.l - P(s, 9);
	c_rect chip(right - P(s, 30) + 1, row.t + (row.height() - P(s, 18)) / 2, P(s, 30), P(s, 18));

	if (rowMode == GuiStyleMode::Pixel) {
		drawPixelFrame(chip, ease, s,
			enabled ? rgbaLerp(withAlpha(rgbaScaleRgb(surf, 1.0f), 245), accent, 0.24f) : withAlpha(rgbaScaleRgb(surf, 0.8f), 245),
			enabled ? rgbaLerp(withAlpha(rgbaScaleRgb(surf, 0.60f), 245), accent, 0.14f) : withAlpha(rgbaScaleRgb(surf, 0.56f), 245),
			accent, false);
	} else {
		drawRoundRect(chip, R(s, 6), fade(enabled ? rgbaScaleAlpha(accent, rowMode == GuiStyleMode::Minimal ? 0.26f : 0.16f)
			: (rowMode == GuiStyleMode::Frost ? CG_ARGB(30, 40, 60, 95) : CG_ARGB(12, 255, 255, 255)), ease));
		if (rowMode == GuiStyleMode::Frost && enabled)
			strokeRoundRect(chip, R(s, 6), 1.0f, fade(rgbaScaleAlpha(accent, 0.55f), ease));
	}
	drawText(chip, enabled ? "ON" : "OFF",
		fade(enabled ? (rowMode == GuiStyleMode::Frost ? accentInk(accent) : accent) : uiFaint(), ease),
		ALIGN_HCENTER | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 700);
	if (enabled && rowMode == GuiStyleMode::Neon) {
		drawSoftShadow(sw, R(s, 6), P(s, 10), fade(rgbaScaleAlpha(accent, 0.42f), ease));
	} else if (enabled && rowMode != GuiStyleMode::Minimal && rowMode != GuiStyleMode::Pixel && rowMode != GuiStyleMode::Frost) {
		drawRoundRect(inflateRect(sw, P(s, 3)), R(s, 11),
			fade(rgbaScaleAlpha(accent, 0.11f), ease));
	}
	drawSwitch(sw, f->toggleAnim, accent, ease);
	if (hasSettings) drawChevron((chev.l + chev.r) / 2, (chev.t + chev.b) / 2,
		P(s, 4), f->expandAnim > 0.5f, uiFaint(), ease);

	// 名称 / 描述
	int textX = icon.r + P(s, 12);
	int textW = std::max(P(s, 30), chip.l - textX - P(s, 10));
	drawText(c_rect(textX, row.t + P(s, 9), textW, P(s, 22)), f->name,
		fade(uiText(), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(9, P(s, 13.5f)), 600);
	if (!f->desc.empty()) {
		drawText(c_rect(textX, row.t + P(s, 30), textW, P(s, 18)), f->desc,
			fade(uiSub(), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 9.5f)));
	}

	addHit(GuiContext::Hit::ToggleFeat, row, f);
	if (hasSettings) addHit(GuiContext::Hit::ExpandFeat, chev, f);

	int used = stride;
	float exp = easeOutCubic(f->expandAnim);
	if (exp <= 0.001f) return used;

	// 展开区域测量
	auto pages = f->getPages();
	int pagesH = pages.empty() ? 0 : P(s, 34);
	bool shortcut = false;
	int settingsH = 0;
	for (const auto& st : f->settings) {
		if (isHiddenSetting(st)) continue;
		if (!st.page.empty() && st.page != f->currentPage) continue;
		if (isHotkeySetting(st.name)) shortcut = true;
		else settingsH += settingRowHeight(st, s);
	}
	if (shortcut) settingsH += P(s, 34);
	int wellH = (pagesH > 0 || settingsH > 0) ? pagesH + settingsH + P(s, 12) : 0;
	int childrenH = 0;
	for (auto* child : f->children) childrenH += measureFeatureHeight(child, w, s, "");
	int contentH = wellH + (wellH > 0 ? P(s, 6) : 0) + childrenH;
	int clippedSubH = (int)((float)contentH * exp + 0.5f);
	if (clippedSubH <= 0) return used;

	int subTop = y + stride;
	c_rect savedClip = c.clipRect;
	c_rect subClip = intersectRect(savedClip, c_rect(row.l, subTop, row.width(), clippedSubH));
	if (subClip.width() > 0 && subClip.height() > 0) c.clipRect = subClip;

	int wellX = row.l + P(s, 58);
	int wellW = std::max(P(s, 120), row.width() - P(s, 68));
	int wellY = subTop + P(s, 3);
	int yCursor = wellY + P(s, 6);
	if (wellH > 0) {
		c_rect well(wellX, wellY, wellW, wellH);
		drawSettingWell(well, s, exp);
		// 与图标相连的细引导线
		drawLine((float)(row.l + P(s, 31)), (float)(row.b + 1),
			(float)(row.l + P(s, 31)), (float)(well.b - P(s, 10)),
			skinIsFrost() ? CG_ARGB(60, 50, 70, 100) : CG_ARGB(30, 255, 255, 255), 1.0f);

		if (!pages.empty()) {
			renderPageTabs(f, well.l + P(s, 8), yCursor, well.width() - P(s, 16), tc, s);
			yCursor += P(s, 34);
		}

		bool shortcutRendered = false;
		for (auto& st : f->settings) {
			if (isHiddenSetting(st)) continue;
			if (!st.page.empty() && st.page != f->currentPage) continue;

			if (isHotkeySetting(st.name)) {
				if (shortcutRendered) continue;
				shortcutRendered = true;
				c_rect sr(well.l + P(s, 6), yCursor, well.width() - P(s, 12), P(s, 34));
				bool hov = sr.contains(c.mouseX, c.mouseY);
				if (hov) drawRoundRect(sr, R(s, 9), rowHoverTint());
				Setting* txtSet = f->findSetting("ShortcutText");
				std::string shortcutText = txtSet ? txtSet->asString() : "无";
				drawText(c_rect(sr.l + P(s, 10), sr.t, sr.width() / 2, sr.height()),
					"快捷键", fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 10.5f)));
				int kw = P(s, 52);
				c_rect key(sr.r - P(s, 10) - kw + 1, sr.t + (sr.height() - P(s, 22)) / 2, kw, P(s, 22));
				drawKeycap(key, prettyShortcut(shortcutText), s, exp);
				addHit(GuiContext::Hit::CaptureShortcut, sr, f, nullptr, 1);
				addHit(GuiContext::Hit::CaptureShortcut, sr, f, nullptr, -1);
				yCursor += P(s, 34);
				continue;
			}

			bool color = isColorSetting(st);
			int rh = settingRowHeight(st, s);
			c_rect sr(well.l + P(s, 6), yCursor, well.width() - P(s, 12), rh);
			bool hov = sr.contains(c.mouseX, c.mouseY);
			if (hov) drawRoundRect(sr, R(s, 9), rowHoverTint());

			if (color) {
				drawText(c_rect(sr.l + P(s, 10), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 10.5f)));
				int rgb = st.asInt();
				unsigned int col = CG_ARGB(255, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
				int hexW = P(s, 56);
				int sw2 = P(s, 22);
				c_rect swatch(sr.r - P(s, 10) - hexW - sw2 - P(s, 8),
					sr.t + (sr.height() - sw2) / 2, sw2, sw2);
				drawRoundRect(swatch, R(s, 5), fade(col, exp));
				strokeRoundRect(swatch, R(s, 5), 1.0f,
					skinIsFrost() ? CG_ARGB(90, 40, 60, 90) : CG_ARGB(70, 255, 255, 255));
				drawText(c_rect(swatch.r + P(s, 8), sr.t, hexW, sr.height()),
					formatHex(rgb), fade(tc.sub, exp), ALIGN_RIGHT | ALIGN_VCENTER,
					std::max(7, P(s, 9)), 600);
				addHit(GuiContext::Hit::PickColor, swatch, f, const_cast<Setting*>(&st));
				addHit(GuiContext::Hit::PickColor, sr, f, const_cast<Setting*>(&st));
			} else if (st.type == SettingType::Select) {
				drawText(c_rect(sr.l + P(s, 10), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 10.5f)));
				int selW = P(s, 126);
				int selH = P(s, 26);
				c_rect box(sr.r - P(s, 10) - selW + 1, sr.t + (sr.height() - selH) / 2, selW, selH);
				bool open = c.selectDropdown.active && c.selectDropdown.set == &st;
				bool bHover = box.contains(c.mouseX, c.mouseY);
				drawSelectBoxChrome(box, open, bHover, exp, s, tc.accent);
				drawText(c_rect(box.l + P(s, 9), box.t, box.width() - P(s, 26), box.height()),
					st.text(), fade(uiText(), exp), ALIGN_LEFT | ALIGN_VCENTER,
					std::max(7, P(s, 9.5f)));
				drawChevron((box.l + box.r) / 2 + box.width() / 2 - P(s, 13),
					(box.t + box.b) / 2, P(s, 3), false, uiSub(), exp);
				addHit(GuiContext::Hit::SelectDropdown, box, f, const_cast<Setting*>(&st));
				addHit(GuiContext::Hit::SelectDropdown, sr, f, const_cast<Setting*>(&st));
				if (open) c.selectDropdown.triggerRect = box;
			} else if (isSliderSetting(st)) {
				drawText(c_rect(sr.l + P(s, 10), sr.t + P(s, 2), sr.width() / 2, P(s, 18)),
					st.name, fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER,
					std::max(8, P(s, 10.5f)));
				drawText(c_rect(sr.l + sr.width() / 2 - P(s, 10), sr.t + P(s, 2),
					sr.width() / 2, P(s, 18)), sliderDisplayText(st), fade(accentInk(tc.accent), exp),
					ALIGN_RIGHT | ALIGN_VCENTER, std::max(8, P(s, 10)), 650);
				float frac = sliderVisualFraction(st);
				int trackH = P(s, 5);
				c_rect track(sr.l + P(s, 12), sr.b - P(s, 12), sr.width() - P(s, 24), trackH);
				drawSliderVisual(track, frac, tc.accent, themeAccent2, exp, s, false);
				addHit(GuiContext::Hit::DragSlider, sr, f, const_cast<Setting*>(&st));
				if (!c.hits.empty() && c.hits.back().type == GuiContext::Hit::DragSlider &&
					c.hits.back().set == &st) c.hits.back().track = track;
			} else if (st.type == SettingType::Bool) {
				drawText(c_rect(sr.l + P(s, 10), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 10.5f)));
				int mw = P(s, 34), mh = P(s, 19);
				c_rect mini(sr.r - P(s, 10) - mw + 1, sr.t + (sr.height() - mh) / 2, mw, mh);
				drawSwitch(mini, st.asBool() ? 1.0f : 0.0f, tc.accent, exp);
				addHit(GuiContext::Hit::ToggleSetting, sr, f, const_cast<Setting*>(&st));
			} else {
				drawText(c_rect(sr.l + P(s, 10), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 10.5f)));
				int chipW = P(s, 110);
				c_rect val(sr.r - P(s, 10) - chipW + 1, sr.t + (sr.height() - P(s, 24)) / 2, chipW, P(s, 24));
				if (skinIsPixel()) drawPixelFrame(val, exp, s, CG_ARGB(245, 42, 44, 54), CG_ARGB(245, 26, 28, 36), tc.accent, false);
				else drawRoundRect(val, R(s, 7), fade(valueChipBg(), exp));
				drawText(c_rect(val.l + P(s, 7), val.t, val.width() - P(s, 14), val.height()),
					st.text(), fade(uiText(), exp), ALIGN_RIGHT | ALIGN_VCENTER,
					std::max(7, P(s, 9.5f)));
				addHit(GuiContext::Hit::StepSetting, sr, f, const_cast<Setting*>(&st));
			}
			yCursor += rh;
		}
		yCursor = wellY + wellH + P(s, 6);
	}

	for (auto* child : f->children) {
		int h = renderFeatureRow(child, x, yCursor, w, indent + P(s, 16), tc, searchFilter, s);
		yCursor += h;
	}
	c.clipRect = savedClip;

	int totalH = P(s, 68) + clippedSubH;
	return totalH;
}

// ============================================================================
// 彗星式竖条多列模式（Columns）
//   • 顶栏：品牌 / 搜索 / 全部·已启用筛选 / 切换面板 / 关闭
//   • 每个分类一条独立竖栏，列内模块紧凑排列，设置原地展开
//   • 每条竖栏拥有自己的 GPU 背景，列间透明可见桌面
// ============================================================================
static int colSettingHeight(const Setting& st, float s) {
	return isSliderSetting(st) ? P(s, 40) : P(s, 32);
}

int measureColumnFeature(Feature* f, int w, float s, const std::string& searchFilter) {
	if (!f) return 0;
	if (!searchFilter.empty() && !featureMatchesSearch(f, searchFilter)) return 0;
	if (w < P(s, 80)) return 0;
	int total = P(s, 48);   // 行 44 + 间距 4
	float exp = easeOutCubic(f->expandAnim);
	if (exp <= 0.001f) return total;

	auto pages = f->getPages();
	int pagesH = pages.empty() ? 0 : P(s, 34);
	bool shortcut = false;
	int settingsH = 0;
	for (const auto& st : f->settings) {
		if (isHiddenSetting(st)) continue;
		if (!st.page.empty() && st.page != f->currentPage) continue;
		if (isHotkeySetting(st.name)) shortcut = true;
		else settingsH += colSettingHeight(st, s);
	}
	if (shortcut) settingsH += P(s, 32);
	int wellH = (pagesH > 0 || settingsH > 0) ? pagesH + settingsH + P(s, 10) : 0;
	int childrenH = 0;
	for (auto* child : f->children) childrenH += measureColumnFeature(child, w, s, "");
	int contentH = wellH + (wellH > 0 ? P(s, 4) : 0) + childrenH;
	return total + (int)((float)contentH * exp + 0.5f);
}

int measureColumnContent(const std::string& category, int w, float s, const std::string& searchFilter) {
	GuiContext& c = ctx();
	int total = 0;
	for (auto* f : Registry::instance().allFeatures()) {
		if (!f || !f->visibleInClickGui || f->category != category) continue;
		if (!searchFilter.empty() && !featureMatchesSearch(f, searchFilter)) continue;
		if (c.moduleFilter == 1 && !f->enabled.load()) continue;
		total += measureColumnFeature(f, w, s, searchFilter);
	}
	return total;
}

int renderColumnFeature(Feature* f, int x, int y, int w, int indent, const ThemeColor& tc,
	const std::string& searchFilter, float s) {
	if (!f) return 0;
	if (!searchFilter.empty() && !featureMatchesSearch(f, searchFilter)) return 0;
	GuiContext& c = ctx();
	int rowH = P(s, 44);
	int stride = P(s, 48);
	if (w - indent < P(s, 80)) return 0;
	c_rect row(x + indent, y, w - indent, rowH);
	bool hover = row.contains(c.mouseX, c.mouseY) && c.clipRect.contains(c.mouseX, c.mouseY);
	bool enabled = f->enabled.load();
	unsigned int accent = accentForName(f->name);
	unsigned int accent2 = skinAccent2(tc.accent, c.style);
	float ease = c.guiAnim > 0.001f ? easeOutCubic(c.guiAnim) : 1.0f;
	if (hover) c.hoveredDesc = f->desc;

	// 紧凑行底（跟随显示模式）
	unsigned int csurf = skinSurfaceTint(c.style);
	GuiStyleMode colMode = curSkinMode();
	int colRad = R(s, 10);
	if (colMode == GuiStyleMode::Pixel) {
		unsigned int top = enabled ? rgbaLerp(withAlpha(rgbaScaleRgb(csurf, 1.08f), 246), accent, 0.12f)
			: withAlpha(rgbaScaleRgb(csurf, 1.08f), 246);
		unsigned int bot = enabled ? rgbaLerp(withAlpha(rgbaScaleRgb(csurf, 0.62f), 246), accent, 0.04f)
			: withAlpha(rgbaScaleRgb(csurf, 0.62f), 246);
		if (hover) { top = rgbaLerp(top, CG_RGB(255, 255, 255), 0.12f); bot = rgbaLerp(bot, CG_RGB(255, 255, 255), 0.07f); }
		drawPixelFrame(row, ease, s, top, bot, accent, enabled);
	} else if (colMode == GuiStyleMode::Minimal) {
		unsigned int fill = enabled ? rgbaLerp(withAlpha(rgbaScaleRgb(csurf, 0.86f), 235), accent, 0.08f)
			: withAlpha(rgbaScaleRgb(csurf, 0.86f), 235);
		if (hover) fill = rgbaLerp(fill, CG_RGB(255, 255, 255), 0.06f);
		drawRoundRect(row, colRad, fade(fill, ease));
		strokeRoundRect(row, colRad, 1.0f, fade(enabled ? rgbaScaleAlpha(accent, 0.58f) : CG_ARGB(38, 255, 255, 255), ease));
	} else {
		unsigned int topCol = enabled ? rgbaLerp(withAlpha(csurf, 150), accent, 0.13f)
			: (colMode == GuiStyleMode::Frost ? CG_ARGB(150, 255, 255, 255) : CG_ARGB(70, 255, 255, 255));
		unsigned int botCol = enabled ? rgbaLerp(withAlpha(rgbaScaleRgb(csurf, 0.62f), 150), accent, 0.05f)
			: (colMode == GuiStyleMode::Frost ? CG_ARGB(120, 240, 246, 252) : CG_ARGB(42, 255, 255, 255));
		if (hover) {
			topCol = rgbaLerp(topCol, withAlpha(rgbaScaleRgb(csurf, 1.6f), 205), 0.24f);
			botCol = rgbaLerp(botCol, withAlpha(rgbaScaleRgb(csurf, 1.25f), 195), 0.16f);
		}
		if (colMode == GuiStyleMode::Neon && enabled)
			drawSoftShadow(row, colRad, P(s, 10), fade(rgbaScaleAlpha(accent, 0.30f), ease));
		drawRoundRectGradient(row, colRad, fade(topCol, ease), fade(botCol, ease), true);
		unsigned int borderCol = enabled
			? rgbaScaleAlpha(accent, colMode == GuiStyleMode::Neon ? 0.85f : (colMode == GuiStyleMode::Velvet ? 0.42f : 0.24f))
			: (colMode == GuiStyleMode::Frost ? CG_ARGB(70, 50, 70, 100)
				: (colMode == GuiStyleMode::Neon ? rgbaScaleAlpha(accent, 0.32f) : CG_ARGB(18, 255, 255, 255)));
		strokeRoundRect(row, colRad, colMode == GuiStyleMode::Neon ? 1.8f : (colMode == GuiStyleMode::Velvet ? 1.5f : 1.0f),
			fade(borderCol, ease));
	}
	if (enabled) {
		if (colMode == GuiStyleMode::Pixel)
			fillRect(c_rect(row.l + P(s, 3), row.t + P(s, 7), P(s, 3), row.height() - P(s, 14)), fade(accent, ease));
		else if (colMode == GuiStyleMode::Minimal)
			fillRect(c_rect(row.l + 1, row.t + P(s, 4), P(s, 2), row.height() - P(s, 8)), fade(accent, ease));
		else if (colMode != GuiStyleMode::Frost)
			drawRoundRect(c_rect(row.l, row.t + P(s, 10), P(s, 2), row.height() - P(s, 20)),
				R(s, 1), fade(accent, ease * 0.95f));
	}

	// 图标块
	int tile = P(s, 28);
	c_rect tr(row.l + P(s, 9), row.t + (rowH - tile) / 2, tile, tile);
	if (colMode == GuiStyleMode::Pixel) {
		drawPixelFrame(tr, ease, s,
			rgbaLerp(withAlpha(rgbaScaleRgb(csurf, 1.0f), 245), accent, enabled ? 0.30f : 0.16f),
			rgbaLerp(withAlpha(rgbaScaleRgb(csurf, 0.60f), 245), accent, enabled ? 0.16f : 0.08f),
			accent, false);
	} else if (colMode == GuiStyleMode::Minimal) {
		drawRoundRect(tr, R(s, 8), fade(enabled ? rgbaScaleAlpha(accent, 0.22f) : CG_ARGB(18, 255, 255, 255), ease));
		strokeRoundRect(tr, R(s, 8), 1.0f, fade(enabled ? rgbaScaleAlpha(accent, 0.68f) : CG_ARGB(40, 255, 255, 255), ease));
	} else {
		drawRoundRectGradient(tr, R(s, 8),
			fade(rgbaScaleAlpha(accent, enabled ? 0.32f : 0.17f), ease),
			fade(rgbaScaleAlpha(accent, 0.08f), ease), true);
		strokeRoundRect(tr, R(s, 8), colMode == GuiStyleMode::Neon ? 1.6f : 1.0f,
			fade(rgbaScaleAlpha(accent, enabled ? (colMode == GuiStyleMode::Neon ? 0.90f : 0.32f) : 0.20f), ease));
	}
	std::string glyph = glyphOf(f->name);
	drawText(tr, glyph, fade(colMode == GuiStyleMode::Frost ? accentInk(accent) : accent, ease), ALIGN_HCENTER | ALIGN_VCENTER,
		glyph.size() > 2 ? std::max(5, P(s, 6.5f)) : std::max(7, P(s, 9.5f)), 700);

	// 右侧控件
	bool hasSettings = !f->getPages().empty() || !f->children.empty();
	if (!hasSettings) {
		for (const auto& st : f->settings) {
			if (isHiddenSetting(st)) continue;
			if (!st.page.empty() && st.page != f->currentPage) continue;
			hasSettings = true; break;
		}
	}
	int right = row.r - P(s, 8);
	c_rect chev;
	if (hasSettings) {
		chev.set(right - P(s, 20) + 1, row.t + (rowH - P(s, 20)) / 2, P(s, 20), P(s, 20));
		right = chev.l - P(s, 4);
	}
	c_rect sw(right - P(s, 32) + 1, row.t + (rowH - P(s, 17)) / 2, P(s, 32), P(s, 17));
	if (enabled && colMode == GuiStyleMode::Neon) {
		drawSoftShadow(sw, R(s, 6), P(s, 9), fade(rgbaScaleAlpha(accent, 0.42f), ease));
	} else if (enabled && colMode != GuiStyleMode::Minimal && colMode != GuiStyleMode::Pixel && colMode != GuiStyleMode::Frost) {
		drawRoundRect(inflateRect(sw, P(s, 2)), R(s, 9),
			fade(rgbaScaleAlpha(accent, 0.12f), ease));
	}
	drawSwitch(sw, f->toggleAnim, accent, ease);
	if (hasSettings) drawChevron((chev.l + chev.r) / 2, (chev.t + chev.b) / 2,
		P(s, 3), f->expandAnim > 0.5f, uiFaint(), ease);

	// 名称
	int textX = tr.r + P(s, 8);
	int textW = std::max(P(s, 18), sw.l - textX - P(s, 4));
	unsigned int nameCol = enabled ? uiText() : rgbaLerp(uiText(), uiSub(), 0.35f);
	drawText(c_rect(textX, row.t, textW, rowH), f->name, fade(nameCol, ease),
		ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 11)), 600);

	addHit(GuiContext::Hit::ToggleFeat, row, f);
	if (hasSettings) addHit(GuiContext::Hit::ExpandFeat, chev, f);

	int used = stride;
	float exp = easeOutCubic(f->expandAnim);
	if (exp <= 0.001f) return used;

	auto pages = f->getPages();
	int pagesH = pages.empty() ? 0 : P(s, 34);
	bool shortcut = false;
	int settingsH = 0;
	for (const auto& st : f->settings) {
		if (isHiddenSetting(st)) continue;
		if (!st.page.empty() && st.page != f->currentPage) continue;
		if (isHotkeySetting(st.name)) shortcut = true;
		else settingsH += colSettingHeight(st, s);
	}
	if (shortcut) settingsH += P(s, 32);
	int wellH = (pagesH > 0 || settingsH > 0) ? pagesH + settingsH + P(s, 10) : 0;
	int childrenH = 0;
	for (auto* child : f->children) childrenH += measureColumnFeature(child, w, s, "");
	int contentH = wellH + (wellH > 0 ? P(s, 4) : 0) + childrenH;
	int clippedSubH = (int)((float)contentH * exp + 0.5f);
	if (clippedSubH <= 0) return used;

	int subTop = y + stride;
	c_rect savedClip = c.clipRect;
	c_rect subClip = intersectRect(savedClip, c_rect(row.l, subTop, row.width(), clippedSubH));
	if (subClip.width() > 0 && subClip.height() > 0) c.clipRect = subClip;

	int yCursor = subTop;
	if (wellH > 0) {
		int wellX = row.l + P(s, 6);
		int wellW = row.width() - P(s, 12);
		c_rect well(wellX, yCursor, wellW, wellH);
		drawSettingWell(well, s, exp);

		int wx = well.l + P(s, 6);
		int ww = well.width() - P(s, 12);
		int wc = well.t + P(s, 5);
		if (!pages.empty()) {
			renderPageTabs(f, wx, wc, ww, tc, s);
			wc += P(s, 34);
		}

		bool shortcutRendered = false;
		for (auto& st : f->settings) {
			if (isHiddenSetting(st)) continue;
			if (!st.page.empty() && st.page != f->currentPage) continue;

			if (isHotkeySetting(st.name)) {
				if (shortcutRendered) continue;
				shortcutRendered = true;
				c_rect sr(wx, wc, ww, P(s, 32));
				if (sr.contains(c.mouseX, c.mouseY))
					drawRoundRect(sr, R(s, 7), fade(rowHoverTint(), exp));
				Setting* txtSet = f->findSetting("ShortcutText");
				std::string shortcutText = txtSet ? txtSet->asString() : "无";
				drawText(c_rect(sr.l + P(s, 7), sr.t, sr.width() / 2, sr.height()), "快捷键",
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 9)));
				int kw = std::max(P(s, 40), (int)shortcutText.size() * P(s, 5) + P(s, 14));
				kw = std::min(kw, sr.width() - P(s, 54));
				c_rect key(sr.r - P(s, 7) - kw + 1, sr.t + (sr.height() - P(s, 20)) / 2, kw, P(s, 20));
				drawKeycap(key, prettyShortcut(shortcutText), s, exp);
				addHit(GuiContext::Hit::CaptureShortcut, sr, f, nullptr, 1);
				addHit(GuiContext::Hit::CaptureShortcut, sr, f, nullptr, -1);
				wc += P(s, 32);
				continue;
			}

			bool color = isColorSetting(st);
			int rh = colSettingHeight(st, s);
			c_rect sr(wx, wc, ww, rh);
			if (sr.contains(c.mouseX, c.mouseY))
				drawRoundRect(sr, R(s, 7), fade(rowHoverTint(), exp));
			int labelFont = std::max(7, P(s, 9));

			if (color) {
				drawText(c_rect(sr.l + P(s, 7), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				int rgb = st.asInt();
				unsigned int col = CG_ARGB(255, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
				int sw2 = P(s, 18);
				c_rect swatch(sr.r - P(s, 7) - sw2, sr.t + (sr.height() - sw2) / 2, sw2, sw2);
				drawRoundRect(swatch, R(s, 4), fade(col, exp));
				strokeRoundRect(swatch, R(s, 4), 1.0f,
					skinIsFrost() ? CG_ARGB(90, 40, 60, 90) : CG_ARGB(70, 255, 255, 255));
				addHit(GuiContext::Hit::PickColor, swatch, f, &st);
				addHit(GuiContext::Hit::PickColor, sr, f, &st);
			} else if (st.type == SettingType::Select) {
				drawText(c_rect(sr.l + P(s, 7), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				int selW = P(s, 82), selH = P(s, 22);
				c_rect box(sr.r - P(s, 7) - selW + 1, sr.t + (sr.height() - selH) / 2, selW, selH);
				bool open = c.selectDropdown.active && c.selectDropdown.set == &st;
				bool bHover = box.contains(c.mouseX, c.mouseY);
				drawSelectBoxChrome(box, open, bHover, exp, s, tc.accent);
				drawText(c_rect(box.l + P(s, 7), box.t, box.width() - P(s, 20), box.height()),
					st.text(), fade(uiText(), exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 8)));
				drawChevron(box.r - P(s, 10), (box.t + box.b) / 2, P(s, 2), false, uiSub(), exp);
				addHit(GuiContext::Hit::SelectDropdown, box, f, &st);
				addHit(GuiContext::Hit::SelectDropdown, sr, f, &st);
				if (open) c.selectDropdown.triggerRect = box;
			} else if (isSliderSetting(st)) {
				drawText(c_rect(sr.l + P(s, 7), sr.t + P(s, 2), sr.width() / 2, P(s, 16)), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				drawText(c_rect(sr.l + sr.width() / 2 - P(s, 7), sr.t + P(s, 2), sr.width() / 2, P(s, 16)),
					sliderDisplayText(st), fade(accentInk(tc.accent), exp), ALIGN_RIGHT | ALIGN_VCENTER, std::max(7, P(s, 8.5f)), 650);
				float frac = sliderVisualFraction(st);
				int trackH = P(s, 4);
				c_rect track(sr.l + P(s, 9), sr.b - P(s, 9), sr.width() - P(s, 18), trackH);
				drawSliderVisual(track, frac, tc.accent, accent2, exp, s, true);
				addHit(GuiContext::Hit::DragSlider, sr, f, &st);
				if (!c.hits.empty() && c.hits.back().type == GuiContext::Hit::DragSlider &&
					c.hits.back().set == &st) c.hits.back().track = track;
			} else if (st.type == SettingType::Bool) {
				drawText(c_rect(sr.l + P(s, 7), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				int mw = P(s, 28), mh = P(s, 15);
				c_rect mini(sr.r - P(s, 7) - mw + 1, sr.t + (sr.height() - mh) / 2, mw, mh);
				drawSwitch(mini, st.asBool() ? 1.0f : 0.0f, tc.accent, exp);
				addHit(GuiContext::Hit::ToggleSetting, sr, f, &st);
			} else {
				drawText(c_rect(sr.l + P(s, 7), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				int chipW = P(s, 66);
				c_rect val(sr.r - P(s, 7) - chipW + 1, sr.t + (sr.height() - P(s, 22)) / 2, chipW, P(s, 22));
				if (skinIsPixel()) drawPixelFrame(val, exp, s, CG_ARGB(245, 42, 44, 54), CG_ARGB(245, 26, 28, 36), tc.accent, false);
				else drawRoundRect(val, R(s, 6), fade(valueChipBg(), exp));
				drawText(c_rect(val.l + P(s, 5), val.t, val.width() - P(s, 10), val.height()),
					st.text(), fade(uiText(), exp), ALIGN_RIGHT | ALIGN_VCENTER, std::max(6, P(s, 8)));
				addHit(GuiContext::Hit::StepSetting, sr, f, &st);
			}
			wc += rh;
		}
		yCursor = well.t + wellH + P(s, 4);
	}
	for (auto* child : f->children) {
		int h = renderColumnFeature(child, x, yCursor, w, indent + P(s, 10), tc, searchFilter, s);
		yCursor += h;
	}
	c.clipRect = savedClip;
	return P(s, 48) + clippedSubH;
}

// 竖条模式顶栏绘制（品牌 / 搜索 / 筛选 / 切换 / 关闭）
static void renderColumnsTopBar(const ColumnsLayout& L, const ThemeColor& tc, float ease, float s,
	bool bgActive, float glass, int baseCount, int baseActive) {
	GuiContext& c = ctx();
	unsigned int accent = tc.accent;
	unsigned int accent2 = skinAccent2(accent, c.style);
	c_rect bar = L.topBar;
	GuiStyleMode barMode = curSkinMode();
	int barRad = barMode == GuiStyleMode::Pixel ? 0
		: (barMode == GuiStyleMode::Neon ? std::max(1, P(s, 3))
			: (barMode == GuiStyleMode::Minimal ? P(s, 5) : R(s, 23)));
	skinShadow(bar, barRad, P(s, 14), fade(CG_ARGB(140, 0, 0, 0), ease), ease, accent);
	unsigned int pt = skinPanelTint(c.style);
	unsigned int surf = skinSurfaceTint(c.style);
	if (barMode == GuiStyleMode::Pixel) {
		drawPixelFrame(bar, ease, s,
			withAlpha(rgbaScaleRgb(pt, 1.08f), 248), withAlpha(rgbaScaleRgb(pt, 0.72f), 248), accent, false);
		drawPixelTexture(bar, ease, s, CG_RGB(255, 255, 255), 9);
	} else if (barMode == GuiStyleMode::Minimal) {
		drawRoundRect(bar, barRad, fade(withAlpha(rgbaScaleRgb(pt, 1.04f), 244), ease));
		strokeRoundRect(bar, barRad, 1.0f, fade(CG_ARGB(70, 255, 255, 255), ease));
	} else if (barMode == GuiStyleMode::Neon) {
		drawRoundRectGradient(bar, barRad, fade(withAlpha(rgbaScaleRgb(pt, 1.10f), 240), ease),
			fade(withAlpha(rgbaScaleRgb(pt, 0.72f), 236), ease), true);
		drawScanlines(bar, ease, s, accent, 24);
		strokeRoundRect(bar, barRad, 2.0f, fade(accent, ease));
	} else if (barMode == GuiStyleMode::Frost) {
		int topA = bgActive ? (int)(224.0f + 18.0f * glass + 0.5f) : 248;
		int botA = bgActive ? (int)(212.0f + 22.0f * glass + 0.5f) : 244;
		drawRoundRectGradient(bar, barRad, fade(withAlpha(rgbaScaleRgb(pt, 1.16f), topA), ease),
			fade(withAlpha(rgbaScaleRgb(pt, 0.93f), botA), ease), true);
		strokeRoundRect(bar, barRad, 1.5f, fade(CG_ARGB(96, 50, 70, 100), ease));
		fillRect(c_rect(bar.l + barRad, bar.t + 1, std::max(0, bar.width() - barRad * 2), 1),
			fade(CG_ARGB(170, 255, 255, 255), ease));
	} else {
		if (bgActive) {
			int topA = (int)(40.0f + 160.0f * glass + 0.5f);
			int botA = (int)(20.0f + 140.0f * glass + 0.5f);
			drawRoundRectGradient(bar, barRad, fade(withAlpha(pt, topA), ease),
				fade(withAlpha(rgbaScaleRgb(pt, 0.82f), botA), ease), true);
		} else {
			drawRoundRectGradient(bar, barRad, fade(withAlpha(rgbaScaleRgb(surf, 0.82f), 250), ease),
				fade(withAlpha(rgbaScaleRgb(pt, 1.35f), 246), ease), true);
		}
		strokeRoundRect(bar, barRad, barMode == GuiStyleMode::Velvet ? 2.0f : 1.0f,
			fade(barMode == GuiStyleMode::Velvet ? rgbaScaleAlpha(accent, 0.48f)
				: rgbaLerp(CG_ARGB(70, 255, 255, 255), accent, 0.25f), ease));
		fillRect(c_rect(bar.l + barRad, bar.t + 1, std::max(0, bar.width() - barRad * 2), 1),
			fade(CG_ARGB(30, 255, 255, 255), ease));
	}

	// 品牌
	c_rect brand = L.brand;
	int logo = P(s, 28);
	c_rect logoRc(brand.l, brand.t + (brand.height() - logo) / 2, logo, logo);
	drawLogoBg(logoRc, s, ease, accent, accent2, 9.0f);
	unsigned int logoText = (skinIsMinimal() || skinIsNeon()) ? accent : CG_RGB(255, 255, 255);
	drawText(logoRc, "C", fade(logoText, ease), ALIGN_HCENTER | ALIGN_VCENTER,
		P(s, 13), 700);
	drawText(c_rect(logoRc.r + P(s, 8), brand.t, brand.width() - logo - P(s, 8), brand.height()),
		"CClickGUI", fade(uiText(), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 12)), 700);

	// 搜索胶囊
	c_rect sb = L.searchBox;
	c.searchBoxRect = sb;
	bool focus = c.searchActive;
	bool hover = sb.contains(c.mouseX, c.mouseY) || focus;
	drawSearchBoxChrome(sb, focus, hover, ease, s, accent, accent2);
	drawSearchGlyph(sb.l + P(s, 13), sb.t + sb.height() / 2, P(s, 4), uiSub(), ease * 0.9f);
	std::string query = searchText;
	bool hasClear = !query.empty();
	int clearW = hasClear ? P(s, 20) : 0;
	int colSearchFontPx = std::max(7, P(s, 9.5f));
	drawText(c_rect(sb.l + P(s, 23), sb.t, sb.width() - P(s, 23) - P(s, 8) - clearW, sb.height()),
		query.empty() ? "搜索模块..." : query, fade(query.empty() ? uiFaint() : uiText(), ease),
		ALIGN_LEFT | ALIGN_VCENTER, colSearchFontPx);
	if (focus && c.cursorVisible) {
		int tw = measureTextWidth(query, colSearchFontPx, 400);
		int textLeft = sb.l + P(s, 23);
		int caretX = textLeft + tw;
		caretX = std::min(caretX, sb.r - P(s, 8) - clearW);
		drawRect(c_rect(caretX, sb.t + P(s, 8), std::max(1, P(s, 1.5f)), sb.height() - P(s, 16)),
			fade(uiText(), ease), 1);
	}
	addHit(GuiContext::Hit::SearchBoxClick, sb);
	if (hasClear) {
		int cs = P(s, 15);
		c_rect clear(sb.r - P(s, 9) - cs, sb.t + (sb.height() - cs) / 2, cs, cs);
		unsigned int clearBg = skinIsFrost() ? CG_ARGB(36, 30, 50, 80)
			: (skinIsPixel() ? CG_ARGB(235, 28, 30, 38) : CG_ARGB(20, 255, 255, 255));
		drawRoundRect(clear, skinIsPixel() ? 0 : cs / 2, fade(clearBg, ease));
		drawLine((float)(clear.l + P(s, 4)), (float)(clear.t + P(s, 4)),
			(float)(clear.r - P(s, 4)), (float)(clear.b - P(s, 4)), fade(uiSub(), ease), 1.2f);
		drawLine((float)(clear.r - P(s, 4)), (float)(clear.t + P(s, 4)),
			(float)(clear.l + P(s, 4)), (float)(clear.b - P(s, 4)), fade(uiSub(), ease), 1.2f);
		addHit(GuiContext::Hit::ClearSearch, clear);
	}

	// 全部 / 已启用筛选
	c_rect fb = L.filterBar;
	GuiStyleMode fm = curSkinMode();
	int fbRad = fm == GuiStyleMode::Pixel ? 0 : R(s, 8);
	unsigned int fbBg = fm == GuiStyleMode::Frost ? CG_ARGB(36, 40, 60, 90)
		: (fm == GuiStyleMode::Neon ? CG_ARGB(190, 4, 5, 12)
			: (fm == GuiStyleMode::Minimal ? CG_ARGB(44, 255, 255, 255) : CG_ARGB(54, 0, 0, 0)));
	drawRoundRect(fb, fbRad, fbBg);
	strokeRoundRect(fb, fbRad, fm == GuiStyleMode::Pixel ? 2.0f : 1.0f,
		fm == GuiStyleMode::Pixel ? CG_ARGB(242, 8, 8, 10) : CG_ARGB(16, 255, 255, 255));
	float ft = easeInOutCubic(c.filterAnim);
	float fpos = (float)c.prevFilter + (float)(c.moduleFilter - c.prevFilter) * ft;
	int glideL = L.filterAll.l + (int)((float)(L.filterActive.l - L.filterAll.l) * fpos + 0.5f);
	c_rect glide(glideL, L.filterAll.t, L.filterAll.width(), L.filterAll.height());
	drawRoundRectGradient(glide, fm == GuiStyleMode::Pixel ? 0 : R(s, 6),
		fade(rgbaScaleAlpha(accent, 0.32f), ease), fade(rgbaScaleAlpha(accent2, 0.26f), ease), true);
	strokeRoundRect(glide, fm == GuiStyleMode::Pixel ? 0 : R(s, 6),
		fm == GuiStyleMode::Pixel ? std::max(2.0f, s + 1.0f) : 1.0f,
		fm == GuiStyleMode::Pixel ? fade(CG_ARGB(242, 8, 8, 10), ease) : fade(rgbaScaleAlpha(accent, 0.28f), ease));
	c_rect chipsRc[2] = { L.filterAll, L.filterActive };
	unsigned int selChipCol = fm == GuiStyleMode::Frost ? CG_RGB(20, 30, 46) : CG_RGB(255, 255, 255);
	for (int i = 0; i < 2; ++i) {
		bool selected = (i == c.moduleFilter);
		bool chHover = chipsRc[i].contains(c.mouseX, c.mouseY);
		if (!selected && chHover) drawRoundRect(chipsRc[i], R(s, 6), CG_ARGB(14, 255, 255, 255));
		std::string label = (i == 0 ? "全部 " : "已启用 ") + std::to_string(i == 0 ? baseCount : baseActive);
		drawText(chipsRc[i], label, fade(selected ? selChipCol : uiSub(), ease),
			ALIGN_HCENTER | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), selected ? 600 : 500);
		addHit(GuiContext::Hit::FilterModules, chipsRc[i], nullptr, nullptr, i);
	}

	// 切换回面板按钮
	{
		c_rect mb = L.modeBtn;
		bool mHover = mb.contains(c.mouseX, c.mouseY);
		bool px = skinIsPixel();
		int mrad = R(s, 10);
		unsigned int mbg = px ? CG_ARGB(245, 44, 46, 56)
			: (skinIsFrost() ? (mHover ? CG_ARGB(52, 30, 50, 80) : CG_ARGB(28, 255, 255, 255))
				: (mHover ? CG_ARGB(36, 255, 255, 255) : CG_ARGB(20, 255, 255, 255)));
		drawRoundRect(mb, mrad, fade(mbg, ease));
		if (px) drawRect(mb, fade(CG_ARGB(242, 8, 8, 10), ease), std::max(2, P(s, 2)));
		else strokeRoundRect(mb, mrad, 1.0f,
			fade(mHover ? rgbaScaleAlpha(accent, 0.55f) : CG_ARGB(30, 255, 255, 255), ease));
		unsigned int ic = fade(mHover ? uiText() : uiSub(), ease);
		int iw = P(s, 13), ih = P(s, 11);
		c_rect panelIcon(mb.l + (mb.width() - iw) / 2, mb.t + (mb.height() - ih) / 2, iw, ih);
		strokeRoundRect(panelIcon, R(s, 3), 1.0f, ic);
		fillRect(c_rect(panelIcon.l + P(s, 3), panelIcon.t + 1, 1, panelIcon.height() - 2), ic);
		addHit(GuiContext::Hit::ToggleGuiMode, mb);
	}

	// 关闭按钮
	{
		c_rect close = L.closeBtn;
		bool closeHover = close.contains(c.mouseX, c.mouseY);
		bool px = skinIsPixel();
		int crad = R(s, 10);
		drawRoundRect(close, crad, fade(closeHover ? CG_ARGB(230, 235, 80, 105)
			: (skinIsFrost() ? CG_ARGB(28, 255, 255, 255) : CG_ARGB(30, 255, 255, 255)), ease));
		if (px) drawRect(close, fade(CG_ARGB(242, 8, 8, 10), ease), std::max(2, P(s, 2)));
		else strokeRoundRect(close, crad, 1.0f,
			fade(closeHover ? CG_ARGB(70, 255, 255, 255) : CG_ARGB(38, 255, 255, 255), ease));
		unsigned int xCol = fade(closeHover ? CG_RGB(255, 255, 255) : uiSub(), ease);
		drawLine((float)(close.l + P(s, 11)), (float)(close.t + P(s, 11)),
			(float)(close.r - P(s, 11)), (float)(close.b - P(s, 11)), xCol, 1.5f);
		drawLine((float)(close.r - P(s, 11)), (float)(close.t + P(s, 11)),
			(float)(close.l + P(s, 11)), (float)(close.b - P(s, 11)), xCol, 1.5f);
		addHit(GuiContext::Hit::CloseGui, close);
	}
}

// 单个分类拖动时的浮动标签（侧栏分类 / 竖条列头通用）
static void drawCategoryDragGhost(float s, float ease) {
	GuiContext& c = ctx();
	if (!c.draggingCategory) return;
	auto cats = Registry::instance().categories();
	if (c.catDragCurrent < 0 || c.catDragCurrent >= (int)cats.size()) return;
	const std::string& name = cats[c.catDragCurrent];
	unsigned int accent = c.style.guiAccent;
	int w = std::max(P(s, 120), (int)name.size() * P(s, 10) + P(s, 44));
	int h = P(s, 34);
	int x = std::clamp(c.mouseX - w / 2, P(s, 8), std::max(P(s, 8), c.w - w - P(s, 8)));
	int y = std::clamp(c.mouseY - h / 2, P(s, 8), std::max(P(s, 8), c.h - h - P(s, 8)));
	c_rect g(x, y, w, h);
	c_rect saved = c.clipRect;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);
	drawSoftShadow(g, R(s, 10), P(s, 12), fade(CG_ARGB(130, 0, 0, 0), ease));
	drawRoundRectGradient(g, R(s, 10),
		fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.16f), ease),
		fade(skinAccent2(accent, c.style), ease), true);
	strokeRoundRect(g, R(s, 10), 1.4f, fade(CG_ARGB(120, 255, 255, 255), ease));
	drawText(g, name, fade(onAccentText(accent), ease), ALIGN_HCENTER | ALIGN_VCENTER,
		std::max(8, P(s, 10.5f)), 700);
	unionRect(c.contentRect, inflateRect(g, P(s, 20)));
	c.clipRect = saved;
}

void renderClickGuiColumns() {
	GuiContext& c = ctx();
	ColumnsLayout L = computeColumnsLayout();
	float ease = L.openEase;
	if (!L.valid || ease <= 0.001f) return;
	float s = L.s;
	c_rect savedClip = c.clipRect;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);

	// 空白区域 / 桌面遮罩区域可拖动整个界面（上下左右移动）
	addHit(GuiContext::Hit::DragPanel, c_rect(0, 0, c.w - 1, c.h - 1));

	ThemeColor tc = getTheme(Theme::Purple, 255);
	tc.text = fade(tc.text, ease);
	tc.sub = fade(tc.sub, ease);
	unsigned int accent = tc.accent;
	unsigned int accent2 = skinAccent2(accent, c.style);
	unsigned int pt = skinPanelTint(c.style);
	unsigned int surf = skinSurfaceTint(c.style);
	bool bgActive = backgroundShaderActive();
	float glass = std::clamp(c.appearance.glassOpacity, 0.0f, 1.0f);
	std::string query = searchText;

	// 全量统计（忽略筛选，用于顶栏计数）
	int baseCount = 0, baseActive = 0;
	for (auto* f : Registry::instance().allFeatures()) {
		if (!f || !f->visibleInClickGui) continue;
		if (!query.empty() && !featureMatchesSearch(f, query)) continue;
		++baseCount;
		if (f->enabled.load()) ++baseActive;
	}

	renderColumnsTopBar(L, tc, ease, s, bgActive, glass, baseCount, baseActive);
	unionRect(c.contentRect, inflateRect(L.topBar, P(s, 28)));

	if (L.columns.empty()) {
		bool onlyActive = (c.moduleFilter == 1);
		std::string title = onlyActive
			? (baseActive == 0 ? "暂无启用的模块" : "没有找到匹配的已启用模块")
			: (query.empty() ? "暂无模块" : "没有找到匹配的模块");
		std::string sub = onlyActive ? "先启用一个模块，或切换回「全部」"
			: (query.empty() ? "通过 Registry::add 添加功能模块" : "换个关键词试试，或按 ESC 清除搜索");
		int cw = P(s, 330), ch = P(s, 104);
		c_rect card((c.w - cw) / 2, L.topBar.b + 1 + P(s, 52), cw, ch);
		int cardRad = R(s, 18);
		skinShadow(card, cardRad, P(s, 18), fade(CG_ARGB(130, 0, 0, 0), ease), ease, accent);
		GuiStyleMode em = curSkinMode();
		if (em == GuiStyleMode::Pixel) {
			drawPixelFrame(card, ease, s, withAlpha(rgbaScaleRgb(surf, 1.08f), 248),
				withAlpha(rgbaScaleRgb(surf, 0.62f), 248), accent, false);
		} else if (em == GuiStyleMode::Minimal) {
			drawRoundRect(card, cardRad, fade(withAlpha(rgbaScaleRgb(surf, 0.86f), 242), ease));
			strokeRoundRect(card, cardRad, 1.0f, fade(CG_ARGB(70, 255, 255, 255), ease));
		} else if (em == GuiStyleMode::Neon) {
			drawRoundRectGradient(card, cardRad, fade(withAlpha(rgbaScaleRgb(surf, 0.9f), 238), ease),
				fade(withAlpha(rgbaScaleRgb(pt, 0.72f), 234), ease), true);
			drawScanlines(card, ease, s, accent, 22);
			strokeRoundRect(card, cardRad, 2.0f, fade(accent, ease));
		} else if (em == GuiStyleMode::Frost) {
			drawRoundRectGradient(card, cardRad, fade(withAlpha(rgbaScaleRgb(surf, 1.02f), 248), ease),
				fade(withAlpha(rgbaScaleRgb(surf, 0.9f), 244), ease), true);
			strokeRoundRect(card, cardRad, 1.5f, fade(CG_ARGB(90, 50, 70, 100), ease));
		} else {
			drawRoundRectGradient(card, cardRad, fade(withAlpha(rgbaScaleRgb(surf, 0.98f), 246), ease),
				fade(withAlpha(rgbaScaleRgb(pt, 1.2f), 242), ease), true);
			strokeRoundRect(card, cardRad, em == GuiStyleMode::Velvet ? 1.6f : 1.0f, fade(rgbaScaleAlpha(accent, 0.34f), ease));
		}
		int orb = P(s, 38);
		c_rect orbRc(card.l + P(s, 20), card.t + (ch - orb) / 2, orb, orb);
		drawRoundRect(orbRc, R(s, 12), rgbaScaleAlpha(accent, 0.13f));
		strokeRoundRect(orbRc, R(s, 12), 1.0f, rgbaScaleAlpha(accent, 0.28f));
		drawSearchGlyph(orbRc.l + orb / 2, orbRc.t + orb / 2, P(s, 6), accent, ease * 0.9f);
		drawText(c_rect(orbRc.r + P(s, 14), card.t + P(s, 24), cw - orb - P(s, 52), P(s, 24)),
			title, fade(uiText(), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(9, P(s, 12)), 600);
		drawText(c_rect(orbRc.r + P(s, 14), card.t + P(s, 50), cw - orb - P(s, 52), P(s, 22)),
			sub, fade(uiSub(), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 9)));
		unionRect(c.contentRect, inflateRect(card, P(s, 30)));
		c.clipRect = savedClip;
		return;
	}

	// 每条竖栏
	GuiStyleMode cm = curSkinMode();
	int colRad = R(s, 18);
	for (const auto& col : L.columns) {
		if (col.rect.r < 0 || col.rect.l > c.w || col.rect.b < 0 || col.rect.t > c.h) continue;
		unsigned int catCol = accentForCategory((size_t)col.catIndex);
		skinShadow(col.rect, colRad, P(s, 18), fade(CG_ARGB(150, 0, 0, 0), ease), ease, accent);
		if (cm == GuiStyleMode::Pixel) {
			drawPixelFrame(col.rect, ease, s, withAlpha(rgbaScaleRgb(pt, 1.10f), 248),
				withAlpha(rgbaScaleRgb(pt, 0.72f), 248), accent, false);
			drawPixelTexture(col.rect, ease, s, CG_RGB(255, 255, 255), 9);
			drawPixelTexture(col.rect, ease, s, catCol, 18);
		} else if (cm == GuiStyleMode::Minimal) {
			drawRoundRect(col.rect, colRad, fade(withAlpha(rgbaScaleRgb(pt, 1.04f), 242), ease));
			drawRoundRectGradient(col.rect, colRad, fade(rgbaScaleAlpha(catCol, 0.07f), ease), withAlpha(catCol, 0), true);
			strokeRoundRect(col.rect, colRad, 1.0f, fade(CG_ARGB(70, 255, 255, 255), ease));
		} else if (cm == GuiStyleMode::Neon) {
			drawRoundRectGradient(col.rect, colRad, fade(withAlpha(rgbaScaleRgb(pt, 1.12f), 238), ease),
				fade(withAlpha(rgbaScaleRgb(pt, 0.70f), 234), ease), true);
			drawRoundRectGradient(col.rect, colRad, fade(rgbaScaleAlpha(catCol, 0.16f), ease), withAlpha(catCol, 0), true);
			drawScanlines(col.rect, ease, s, accent, 22);
			strokeRoundRect(col.rect, colRad, 2.0f, fade(rgbaLerp(accent, catCol, 0.35f), ease));
		} else if (cm == GuiStyleMode::Frost) {
			int topA = bgActive ? (int)(224.0f + 18.0f * glass + 0.5f) : 249;
			int botA = bgActive ? (int)(212.0f + 22.0f * glass + 0.5f) : 245;
			drawRoundRectGradient(col.rect, colRad, fade(withAlpha(rgbaScaleRgb(pt, 1.16f), topA), ease),
				fade(withAlpha(rgbaScaleRgb(pt, 0.93f), botA), ease), true);
			drawRoundRectGradient(col.rect, colRad, fade(rgbaScaleAlpha(catCol, 0.08f), ease), withAlpha(catCol, 0), true);
			strokeRoundRect(col.rect, colRad, 1.5f, fade(rgbaLerp(CG_ARGB(96, 50, 70, 100), catCol, 0.25f), ease));
			fillRect(c_rect(col.rect.l + colRad, col.rect.t + 1,
				std::max(0, col.rect.width() - colRad * 2), 1), fade(CG_ARGB(170, 255, 255, 255), ease));
		} else {
			if (bgActive) {
				int topA = (int)(40.0f + 150.0f * glass + 0.5f);
				int botA = (int)(20.0f + 130.0f * glass + 0.5f);
				drawRoundRectGradient(col.rect, colRad, fade(withAlpha(pt, topA), ease),
					fade(withAlpha(rgbaScaleRgb(pt, 0.82f), botA), ease), true);
			} else {
				drawRoundRectGradient(col.rect, colRad, fade(withAlpha(rgbaScaleRgb(surf, 0.82f), 248), ease),
					fade(withAlpha(rgbaScaleRgb(pt, 1.35f), 242), ease), true);
			}
			// 分类色雾
			drawRoundRectGradient(col.rect, colRad, fade(rgbaScaleAlpha(catCol, 0.13f), ease),
				withAlpha(catCol, 0), true);
			strokeRoundRect(col.rect, colRad, cm == GuiStyleMode::Velvet ? 2.0f : 1.0f,
				fade(cm == GuiStyleMode::Velvet ? rgbaScaleAlpha(accent, 0.48f)
					: rgbaLerp(CG_ARGB(70, 255, 255, 255), accent, 0.25f), ease));
			if (cm == GuiStyleMode::Velvet)
				strokeRoundRect(c_rect(col.rect.l + 4, col.rect.t + 4, col.rect.width() - 8, col.rect.height() - 8),
					std::max(1, colRad - 4), 1.0f, fade(CG_ARGB(46, 255, 255, 255), ease));
			fillRect(c_rect(col.rect.l + colRad, col.rect.t + 1,
				std::max(0, col.rect.width() - colRad * 2), 1), fade(CG_ARGB(32, 255, 255, 255), ease));
		}

		// 表头（按住单个列头可拖到任意列位置）
		c_rect hd = col.header;
		addHit(GuiContext::Hit::DragCategory, hd, nullptr, nullptr, col.catIndex);
		int dot = P(s, 7);
		c_rect dotRc(hd.l + P(s, 14), hd.t + P(s, 16), dot, dot);
		drawRoundRect(inflateRect(dotRc, P(s, 2)), (dot + P(s, 4)) / 2, fade(rgbaScaleAlpha(catCol, 0.20f), ease));
		drawRoundRect(dotRc, dot / 2, fade(catCol, ease));
		auto cats = Registry::instance().categories();
		std::string catName = (col.catIndex >= 0 && col.catIndex < (int)cats.size()) ? cats[col.catIndex] : "";
		int countW = P(s, 34);
		c_rect countRc(hd.r - P(s, 12) - countW + 1, hd.t + P(s, 13), countW, P(s, 18));
		int titleX = dotRc.r + P(s, 8);
		int titleW = countRc.l - titleX - P(s, 6);
		drawText(c_rect(titleX, hd.t + P(s, 6), std::max(P(s, 24), titleW), P(s, 28)), catName,
			fade(uiText(), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(10, P(s, 14)), 700);
		// 该列可见模块计数
		int colTotal = 0, colActive = 0;
		for (auto* f : Registry::instance().allFeatures()) {
			if (!f || !f->visibleInClickGui || f->category != catName) continue;
			if (!query.empty() && !featureMatchesSearch(f, query)) continue;
			if (c.moduleFilter == 1 && !f->enabled.load()) continue;
			++colTotal;
			if (f->enabled.load()) ++colActive;
		}
		char cb[16];
		std::snprintf(cb, sizeof(cb), "%d/%d", colActive, colTotal);
		drawRoundRect(countRc, R(s, 6), fade(skinIsFrost() ? CG_ARGB(26, 40, 60, 95) : CG_ARGB(18, 255, 255, 255), ease));
		drawText(countRc, cb, fade(colActive > 0 ? uiText() : uiFaint(), ease),
			ALIGN_HCENTER | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 600);
		fillRect(c_rect(hd.l + P(s, 12), hd.b, std::max(0, hd.width() - P(s, 24)), 1),
			fade(CG_ARGB(20, 255, 255, 255), ease));

		// 内容区
		int viewH = col.viewport.height();
		c.clipRect = intersectRect(savedClip, col.viewport);
		int yy = col.viewport.t - col.scrollY;
		for (auto* f : Registry::instance().allFeatures()) {
			if (!f || !f->visibleInClickGui || f->category != catName) continue;
			if (!query.empty() && !featureMatchesSearch(f, query)) continue;
			if (c.moduleFilter == 1 && !f->enabled.load()) continue;
			int fh = measureColumnFeature(f, col.viewport.width(), s, query);
			if (yy + fh >= col.viewport.t && yy <= col.viewport.b)
				renderColumnFeature(f, col.viewport.l, yy, col.viewport.width(), 0, tc, query, s);
			yy += fh;
			if (yy > col.viewport.b) break;
		}
		// 列内滚动渐隐（底色跟随当前显示模式）
		if (col.totalH > viewH) {
			int fadeH = P(s, 12);
			unsigned int fadeBase = rgbaScaleRgb(pt, cm == GuiStyleMode::Frost ? 1.02f : 1.05f);
			if (col.scrollY > 0) {
				drawRoundRectGradient(c_rect(col.viewport.l, col.viewport.t, col.viewport.width(), fadeH), 0,
					fade(withAlpha(fadeBase, 118), ease), withAlpha(fadeBase, 0), true);
			}
			if (col.scrollY + viewH < col.totalH) {
				drawRoundRectGradient(c_rect(col.viewport.l, col.viewport.b - fadeH + 1,
					col.viewport.width(), fadeH), 0, withAlpha(fadeBase, 0),
					fade(withAlpha(fadeBase, 118), ease), true);
			}
		}
		c.clipRect = savedClip;

		// 列滚动条
		if (col.totalH > viewH && viewH > 0) {
			int barW = std::max(3, P(s, 4));
			int barH = std::max(P(s, 22), viewH * viewH / col.totalH);
			int barPos = (viewH - barH) * col.scrollY / std::max(1, col.totalH - viewH);
			c_rect bar(col.rect.r - P(s, 7), col.viewport.t + barPos, barW, barH);
			drawRoundRectGradient(bar, skinIsPixel() ? 0 : barW / 2, fade(accent, ease * 0.9f), fade(accent2, ease * 0.9f), true);
			addHit(GuiContext::Hit::ColumnScrollBar, bar, nullptr, nullptr, col.catIndex);
		}
		unionRect(c.contentRect, inflateRect(col.rect, P(s, 32)));
	}
	c.clipRect = savedClip;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);
	drawCategoryDragGhost(s, ease);
}

// ----------------------------------------------------------------------------
// Toast（右下角堆叠）
// ----------------------------------------------------------------------------
void renderToast() {
	GuiContext& c = ctx(); NotifyStyle& ns = c.notifyStyle;
	float scale = ns.scale * c.systemScale;
	int minW = (int)(318 * scale), minH = (int)(66 * scale);
	int right = (int)(18 * scale);
	int fontTitle = std::max(9, (int)(14 * scale)), fontMsg = std::max(8, (int)(10.5f * scale));
	int iconSize = (int)(34 * scale);
	unsigned long long now = nowMs();

	for (size_t i = 0; i < c.toasts.size(); ++i) {
		auto& t = c.toasts[i];
		float e = easeOutCubic(t.progress);
		if (e <= 0.01f) continue;
		float ctEase = easeInOutCubic(t.contentT);

		int tgtW = (t.targetBaseW > 0) ? t.targetBaseW : minW;
		int tgtH = (t.targetBaseH > 0) ? t.targetBaseH : minH;
		int prvW = (t.prevBaseW > 0) ? t.prevBaseW : tgtW;
		int prvH = (t.prevBaseH > 0) ? t.prevBaseH : tgtH;
		int curW = (int)((float)prvW + (float)(tgtW - prvW) * ctEase);
		int curH = (int)((float)prvH + (float)(tgtH - prvH) * ctEase);
		curW = std::max(minW, curW); curH = std::max(minH, curH);

		float slotY = (t.visualY >= 0.0f) ? t.visualY
			: ((float)(c.h - 18 * scale - curH));
		int x = std::max(6, (int)(c.w - curW - right + ns.offsetX * c.systemScale + (1.0f - e) * 34.0f));
		int y = (int)slotY;
		t.rect.set(x, y, curW, curH);

		ThemeColor th = getTheme(t.theme, 255);
		unsigned int accent = th.accent;
		unsigned int bgA = fade(ns.bg, e * 0.94f);
		drawSoftShadow(t.rect, (int)(16 * scale), (int)(16 * scale), fade(CG_ARGB(110, 0, 0, 0), e));
		drawRoundRectGradient(t.rect, (int)(16 * scale),
			fade(rgbaLerp(ns.bg, CG_RGB(255, 255, 255), 0.04f), e),
			bgA, true);
		drawRoundRect(t.rect, (int)(16 * scale), fade(withAlpha(ns.bg, 235), e * 0.35f));
		strokeRoundRect(t.rect, (int)(16 * scale), 1.0f, fade(withAlpha(accent, 52), e));

		if (ns.showIcon) {
			c_rect iconRc(x + (int)(14 * scale), y + (curH - iconSize) / 2, iconSize, iconSize);
			drawRoundRectGradient(iconRc, (int)(11 * scale),
				fade(withAlpha(accent, 46), e), fade(withAlpha(accent, 20), e), true);
			strokeRoundRect(iconRc, (int)(11 * scale), 1.0f, fade(withAlpha(accent, 62), e));
			drawText(iconRc, iconChar(t.icon), fade(accent, e),
				ALIGN_HCENTER | ALIGN_VCENTER, std::max(8, (int)(13 * scale)), 700);
		}
		if (ns.showText) {
			int textX = x + (int)(56 * scale);
			int textW = curW - (int)(72 * scale);
			int titleH = (int)(fontTitle * 1.6f);
			int titlePad = std::max(0, (curH - (titleH + fontMsg + (int)(10 * scale))) / 2 + (int)(5 * scale));
			bool multiLine = (tgtH > minH + 2);
			drawFadingText2(textX, y + titlePad, textW, curH - titlePad,
				ctEase, e, ns.text, t.prevTitle, t.prevMsg, t.title, t.msg,
				fontTitle, fontMsg, true, !t.prevMsg.empty(), 0, 0, multiLine, nullptr);
		}

		// 生命周期进度线
		if (t.dur > 0) {
			unsigned long long age = now >= t.start ? now - t.start : 0;
			float remain = 1.0f - std::clamp((float)age / (float)t.dur, 0.0f, 1.0f);
			if (remain > 0.01f) {
				int pw = (int)((float)(curW - (int)(28 * scale)) * remain);
				c_rect prog(x + (int)(14 * scale), t.rect.b - 2, pw, 2);
				drawRoundRect(prog, 1, fade(withAlpha(accent, 150), e * 0.8f));
			}
		}

		if (e > 0.5f && ctEase > 0.3f) addHit(GuiContext::Hit::CloseToast, t.rect, nullptr, nullptr, 1, t.id);
		unionRect(c.contentRect, inflateRect(t.rect, (int)(28 * scale) + 2));
	}
}

// ----------------------------------------------------------------------------
// 主面板
// ----------------------------------------------------------------------------
void renderClickGui() {
	GuiContext& c = ctx();
	if (c.style.guiAlpha == 0) return;
	c.hoveredDesc.clear();
	if (c.guiMode == GuiMode::Columns) { renderClickGuiColumns(); return; }

	GuiLayout L = computeLayout();
	float ease = L.openEase;
	if (ease <= 0.001f) return;
	float s = L.s;
	c_rect panel = L.panel;
	c_rect savedClip = c.clipRect;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);

	// 低优先级全屏拖拽命中：面板空白处 / 遮罩区域拖动可上下左右移动界面
	addHit(GuiContext::Hit::DragPanel, c_rect(0, 0, c.w - 1, c.h - 1));

	ThemeColor tc = getTheme(Theme::Purple, 255);
	tc.text = fade(tc.text, ease);
	tc.sub = fade(tc.sub, ease);
	unsigned int accent = tc.accent;
	unsigned int accent2 = skinAccent2(accent, c.style);
	unsigned int pt = skinPanelTint(c.style);
	unsigned int surf = skinSurfaceTint(c.style);
	float glass = std::clamp(c.appearance.glassOpacity, 0.0f, 1.0f);

	// 面板投影与底色（阴影必须在设置内容裁剪之前）
	GuiStyleMode panelMode = curSkinMode();
	skinShadow(panel, (int)L.radius, P(s, 28), fade(CG_ARGB(175, 0, 0, 0), ease), ease, accent);
	if (panelMode == GuiStyleMode::Pixel) {
		// MC 像素：方块底板 + 抖动纹理 + 黑色粗边 + 斜面
		drawRoundRectGradient(panel, 0,
			fade(withAlpha(rgbaScaleRgb(pt, 1.10f), 248), ease),
			fade(withAlpha(rgbaScaleRgb(pt, 0.72f), 248), ease), true);
		drawPixelTexture(panel, ease, s, CG_RGB(255, 255, 255), 9);
		drawPixelTexture(panel, ease, s, CG_RGB(0, 0, 0), 10);
		int bw = std::max(2, P(s, 3));
		drawRect(panel, fade(CG_ARGB(245, 8, 8, 10), ease), bw);
		int th = std::max(1, P(s, 3));
		fillRect(c_rect(panel.l + bw, panel.t + bw, panel.width() - bw * 2, th), fade(CG_ARGB(112, 255, 255, 255), ease));
		fillRect(c_rect(panel.l + bw, panel.t + bw, th, panel.height() - bw * 2), fade(CG_ARGB(112, 255, 255, 255), ease));
		fillRect(c_rect(panel.l + bw, panel.b - bw - th + 1, panel.width() - bw * 2, th), fade(CG_ARGB(125, 0, 0, 0), ease));
		fillRect(c_rect(panel.r - bw - th + 1, panel.t + bw, th, panel.height() - bw * 2), fade(CG_ARGB(125, 0, 0, 0), ease));
	} else if (panelMode == GuiStyleMode::Minimal) {
		// 极简：纯色平面 + 1px 细描边，无渐变
		drawRoundRect(panel, (int)L.radius, fade(withAlpha(rgbaScaleRgb(pt, 1.04f), 242), ease));
		strokeRoundRect(panel, (int)L.radius, 1.0f, fade(CG_ARGB(70, 255, 255, 255), ease));
	} else if (panelMode == GuiStyleMode::Neon) {
		// 霓虹：近黑底 + 扫描线 + 霓虹双层描边
		drawRoundRectGradient(panel, (int)L.radius,
			fade(withAlpha(rgbaScaleRgb(pt, 1.12f), 238), ease),
			fade(withAlpha(rgbaScaleRgb(pt, 0.70f), 234), ease), true);
		drawScanlines(panel, ease, s, accent, 26);
		strokeRoundRect(panel, (int)L.radius, 2.0f, fade(accent, ease));
		strokeRoundRect(c_rect(panel.l + 3, panel.t + 3, panel.width() - 6, panel.height() - 6),
			std::max(1, (int)L.radius - 2), 1.0f, fade(CG_ARGB(44, 255, 255, 255), ease));
	} else if (panelMode == GuiStyleMode::Frost) {
		// 霜白：浅色磨砂面板（高不透明度保证深色文字可读）
		if (backgroundShaderActive()) {
			int topA = (int)(222.0f + 20.0f * glass + 0.5f);
			int botA = (int)(210.0f + 24.0f * glass + 0.5f);
			drawRoundRectGradient(panel, (int)L.radius,
				fade(withAlpha(rgbaScaleRgb(pt, 1.14f), topA), ease),
				fade(withAlpha(rgbaScaleRgb(pt, 0.92f), botA), ease), true);
		} else {
			drawRoundRectGradient(panel, (int)L.radius,
				fade(withAlpha(rgbaScaleRgb(pt, 1.18f), 250), ease),
				fade(withAlpha(rgbaScaleRgb(pt, 0.94f), 246), ease), true);
		}
		strokeRoundRect(panel, (int)L.radius, 1.5f, fade(CG_ARGB(96, 50, 70, 100), ease));
		fillRect(c_rect(panel.l + (int)L.radius, panel.t + 1,
			panel.width() - (int)L.radius * 2, 1), fade(CG_ARGB(180, 255, 255, 255), ease));
	} else {
		if (backgroundShaderActive()) {
			// 深色玻璃遮罩：让极光作为“底层光”透出，同时保证文字对比度
			int topA = (int)(40.0f + 160.0f * glass + 0.5f);
			int botA = (int)(20.0f + 140.0f * glass + 0.5f);
			drawRoundRectGradient(panel, (int)L.radius,
				fade(withAlpha(pt, topA), ease), fade(withAlpha(rgbaScaleRgb(pt, 0.82f), botA), ease), true);
		} else {
			drawRoundRectGradient(panel, (int)L.radius,
				fade(withAlpha(rgbaScaleRgb(surf, 0.82f), 250), ease),
				fade(withAlpha(rgbaScaleRgb(pt, 1.35f), 246), ease), true);
		}
		strokeRoundRect(panel, (int)L.radius, panelMode == GuiStyleMode::Velvet ? 2.0f : 1.0f,
			fade(panelMode == GuiStyleMode::Velvet ? rgbaScaleAlpha(accent, 0.48f)
				: rgbaLerp(CG_ARGB(70, 255, 255, 255), tc.accent, 0.28f), ease));
		if (panelMode == GuiStyleMode::Velvet)
			strokeRoundRect(c_rect(panel.l + 4, panel.t + 4, panel.width() - 8, panel.height() - 8),
				std::max(1, (int)L.radius - 4), 1.0f, fade(CG_ARGB(46, 255, 255, 255), ease));
		fillRect(c_rect(panel.l + (int)L.radius, panel.t + 1,
			panel.width() - (int)L.radius * 2, 1), fade(CG_ARGB(30, 255, 255, 255), ease));
	}
	// 侧栏压暗 / 分隔
	if (L.sidebar.width() > 8) {
		if (panelMode == GuiStyleMode::Frost) {
			int sideA = (int)(22.0f + 18.0f * glass + 0.5f);
			drawRoundRectGradient(panel, (int)L.radius,
				fade(withAlpha(rgbaScaleRgb(pt, 0.86f), sideA), ease), withAlpha(pt, 0), false);
			fillRect(c_rect(L.sidebar.r, panel.t + P(s, 16), 1, panel.height() - P(s, 32)),
				fade(CG_ARGB(70, 50, 70, 100), ease));
		} else if (panelMode == GuiStyleMode::Minimal) {
			int sideA = (int)(34.0f + 40.0f * glass + 0.5f);
			drawRoundRectGradient(panel, (int)L.radius,
				fade(withAlpha(CG_RGB(0, 0, 0), sideA), ease), withAlpha(CG_RGB(0, 0, 0), 0), false);
			fillRect(c_rect(L.sidebar.r, panel.t + 8, 1, panel.height() - 16),
				fade(CG_ARGB(40, 255, 255, 255), ease));
		} else if (panelMode == GuiStyleMode::Pixel) {
			fillRect(c_rect(L.sidebar.r, panel.t + P(s, 10), std::max(2, P(s, 3)), panel.height() - P(s, 20)),
				fade(CG_ARGB(80, 0, 0, 0), ease));
		} else {
			int sideA = (int)(60.0f + 170.0f * glass + 0.5f);
			drawRoundRectGradient(panel, (int)L.radius,
				fade(withAlpha(rgbaScaleRgb(pt, 0.9f), sideA), ease), withAlpha(pt, 0), false);
			fillRect(c_rect(L.sidebar.r, panel.t + P(s, 16), 1, panel.height() - P(s, 32)),
				fade(panelMode == GuiStyleMode::Neon ? withAlpha(accent, 70) : CG_ARGB(26, 255, 255, 255), ease));
		}
	}

	// 顶部拖动把手
	{
		c_rect handle(panel.l + panel.width() / 2 - P(s, 20), panel.t + P(s, 6), P(s, 40), P(s, 4));
		drawRoundRect(handle, R(s, 2), fade(CG_ARGB(34, 255, 255, 255), ease));
		addHit(GuiContext::Hit::DragPanel,
			c_rect(handle.l - P(s, 16), panel.t + 1, handle.width() + P(s, 32), P(s, 18)));
	}

	// ======================= 侧栏：品牌 =======================
	{
		c.clipRect = L.sidebar;
		c_rect brand = L.brand;
		int logo = P(s, 40);
		c_rect logoRc(brand.l, brand.t + (brand.height() - logo) / 2, logo, logo);
		drawLogoBg(logoRc, s, ease, accent, accent2, 13.0f);
		unsigned int logoText = (skinIsMinimal() || skinIsNeon()) ? accent : CG_RGB(255, 255, 255);
		drawText(logoRc, "C", fade(logoText, ease),
			ALIGN_HCENTER | ALIGN_VCENTER, P(s, 20), 700);

		int nameX = logoRc.r + P(s, 11);
		int nameY = logoRc.t + P(s, 2);
		drawText(c_rect(nameX, nameY, brand.r - nameX, P(s, 20)), "CClickGUI",
			fade(uiText(), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(9, P(s, 14.5f)), 700);
		// NOVA 徽标
		int badgeW = P(s, 30), badgeH = P(s, 12);
		int nameW = P(s, 70);
		c_rect badge(nameX + nameW, nameY + P(s, 4), badgeW, badgeH);
		if (badge.r < brand.r) {
			drawRoundRect(badge, P(s, 4), fade(withAlpha(accent, 46), ease));
			strokeRoundRect(badge, P(s, 4), 1.0f, fade(rgbaScaleAlpha(accent, 0.30f), ease));
			drawText(badge, "NOVA", fade(accent, ease), ALIGN_HCENTER | ALIGN_VCENTER,
				std::max(5, P(s, 6.5f)), 700);
		}
		drawText(c_rect(nameX, logoRc.t + P(s, 22), brand.r - nameX, P(s, 14)),
			"v" CGUI_VERSION_STRING " · NOVA", fade(uiFaint(), ease),
			ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 600);
		addHit(GuiContext::Hit::DragPanel, brand);
	}

	// ======================= 侧栏：分类导航 =======================
	{
		auto cats = Registry::instance().categories();
		int totalCat = (int)cats.size();
		drawText(c_rect(L.navX, L.navTop - P(s, 24), L.navW, P(s, 14)), "CATEGORIES",
			fade(rgbaScaleAlpha(uiText(), 0.55f), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 700);
		char totalBuf[8]; std::snprintf(totalBuf, sizeof(totalBuf), "%02d", totalCat);
		drawText(c_rect(L.navX, L.navTop - P(s, 24), L.navW, P(s, 14)), totalBuf,
			fade(uiFaint(), ease), ALIGN_RIGHT | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 600);

		c.clipRect = intersectRect(savedClip, L.navClip);
		int stride = L.navItemH + L.navGap;
		int totalH = totalCat > 0 ? totalCat * stride - L.navGap : 0;
		int clipH = L.navClip.height();
		int maxScroll = std::max(0, totalH - clipH);
		c.catScrollY = std::clamp(c.catScrollY, 0, maxScroll);
		if (c.selCat < 0) c.selCat = 0;
		if (c.selCat >= totalCat) c.selCat = std::max(0, totalCat - 1);

		int selY = L.navTop - c.catScrollY + c.selCat * stride;
		int srcY = selY;
		if (c.prevSelCat >= 0 && c.prevSelCat < totalCat)
			srcY = L.navTop - c.catScrollY + c.prevSelCat * stride;
		float ct = easeInOutCubic(c.catSwitchT);
		int gliderY = srcY + (int)((float)(selY - srcY) * ct + 0.5f);
		if (totalCat > 0) {
			c_rect glider(L.navX, gliderY, L.navW, L.navItemH);
			if (!skinIsMinimal() && !skinIsPixel())
				drawRoundRect(inflateRect(glider, P(s, 3)), R(s, 15),
					fade(rgbaScaleAlpha(tc.accent, 0.13f), ease));
			drawRoundRectGradient(glider, R(s, 13),
				fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.10f), ease),
				fade(accent2, ease), true);
			if (skinIsPixel()) {
				drawRect(glider, fade(CG_ARGB(242, 8, 8, 10), ease), std::max(2, P(s, 2)));
				fillRect(c_rect(glider.l + P(s, 3), glider.t + P(s, 3), glider.width() - P(s, 6), std::max(1, P(s, 2))),
					fade(CG_ARGB(100, 255, 255, 255), ease));
			} else if (skinIsNeon()) {
				strokeRoundRect(glider, R(s, 13), 1.5f, fade(accent, ease));
				drawSoftShadow(glider, R(s, 13), P(s, 9), fade(rgbaScaleAlpha(accent, 0.40f), ease));
			} else {
				strokeRoundRect(glider, R(s, 13), skinIsVelvet() ? 1.6f : 1.0f,
					fade(skinIsFrost() ? rgbaScaleAlpha(accent, 0.55f) : CG_ARGB(54, 255, 255, 255), ease));
				fillRect(c_rect(glider.l + R(s, 10), glider.t + 1,
					glider.width() - R(s, 20), 1), fade(CG_ARGB(52, 255, 255, 255), ease));
			}
		}

		for (int i = 0; i < totalCat; ++i) {
			int iy = L.navTop - c.catScrollY + i * stride;
			c_rect item(L.navX, iy, L.navW, L.navItemH);
			if (item.b < L.navClip.t || item.t > L.navClip.b) continue;
			bool selected = (i == c.selCat);
			bool hover = item.contains(c.mouseX, c.mouseY) && L.navClip.contains(c.mouseX, c.mouseY);
			unsigned int selText = selected ? onAccentText(accent) : uiSub();
			if (!selected && hover) drawRoundRect(item, R(s, 13), CG_ARGB(16, 255, 255, 255));

			int idxX = item.l + P(s, 13);
			drawText(c_rect(idxX, item.t, P(s, 18), item.height()),
				(i + 1 < 10 ? "0" : "") + std::to_string(i + 1),
				fade(selected ? selText : uiFaint(), ease * (selected ? 0.9f : 0.75f)),
				ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 8)), 600);

			int dot = P(s, 6);
			c_rect dotRc(item.l + P(s, 35), item.t + (item.height() - dot) / 2, dot, dot);
			unsigned int dotCol = selected ? selText : accentForCategory((size_t)i);
			drawRoundRect(dotRc, dot / 2, fade(dotCol, ease));
			if (!selected) {
				drawRoundRect(inflateRect(dotRc, P(s, 2)), (dot + P(s, 4)) / 2,
					fade(rgbaScaleAlpha(dotCol, 0.16f), ease));
			}

			int countW = P(s, 28);
			c_rect countRc(item.r - P(s, 12) - countW + 1, item.t + (item.height() - P(s, 17)) / 2,
				countW, P(s, 17));
			int nameX = item.l + P(s, 48);
			int nameW = countRc.l - nameX - P(s, 6);
			drawText(c_rect(nameX, item.t, std::max(P(s, 20), nameW), item.height()), cats[i],
				fade(selected ? selText : uiSub(), ease),
				ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 12.5f)), selected ? 600 : 400);
			drawRoundRect(countRc, R(s, 5),
				fade(selected ? (skinIsFrost() ? CG_ARGB(44, 20, 30, 45) : CG_ARGB(60, 255, 255, 255))
					: (skinIsMinimal() || skinIsPixel() ? CG_ARGB(18, 255, 255, 255) : CG_ARGB(22, 255, 255, 255)), ease));
			char cb[8];
			int itemCount = 0;
			for (auto* feat : Registry::instance().allFeatures())
				if (feat && feat->visibleInClickGui && feat->category == cats[i]) ++itemCount;
			std::snprintf(cb, sizeof(cb), "%02d", itemCount);
			drawText(countRc, cb, fade(selected ? selText : uiFaint(), ease),
				ALIGN_HCENTER | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 600);

			addHit(GuiContext::Hit::SelectCat, item, nullptr, nullptr, i, 0, "");
		}

		if (totalH > clipH) {
			int barW = std::max(3, P(s, 3));
			int barH = std::max(P(s, 24), clipH * clipH / totalH);
			int barPos = (clipH - barH) * c.catScrollY / (totalH - clipH);
			c_rect bar(L.navX + L.navW + P(s, 2), L.navTop + barPos, barW, barH);
			drawRoundRect(bar, barW / 2, fade(rgbaScaleAlpha(accent, 0.65f), ease));
			addHit(GuiContext::Hit::ScrollBar, bar, nullptr, nullptr, 1);
		}
		c.clipRect = L.sidebar;
	}

	// ======================= 侧栏：底部快捷键提示 =======================
	{
		c_rect foot(L.navX, panel.b - P(s, 18) - P(s, 40), L.navW, P(s, 40));
		drawRoundRectGradient(foot, R(s, 12),
			fade(CG_ARGB(22, 255, 255, 255), ease), fade(CG_ARGB(10, 255, 255, 255), ease), true);
		strokeRoundRect(foot, R(s, 12), 1.0f,
			fade(skinIsPixel() ? CG_ARGB(200, 8, 8, 10) : CG_ARGB(28, 255, 255, 255), ease));
		drawText(c_rect(foot.l + P(s, 13), foot.t, foot.width() / 2, foot.height()),
			"呼出面板", fade(uiSub(), ease), ALIGN_LEFT | ALIGN_VCENTER,
			std::max(6, P(s, 8.5f)));
		std::string hk = "Alt+C";
		if (Setting* hs = GetGuiFeature().findSetting("ShortcutText")) hk = hs->asString();
		std::string pretty = prettyShortcut(hk);
		int kw = std::max(P(s, 46), (int)pretty.size() * P(s, 6) + P(s, 14));
		kw = std::max(P(s, 36), std::min(kw, foot.width() - P(s, 80)));
		c_rect key(foot.r - P(s, 12) - kw + 1, foot.t + (foot.height() - P(s, 20)) / 2, kw, P(s, 20));
		drawKeycap(key, pretty, s, ease);
	}

	// ======================= 主区：标题 / 搜索 / 关闭 =======================
	{
		c.clipRect = L.main;
		std::string query = searchText;
		auto cats = Registry::instance().categories();
		std::string catName = "—";
		if (!cats.empty()) {
			if (c.selCat < 0) c.selCat = 0;
			if (c.selCat >= (int)cats.size()) c.selCat = (int)cats.size() - 1;
			catName = cats[c.selCat];
		}

		int baseCount = 0, baseActive = 0, listCount = 0, activeCount = 0;
		for (auto* feat : Registry::instance().allFeatures()) {
			if (!feat || !feat->visibleInClickGui) continue;
			bool match = query.empty() ? (feat->category == catName) : featureMatchesSearch(feat, query);
			if (!match) continue;
			++baseCount;
			if (feat->enabled.load()) ++baseActive;
			if (c.moduleFilter == 1 && !feat->enabled.load()) continue;
			++listCount;
			if (feat->enabled.load()) ++activeCount;
		}

		int copyX = L.main.l + P(s, 26);
		int copyW = std::max(P(s, 80), L.searchBox.l - copyX - P(s, 16));
		int eyebrowY = panel.t + P(s, 28);
		std::string eyebrow = query.empty()
			? "WORKSPACE  /  " + (c.selCat + 1 < 10 ? std::string("0") : std::string("")) + std::to_string(c.selCat + 1)
			: "SEARCH  /  RESULTS";
		drawText(c_rect(copyX, eyebrowY, copyW, P(s, 12)),
			eyebrow, fade(skinIsFrost() ? accentInk(accent) : rgbaLerp(accent, CG_RGB(255, 255, 255), 0.18f), ease),
			ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 8.5f)), 700);

		std::string title = query.empty() ? catName : "搜索结果";
		drawText(c_rect(copyX, panel.t + P(s, 44), copyW, P(s, 34)),
			title, fade(uiText(), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(12, P(s, 27)), 700);

		char subBuf[256];
		if (query.empty())
			std::snprintf(subBuf, sizeof(subBuf), "%d 个模块 · %d 个已启用", baseCount, baseActive);
		else
			std::snprintf(subBuf, sizeof(subBuf), "%d 个结果 · %d 个已启用", baseCount, baseActive);
		int ringD = P(s, 15);
		c_rect ringRc(copyX, panel.t + P(s, 81), ringD, ringD);
		drawActivityRing(ringRc, baseCount > 0 ? (float)baseActive / (float)baseCount : 0.0f,
			tc.accent, ease, s);
		drawText(c_rect(copyX + P(s, 22), panel.t + P(s, 80),
			std::max(P(s, 40), copyW - P(s, 22)), P(s, 18)),
			subBuf, fade(rgbaLerp(uiSub(), uiText(), 0.45f), ease),
			ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 9.5f)));

		// 搜索胶囊
		c_rect sb = L.searchBox;
		c.searchBoxRect = sb;
		bool focus = c.searchActive;
		bool hover = sb.contains(c.mouseX, c.mouseY) || focus;
		drawSearchBoxChrome(sb, focus, hover, ease, s, tc.accent, accent2);
		drawSearchGlyph(sb.l + P(s, 15), sb.t + sb.height() / 2, P(s, 5), uiSub(), ease * 0.9f);
		bool hasClear = !query.empty();
		int clearW = hasClear ? P(s, 22) : 0;
		c_rect textRect(sb.l + P(s, 26), sb.t, sb.width() - P(s, 26) - P(s, 10) - clearW, sb.height());
		int searchFontPx = std::max(7, P(s, 10));
		drawText(textRect, query.empty() ? "搜索模块..." : query,
			fade(query.empty() ? uiFaint() : uiText(), ease),
			ALIGN_LEFT | ALIGN_VCENTER, searchFontPx);
		if (focus && c.cursorVisible) {
			// 用 DWrite 实测文字宽度定位光标，保证与绘制出的字形完全对齐
			int tw = measureTextWidth(query, searchFontPx, 400);
			int caretX = textRect.l + tw;
			caretX = std::min(caretX, textRect.r);
			drawRect(c_rect(caretX, sb.t + P(s, 10), std::max(1, P(s, 1.5f)), sb.height() - P(s, 20)),
				fade(uiText(), ease), 1);
		}
		addHit(GuiContext::Hit::SearchBoxClick, sb);
		if (hasClear) {
			int cs = P(s, 16);
			c_rect clear(sb.r - P(s, 10) - cs / 2 - cs / 2, sb.t + (sb.height() - cs) / 2, cs, cs);
			unsigned int clearBg = skinIsFrost() ? CG_ARGB(36, 30, 50, 80)
				: (skinIsPixel() ? CG_ARGB(235, 28, 30, 38)
					: (skinIsMinimal() ? CG_ARGB(22, 255, 255, 255) : CG_ARGB(20, 255, 255, 255)));
			drawRoundRect(clear, skinIsPixel() ? 0 : cs / 2, fade(clearBg, ease));
			if (skinIsPixel()) drawRect(clear, fade(CG_ARGB(240, 8, 8, 10), ease), 2);
			drawLine((float)(clear.l + P(s, 5)), (float)(clear.t + P(s, 5)),
				(float)(clear.r - P(s, 5)), (float)(clear.b - P(s, 5)), fade(uiSub(), ease), 1.2f);
			drawLine((float)(clear.r - P(s, 5)), (float)(clear.t + P(s, 5)),
				(float)(clear.l + P(s, 5)), (float)(clear.b - P(s, 5)), fade(uiSub(), ease), 1.2f);
			addHit(GuiContext::Hit::ClearSearch, clear);
		}

		// 布局切换按钮：面板 → 竖条多列
		{
			c_rect mb = L.modeBtn;
			bool mHover = mb.contains(c.mouseX, c.mouseY);
			bool px = skinIsPixel();
			int mrad = R(s, 11);
			unsigned int mbg = px ? CG_ARGB(245, 44, 46, 56)
				: (skinIsFrost() ? (mHover ? CG_ARGB(52, 30, 50, 80) : CG_ARGB(28, 255, 255, 255))
					: (mHover ? CG_ARGB(36, 255, 255, 255) : CG_ARGB(20, 255, 255, 255)));
			drawRoundRect(mb, mrad, fade(mbg, ease));
			if (px) drawRect(mb, fade(CG_ARGB(242, 8, 8, 10), ease), std::max(2, P(s, 2)));
			else strokeRoundRect(mb, mrad, 1.0f,
				fade(mHover ? rgbaScaleAlpha(tc.accent, 0.55f) : CG_ARGB(30, 255, 255, 255), ease));
			unsigned int ic = fade(mHover ? uiText() : uiSub(), ease);
			int bw = P(s, 5), bh = P(s, 14);
			int gap = P(s, 3);
			int icx = mb.l + (mb.width() - bw * 2 - gap) / 2;
			int icy = mb.t + (mb.height() - bh) / 2;
			drawRoundRect(c_rect(icx, icy, bw, bh), R(s, 2), ic);
			drawRoundRect(c_rect(icx + bw + gap, icy, bw, bh), R(s, 2), ic);
			addHit(GuiContext::Hit::ToggleGuiMode, mb);
		}

		// 关闭按钮
		c_rect close = L.closeBtn;
		bool closeHover = close.contains(c.mouseX, c.mouseY);
		{
			bool px = skinIsPixel();
			int crad = R(s, 11);
			drawRoundRect(close, crad, fade(closeHover ? CG_ARGB(230, 235, 80, 105)
				: (skinIsFrost() ? CG_ARGB(28, 255, 255, 255) : CG_ARGB(30, 255, 255, 255)), ease));
			if (px) drawRect(close, fade(CG_ARGB(242, 8, 8, 10), ease), std::max(2, P(s, 2)));
			else strokeRoundRect(close, crad, 1.0f,
				fade(closeHover ? CG_ARGB(70, 255, 255, 255) : CG_ARGB(38, 255, 255, 255), ease));
		}
		unsigned int xCol = fade(closeHover ? CG_RGB(255, 255, 255) : uiSub(), ease);
		drawLine((float)(close.l + P(s, 12)), (float)(close.t + P(s, 12)),
			(float)(close.r - P(s, 12)), (float)(close.b - P(s, 12)), xCol, 1.5f);
		drawLine((float)(close.r - P(s, 12)), (float)(close.t + P(s, 12)),
			(float)(close.l + P(s, 12)), (float)(close.b - P(s, 12)), xCol, 1.5f);
		addHit(GuiContext::Hit::CloseGui, close);

		// 标题区域可拖动（不与搜索/关闭冲突）
		addHit(GuiContext::Hit::DragPanel,
			c_rect(L.main.l, panel.t, std::max(P(s, 40), sb.l - L.main.l - P(s, 12)), P(s, 108)));

		fillRect(c_rect(L.main.l + P(s, 2), panel.t + P(s, 108), L.main.width() - P(s, 4), 1),
			fade(skinIsFrost() ? CG_ARGB(70, 50, 70, 100) : CG_ARGB(28, 255, 255, 255), ease));

		// 列表标题行 + 全部 / 已启用筛选
		int headY = panel.t + P(s, 112);
		int dot = P(s, 5);
		c_rect dotRc(L.main.l + P(s, 26), headY + P(s, 9), dot, dot);
		drawRoundRect(dotRc, dot / 2, fade(tc.accent, ease));
		drawText(c_rect(dotRc.r + P(s, 7), headY + P(s, 4), P(s, 120), P(s, 14)), "MODULES",
			fade(rgbaScaleAlpha(uiText(), 0.72f), ease), ALIGN_LEFT | ALIGN_VCENTER,
			std::max(6, P(s, 7.5f)), 700);

		int chipW = P(s, 62), chipGap = P(s, 3), chipPad = P(s, 3);
		int chipsX = L.main.l + P(s, 98);
		c_rect chipsBar(chipsX, headY, chipW * 2 + chipGap + chipPad * 2, P(s, 23));
		GuiStyleMode pm = curSkinMode();
		int chipsRad = R(s, 9);
		unsigned int chipsBg = pm == GuiStyleMode::Frost ? CG_ARGB(36, 40, 60, 95)
			: (pm == GuiStyleMode::Neon ? CG_ARGB(190, 4, 5, 12)
				: (pm == GuiStyleMode::Minimal ? CG_ARGB(44, 255, 255, 255) : CG_ARGB(54, 0, 0, 0)));
		drawRoundRect(chipsBar, chipsRad, chipsBg);
		strokeRoundRect(chipsBar, chipsRad, pm == GuiStyleMode::Pixel ? 2.0f : 1.0f,
			pm == GuiStyleMode::Pixel ? CG_ARGB(242, 8, 8, 10) : CG_ARGB(16, 255, 255, 255));
		float ft = easeInOutCubic(c.filterAnim);
		float fpos = (float)c.prevFilter + (float)(c.moduleFilter - c.prevFilter) * ft;
		int glideX = chipsBar.l + chipPad + (int)(fpos * (float)(chipW + chipGap) + 0.5f);
		c_rect glide(glideX, chipsBar.t + chipPad, chipW, chipsBar.height() - chipPad * 2);
		int glideRad = pm == GuiStyleMode::Pixel ? 0 : R(s, 7);
		drawRoundRectGradient(glide, glideRad,
			fade(rgbaScaleAlpha(tc.accent, 0.32f), ease),
			fade(rgbaScaleAlpha(accent2, 0.26f), ease), true);
		strokeRoundRect(glide, glideRad, pm == GuiStyleMode::Pixel ? std::max(2.0f, s + 1.0f) : 1.0f,
			pm == GuiStyleMode::Pixel ? fade(CG_ARGB(242, 8, 8, 10), ease) : fade(rgbaScaleAlpha(tc.accent, 0.28f), ease));
		unsigned int selChipTxt = pm == GuiStyleMode::Frost ? CG_RGB(20, 30, 46) : CG_RGB(255, 255, 255);
		for (int i = 0; i < 2; ++i) {
			c_rect chipRc(chipsBar.l + chipPad + i * (chipW + chipGap),
				chipsBar.t + chipPad, chipW, chipsBar.height() - chipPad * 2);
			bool selected = (i == c.moduleFilter);
			bool chipHover = chipRc.contains(c.mouseX, c.mouseY);
			if (!selected && chipHover)
				drawRoundRect(chipRc, R(s, 7), CG_ARGB(14, 255, 255, 255));
			std::string label = (i == 0 ? "全部 " : "已启用 ") +
				std::to_string(i == 0 ? baseCount : baseActive);
			drawText(chipRc, label, fade(selected ? selChipTxt : uiSub(), ease),
				ALIGN_HCENTER | ALIGN_VCENTER, std::max(7, P(s, 8.5f)), selected ? 600 : 500);
			addHit(GuiContext::Hit::FilterModules, chipRc, nullptr, nullptr, i);
		}

		char metaBuf[64];
		std::snprintf(metaBuf, sizeof(metaBuf), "%d MODULES · %d ACTIVE", listCount, activeCount);
		drawText(c_rect(L.main.l + P(s, 26), headY + P(s, 4), L.main.width() - P(s, 52), P(s, 14)), metaBuf,
			fade(rgbaScaleAlpha(uiText(), 0.62f), ease), ALIGN_RIGHT | ALIGN_VCENTER,
			std::max(6, P(s, 7.5f)), 600);

		// ======================= 功能列表 =======================
		c.clipRect = intersectRect(savedClip, L.listClip);
		int totalH = 0;
		for (auto* feat : Registry::instance().allFeatures()) {
			if (!feat || !feat->visibleInClickGui) continue;
			bool match = query.empty() ? (feat->category == catName) : featureMatchesSearch(feat, query);
			if (!match) continue;
			if (c.moduleFilter == 1 && !feat->enabled.load()) continue;
			totalH += measureFeatureHeight(feat, L.listW, s, query);
		}
		int clipH = L.listClip.height();
		if (c.scrollY > totalH - clipH) c.scrollY = std::max(0, totalH - clipH);
		if (c.scrollY < 0) c.scrollY = 0;

		if (totalH == 0) {
			bool onlyActive = (c.moduleFilter == 1);
			std::string emptyTitle, emptySub;
			if (onlyActive) {
				if (baseActive == 0) {
					emptyTitle = "暂无启用的模块";
					emptySub = "先启用一个模块，或切换回「全部」";
				} else {
					emptyTitle = "没有找到匹配的已启用模块";
					emptySub = "换个关键词，或切换回「全部」";
				}
			} else if (!query.empty()) {
				emptyTitle = "没有找到匹配的模块";
				emptySub = "换个关键词试试，或按 ESC 清除搜索";
			} else {
				emptyTitle = "当前分类还没有模块";
				emptySub = "通过 Registry::add 添加功能模块";
			}
			drawEmptyState(L, s, ease, tc.accent, emptyTitle, emptySub);
		} else {
			int yy = L.listTop - c.scrollY;
			for (auto* feat : Registry::instance().allFeatures()) {
				if (!feat || !feat->visibleInClickGui) continue;
				bool match = query.empty() ? (feat->category == catName) : featureMatchesSearch(feat, query);
				if (!match) continue;
				if (c.moduleFilter == 1 && !feat->enabled.load()) continue;
				int fh = measureFeatureHeight(feat, L.listW, s, query);
				if (yy + fh >= L.listClip.t && yy <= L.listClip.b)
					renderFeatureRow(feat, L.listX, yy, L.listW, 0, tc, query, s);
				yy += fh;
				if (yy > L.listClip.b) break;
			}
		}

		// 列表上下滚动渐隐（底色跟随当前显示模式）
		if (totalH > 0) {
			int fadeH = P(s, 14);
			unsigned int fadeBase = rgbaScaleRgb(pt, skinIsFrost() ? 1.02f : 1.08f);
			if (c.scrollY > 0) {
				drawRoundRectGradient(c_rect(L.listClip.l, L.listClip.t, L.listClip.width(), fadeH), 0,
					fade(withAlpha(fadeBase, 125), ease), withAlpha(fadeBase, 0), true);
			}
			if (c.scrollY + clipH < totalH) {
				drawRoundRectGradient(c_rect(L.listClip.l, L.listClip.b - fadeH + 1,
					L.listClip.width(), fadeH), 0,
					withAlpha(fadeBase, 0), fade(withAlpha(fadeBase, 125), ease), true);
			}
		}

		// 滚动条
		if (totalH > clipH) {
			int barW = std::max(3, P(s, 5));
			int barH = std::max(P(s, 26), clipH * clipH / totalH);
			int barPos = (clipH - barH) * c.scrollY / (totalH - clipH);
			c_rect bar(L.listX + L.listW + P(s, 4), L.listClip.t + barPos, barW, barH);
			drawRoundRectGradient(bar, skinIsPixel() ? 0 : barW / 2,
				fade(tc.accent, ease * 0.9f), fade(accent2, ease * 0.9f), true);
			addHit(GuiContext::Hit::ScrollBar, bar);
		}

		// ======================= 底部状态栏 =======================
		c.clipRect = L.main;
		fillRect(c_rect(L.main.l + P(s, 2), L.footerY, L.main.width() - P(s, 4), 1),
			fade(skinIsFrost() ? CG_ARGB(70, 50, 70, 100) : CG_ARGB(24, 255, 255, 255), ease));
		int engineW = P(s, 118);
		std::string hint = c.hoveredDesc;
		if (hint.empty()) {
			if (!query.empty()) hint = "输入关键词筛选 · ESC 退出搜索";
			else hint = "左键开关 · 空白处拖动 / 方向键移动整体 · 拖动列头任意放置分类";
		}
		drawText(c_rect(L.main.l + P(s, 26), L.footerY + 1,
			std::max(P(s, 80), L.main.width() - P(s, 52) - engineW), L.panel.b - L.footerY - 1),
			hint, fade(rgbaScaleAlpha(uiText(), 0.52f), ease), ALIGN_LEFT | ALIGN_VCENTER,
			std::max(6, P(s, 8.5f)));
		drawText(c_rect(L.main.r - P(s, 26) - engineW, L.footerY + 1, engineW,
			L.panel.b - L.footerY - 1), std::string("NOVA ENGINE · v") + CGUI_VERSION_STRING,
			fade(skinIsFrost() ? CG_ARGB(130, 40, 60, 90) : CG_ARGB(64, 255, 255, 255), ease), ALIGN_RIGHT | ALIGN_VCENTER,
			std::max(5, P(s, 6.5f)), 700);
	}

	drawCategoryDragGhost(s, ease);
	unionRect(c.contentRect, inflateRect(panel, P(s, 44)));
	c.clipRect = savedClip;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);
}

// ----------------------------------------------------------------------------
// Select 下拉浮层
// ----------------------------------------------------------------------------
void renderSelectDropdownOverlay() {
	GuiContext& c = ctx();
	if (!c.selectDropdown.active) return;
	Feature* f = c.selectDropdown.feat;
	Setting* st = c.selectDropdown.set;
	if (!f || !st || st->options.empty()) return;
	c_rect trigger = c.selectDropdown.triggerRect;
	if (trigger.width() <= 0) return;

	float s = std::max(0.6f, c.style.guiScale * c.systemScale);
	int optH = std::max(20, P(s, 28));
	int pad = P(s, 4);
	int fontPx = std::max(7, P(s, 9.5f));
	const int n = (int)st->options.size();
	const bool grid = n > 10;
	int gridRows = grid ? std::min(10, n) : n;
	int gridCols = grid ? (n + 9) / 10 : 1;

	// 粗略估算 UTF-8 文本像素宽度（CJK 全宽 / 拉丁窄宽），用于多列网格列宽
	auto estimateWidth = [&](const std::string& text) {
		int w = 0;
		for (size_t i = 0; i < text.size();) {
			unsigned char ch = (unsigned char)text[i];
			int cpLen = ch < 0x80 ? 1 : (ch < 0xE0 ? 2 : (ch < 0xF0 ? 3 : 4));
			if (cpLen == 1) w += (int)((float)fontPx * 0.58f + 0.5f);
			else if (cpLen == 2) w += (int)((float)fontPx * 0.62f + 0.5f);
			else w += fontPx;
			i += (size_t)cpLen;
			if (i > text.size()) break;
		}
		return w;
	};

	int cellW = 0;
	int panelW = 0;
	if (grid) {
		int maxTextW = 0;
		for (const auto& o : st->options) maxTextW = std::max(maxTextW, estimateWidth(o));
		cellW = std::clamp(maxTextW + P(s, 22), P(s, 104), P(s, 168));
		int maxPanelW = std::max(P(s, 100), c.w - P(s, 20));
		if (gridCols * cellW + pad * 2 > maxPanelW)
			cellW = std::max(P(s, 56), (maxPanelW - pad * 2) / gridCols);
		panelW = gridCols * cellW + pad * 2;
	} else {
		panelW = trigger.width() + P(s, 8);
	}
	int panelH = gridRows * optH + pad * 2;
	int px = trigger.l - P(s, 4);
	int py = trigger.b + P(s, 3);
	if (py + panelH > c.h - P(s, 10)) py = trigger.t - panelH - P(s, 3);
	py = std::max(P(s, 10), std::min(c.h - panelH - P(s, 10), py));
	px = std::max(P(s, 10), std::min(c.w - panelW - P(s, 10), px));

	c_rect savedClip = c.clipRect;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);

	ThemeColor tc = getTheme(Theme::Purple, c.style.guiAlpha);
	GuiStyleMode dm = curSkinMode();
	unsigned int dSurf = skinSurfaceTint(c.style);
	unsigned int dPt = skinPanelTint(c.style);
	c_rect panelRect(px, py, panelW, panelH);
	int dRad = R(s, 11);
	skinShadow(panelRect, dRad, P(s, 12), CG_ARGB(110, 0, 0, 0), 1.0f, tc.accent);
	if (dm == GuiStyleMode::Pixel) {
		drawPixelFrame(panelRect, 1.0f, s, withAlpha(rgbaScaleRgb(dSurf, 1.05f), 250),
			withAlpha(rgbaScaleRgb(dPt, 0.9f), 248), tc.accent, false);
		drawPixelTexture(panelRect, 1.0f, s, CG_RGB(255, 255, 255), 8);
	} else if (dm == GuiStyleMode::Minimal) {
		drawRoundRect(panelRect, dRad, withAlpha(rgbaScaleRgb(dPt, 1.06f), 246));
		strokeRoundRect(panelRect, dRad, 1.0f, CG_ARGB(80, 255, 255, 255));
	} else if (dm == GuiStyleMode::Neon) {
		drawRoundRectGradient(panelRect, dRad, withAlpha(rgbaScaleRgb(dPt, 0.9f), 244),
			withAlpha(rgbaScaleRgb(dPt, 0.56f), 242), true);
		drawScanlines(panelRect, 1.0f, s, tc.accent, 22);
		strokeRoundRect(panelRect, dRad, 2.0f, tc.accent);
	} else if (dm == GuiStyleMode::Frost) {
		drawRoundRectGradient(panelRect, dRad, withAlpha(rgbaScaleRgb(dSurf, 1.02f), 252),
			withAlpha(rgbaScaleRgb(dSurf, 0.9f), 248), true);
		strokeRoundRect(panelRect, dRad, 1.5f, CG_ARGB(96, 50, 70, 100));
	} else {
		drawRoundRectGradient(panelRect, dRad, withAlpha(dSurf, 250),
			withAlpha(rgbaScaleRgb(dPt, 1.2f), 248), true);
		strokeRoundRect(panelRect, dRad, dm == GuiStyleMode::Velvet ? 1.8f : 1.0f,
			rgbaScaleAlpha(tc.accent, dm == GuiStyleMode::Velvet ? 0.5f : 0.35f));
	}
	unionRect(c.contentRect, inflateRect(panelRect, P(s, 26)));

	int selIdx = st->selectIndex();
	for (int i = 0; i < n; ++i) {
		int gcol = grid ? (i / 10) : 0;
		int grow = grid ? (i % 10) : i;
		int ox = px + pad + gcol * cellW;
		int oy = py + pad + grow * optH;
		int ow = grid ? cellW : (panelW - pad * 2);
		c_rect optRect(ox, oy, ow, optH - P(s, 2));
		bool hovered = optRect.contains(c.mouseX, c.mouseY);
		bool selected = (i == selIdx);
		int optRad = R(s, 7);
		unsigned int hoverBg = dm == GuiStyleMode::Frost ? CG_ARGB(24, 30, 50, 85)
			: (dm == GuiStyleMode::Pixel ? CG_ARGB(235, 42, 44, 54) : CG_ARGB(18, 255, 255, 255));
		if (selected) {
			if (dm == GuiStyleMode::Pixel) {
				drawPixelFrame(optRect, 1.0f, s, rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.16f),
					rgbaScaleRgb(tc.accent, 0.62f), tc.accent, false);
			} else if (dm == GuiStyleMode::Minimal) {
				drawRoundRect(optRect, optRad, rgbaScaleAlpha(tc.accent, 0.28f));
				strokeRoundRect(optRect, optRad, 1.0f, tc.accent);
			} else {
				drawRoundRectGradient(optRect, optRad,
					rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.16f), tc.accent, true);
			}
		} else if (hovered) {
			drawRoundRect(optRect, optRad, hoverBg);
		}
		unsigned int optTextCol = selected ? (dm == GuiStyleMode::Minimal ? accentInk(tc.accent) : onAccentText(tc.accent)) : uiText();
		drawText(c_rect(optRect.l + P(s, 9), optRect.t, optRect.width() - P(s, 14), optRect.height()),
			st->options[i], optTextCol,
			ALIGN_LEFT | ALIGN_VCENTER, fontPx, selected ? 600 : 400);
		GuiContext::Hit h;
		h.type = GuiContext::Hit::SelectOption;
		h.rect = optRect;
		h.feat = f;
		h.set = st;
		h.dir = 0;
		h.toastId = 0;
		h.optionIndex = i;
		c.hits.push_back(h);
	}
	c.clipRect = savedClip;
}

// ----------------------------------------------------------------------------
// 快捷键捕获浮层
// ----------------------------------------------------------------------------
void renderHotkeyCaptureOverlay() {
	GuiContext& c = ctx();
	if (!c.hotkeyCapture.active || !c.hotkeyCapture.target) return;
	float s = std::max(0.6f, c.style.guiScale * c.systemScale);
	ThemeColor tc = getTheme(Theme::Purple, c.style.guiAlpha);
	c_rect savedClip = c.clipRect;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);

	c_rect dim(0, 0, c.w, c.h);
	fillRect(dim, CG_ARGB(135, 0, 0, 0));
	unionRect(c.contentRect, dim);
	addHit(GuiContext::Hit::CancelHotkeyCapture, dim);

	int pw = std::max(P(s, 320), P(s, 440));
	int ph = P(s, 208);
	int px = (c.w - pw) / 2, py = (c.h - ph) / 2;
	c_rect panel(px, py, pw, ph);
	GuiStyleMode hm = curSkinMode();
	unsigned int hSurf = skinSurfaceTint(c.style);
	unsigned int hPt = skinPanelTint(c.style);
	int hRad = R(s, 18);
	skinShadow(panel, hRad, P(s, 24), CG_ARGB(130, 0, 0, 0), 1.0f, tc.accent);
	if (hm == GuiStyleMode::Pixel) {
		drawPixelFrame(panel, 1.0f, s, withAlpha(rgbaScaleRgb(hSurf, 1.05f), 250),
			withAlpha(rgbaScaleRgb(hPt, 0.9f), 248), tc.accent, false);
		drawPixelTexture(panel, 1.0f, s, CG_RGB(255, 255, 255), 8);
	} else if (hm == GuiStyleMode::Minimal) {
		drawRoundRect(panel, hRad, withAlpha(rgbaScaleRgb(hPt, 1.06f), 246));
		strokeRoundRect(panel, hRad, 1.0f, CG_ARGB(80, 255, 255, 255));
	} else if (hm == GuiStyleMode::Neon) {
		drawRoundRectGradient(panel, hRad, withAlpha(rgbaScaleRgb(hPt, 0.9f), 244),
			withAlpha(rgbaScaleRgb(hPt, 0.56f), 242), true);
		drawScanlines(panel, 1.0f, s, tc.accent, 22);
		strokeRoundRect(panel, hRad, 2.0f, tc.accent);
	} else if (hm == GuiStyleMode::Frost) {
		drawRoundRectGradient(panel, hRad, withAlpha(rgbaScaleRgb(hSurf, 1.02f), 252),
			withAlpha(rgbaScaleRgb(hSurf, 0.9f), 248), true);
		strokeRoundRect(panel, hRad, 1.5f, CG_ARGB(96, 50, 70, 100));
	} else {
		drawRoundRectGradient(panel, hRad, withAlpha(rgbaScaleRgb(hSurf, 1.05f), 250),
			withAlpha(rgbaScaleRgb(hPt, 1.2f), 248), true);
		strokeRoundRect(panel, hRad, hm == GuiStyleMode::Velvet ? 1.8f : 1.0f,
			rgbaScaleAlpha(tc.accent, hm == GuiStyleMode::Velvet ? 0.5f : 0.34f));
	}
	addHit(GuiContext::Hit::NoopHit, panel);

	// 键帽图标
	int icon = P(s, 42);
	c_rect iconRc(px + P(s, 24), py + P(s, 24), icon, icon);
	if (hm == GuiStyleMode::Pixel) {
		drawPixelFrame(iconRc, 1.0f, s, rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.18f),
			rgbaScaleRgb(tc.accent, 0.60f), tc.accent, false);
	} else {
		drawRoundRectGradient(iconRc, R(s, 12),
			rgbaScaleAlpha(tc.accent, 0.26f), rgbaScaleAlpha(tc.accent, 0.10f), true);
		strokeRoundRect(iconRc, R(s, 12), hm == GuiStyleMode::Neon ? 1.6f : 1.0f,
			rgbaScaleAlpha(tc.accent, hm == GuiStyleMode::Neon ? 0.85f : 0.35f));
	}
	unsigned int keyAccent = hm == GuiStyleMode::Frost ? accentInk(tc.accent) : tc.accent;
	drawText(iconRc, "KEY", keyAccent, ALIGN_HCENTER | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 700);

	drawText(c_rect(iconRc.r + P(s, 14), py + P(s, 22), pw - (iconRc.r - px) - P(s, 38), P(s, 26)),
		"绑定快捷键", uiText(), ALIGN_LEFT | ALIGN_VCENTER, std::max(10, P(s, 17)), 700);
	drawText(c_rect(iconRc.r + P(s, 14), py + P(s, 49), pw - (iconRc.r - px) - P(s, 38), P(s, 16)),
		c.hotkeyCapture.target->name, rgbaScaleAlpha(binaryAccent(keyAccent), 0.92f),
		ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 9.5f)), 600);

	drawText(c_rect(px + P(s, 24), py + P(s, 84), pw - P(s, 48), P(s, 18)),
		"按下组合键开始捕获 · ESC 取消", uiSub(), ALIGN_LEFT | ALIGN_VCENTER,
		std::max(7, P(s, 8.8f)));

	std::string cur = "无";
	if (Setting* st = c.hotkeyCapture.target->findSetting("ShortcutText")) cur = st->asString();
	int keyW = std::min(pw - P(s, 48), std::max(P(s, 150), (int)cur.size() * P(s, 10) + P(s, 60)));
	c_rect keyBox(px + (pw - keyW) / 2, py + P(s, 110), keyW, P(s, 48));
	int kRad = R(s, 11);
	if (hm == GuiStyleMode::Pixel) {
		drawPixelFrame(keyBox, 1.0f, s, withAlpha(rgbaScaleRgb(hSurf, 0.86f), 248),
			withAlpha(rgbaScaleRgb(hSurf, 0.62f), 248), tc.accent, false);
	} else if (hm == GuiStyleMode::Minimal) {
		drawRoundRect(keyBox, kRad, CG_ARGB(22, 255, 255, 255));
		strokeRoundRect(keyBox, kRad, 1.0f, CG_ARGB(70, 255, 255, 255));
	} else if (hm == GuiStyleMode::Neon) {
		drawRoundRect(keyBox, kRad, CG_ARGB(240, 4, 5, 12));
		strokeRoundRect(keyBox, kRad, 1.5f, rgbaScaleAlpha(tc.accent, 0.75f));
		drawSoftShadow(keyBox, kRad, P(s, 10), rgbaScaleAlpha(tc.accent, 0.25f));
	} else if (hm == GuiStyleMode::Frost) {
		drawRoundRect(keyBox, kRad, withAlpha(rgbaScaleRgb(hSurf, 1.0f), 250));
		strokeRoundRect(keyBox, kRad, 1.2f, rgbaScaleAlpha(tc.accent, 0.55f));
	} else {
		drawRoundRectGradient(keyBox, kRad,
			CG_ARGB(13, 255, 255, 255), CG_ARGB(5, 255, 255, 255), true);
		strokeRoundRect(keyBox, kRad, 1.0f, rgbaScaleAlpha(tc.accent, 0.28f));
	}
	drawText(keyBox, cur.empty() ? "无" : cur, uiText(),
		ALIGN_HCENTER | ALIGN_VCENTER, std::max(10, P(s, 16)), 700);

	int bw = P(s, 92), bh = P(s, 32);
	c_rect cancelBtn(px + pw - bw - P(s, 24), py + ph - bh - P(s, 20), bw, bh);
	bool hover = cancelBtn.contains(c.mouseX, c.mouseY);
	int cancelRad = R(s, 9);
	drawRoundRect(cancelBtn, cancelRad,
		hover ? CG_ARGB(235, 220, 70, 100) : CG_ARGB(235, 82, 48, 64));
	if (hm == GuiStyleMode::Pixel) drawRect(cancelBtn, CG_ARGB(242, 8, 8, 10), std::max(2, P(s, 2)));
	else strokeRoundRect(cancelBtn, cancelRad, 1.0f, CG_ARGB(70, 255, 255, 255));
	drawText(cancelBtn, "取消", CG_RGB(255, 255, 255), ALIGN_HCENTER | ALIGN_VCENTER,
		std::max(8, P(s, 10.5f)), 600);
	addHit(GuiContext::Hit::CancelHotkeyCapture, cancelBtn);

	unionRect(c.contentRect, inflateRect(panel, P(s, 40)));
	c.clipRect = savedClip;
}

// ----------------------------------------------------------------------------
// 每帧总渲染入口（GPU：Direct2D 目标上执行）
// ----------------------------------------------------------------------------
void renderAll() {
	GuiContext& c = ctx(); if (!c.init || c.w <= 0 || c.h <= 0) return;
	size_t requiredSize = (size_t)c.w * c.h;
	if (c.preFb.size() != requiredSize) c.preFb.resize(requiredSize, 0);
	if (c.clipRect.r == 0 && c.clipRect.b == 0) c.clipRect.set(0, 0, c.w - 1, c.h - 1);
	anim::updateToasts();
	c.hits.clear();
	c.contentRect.set(0, 0, 0, 0);

	// 与背景着色器 / renderClickGui 内部的 openEase 阈值保持一致：
	// 只要 guiAnim 仍大于 0 就交给 renderClickGui 自行判断（openEase <= 0.001 时直接返回），
	// 避免出现「只画了背景但未画 GUI」的残影帧。
	if (c.guiAnim > 0.0f) renderClickGui();
	renderSelectDropdownOverlay();
	renderToast();
	renderHotkeyCaptureOverlay();
}

// ----------------------------------------------------------------------------
// 面板几何（背景着色器共用）
// ----------------------------------------------------------------------------
void computePanelLayout(c_rect& panel, float& radiusPx, float& openEase) {
	GuiLayout L = computeLayout();
	panel = L.panel;
	radiusPx = L.radius;
	openEase = L.openEase;
}

} // namespace render

// ============================================================================
// 竖条多列布局（渲染 / 输入 / GPU 背景区域共用）
// ============================================================================
ColumnsLayout computeColumnsLayout() {
	ColumnsLayout L;
	GuiContext& c = ctx();
	float ease = easeOutCubic(c.guiAnim);
	if (ease <= 0.001f) return L;
	float styleS = std::max(0.5f, c.style.guiScale) * std::max(0.5f, c.systemScale);
	float springT = std::clamp(c.guiAnim, 0.0f, 1.0f);
	float pop = 0.90f + 0.10f * ease + 0.02f * std::sin(springT * 3.14159265358979f);
	float s = styleS * pop;
	L.valid = true;
	L.s = s;
	L.openEase = ease;

	// 顶栏（先按未平移的基础位置布局）
	int barH = P(s, 46);
	int barW = std::min(c.w - P(s, 80), P(s, 660));
	if (barW < P(s, 360)) barW = std::max(P(s, 240), c.w - P(s, 40));
	int barX = (c.w - barW) / 2;
	int barY = P(s, 26);
	L.topBar.set(barX, barY, barW, barH);
	L.brand.set(barX + P(s, 10), barY, P(s, 118), barH);

	int btn = P(s, 32), btnY = barY + (barH - btn) / 2;
	L.closeBtn.set(barX + barW - P(s, 10) - btn + 1, btnY, btn, btn);
	L.modeBtn.set(L.closeBtn.l - P(s, 8) - btn + 1, btnY, btn, btn);
	int filterW = P(s, 122), filterH = P(s, 24);
	L.filterBar.set(L.modeBtn.l - P(s, 10) - filterW + 1, barY + (barH - filterH) / 2, filterW, filterH);
	int fpad = P(s, 3), fchip = (filterW - P(s, 6) - P(s, 3)) / 2;
	L.filterAll.set(L.filterBar.l + fpad, L.filterBar.t + fpad, fchip, filterH - fpad * 2);
	L.filterActive.set(L.filterAll.r + 1 + P(s, 3), L.filterAll.t, fchip, filterH - fpad * 2);

	int searchX = barX + P(s, 132);
	int searchW = L.filterBar.l - P(s, 10) - searchX;
	searchW = std::clamp(searchW, P(s, 90), P(s, 230));
	int searchH = P(s, 32);
	L.searchBox.set(searchX, barY + (barH - searchH) / 2, searchW, searchH);

	// 可见分类列
	auto cats = Registry::instance().categories();
	std::string query = searchText;
	std::vector<int> vis;
	for (int i = 0; i < (int)cats.size(); ++i) {
		bool any = false;
		for (auto* f : Registry::instance().allFeatures()) {
			if (!f || !f->visibleInClickGui || f->category != cats[i]) continue;
			if (!query.empty() && !render::featureMatchesSearch(f, query)) continue;
			if (c.moduleFilter == 1 && !f->enabled.load()) continue;
			any = true; break;
		}
		if (any) vis.push_back(i);
	}
	if (c.colScrollY.size() < cats.size()) c.colScrollY.resize(cats.size(), 0);
	if (c.colScrollY.size() > cats.size()) c.colScrollY.resize(cats.size());
	if (vis.empty()) return L;

	int colW = P(s, 236), gap = P(s, 12);
	int availW = std::max(P(s, 300), c.w - P(s, 64));
	int n = (int)vis.size();
	if (n * colW + (n - 1) * gap > availW)
		colW = std::max(P(s, 150), (availW - (n - 1) * gap) / n);
	int totalW = n * colW + (n - 1) * gap;
	int startX = (c.w - totalW) / 2;
	int maxColH = c.h - P(s, 26) - P(s, 46) - P(s, 14) - P(s, 36);
	maxColH = std::min(maxColH, P(s, 720));
	if (maxColH < P(s, 200)) maxColH = P(s, 200);
	int headerH = P(s, 48);
	std::vector<int> colHeights, colContentH;
	colHeights.reserve(vis.size());
	colContentH.reserve(vis.size());
	for (int ci : vis) {
		int contentH = render::measureColumnContent(cats[ci], colW, s, query);
		int wanted = headerH + contentH + P(s, 10);
		int h = std::min(std::max(wanted, headerH + P(s, 36)), maxColH);
		colHeights.push_back(h);
		colContentH.push_back(contentH);
	}
	int topY = P(s, 26) + barH + 1 + P(s, 14);

	int x = startX;
	for (size_t k = 0; k < vis.size(); ++k) {
		int ci = vis[k];
		int h = colHeights[k];
		ColumnLayout col;
		col.catIndex = ci;
		col.rect.set(x, topY, colW, h);
		col.header.set(x, topY, colW, headerH);
		int viewY = topY + headerH;
		int viewH = std::max(P(s, 20), h - headerH - P(s, 6));
		col.viewport.set(x + P(s, 8), viewY, colW - P(s, 16), viewH);
		col.totalH = colContentH[k];
		col.maxScroll = std::max(0, col.totalH - viewH);
		col.scrollY = std::clamp(c.colScrollY[ci], 0, col.maxScroll);
		c.colScrollY[ci] = col.scrollY;
		L.columns.push_back(col);
		x += colW + gap;
	}

	// 单个分类列的自由 XY 偏移（鼠标拖动列头到桌面任意位置；不改变分类顺序）
	for (auto& col : L.columns) {
		if (col.catIndex < 0 || col.catIndex >= (int)cats.size()) continue;
		auto it = c.colFreeOffsets.find(cats[col.catIndex]);
		if (it == c.colFreeOffsets.end()) continue;
		int ox = it->second.x, oy = it->second.y;
		if (ox == 0 && oy == 0) continue;
		auto shiftCol = [&](c_rect& r) { r.l += ox; r.r += ox; r.t += oy; r.b += oy; };
		shiftCol(col.rect); shiftCol(col.header); shiftCol(col.viewport);
	}

	// 整条界面（顶栏 + 全部竖列）作为一个整体刚性自由平移。
	// 允许平移到任意方向浏览超屏内容，同时夹取保证至少留有一部分在屏幕内可见。
	int minX = L.topBar.l, maxX = L.topBar.r, minY = L.topBar.t, maxY = L.topBar.b;
	for (const auto& col : L.columns) {
		minX = std::min(minX, col.rect.l);
		maxX = std::max(maxX, col.rect.r);
		minY = std::min(minY, col.rect.t);
		maxY = std::max(maxY, col.rect.b);
	}
	int panX = (int)std::lround((float)c.panelOffsetX * pop);
	int panY = (int)std::lround((float)c.panelOffsetY * pop);
	int marginX = P(s, 80), marginY = P(s, 60);
	int lowX = marginX - maxX, highX = c.w - marginX - minX;
	int lowY = marginY - maxY, highY = c.h - marginY - minY;
	panX = std::clamp(panX, lowX, highX);
	panY = std::clamp(panY, lowY, highY);
	if (panX != 0 || panY != 0) {
		auto shift = [&](c_rect& r) { r.l += panX; r.r += panX; r.t += panY; r.b += panY; };
		shift(L.topBar); shift(L.brand); shift(L.closeBtn); shift(L.modeBtn);
		shift(L.filterBar); shift(L.filterAll); shift(L.filterActive); shift(L.searchBox);
		for (auto& col : L.columns) {
			shift(col.rect); shift(col.header); shift(col.viewport);
		}
	}
	return L;
}

std::vector<ShaderRegion> computeShaderRegions(float& openEase) {
	GuiContext& c = ctx();
	std::vector<ShaderRegion> out;
	float ease = easeOutCubic(c.guiAnim);
	openEase = ease;
	if (ease <= 0.001f) return out;
	if (c.guiMode == GuiMode::Columns) {
		ColumnsLayout L = computeColumnsLayout();
		if (!L.valid) return out;
		if (L.topBar.width() > 0 && L.topBar.height() > 0)
			out.push_back({ L.topBar, (float)L.topBar.height() * 0.5f });
		float colRad = (float)P(L.s, 18);
		for (const auto& col : L.columns) out.push_back({ col.rect, colRad });
	} else {
		GuiLayout L = computeLayout();
		out.push_back({ L.panel, L.radius });
	}
	return out;
}

} // namespace detail
} // namespace cgui
