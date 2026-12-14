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
constexpr unsigned int kText    = CG_RGB(244, 245, 251);
constexpr unsigned int kSub     = CG_RGB(150, 157, 176);
constexpr unsigned int kFaint   = CG_RGB(98, 106, 126);
constexpr unsigned int kPalette[] = { kAccent, kCyan, kGreen, kAmber, kPink, CG_RGB(167, 139, 250) };

inline int P(float s, float v) { return (int)std::lround(v * s); }
inline unsigned int fade(unsigned int col, float a) {
	return rgbaScaleAlpha(col, std::clamp(a, 0.0f, 1.0f));
}
inline unsigned int withAlpha(unsigned int col, int a) {
	return (col & 0x00FFFFFFu) | ((unsigned int)std::clamp(a, 0, 255) << 24);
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
	int rad = r.height() / 2;
	drawRoundRect(r, rad, fade(CG_ARGB(26, 255, 255, 255), alpha));
	if (e > 0.01f) {
		drawRoundRectGradient(r, rad,
			fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.14f), alpha * e),
			fade(accent, alpha * e), true);
	}
	strokeRoundRect(r, rad, 1.0f, fade(CG_ARGB(36, 255, 255, 255), alpha));
	int knob = r.height() - 6;
	int x = r.l + 3 + (int)((float)(r.width() - knob - 6) * e + 0.5f);
	c_rect kr(x, r.t + 3, knob, knob);
	drawRoundRect(kr, knob / 2, fade(CG_RGB(246, 247, 251), alpha));
	strokeRoundRect(kr, knob / 2, 1.0f, fade(CG_ARGB(60, 255, 255, 255), alpha));
}

void drawKeycap(c_rect r, const std::string& text, float s, float alpha) {
	int rad = P(s, 5);
	drawRoundRectGradient(r, rad,
		fade(CG_ARGB(28, 255, 255, 255), alpha),
		fade(CG_ARGB(10, 255, 255, 255), alpha), true);
	strokeRoundRect(r, rad, 1.0f, fade(CG_ARGB(34, 255, 255, 255), alpha));
	drawText(r, text, fade(CG_RGB(214, 218, 232), alpha), ALIGN_HCENTER | ALIGN_VCENTER,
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
		title, fade(kText, ease), ALIGN_HCENTER | ALIGN_VCENTER, std::max(9, P(s, 11.5f)), 600);
	drawText(c_rect(cx - P(s, 180), cy + P(s, 56), P(s, 360), P(s, 18)),
		sub, fade(kSub, ease), ALIGN_HCENTER | ALIGN_VCENTER, std::max(8, P(s, 9.5f)));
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
	L.radius = (float)P(s, 26);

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
	int footCardH = P(s, 58);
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
	if (b.width() <= 0 || b.height() <= 0) return;
	if (a.width() <= 0 || a.height() <= 0) { a = b; return; }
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
	drawRoundRect(bar, P(s, 9), CG_ARGB(72, 3, 4, 8));
	strokeRoundRect(bar, P(s, 9), 1.0f, CG_ARGB(22, 255, 255, 255));
	for (size_t i = 0; i < pages.size(); ++i) {
		c_rect tab(x + pad + (int)i * (tabW + gap), y + pad, tabW, tabH);
		if (tab.r > bar.r - pad) break;
		bool selected = (pages[i] == f->currentPage);
		if (selected) {
			drawRoundRectGradient(tab, P(s, 7),
				fade(rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.18f), 0.9f),
				fade(tc.accent, 0.9f), true);
			strokeRoundRect(tab, P(s, 7), 1.0f, CG_ARGB(60, 255, 255, 255));
		}
		drawText(c_rect(tab.l + 3, tab.t, tab.width() - 6, tab.height()), pages[i],
			selected ? CG_RGB(255, 255, 255) : tc.sub,
			ALIGN_HCENTER | ALIGN_VCENTER, std::max(8, P(s, 9.5f)), selected ? 600 : 400);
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
	unsigned int themeAccent2 = rgbaLerp(tc.accent, CG_RGB(80, 170, 255), 0.42f);
	float ease = c.guiAnim > 0.001f ? easeOutCubic(c.guiAnim) : 1.0f;
	if (hover) c.hoveredDesc = f->desc.empty() ? "点击开关启用模块" : f->desc;

	// 卡片底（启用时带一层同色薄雾）
	unsigned int topCol = enabled
		? rgbaLerp(CG_ARGB(224, 40, 42, 60), accent, 0.10f)
		: CG_ARGB(220, 37, 39, 54);
	unsigned int botCol = enabled
		? rgbaLerp(CG_ARGB(232, 25, 27, 38), accent, 0.04f)
		: CG_ARGB(228, 23, 25, 35);
	if (hover) {
		topCol = rgbaLerp(topCol, CG_ARGB(244, 70, 73, 98), 0.24f);
		botCol = rgbaLerp(botCol, CG_ARGB(244, 46, 49, 66), 0.16f);
	}
	int rowRad = P(s, 16);
	drawRoundRectGradient(row, rowRad, fade(topCol, ease), fade(botCol, ease), true);
	fillRect(c_rect(row.l + rowRad, row.t + 1, std::max(0, row.width() - rowRad * 2), 1),
		fade(CG_ARGB(20, 255, 255, 255), ease));
	strokeRoundRect(row, rowRad, 1.0f,
		fade(enabled ? rgbaScaleAlpha(accent, 0.24f) : CG_ARGB(30, 255, 255, 255), ease));

	// 启用状态左侧光条
	if (enabled) {
		c_rect bar(row.l, row.t + P(s, 14), P(s, 2), row.height() - P(s, 28));
		drawRoundRect(bar, P(s, 1), fade(accent, ease * 0.95f));
		drawRoundRect(inflateRect(bar, P(s, 1)), P(s, 2), fade(accent, ease * 0.10f));
	}

	// 图标块
	int iconSize = P(s, 38);
	c_rect icon(row.l + P(s, 12), row.t + (row.height() - iconSize) / 2, iconSize, iconSize);
	drawRoundRectGradient(icon, P(s, 12),
		fade(rgbaScaleAlpha(accent, enabled ? 0.30f : 0.17f), ease),
		fade(rgbaScaleAlpha(accent, enabled ? 0.13f : 0.08f), ease), true);
	strokeRoundRect(icon, P(s, 12), 1.0f, fade(rgbaScaleAlpha(accent, enabled ? 0.34f : 0.20f), ease));
	std::string glyph = glyphOf(f->name);
	drawText(icon, glyph, fade(accent, ease), ALIGN_HCENTER | ALIGN_VCENTER,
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

	drawRoundRect(chip, P(s, 6), fade(enabled ? rgbaScaleAlpha(accent, 0.16f)
		: CG_ARGB(12, 255, 255, 255), ease));
	drawText(chip, enabled ? "ON" : "OFF",
		fade(enabled ? accent : kFaint, ease),
		ALIGN_HCENTER | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 700);
	if (enabled) {
		drawRoundRect(inflateRect(sw, P(s, 3)), (sw.height() + P(s, 6)) / 2,
			fade(rgbaScaleAlpha(accent, 0.11f), ease));
	}
	drawSwitch(sw, f->toggleAnim, accent, ease);
	if (hasSettings) drawChevron((chev.l + chev.r) / 2, (chev.t + chev.b) / 2,
		P(s, 4), f->expandAnim > 0.5f, kFaint, ease);

	// 名称 / 描述
	int textX = icon.r + P(s, 12);
	int textW = std::max(P(s, 30), chip.l - textX - P(s, 10));
	drawText(c_rect(textX, row.t + P(s, 9), textW, P(s, 22)), f->name,
		fade(kText, ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(9, P(s, 13.5f)), 600);
	if (!f->desc.empty()) {
		drawText(c_rect(textX, row.t + P(s, 30), textW, P(s, 18)), f->desc,
			fade(kSub, ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 9.5f)));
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
		drawRoundRect(well, P(s, 14), CG_ARGB(118, 5, 6, 11));
		strokeRoundRect(well, P(s, 14), 1.0f, CG_ARGB(24, 255, 255, 255));
		// 与图标相连的细引导线
		drawLine((float)(row.l + P(s, 31)), (float)(row.b + 1),
			(float)(row.l + P(s, 31)), (float)(well.b - P(s, 10)),
			CG_ARGB(30, 255, 255, 255), 1.0f);

		if (!pages.empty()) {
			renderPageTabs(f, well.l + P(s, 8), yCursor, well.width() - P(s, 16), tc, s);
			yCursor += P(s, 34);
		}

		bool shortcutRendered = false;
		for (const auto& st : f->settings) {
			if (isHiddenSetting(st)) continue;
			if (!st.page.empty() && st.page != f->currentPage) continue;

			if (isHotkeySetting(st.name)) {
				if (shortcutRendered) continue;
				shortcutRendered = true;
				c_rect sr(well.l + P(s, 6), yCursor, well.width() - P(s, 12), P(s, 34));
				bool hov = sr.contains(c.mouseX, c.mouseY);
				if (hov) drawRoundRect(sr, P(s, 9), CG_ARGB(12, 255, 255, 255));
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
			if (hov) drawRoundRect(sr, P(s, 9), CG_ARGB(12, 255, 255, 255));

			if (color) {
				drawText(c_rect(sr.l + P(s, 10), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 10.5f)));
				int rgb = st.asInt();
				unsigned int col = CG_ARGB(255, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
				int hexW = P(s, 56);
				int sw2 = P(s, 22);
				c_rect swatch(sr.r - P(s, 10) - hexW - sw2 - P(s, 8),
					sr.t + (sr.height() - sw2) / 2, sw2, sw2);
				drawRoundRect(swatch, P(s, 5), fade(col, exp));
				strokeRoundRect(swatch, P(s, 5), 1.0f, CG_ARGB(70, 255, 255, 255));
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
				drawRoundRectGradient(box, P(s, 8),
					fade(open ? rgbaScaleAlpha(tc.accent, 0.40f) : (bHover ? CG_ARGB(26, 255, 255, 255) : CG_ARGB(15, 255, 255, 255)), exp),
					fade(CG_ARGB(8, 255, 255, 255), exp), true);
				strokeRoundRect(box, P(s, 8), 1.0f,
					fade(open ? rgbaScaleAlpha(tc.accent, 0.55f) : CG_ARGB(28, 255, 255, 255), exp));
				drawText(c_rect(box.l + P(s, 9), box.t, box.width() - P(s, 26), box.height()),
					st.text(), fade(kText, exp), ALIGN_LEFT | ALIGN_VCENTER,
					std::max(7, P(s, 9.5f)));
				drawChevron((box.l + box.r) / 2 + box.width() / 2 - P(s, 13),
					(box.t + box.b) / 2, P(s, 3), false, kSub, exp);
				addHit(GuiContext::Hit::SelectDropdown, box, f, const_cast<Setting*>(&st));
				addHit(GuiContext::Hit::SelectDropdown, sr, f, const_cast<Setting*>(&st));
				if (open) c.selectDropdown.triggerRect = box;
			} else if (isSliderSetting(st)) {
				drawText(c_rect(sr.l + P(s, 10), sr.t + P(s, 2), sr.width() / 2, P(s, 18)),
					st.name, fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER,
					std::max(8, P(s, 10.5f)));
				drawText(c_rect(sr.l + sr.width() / 2 - P(s, 10), sr.t + P(s, 2),
					sr.width() / 2, P(s, 18)), st.text(), fade(tc.accent, exp),
					ALIGN_RIGHT | ALIGN_VCENTER, std::max(8, P(s, 10)), 650);
				float frac = (st.maxVal > st.minVal)
					? (st.asFloat() - st.minVal) / (st.maxVal - st.minVal) : 0.0f;
				frac = std::clamp(frac, 0.0f, 1.0f);
				int trackH = P(s, 5);
				c_rect track(sr.l + P(s, 12), sr.b - P(s, 12), sr.width() - P(s, 24), trackH);
				drawRoundRect(track, trackH / 2, CG_ARGB(150, 255, 255, 255));
				int fillW = (int)((float)track.width() * easeOutCubic(frac) + 0.5f);
				if (fillW > trackH) {
					drawRoundRectGradient(c_rect(track.l, track.t, fillW, trackH), trackH / 2,
						fade(rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.18f), exp),
						fade(themeAccent2, exp), false);
				}
				int knobR = P(s, 5);
				int knobX = track.l + (int)((float)(track.width() - 1) * easeOutCubic(frac) + 0.5f);
				c_rect knob(knobX - knobR, track.t + trackH / 2 - knobR, knobR * 2, knobR * 2);
				drawRoundRect(knob, knobR, fade(CG_RGB(255, 255, 255), exp));
				strokeRoundRect(knob, knobR, 1.0f, fade(rgbaScaleAlpha(tc.accent, 0.6f), exp));
				addHit(GuiContext::Hit::DragSlider, sr, f, const_cast<Setting*>(&st));
				if (!c.hits.empty() && c.hits.back().type == GuiContext::Hit::DragSlider &&
					c.hits.back().set == &st) c.hits.back().track = track;
			} else if (st.type == SettingType::Bool) {
				drawText(c_rect(sr.l + P(s, 10), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 10.5f)));
				int mw = P(s, 34), mh = P(s, 19);
				c_rect mini(sr.r - P(s, 10) - mw + 1, sr.t + (sr.height() - mh) / 2, mw, mh);
				drawRoundRect(mini, mh / 2, CG_ARGB(150, 255, 255, 255));
				if (st.asBool()) {
					drawRoundRectGradient(mini, mh / 2,
						fade(rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.12f), exp),
						fade(themeAccent2, exp), true);
				}
				int kr = mh / 2 - 3;
				int kx = st.asBool() ? mini.r - kr - 4 : mini.l + kr + 4;
				drawRoundRect(c_rect(kx - kr, mini.t + mh / 2 - kr, kr * 2, kr * 2), kr,
					fade(CG_RGB(246, 247, 251), exp));
				addHit(GuiContext::Hit::ToggleSetting, sr, f, const_cast<Setting*>(&st));
			} else {
				drawText(c_rect(sr.l + P(s, 10), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 10.5f)));
				int chipW = P(s, 110);
				c_rect val(sr.r - P(s, 10) - chipW + 1, sr.t + (sr.height() - P(s, 24)) / 2, chipW, P(s, 24));
				drawRoundRect(val, P(s, 7), CG_ARGB(150, 255, 255, 255));
				drawText(c_rect(val.l + P(s, 7), val.t, val.width() - P(s, 14), val.height()),
					st.text(), fade(kText, exp), ALIGN_RIGHT | ALIGN_VCENTER,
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
	unsigned int accent2 = rgbaLerp(tc.accent, CG_RGB(80, 170, 255), 0.42f);
	float ease = c.guiAnim > 0.001f ? easeOutCubic(c.guiAnim) : 1.0f;
	if (hover) c.hoveredDesc = f->desc;

	// 紧凑行底
	unsigned int topCol = enabled ? rgbaLerp(CG_ARGB(150, 36, 38, 54), accent, 0.13f)
		: CG_ARGB(70, 255, 255, 255);
	unsigned int botCol = enabled ? rgbaLerp(CG_ARGB(150, 22, 24, 36), accent, 0.05f)
		: CG_ARGB(42, 255, 255, 255);
	if (hover) {
		topCol = rgbaLerp(topCol, CG_ARGB(200, 90, 94, 122), 0.24f);
		botCol = rgbaLerp(botCol, CG_ARGB(190, 58, 62, 84), 0.16f);
	}
	drawRoundRectGradient(row, P(s, 10), fade(topCol, ease), fade(botCol, ease), true);
	if (enabled) {
		drawRoundRect(c_rect(row.l, row.t + P(s, 10), P(s, 2), row.height() - P(s, 20)),
			P(s, 1), fade(accent, ease * 0.95f));
	}
	strokeRoundRect(row, P(s, 10), 1.0f,
		fade(enabled ? rgbaScaleAlpha(accent, 0.24f) : CG_ARGB(18, 255, 255, 255), ease));

	// 图标块
	int tile = P(s, 28);
	c_rect tr(row.l + P(s, 9), row.t + (rowH - tile) / 2, tile, tile);
	drawRoundRectGradient(tr, P(s, 8),
		fade(rgbaScaleAlpha(accent, enabled ? 0.32f : 0.17f), ease),
		fade(rgbaScaleAlpha(accent, 0.08f), ease), true);
	strokeRoundRect(tr, P(s, 8), 1.0f, fade(rgbaScaleAlpha(accent, enabled ? 0.32f : 0.20f), ease));
	std::string glyph = glyphOf(f->name);
	drawText(tr, glyph, fade(accent, ease), ALIGN_HCENTER | ALIGN_VCENTER,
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
	if (enabled) {
		drawRoundRect(inflateRect(sw, P(s, 2)), (sw.height() + P(s, 4)) / 2,
			fade(rgbaScaleAlpha(accent, 0.12f), ease));
	}
	drawSwitch(sw, f->toggleAnim, accent, ease);
	if (hasSettings) drawChevron((chev.l + chev.r) / 2, (chev.t + chev.b) / 2,
		P(s, 3), f->expandAnim > 0.5f, kFaint, ease);

	// 名称
	int textX = tr.r + P(s, 8);
	int textW = std::max(P(s, 18), sw.l - textX - P(s, 4));
	unsigned int nameCol = enabled ? kText : rgbaLerp(kText, kSub, 0.35f);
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
		drawRoundRect(well, P(s, 10), fade(CG_ARGB(118, 5, 6, 11), exp));
		strokeRoundRect(well, P(s, 10), 1.0f, fade(CG_ARGB(22, 255, 255, 255), exp));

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
					drawRoundRect(sr, P(s, 7), fade(CG_ARGB(12, 255, 255, 255), exp));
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
				drawRoundRect(sr, P(s, 7), fade(CG_ARGB(12, 255, 255, 255), exp));
			int labelFont = std::max(7, P(s, 9));

			if (color) {
				drawText(c_rect(sr.l + P(s, 7), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				int rgb = st.asInt();
				unsigned int col = CG_ARGB(255, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
				int sw2 = P(s, 18);
				c_rect swatch(sr.r - P(s, 7) - sw2, sr.t + (sr.height() - sw2) / 2, sw2, sw2);
				drawRoundRect(swatch, P(s, 4), fade(col, exp));
				strokeRoundRect(swatch, P(s, 4), 1.0f, CG_ARGB(70, 255, 255, 255));
				addHit(GuiContext::Hit::PickColor, swatch, f, &st);
				addHit(GuiContext::Hit::PickColor, sr, f, &st);
			} else if (st.type == SettingType::Select) {
				drawText(c_rect(sr.l + P(s, 7), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				int selW = P(s, 82), selH = P(s, 22);
				c_rect box(sr.r - P(s, 7) - selW + 1, sr.t + (sr.height() - selH) / 2, selW, selH);
				bool open = c.selectDropdown.active && c.selectDropdown.set == &st;
				bool bHover = box.contains(c.mouseX, c.mouseY);
				drawRoundRectGradient(box, P(s, 6),
					fade(open ? rgbaScaleAlpha(tc.accent, 0.40f) : (bHover ? CG_ARGB(26, 255, 255, 255) : CG_ARGB(15, 255, 255, 255)), exp),
					fade(CG_ARGB(8, 255, 255, 255), exp), true);
				strokeRoundRect(box, P(s, 6), 1.0f,
					fade(open ? rgbaScaleAlpha(tc.accent, 0.55f) : CG_ARGB(28, 255, 255, 255), exp));
				drawText(c_rect(box.l + P(s, 7), box.t, box.width() - P(s, 20), box.height()),
					st.text(), fade(kText, exp), ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 8)));
				drawChevron(box.r - P(s, 10), (box.t + box.b) / 2, P(s, 2), false, kSub, exp);
				addHit(GuiContext::Hit::SelectDropdown, box, f, &st);
				addHit(GuiContext::Hit::SelectDropdown, sr, f, &st);
				if (open) c.selectDropdown.triggerRect = box;
			} else if (isSliderSetting(st)) {
				drawText(c_rect(sr.l + P(s, 7), sr.t + P(s, 2), sr.width() / 2, P(s, 16)), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				drawText(c_rect(sr.l + sr.width() / 2 - P(s, 7), sr.t + P(s, 2), sr.width() / 2, P(s, 16)),
					st.text(), fade(tc.accent, exp), ALIGN_RIGHT | ALIGN_VCENTER, std::max(7, P(s, 8.5f)), 650);
				float frac = (st.maxVal > st.minVal)
					? (st.asFloat() - st.minVal) / (st.maxVal - st.minVal) : 0.0f;
				frac = std::clamp(frac, 0.0f, 1.0f);
				int trackH = P(s, 4);
				c_rect track(sr.l + P(s, 9), sr.b - P(s, 9), sr.width() - P(s, 18), trackH);
				drawRoundRect(track, trackH / 2, CG_ARGB(150, 255, 255, 255));
				int fillW = (int)((float)track.width() * easeOutCubic(frac) + 0.5f);
				if (fillW > trackH) {
					drawRoundRectGradient(c_rect(track.l, track.t, fillW, trackH), trackH / 2,
						fade(rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.18f), exp),
						fade(accent2, exp), false);
				}
				int knobR = P(s, 4);
				int knobX = track.l + (int)((float)(track.width() - 1) * easeOutCubic(frac) + 0.5f);
				c_rect knob(knobX - knobR, track.t + trackH / 2 - knobR, knobR * 2, knobR * 2);
				drawRoundRect(knob, knobR, fade(CG_RGB(255, 255, 255), exp));
				strokeRoundRect(knob, knobR, 1.0f, fade(rgbaScaleAlpha(tc.accent, 0.6f), exp));
				addHit(GuiContext::Hit::DragSlider, sr, f, &st);
				if (!c.hits.empty() && c.hits.back().type == GuiContext::Hit::DragSlider &&
					c.hits.back().set == &st) c.hits.back().track = track;
			} else if (st.type == SettingType::Bool) {
				drawText(c_rect(sr.l + P(s, 7), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				int mw = P(s, 28), mh = P(s, 15);
				c_rect mini(sr.r - P(s, 7) - mw + 1, sr.t + (sr.height() - mh) / 2, mw, mh);
				drawRoundRect(mini, mh / 2, fade(CG_ARGB(150, 255, 255, 255), exp));
				if (st.asBool()) {
					drawRoundRectGradient(mini, mh / 2,
						fade(rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.12f), exp),
						fade(accent2, exp), true);
				}
				int kr = mh / 2 - 2;
				int kx = st.asBool() ? mini.r - kr - 3 : mini.l + kr + 3;
				drawRoundRect(c_rect(kx - kr, mini.t + mh / 2 - kr, kr * 2, kr * 2), kr,
					fade(CG_RGB(246, 247, 251), exp));
				addHit(GuiContext::Hit::ToggleSetting, sr, f, &st);
			} else {
				drawText(c_rect(sr.l + P(s, 7), sr.t, sr.width() / 2, sr.height()), st.name,
					fade(tc.sub, exp), ALIGN_LEFT | ALIGN_VCENTER, labelFont);
				int chipW = P(s, 66);
				c_rect val(sr.r - P(s, 7) - chipW + 1, sr.t + (sr.height() - P(s, 22)) / 2, chipW, P(s, 22));
				drawRoundRect(val, P(s, 6), fade(CG_ARGB(150, 255, 255, 255), exp));
				drawText(c_rect(val.l + P(s, 5), val.t, val.width() - P(s, 10), val.height()),
					st.text(), fade(kText, exp), ALIGN_RIGHT | ALIGN_VCENTER, std::max(6, P(s, 8)));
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
	unsigned int accent2 = rgbaLerp(accent, CG_RGB(80, 170, 255), 0.42f);
	c_rect bar = L.topBar;
	int barRad = bar.height() / 2;
	drawSoftShadow(bar, barRad, P(s, 14), fade(CG_ARGB(140, 0, 0, 0), ease));
	if (bgActive) {
		int topA = (int)(40.0f + 160.0f * glass + 0.5f);
		int botA = (int)(20.0f + 140.0f * glass + 0.5f);
		drawRoundRectGradient(bar, barRad, fade(CG_ARGB(topA, 6, 7, 12), ease),
			fade(CG_ARGB(botA, 5, 6, 10), ease), true);
	} else {
		drawRoundRectGradient(bar, barRad, fade(CG_ARGB(250, 28, 30, 44), ease),
			fade(CG_ARGB(246, 15, 16, 24), ease), true);
	}
	strokeRoundRect(bar, barRad, 1.0f, fade(rgbaLerp(CG_ARGB(70, 255, 255, 255), accent, 0.25f), ease));
	fillRect(c_rect(bar.l + barRad, bar.t + 1, std::max(0, bar.width() - barRad * 2), 1),
		fade(CG_ARGB(30, 255, 255, 255), ease));

	// 品牌
	c_rect brand = L.brand;
	int logo = P(s, 28);
	c_rect logoRc(brand.l, brand.t + (brand.height() - logo) / 2, logo, logo);
	drawRoundRectGradient(logoRc, P(s, 9),
		fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.16f), ease), fade(accent2, ease), true);
	strokeRoundRect(logoRc, P(s, 9), 1.0f, fade(CG_ARGB(70, 255, 255, 255), ease));
	drawText(logoRc, "C", fade(CG_RGB(255, 255, 255), ease), ALIGN_HCENTER | ALIGN_VCENTER,
		P(s, 13), 700);
	drawText(c_rect(logoRc.r + P(s, 8), brand.t, brand.width() - logo - P(s, 8), brand.height()),
		"CClickGUI", fade(kText, ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 12)), 700);

	// 搜索胶囊
	c_rect sb = L.searchBox;
	c.searchBoxRect = sb;
	bool focus = c.searchActive;
	bool hover = sb.contains(c.mouseX, c.mouseY) || focus;
	drawRoundRectGradient(sb, P(s, 10),
		fade(hover ? CG_ARGB(236, 24, 27, 40) : CG_ARGB(220, 15, 17, 27), ease),
		fade(CG_ARGB(224, 9, 10, 17), ease), true);
	strokeRoundRect(sb, P(s, 10), 1.0f,
		fade(focus ? rgbaScaleAlpha(accent, 0.68f) : CG_ARGB(32, 255, 255, 255), ease));
	if (focus) strokeRoundRect(inflateRect(sb, 2), P(s, 12), 1.0f, fade(rgbaScaleAlpha(accent, 0.20f), ease));
	drawSearchGlyph(sb.l + P(s, 13), sb.t + sb.height() / 2, P(s, 4), kSub, ease * 0.9f);
	std::string query = searchText;
	bool hasClear = !query.empty();
	int clearW = hasClear ? P(s, 20) : 0;
	drawText(c_rect(sb.l + P(s, 23), sb.t, sb.width() - P(s, 23) - P(s, 8) - clearW, sb.height()),
		query.empty() ? "搜索模块..." : query, fade(query.empty() ? kFaint : kText, ease),
		ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 9.5f)));
	if (focus && c.cursorVisible) {
		int tw = 0;
		for (unsigned char ch : query) tw += (ch < 0x80) ? P(s, 5) : P(s, 9);
		int caretX = std::min(sb.l + P(s, 24) + tw, sb.r - P(s, 12) - clearW);
		drawRect(c_rect(caretX, sb.t + P(s, 8), std::max(1, P(s, 1.5f)), sb.height() - P(s, 16)),
			fade(kText, ease), 1);
	}
	addHit(GuiContext::Hit::SearchBoxClick, sb);
	if (hasClear) {
		int cs = P(s, 15);
		c_rect clear(sb.r - P(s, 9) - cs, sb.t + (sb.height() - cs) / 2, cs, cs);
		drawRoundRect(clear, cs / 2, fade(CG_ARGB(20, 255, 255, 255), ease));
		drawLine((float)(clear.l + P(s, 4)), (float)(clear.t + P(s, 4)),
			(float)(clear.r - P(s, 4)), (float)(clear.b - P(s, 4)), fade(kSub, ease), 1.2f);
		drawLine((float)(clear.r - P(s, 4)), (float)(clear.t + P(s, 4)),
			(float)(clear.l + P(s, 4)), (float)(clear.b - P(s, 4)), fade(kSub, ease), 1.2f);
		addHit(GuiContext::Hit::ClearSearch, clear);
	}

	// 全部 / 已启用筛选
	c_rect fb = L.filterBar;
	drawRoundRect(fb, P(s, 8), CG_ARGB(54, 0, 0, 0));
	strokeRoundRect(fb, P(s, 8), 1.0f, CG_ARGB(16, 255, 255, 255));
	float ft = easeInOutCubic(c.filterAnim);
	float fpos = (float)c.prevFilter + (float)(c.moduleFilter - c.prevFilter) * ft;
	int glideL = L.filterAll.l + (int)((float)(L.filterActive.l - L.filterAll.l) * fpos + 0.5f);
	c_rect glide(glideL, L.filterAll.t, L.filterAll.width(), L.filterAll.height());
	drawRoundRectGradient(glide, P(s, 6),
		fade(rgbaScaleAlpha(accent, 0.32f), ease), fade(rgbaScaleAlpha(accent2, 0.26f), ease), true);
	strokeRoundRect(glide, P(s, 6), 1.0f, fade(rgbaScaleAlpha(accent, 0.28f), ease));
	c_rect chipsRc[2] = { L.filterAll, L.filterActive };
	for (int i = 0; i < 2; ++i) {
		bool selected = (i == c.moduleFilter);
		bool chHover = chipsRc[i].contains(c.mouseX, c.mouseY);
		if (!selected && chHover) drawRoundRect(chipsRc[i], P(s, 6), CG_ARGB(14, 255, 255, 255));
		std::string label = (i == 0 ? "全部 " : "已启用 ") + std::to_string(i == 0 ? baseCount : baseActive);
		drawText(chipsRc[i], label, fade(selected ? CG_RGB(255, 255, 255) : kSub, ease),
			ALIGN_HCENTER | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), selected ? 600 : 500);
		addHit(GuiContext::Hit::FilterModules, chipsRc[i], nullptr, nullptr, i);
	}

	// 切换回面板按钮
	{
		c_rect mb = L.modeBtn;
		bool mHover = mb.contains(c.mouseX, c.mouseY);
		drawRoundRectGradient(mb, P(s, 10),
			fade(mHover ? CG_ARGB(36, 255, 255, 255) : CG_ARGB(20, 255, 255, 255), ease),
			fade(CG_ARGB(10, 255, 255, 255), ease), true);
		strokeRoundRect(mb, P(s, 10), 1.0f,
			fade(mHover ? rgbaScaleAlpha(accent, 0.55f) : CG_ARGB(30, 255, 255, 255), ease));
		unsigned int ic = fade(mHover ? CG_RGB(255, 255, 255) : kSub, ease);
		int iw = P(s, 13), ih = P(s, 11);
		c_rect panelIcon(mb.l + (mb.width() - iw) / 2, mb.t + (mb.height() - ih) / 2, iw, ih);
		strokeRoundRect(panelIcon, P(s, 3), 1.0f, ic);
		fillRect(c_rect(panelIcon.l + P(s, 3), panelIcon.t + 1, 1, panelIcon.height() - 2), ic);
		addHit(GuiContext::Hit::ToggleGuiMode, mb);
	}

	// 关闭按钮
	{
		c_rect close = L.closeBtn;
		bool closeHover = close.contains(c.mouseX, c.mouseY);
		drawRoundRectGradient(close, P(s, 10),
			fade(closeHover ? CG_ARGB(230, 235, 80, 105) : CG_ARGB(30, 255, 255, 255), ease),
			fade(closeHover ? CG_ARGB(222, 170, 40, 66) : CG_ARGB(16, 255, 255, 255), ease), true);
		strokeRoundRect(close, P(s, 10), 1.0f,
			fade(closeHover ? CG_ARGB(70, 255, 255, 255) : CG_ARGB(38, 255, 255, 255), ease));
		unsigned int xCol = fade(closeHover ? CG_RGB(255, 255, 255) : kSub, ease);
		drawLine((float)(close.l + P(s, 11)), (float)(close.t + P(s, 11)),
			(float)(close.r - P(s, 11)), (float)(close.b - P(s, 11)), xCol, 1.5f);
		drawLine((float)(close.r - P(s, 11)), (float)(close.t + P(s, 11)),
			(float)(close.l + P(s, 11)), (float)(close.b - P(s, 11)), xCol, 1.5f);
		addHit(GuiContext::Hit::CloseGui, close);
	}
}

void renderClickGuiColumns() {
	GuiContext& c = ctx();
	ColumnsLayout L = computeColumnsLayout();
	float ease = L.openEase;
	if (!L.valid || ease <= 0.001f) return;
	float s = L.s;
	c_rect savedClip = c.clipRect;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);

	ThemeColor tc = getTheme(Theme::Purple, 255);
	tc.text = fade(tc.text, ease);
	tc.sub = fade(tc.sub, ease);
	unsigned int accent = tc.accent;
	unsigned int accent2 = rgbaLerp(accent, CG_RGB(80, 170, 255), 0.42f);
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
	unionRect(c.contentRect, inflateRect(L.topBar, P(s, 14)));

	if (L.columns.empty()) {
		bool onlyActive = (c.moduleFilter == 1);
		std::string title = onlyActive
			? (baseActive == 0 ? "暂无启用的模块" : "没有找到匹配的已启用模块")
			: (query.empty() ? "暂无模块" : "没有找到匹配的模块");
		std::string sub = onlyActive ? "先启用一个模块，或切换回「全部」"
			: (query.empty() ? "通过 Registry::add 添加功能模块" : "换个关键词试试，或按 ESC 清除搜索");
		int cw = P(s, 330), ch = P(s, 104);
		c_rect card((c.w - cw) / 2, L.topBar.b + 1 + P(s, 52), cw, ch);
		drawSoftShadow(card, P(s, 18), P(s, 18), fade(CG_ARGB(130, 0, 0, 0), ease));
		drawRoundRectGradient(card, P(s, 18), CG_ARGB(246, 27, 29, 42), CG_ARGB(242, 14, 15, 23), true);
		strokeRoundRect(card, P(s, 18), 1.0f, rgbaScaleAlpha(accent, 0.30f));
		int orb = P(s, 38);
		c_rect orbRc(card.l + P(s, 20), card.t + (ch - orb) / 2, orb, orb);
		drawRoundRect(orbRc, P(s, 12), rgbaScaleAlpha(accent, 0.13f));
		strokeRoundRect(orbRc, P(s, 12), 1.0f, rgbaScaleAlpha(accent, 0.28f));
		drawSearchGlyph(orbRc.l + orb / 2, orbRc.t + orb / 2, P(s, 6), accent, ease * 0.9f);
		drawText(c_rect(orbRc.r + P(s, 14), card.t + P(s, 24), cw - orb - P(s, 52), P(s, 24)),
			title, fade(kText, ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(9, P(s, 12)), 600);
		drawText(c_rect(orbRc.r + P(s, 14), card.t + P(s, 50), cw - orb - P(s, 52), P(s, 22)),
			sub, fade(kSub, ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 9)));
		unionRect(c.contentRect, inflateRect(card, P(s, 14)));
		c.clipRect = savedClip;
		return;
	}

	// 每条竖栏
	int colRad = P(s, 18);
	for (const auto& col : L.columns) {
		if (col.rect.r < 0 || col.rect.l > c.w || col.rect.b < 0 || col.rect.t > c.h) continue;
		unsigned int catCol = accentForCategory((size_t)col.catIndex);
		drawSoftShadow(col.rect, colRad, P(s, 18), fade(CG_ARGB(150, 0, 0, 0), ease));
		if (bgActive) {
			int topA = (int)(40.0f + 150.0f * glass + 0.5f);
			int botA = (int)(20.0f + 130.0f * glass + 0.5f);
			drawRoundRectGradient(col.rect, colRad, fade(CG_ARGB(topA, 6, 7, 12), ease),
				fade(CG_ARGB(botA, 5, 6, 10), ease), true);
		} else {
			drawRoundRectGradient(col.rect, colRad, fade(CG_ARGB(248, 28, 30, 44), ease),
				fade(CG_ARGB(242, 14, 15, 23), ease), true);
		}
		// 分类色雾
		drawRoundRectGradient(col.rect, colRad, fade(rgbaScaleAlpha(catCol, 0.13f), ease),
			withAlpha(catCol, 0), true);
		strokeRoundRect(col.rect, colRad, 1.0f, fade(rgbaLerp(CG_ARGB(70, 255, 255, 255), accent, 0.25f), ease));
		fillRect(c_rect(col.rect.l + colRad, col.rect.t + 1,
			std::max(0, col.rect.width() - colRad * 2), 1), fade(CG_ARGB(32, 255, 255, 255), ease));

		// 表头
		c_rect hd = col.header;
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
			fade(kText, ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(10, P(s, 14)), 700);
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
		drawRoundRect(countRc, P(s, 6), fade(CG_ARGB(18, 255, 255, 255), ease));
		drawText(countRc, cb, fade(colActive > 0 ? kText : kFaint, ease),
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
		// 列内滚动渐隐
		if (col.totalH > viewH) {
			int fadeH = P(s, 12);
			if (col.scrollY > 0) {
				drawRoundRectGradient(c_rect(col.viewport.l, col.viewport.t, col.viewport.width(), fadeH), 0,
					fade(CG_ARGB(105, 5, 6, 10), ease), CG_ARGB(0, 5, 6, 10), true);
			}
			if (col.scrollY + viewH < col.totalH) {
				drawRoundRectGradient(c_rect(col.viewport.l, col.viewport.b - fadeH + 1,
					col.viewport.width(), fadeH), 0, CG_ARGB(0, 5, 6, 10),
					fade(CG_ARGB(105, 5, 6, 10), ease), true);
			}
		}
		c.clipRect = savedClip;

		// 列滚动条
		if (col.totalH > viewH && viewH > 0) {
			int barW = std::max(3, P(s, 4));
			int barH = std::max(P(s, 22), viewH * viewH / col.totalH);
			int barPos = (viewH - barH) * col.scrollY / std::max(1, col.totalH - viewH);
			c_rect bar(col.rect.r - P(s, 7), col.viewport.t + barPos, barW, barH);
			drawRoundRectGradient(bar, barW / 2, fade(accent, ease * 0.9f), fade(accent2, ease * 0.9f), true);
			addHit(GuiContext::Hit::ColumnScrollBar, bar, nullptr, nullptr, col.catIndex);
		}
		unionRect(c.contentRect, inflateRect(col.rect, P(s, 20)));
	}
	c.clipRect = savedClip;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);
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
		unionRect(c.contentRect, inflateRect(t.rect, 10));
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

	ThemeColor tc = getTheme(Theme::Purple, 255);
	tc.text = fade(tc.text, ease);
	tc.sub = fade(tc.sub, ease);
	unsigned int accent = tc.accent;
	unsigned int accent2 = rgbaLerp(accent, CG_RGB(80, 170, 255), 0.42f);
	float glass = std::clamp(c.appearance.glassOpacity, 0.0f, 1.0f);

	// 面板投影与底色（阴影必须在设置内容裁剪之前）
	drawSoftShadow(panel, (int)L.radius, P(s, 28), fade(CG_ARGB(175, 0, 0, 0), ease));
	if (backgroundShaderActive()) {
		// 深色玻璃遮罩：让极光作为“底层光”透出，同时保证文字对比度
		int topA = (int)(40.0f + 160.0f * glass + 0.5f);
		int botA = (int)(20.0f + 140.0f * glass + 0.5f);
		drawRoundRectGradient(panel, (int)L.radius,
			fade(CG_ARGB(topA, 6, 7, 12), ease), fade(CG_ARGB(botA, 5, 6, 10), ease), true);
	} else {
		drawRoundRectGradient(panel, (int)L.radius,
			fade(CG_ARGB(250, 28, 30, 44), ease), fade(CG_ARGB(246, 15, 16, 24), ease), true);
	}
	// 侧栏压暗（横向渐变，避免方形边角破坏圆角面板）
	if (L.sidebar.width() > 8) {
		int sideA = (int)(60.0f + 170.0f * glass + 0.5f);
		drawRoundRectGradient(panel, (int)L.radius,
			fade(CG_ARGB(sideA, 6, 7, 11), ease), CG_ARGB(0, 6, 7, 11), false);
		fillRect(c_rect(L.sidebar.r, panel.t + P(s, 16), 1, panel.height() - P(s, 32)),
			fade(CG_ARGB(26, 255, 255, 255), ease));
	}
	strokeRoundRect(panel, (int)L.radius, 1.0f,
		fade(rgbaLerp(CG_ARGB(70, 255, 255, 255), tc.accent, 0.28f), ease));
	fillRect(c_rect(panel.l + (int)L.radius, panel.t + 1,
		panel.width() - (int)L.radius * 2, 1), fade(CG_ARGB(30, 255, 255, 255), ease));

	// 顶部拖动把手
	{
		c_rect handle(panel.l + panel.width() / 2 - P(s, 20), panel.t + P(s, 6), P(s, 40), P(s, 4));
		drawRoundRect(handle, P(s, 2), fade(CG_ARGB(34, 255, 255, 255), ease));
		addHit(GuiContext::Hit::DragPanel,
			c_rect(handle.l - P(s, 16), panel.t + 1, handle.width() + P(s, 32), P(s, 18)));
	}

	// ======================= 侧栏：品牌 =======================
	{
		c.clipRect = L.sidebar;
		c_rect brand = L.brand;
		int logo = P(s, 40);
		c_rect logoRc(brand.l, brand.t + (brand.height() - logo) / 2, logo, logo);
		drawRoundRectGradient(logoRc, P(s, 13),
			fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.16f), ease),
			fade(accent2, ease), true);
		strokeRoundRect(logoRc, P(s, 13), 1.0f, fade(CG_ARGB(70, 255, 255, 255), ease));
		drawText(logoRc, "C", fade(CG_RGB(255, 255, 255), ease),
			ALIGN_HCENTER | ALIGN_VCENTER, P(s, 20), 700);

		int nameX = logoRc.r + P(s, 11);
		int nameY = logoRc.t + P(s, 2);
		drawText(c_rect(nameX, nameY, brand.r - nameX, P(s, 20)), "CClickGUI",
			fade(kText, ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(9, P(s, 14.5f)), 700);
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
			"v" CGUI_VERSION_STRING " · GPU INTERFACE", fade(kFaint, ease),
			ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 600);
		addHit(GuiContext::Hit::DragPanel, brand);
	}

	// ======================= 侧栏：分类导航 =======================
	{
		auto cats = Registry::instance().categories();
		int totalCat = (int)cats.size();
		drawText(c_rect(L.navX, L.navTop - P(s, 24), L.navW, P(s, 14)), "CATEGORIES",
			fade(rgbaScaleAlpha(kText, 0.55f), ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 700);
		char totalBuf[8]; std::snprintf(totalBuf, sizeof(totalBuf), "%02d", totalCat);
		drawText(c_rect(L.navX, L.navTop - P(s, 24), L.navW, P(s, 14)), totalBuf,
			fade(kFaint, ease), ALIGN_RIGHT | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 600);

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
			drawRoundRect(inflateRect(glider, P(s, 3)), P(s, 15),
				fade(rgbaScaleAlpha(tc.accent, 0.13f), ease));
			drawRoundRectGradient(glider, P(s, 13),
				fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.10f), ease),
				fade(accent2, ease), true);
			strokeRoundRect(glider, P(s, 13), 1.0f, fade(CG_ARGB(54, 255, 255, 255), ease));
			fillRect(c_rect(glider.l + P(s, 10), glider.t + 1,
				glider.width() - P(s, 20), 1), fade(CG_ARGB(52, 255, 255, 255), ease));
		}

		for (int i = 0; i < totalCat; ++i) {
			int iy = L.navTop - c.catScrollY + i * stride;
			c_rect item(L.navX, iy, L.navW, L.navItemH);
			if (item.b < L.navClip.t || item.t > L.navClip.b) continue;
			bool selected = (i == c.selCat);
			bool hover = item.contains(c.mouseX, c.mouseY) && L.navClip.contains(c.mouseX, c.mouseY);
			if (!selected && hover) drawRoundRect(item, P(s, 13), CG_ARGB(16, 255, 255, 255));

			int idxX = item.l + P(s, 13);
			drawText(c_rect(idxX, item.t, P(s, 18), item.height()),
				(i + 1 < 10 ? "0" : "") + std::to_string(i + 1),
				fade(selected ? CG_RGB(255, 255, 255) : kFaint, ease * (selected ? 0.9f : 0.75f)),
				ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 8)), 600);

			int dot = P(s, 6);
			c_rect dotRc(item.l + P(s, 35), item.t + (item.height() - dot) / 2, dot, dot);
			unsigned int dotCol = selected ? CG_RGB(255, 255, 255) : accentForCategory((size_t)i);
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
				fade(selected ? CG_RGB(255, 255, 255) : kSub, ease),
				ALIGN_LEFT | ALIGN_VCENTER, std::max(8, P(s, 12.5f)), selected ? 600 : 400);
			drawRoundRect(countRc, P(s, 5),
				fade(selected ? CG_ARGB(60, 255, 255, 255) : CG_ARGB(22, 255, 255, 255), ease));
			char cb[8];
			int itemCount = 0;
			for (auto* feat : Registry::instance().allFeatures())
				if (feat && feat->visibleInClickGui && feat->category == cats[i]) ++itemCount;
			std::snprintf(cb, sizeof(cb), "%02d", itemCount);
			drawText(countRc, cb, fade(selected ? CG_RGB(255, 255, 255) : kFaint, ease),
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

	// ======================= 侧栏：底部状态 =======================
	{
		c_rect foot(L.navX, panel.b - P(s, 18) - P(s, 58), L.navW, P(s, 58));
		drawRoundRectGradient(foot, P(s, 14),
			fade(CG_ARGB(22, 255, 255, 255), ease), fade(CG_ARGB(10, 255, 255, 255), ease), true);
		strokeRoundRect(foot, P(s, 14), 1.0f, fade(CG_ARGB(28, 255, 255, 255), ease));
		int dot = P(s, 6);
		c_rect dotRc(foot.l + P(s, 13), foot.t + P(s, 15), dot, dot);
		drawRoundRect(inflateRect(dotRc, P(s, 2)), (dot + P(s, 4)) / 2, fade(rgbaScaleAlpha(kGreen, 0.18f), ease));
		drawRoundRect(dotRc, dot / 2, fade(kGreen, ease));
		drawText(c_rect(dotRc.r + P(s, 8), foot.t + P(s, 7), foot.width() - P(s, 30), P(s, 18)),
			"D3D11 · 硬件加速", fade(kSub, ease), ALIGN_LEFT | ALIGN_VCENTER,
			std::max(6, P(s, 8.5f)), 500);
		drawText(c_rect(foot.l + P(s, 13), foot.t + P(s, 27), foot.width() / 2, P(s, 18)),
			"呼出面板", fade(kFaint, ease), ALIGN_LEFT | ALIGN_VCENTER,
			std::max(6, P(s, 8.5f)));
		std::string hk = "Alt+C";
		if (Setting* hs = GetGuiFeature().findSetting("ShortcutText")) hk = hs->asString();
		std::string pretty = prettyShortcut(hk);
		int kw = std::max(P(s, 46), (int)pretty.size() * P(s, 6) + P(s, 14));
		kw = std::max(P(s, 36), std::min(kw, foot.width() - P(s, 80)));
		c_rect key(foot.r - P(s, 12) - kw + 1, foot.t + P(s, 29), kw, P(s, 20));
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
			eyebrow, fade(rgbaLerp(accent, CG_RGB(255, 255, 255), 0.18f), ease),
			ALIGN_LEFT | ALIGN_VCENTER, std::max(6, P(s, 8.5f)), 700);

		std::string title = query.empty() ? catName : "搜索结果";
		drawText(c_rect(copyX, panel.t + P(s, 44), copyW, P(s, 34)),
			title, fade(kText, ease), ALIGN_LEFT | ALIGN_VCENTER, std::max(12, P(s, 27)), 700);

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
			subBuf, fade(rgbaLerp(kSub, kText, 0.45f), ease),
			ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 9.5f)));

		// 搜索胶囊
		c_rect sb = L.searchBox;
		c.searchBoxRect = sb;
		bool focus = c.searchActive;
		bool hover = sb.contains(c.mouseX, c.mouseY) || focus;
		drawRoundRectGradient(sb, P(s, 11),
			fade(hover ? CG_ARGB(236, 24, 27, 40) : CG_ARGB(222, 16, 18, 28), ease),
			fade(CG_ARGB(226, 10, 11, 18), ease), true);
		strokeRoundRect(sb, P(s, 11), 1.0f,
			fade(focus ? rgbaScaleAlpha(tc.accent, 0.65f) : CG_ARGB(34, 255, 255, 255), ease));
		if (focus) {
			strokeRoundRect(inflateRect(sb, 2), P(s, 13), 1.0f, fade(rgbaScaleAlpha(tc.accent, 0.20f), ease));
		}
		drawSearchGlyph(sb.l + P(s, 15), sb.t + sb.height() / 2, P(s, 5), kSub, ease * 0.9f);
		bool hasClear = !query.empty();
		int clearW = hasClear ? P(s, 22) : 0;
		c_rect textRect(sb.l + P(s, 26), sb.t, sb.width() - P(s, 26) - P(s, 10) - clearW, sb.height());
		drawText(textRect, query.empty() ? "搜索模块..." : query,
			fade(query.empty() ? kFaint : kText, ease),
			ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 10)));
		if (focus && c.cursorVisible) {
			int tw = 0;
			for (unsigned char ch : query) tw += (ch < 0x80) ? P(s, 5) : P(s, 10);
			int caretX = sb.l + P(s, 27) + tw;
			caretX = std::min(caretX, sb.r - P(s, 14) - clearW);
			drawRect(c_rect(caretX, sb.t + P(s, 10), std::max(1, P(s, 1.5f)), sb.height() - P(s, 20)),
				fade(kText, ease), 1);
		}
		addHit(GuiContext::Hit::SearchBoxClick, sb);
		if (hasClear) {
			int cs = P(s, 16);
			c_rect clear(sb.r - P(s, 10) - cs / 2 - cs / 2, sb.t + (sb.height() - cs) / 2, cs, cs);
			drawRoundRect(clear, cs / 2, fade(CG_ARGB(20, 255, 255, 255), ease));
			drawLine((float)(clear.l + P(s, 5)), (float)(clear.t + P(s, 5)),
				(float)(clear.r - P(s, 5)), (float)(clear.b - P(s, 5)), fade(kSub, ease), 1.2f);
			drawLine((float)(clear.r - P(s, 5)), (float)(clear.t + P(s, 5)),
				(float)(clear.l + P(s, 5)), (float)(clear.b - P(s, 5)), fade(kSub, ease), 1.2f);
			addHit(GuiContext::Hit::ClearSearch, clear);
		}

		// 布局切换按钮：面板 → 竖条多列
		{
			c_rect mb = L.modeBtn;
			bool mHover = mb.contains(c.mouseX, c.mouseY);
			drawRoundRectGradient(mb, P(s, 11),
				fade(mHover ? CG_ARGB(36, 255, 255, 255) : CG_ARGB(20, 255, 255, 255), ease),
				fade(CG_ARGB(10, 255, 255, 255), ease), true);
			strokeRoundRect(mb, P(s, 11), 1.0f,
				fade(mHover ? rgbaScaleAlpha(tc.accent, 0.55f) : CG_ARGB(30, 255, 255, 255), ease));
			unsigned int ic = fade(mHover ? CG_RGB(255, 255, 255) : kSub, ease);
			int bw = P(s, 5), bh = P(s, 14);
			int gap = P(s, 3);
			int icx = mb.l + (mb.width() - bw * 2 - gap) / 2;
			int icy = mb.t + (mb.height() - bh) / 2;
			drawRoundRect(c_rect(icx, icy, bw, bh), P(s, 2), ic);
			drawRoundRect(c_rect(icx + bw + gap, icy, bw, bh), P(s, 2), ic);
			addHit(GuiContext::Hit::ToggleGuiMode, mb);
		}

		// 关闭按钮
		c_rect close = L.closeBtn;
		bool closeHover = close.contains(c.mouseX, c.mouseY);
		drawRoundRectGradient(close, P(s, 11),
			fade(closeHover ? CG_ARGB(230, 235, 80, 105) : CG_ARGB(30, 255, 255, 255), ease),
			fade(closeHover ? CG_ARGB(222, 170, 40, 66) : CG_ARGB(16, 255, 255, 255), ease), true);
		strokeRoundRect(close, P(s, 11), 1.0f,
			fade(closeHover ? CG_ARGB(70, 255, 255, 255) : CG_ARGB(38, 255, 255, 255), ease));
		unsigned int xCol = fade(closeHover ? CG_RGB(255, 255, 255) : kSub, ease);
		drawLine((float)(close.l + P(s, 12)), (float)(close.t + P(s, 12)),
			(float)(close.r - P(s, 12)), (float)(close.b - P(s, 12)), xCol, 1.5f);
		drawLine((float)(close.r - P(s, 12)), (float)(close.t + P(s, 12)),
			(float)(close.l + P(s, 12)), (float)(close.b - P(s, 12)), xCol, 1.5f);
		addHit(GuiContext::Hit::CloseGui, close);

		// 标题区域可拖动（不与搜索/关闭冲突）
		addHit(GuiContext::Hit::DragPanel,
			c_rect(L.main.l, panel.t, std::max(P(s, 40), sb.l - L.main.l - P(s, 12)), P(s, 108)));

		fillRect(c_rect(L.main.l + P(s, 2), panel.t + P(s, 108), L.main.width() - P(s, 4), 1),
			fade(CG_ARGB(28, 255, 255, 255), ease));

		// 列表标题行 + 全部 / 已启用筛选
		int headY = panel.t + P(s, 112);
		int dot = P(s, 5);
		c_rect dotRc(L.main.l + P(s, 26), headY + P(s, 9), dot, dot);
		drawRoundRect(dotRc, dot / 2, fade(tc.accent, ease));
		drawText(c_rect(dotRc.r + P(s, 7), headY + P(s, 4), P(s, 120), P(s, 14)), "MODULES",
			fade(rgbaScaleAlpha(kText, 0.72f), ease), ALIGN_LEFT | ALIGN_VCENTER,
			std::max(6, P(s, 7.5f)), 700);

		int chipW = P(s, 62), chipGap = P(s, 3), chipPad = P(s, 3);
		int chipsX = L.main.l + P(s, 98);
		c_rect chipsBar(chipsX, headY, chipW * 2 + chipGap + chipPad * 2, P(s, 23));
		drawRoundRect(chipsBar, P(s, 9), CG_ARGB(54, 0, 0, 0));
		strokeRoundRect(chipsBar, P(s, 9), 1.0f, CG_ARGB(16, 255, 255, 255));
		float ft = easeInOutCubic(c.filterAnim);
		float fpos = (float)c.prevFilter + (float)(c.moduleFilter - c.prevFilter) * ft;
		int glideX = chipsBar.l + chipPad + (int)(fpos * (float)(chipW + chipGap) + 0.5f);
		c_rect glide(glideX, chipsBar.t + chipPad, chipW, chipsBar.height() - chipPad * 2);
		drawRoundRectGradient(glide, P(s, 7),
			fade(rgbaScaleAlpha(tc.accent, 0.32f), ease),
			fade(rgbaScaleAlpha(accent2, 0.26f), ease), true);
		strokeRoundRect(glide, P(s, 7), 1.0f, fade(rgbaScaleAlpha(tc.accent, 0.28f), ease));
		for (int i = 0; i < 2; ++i) {
			c_rect chipRc(chipsBar.l + chipPad + i * (chipW + chipGap),
				chipsBar.t + chipPad, chipW, chipsBar.height() - chipPad * 2);
			bool selected = (i == c.moduleFilter);
			bool chipHover = chipRc.contains(c.mouseX, c.mouseY);
			if (!selected && chipHover)
				drawRoundRect(chipRc, P(s, 7), CG_ARGB(14, 255, 255, 255));
			std::string label = (i == 0 ? "全部 " : "已启用 ") +
				std::to_string(i == 0 ? baseCount : baseActive);
			drawText(chipRc, label, fade(selected ? CG_RGB(255, 255, 255) : kSub, ease),
				ALIGN_HCENTER | ALIGN_VCENTER, std::max(7, P(s, 8.5f)), selected ? 600 : 500);
			addHit(GuiContext::Hit::FilterModules, chipRc, nullptr, nullptr, i);
		}

		char metaBuf[64];
		std::snprintf(metaBuf, sizeof(metaBuf), "%d MODULES · %d ACTIVE", listCount, activeCount);
		drawText(c_rect(L.main.l + P(s, 26), headY + P(s, 4), L.main.width() - P(s, 52), P(s, 14)), metaBuf,
			fade(rgbaScaleAlpha(kText, 0.62f), ease), ALIGN_RIGHT | ALIGN_VCENTER,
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

		// 列表上下滚动渐隐（现代滚动边缘）
		if (totalH > 0) {
			int fadeH = P(s, 14);
			if (c.scrollY > 0) {
				drawRoundRectGradient(c_rect(L.listClip.l, L.listClip.t, L.listClip.width(), fadeH), 0,
					fade(CG_ARGB(115, 5, 6, 10), ease), CG_ARGB(0, 5, 6, 10), true);
			}
			if (c.scrollY + clipH < totalH) {
				drawRoundRectGradient(c_rect(L.listClip.l, L.listClip.b - fadeH + 1,
					L.listClip.width(), fadeH), 0,
					CG_ARGB(0, 5, 6, 10), fade(CG_ARGB(115, 5, 6, 10), ease), true);
			}
		}

		// 滚动条
		if (totalH > clipH) {
			int barW = std::max(3, P(s, 5));
			int barH = std::max(P(s, 26), clipH * clipH / totalH);
			int barPos = (clipH - barH) * c.scrollY / (totalH - clipH);
			c_rect bar(L.listX + L.listW + P(s, 4), L.listClip.t + barPos, barW, barH);
			drawRoundRectGradient(bar, barW / 2,
				fade(tc.accent, ease * 0.9f), fade(accent2, ease * 0.9f), true);
			addHit(GuiContext::Hit::ScrollBar, bar);
		}

		// ======================= 底部状态栏 =======================
		c.clipRect = L.main;
		fillRect(c_rect(L.main.l + P(s, 2), L.footerY, L.main.width() - P(s, 4), 1),
			fade(CG_ARGB(24, 255, 255, 255), ease));
		int engineW = P(s, 118);
		std::string hint = c.hoveredDesc;
		if (hint.empty()) {
			if (!query.empty()) hint = "输入关键词筛选 · ESC 退出搜索";
			else hint = "左键点击模块开关 · 点击右侧箭头展开设置";
		}
		drawText(c_rect(L.main.l + P(s, 26), L.footerY + 1,
			std::max(P(s, 80), L.main.width() - P(s, 52) - engineW), L.panel.b - L.footerY - 1),
			hint, fade(rgbaScaleAlpha(kText, 0.52f), ease), ALIGN_LEFT | ALIGN_VCENTER,
			std::max(6, P(s, 8.5f)));
		drawText(c_rect(L.main.r - P(s, 26) - engineW, L.footerY + 1, engineW,
			L.panel.b - L.footerY - 1), std::string("NOVA ENGINE · v") + CGUI_VERSION_STRING,
			fade(CG_ARGB(64, 255, 255, 255), ease), ALIGN_RIGHT | ALIGN_VCENTER,
			std::max(5, P(s, 6.5f)), 700);
	}

	unionRect(c.contentRect, inflateRect(panel, P(s, 30)));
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
	int panelW = trigger.width() + P(s, 8);
	int panelH = (int)st->options.size() * optH + pad * 2;
	int px = trigger.l - P(s, 4);
	int py = trigger.b + P(s, 3);
	if (py + panelH > c.h - P(s, 10)) py = trigger.t - panelH - P(s, 3);
	py = std::max(P(s, 10), std::min(c.h - panelH - P(s, 10), py));
	px = std::max(P(s, 10), std::min(c.w - panelW - P(s, 10), px));

	c_rect savedClip = c.clipRect;
	c.clipRect.set(0, 0, c.w - 1, c.h - 1);

	ThemeColor tc = getTheme(Theme::Purple, c.style.guiAlpha);
	c_rect panelRect(px, py, panelW, panelH);
	drawSoftShadow(panelRect, P(s, 10), P(s, 12), CG_ARGB(110, 0, 0, 0));
	drawRoundRectGradient(panelRect, P(s, 11),
		CG_ARGB(250, 30, 32, 45), CG_ARGB(248, 17, 18, 26), true);
	strokeRoundRect(panelRect, P(s, 11), 1.0f, rgbaScaleAlpha(tc.accent, 0.35f));
	unionRect(c.contentRect, inflateRect(panelRect, 10));

	int selIdx = st->selectIndex();
	for (int i = 0; i < (int)st->options.size(); ++i) {
		int oy = py + pad + i * optH;
		c_rect optRect(px + pad, oy, panelW - pad * 2, optH - P(s, 2));
		bool hovered = optRect.contains(c.mouseX, c.mouseY);
		bool selected = (i == selIdx);
		if (selected) {
			drawRoundRectGradient(optRect, P(s, 7),
				rgbaLerp(tc.accent, CG_RGB(255, 255, 255), 0.16f), tc.accent, true);
		} else if (hovered) {
			drawRoundRect(optRect, P(s, 7), CG_ARGB(18, 255, 255, 255));
		}
		drawText(c_rect(optRect.l + P(s, 9), optRect.t, optRect.width() - P(s, 14), optRect.height()),
			st->options[i], selected ? CG_RGB(255, 255, 255) : kText,
			ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 9.5f)), selected ? 600 : 400);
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
	drawSoftShadow(panel, P(s, 18), P(s, 24), CG_ARGB(130, 0, 0, 0));
	drawRoundRectGradient(panel, P(s, 18),
		CG_ARGB(250, 32, 33, 47), CG_ARGB(248, 15, 16, 23), true);
	strokeRoundRect(panel, P(s, 18), 1.0f, rgbaScaleAlpha(tc.accent, 0.34f));
	addHit(GuiContext::Hit::NoopHit, panel);

	// 键帽图标
	int icon = P(s, 42);
	c_rect iconRc(px + P(s, 24), py + P(s, 24), icon, icon);
	drawRoundRectGradient(iconRc, P(s, 12),
		rgbaScaleAlpha(tc.accent, 0.26f), rgbaScaleAlpha(tc.accent, 0.10f), true);
	strokeRoundRect(iconRc, P(s, 12), 1.0f, rgbaScaleAlpha(tc.accent, 0.35f));
	drawText(iconRc, "KEY", tc.accent, ALIGN_HCENTER | ALIGN_VCENTER, std::max(6, P(s, 7.5f)), 700);

	drawText(c_rect(iconRc.r + P(s, 14), py + P(s, 22), pw - (iconRc.r - px) - P(s, 38), P(s, 26)),
		"绑定快捷键", kText, ALIGN_LEFT | ALIGN_VCENTER, std::max(10, P(s, 17)), 700);
	drawText(c_rect(iconRc.r + P(s, 14), py + P(s, 49), pw - (iconRc.r - px) - P(s, 38), P(s, 16)),
		c.hotkeyCapture.target->name, rgbaScaleAlpha(tc.accent, 0.92f),
		ALIGN_LEFT | ALIGN_VCENTER, std::max(7, P(s, 9.5f)), 600);

	drawText(c_rect(px + P(s, 24), py + P(s, 84), pw - P(s, 48), P(s, 18)),
		"按下组合键开始捕获 · ESC 取消", kSub, ALIGN_LEFT | ALIGN_VCENTER,
		std::max(7, P(s, 8.8f)));

	std::string cur = "无";
	if (Setting* st = c.hotkeyCapture.target->findSetting("ShortcutText")) cur = st->asString();
	int keyW = std::min(pw - P(s, 48), std::max(P(s, 150), (int)cur.size() * P(s, 10) + P(s, 60)));
	c_rect keyBox(px + (pw - keyW) / 2, py + P(s, 110), keyW, P(s, 48));
	drawRoundRectGradient(keyBox, P(s, 11),
		CG_ARGB(13, 255, 255, 255), CG_ARGB(5, 255, 255, 255), true);
	strokeRoundRect(keyBox, P(s, 11), 1.0f, rgbaScaleAlpha(tc.accent, 0.28f));
	drawText(keyBox, cur.empty() ? "无" : cur, kText,
		ALIGN_HCENTER | ALIGN_VCENTER, std::max(10, P(s, 16)), 700);

	int bw = P(s, 92), bh = P(s, 32);
	c_rect cancelBtn(px + pw - bw - P(s, 24), py + ph - bh - P(s, 20), bw, bh);
	bool hover = cancelBtn.contains(c.mouseX, c.mouseY);
	drawRoundRectGradient(cancelBtn, P(s, 9),
		hover ? CG_ARGB(235, 220, 70, 100) : CG_ARGB(235, 82, 48, 64),
		hover ? CG_ARGB(235, 180, 45, 78) : CG_ARGB(235, 58, 32, 46), true);
	strokeRoundRect(cancelBtn, P(s, 9), 1.0f, CG_ARGB(70, 255, 255, 255));
	drawText(cancelBtn, "取消", CG_RGB(255, 255, 255), ALIGN_HCENTER | ALIGN_VCENTER,
		std::max(8, P(s, 10.5f)), 600);
	addHit(GuiContext::Hit::CancelHotkeyCapture, cancelBtn);

	unionRect(c.contentRect, inflateRect(panel, P(s, 20)));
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
	anim::updateAnims();
	anim::updateToasts();
	c.hits.clear();
	c.contentRect.set(0, 0, 0, 0);

	bool shouldDrawGui = c.guiAnim > 0.005f;
	if (shouldDrawGui) renderClickGui();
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

	// 顶栏
	int barH = P(s, 46), barY = P(s, 26);
	int barW = std::min(c.w - P(s, 80), P(s, 660));
	if (barW < P(s, 360)) barW = std::max(P(s, 240), c.w - P(s, 40));
	int barX = (c.w - barW) / 2;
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

	int topY = L.topBar.b + 1 + P(s, 14);
	int colW = P(s, 236), gap = P(s, 12);
	int availW = std::max(P(s, 300), c.w - P(s, 64));
	int n = (int)vis.size();
	if (n * colW + (n - 1) * gap > availW)
		colW = std::max(P(s, 150), (availW - (n - 1) * gap) / n);
	int totalW = n * colW + (n - 1) * gap;
	int startX = (c.w - totalW) / 2;
	int maxColH = c.h - topY - P(s, 36);
	maxColH = std::min(maxColH, P(s, 720));
	if (maxColH < P(s, 200)) maxColH = P(s, 200);
	int headerH = P(s, 48);

	int x = startX;
	for (int ci : vis) {
		int contentH = render::measureColumnContent(cats[ci], colW, s, query);
		int wanted = headerH + contentH + P(s, 10);
		int h = std::min(std::max(wanted, headerH + P(s, 36)), maxColH);
		ColumnLayout col;
		col.catIndex = ci;
		col.rect.set(x, topY, colW, h);
		col.header.set(x, topY, colW, headerH);
		int viewY = topY + headerH;
		int viewH = std::max(P(s, 20), h - headerH - P(s, 6));
		col.viewport.set(x + P(s, 8), viewY, colW - P(s, 16), viewH);
		col.totalH = contentH;
		col.maxScroll = std::max(0, contentH - viewH);
		col.scrollY = std::clamp(c.colScrollY[ci], 0, col.maxScroll);
		c.colScrollY[ci] = col.scrollY;
		L.columns.push_back(col);
		x += colW + gap;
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
