// CClickGUI 核心：Registry / Feature 生命周期 / GUI 显隐控制 / 样式访问。

#include "Internal.h"
#include "Util.h"

namespace cgui {

std::string searchText;

Registry& Registry::instance() {
	static Registry r;
	return r;
}

Feature* GetFeature(const char* name) {
	if (!name) return nullptr;
	return Registry::instance().find(name);
}

Setting* GetSetting(const char* featName, const char* setName) {
	Feature* f = GetFeature(featName);
	return f ? f->findSetting(setName ? setName : "") : nullptr;
}

bool GetSettingBool(const char* featName, const char* setName, bool defValue) {
	Setting* s = GetSetting(featName, setName);
	return s ? s->asBool() : defValue;
}

int GetSettingInt(const char* featName, const char* setName, int defValue) {
	Setting* s = GetSetting(featName, setName);
	return s ? s->asInt() : defValue;
}

std::string GetSettingString(const char* featName, const char* setName, const std::string& defValue) {
	Setting* s = GetSetting(featName, setName);
	return s ? s->asString() : defValue;
}

void Feature::setEnabled(bool state) {
	if (enabled.load() == state) return;
	enabled.store(state);
	if (state) {
		disableCalled.store(false);
		startThread();
		if (onEnable) onEnable(*this);
	} else {
		stopThread();
		bool expected = false;
		if (disableCalled.compare_exchange_strong(expected, true) && onDisable) onDisable(*this);
		disableCalled.store(false);
	}
}

namespace detail {
	bool& initialized() { static bool init = false; return init; }
	GuiContext& ctx() { static GuiContext g; return g; }
}

void RegisterCoreFeatures() {
	static bool coreRegistered = false;
	if (!coreRegistered) {
		Feature& clickgui = GetGuiFeature();
		Registry::instance().add(&clickgui);
		coreRegistered = true;
		RefreshHotkeyForFeature(&clickgui);
	}
}

Feature& GetGuiFeature() {
	static Feature f("ClickGUI", "GUI", "半透明功能面板，默认 Alt+C 开关");
	static bool inited = false;
	if (!inited) {
		f.visibleInClickGui = true;
		f.onEnable = [](Feature&) { detail::ctx().guiVisible = true; };
		f.onDisable = [](Feature&) {
			auto& c = detail::ctx();
			c.guiVisible = false;
			c.selectDropdown.active = false;
			c.selectDropdown.feat = nullptr;
			c.selectDropdown.set = nullptr;
			detail::exitSearchMode();
			searchText.clear();
		};
		if (!f.findSetting("HotkeyVK")) {
			f.addSetting(Setting::Int("HotkeyVK", "虚拟键码", 'C', 0, 255, 1));
			f.addSetting(Setting::Bool("HotkeyAlt", "需要Alt", true));
			f.addSetting(Setting::Bool("HotkeyCtrl", "需要Ctrl", false));
			f.addSetting(Setting::Bool("HotkeyShift", "需要Shift", false));
			f.addSetting(Setting::String("ShortcutText", "显示文本", "Alt+C"));
		}
		inited = true;
	}
	return f;
}

void ToggleGui() { RegisterCoreFeatures(); GetGuiFeature().toggle(); }
void ShowGui(bool s) { RegisterCoreFeatures(); GetGuiFeature().setEnabled(s); }
bool IsGuiVisible() { return detail::ctx().guiVisible; }

void ApplyStyle(const UIStyle& style) { auto& c = detail::ctx(); std::lock_guard<std::recursive_mutex> lock(c.mtx); c.style = style; c.style.custom = true; }
UIStyle GetStyle() { return detail::ctx().style; }
void SetAppearanceOptions(const AppearanceOptions& o) {
	auto& c = detail::ctx();
	std::lock_guard<std::recursive_mutex> lock(c.mtx);
	c.appearance.glassOpacity = std::clamp(o.glassOpacity, 0.0f, 1.0f);
	c.appearance.backgroundSpeed = std::clamp(o.backgroundSpeed, 0.0f, 3.0f);
	c.appearance.backgroundBrightness = std::clamp(o.backgroundBrightness, 0.15f, 2.0f);
	c.appearance.mouseGlow = std::clamp(o.mouseGlow, 0.0f, 2.0f);
	c.appearance.backdropDim = std::clamp(o.backdropDim, 0.0f, 0.92f);
}
AppearanceOptions GetAppearanceOptions() { return detail::ctx().appearance; }
void SetGuiMode(GuiMode mode) {
	auto& c = detail::ctx();
	std::lock_guard<std::recursive_mutex> lock(c.mtx);
	if (c.guiMode == mode) return;
	c.guiMode = mode;
	c.scrollY = 0;
	c.selectDropdown.active = false;
	c.selectDropdown.feat = nullptr;
	c.selectDropdown.set = nullptr;
}
GuiMode GetGuiMode() { return detail::ctx().guiMode; }

// ============================================================================
// 60 套皮肤 / 配色预设：6 种显示模式（风格家族） × 10 套配色
// ============================================================================
namespace {

struct SkinColorway { const char* name; unsigned int accent, accent2; };
struct SkinFamily {
	const char* name;
	GuiStyleMode mode;
	unsigned int panel, surface, border, text;
	float radius;
	float panelMix, surfaceMix, borderMix;
	const char* fontName;
};
struct SkinPreset {
	std::string name;
	unsigned int accent, accent2, border, bg, text, panelTint, surfaceTint;
	float radiusScale;
	GuiStyleMode mode;
	const char* fontName;
	int colorway;
};

int g_currentColorway = 0;

unsigned int mixRgb(unsigned int a, unsigned int b, float t) {
	unsigned int r = (unsigned int)((float)CG_R(a) + ((float)CG_R(b) - (float)CG_R(a)) * t + 0.5f);
	unsigned int g = (unsigned int)((float)CG_G(a) + ((float)CG_G(b) - (float)CG_G(a)) * t + 0.5f);
	unsigned int bl = (unsigned int)((float)CG_B(a) + ((float)CG_B(b) - (float)CG_B(a)) * t + 0.5f);
	return CG_RGB(r, g, bl);
}
unsigned int scaleRgb(unsigned int c, float k) {
	return CG_RGB((int)(CG_R(c) * k + 0.5f), (int)(CG_G(c) * k + 0.5f), (int)(CG_B(c) * k + 0.5f));
}

const SkinColorway kSkinColorways[] = {
	{ "紫罗兰", CG_RGB(139, 123, 255), CG_RGB(77, 163, 255) },
	{ "青空",   CG_RGB(79, 195, 255),  CG_RGB(123, 140, 255) },
	{ "薄荷",   CG_RGB(94, 230, 168),  CG_RGB(60, 199, 232) },
	{ "琥珀",   CG_RGB(255, 196, 107), CG_RGB(255, 122, 89) },
	{ "绯红",   CG_RGB(255, 95, 126),  CG_RGB(255, 154, 107) },
	{ "樱花",   CG_RGB(255, 138, 194), CG_RGB(181, 140, 255) },
	{ "金盏",   CG_RGB(255, 209, 102), CG_RGB(255, 142, 83) },
	{ "深海",   CG_RGB(63, 124, 255),  CG_RGB(54, 209, 220) },
	{ "苔原",   CG_RGB(155, 216, 107), CG_RGB(70, 194, 168) },
	{ "星云",   CG_RGB(192, 132, 252), CG_RGB(244, 114, 182) },
};

const SkinFamily kSkinFamilies[] = {
	{ "流光", GuiStyleMode::Glass,   CG_RGB(8, 10, 18),    CG_RGB(38, 41, 60),   CG_RGB(150, 158, 188), CG_RGB(244, 245, 251), 1.00f, 0.05f, 0.10f, 0.35f, "" },
	{ "霓虹", GuiStyleMode::Neon,    CG_RGB(4, 4, 10),     CG_RGB(14, 14, 30),   CG_RGB(225, 232, 255), CG_RGB(250, 250, 255), 0.00f, 0.06f, 0.10f, 0.85f, "" },
	{ "霜白", GuiStyleMode::Frost,   CG_RGB(232, 239, 249), CG_RGB(252, 253, 255), CG_RGB(150, 170, 200), CG_RGB(22, 32, 48),   1.05f, 0.05f, 0.04f, 0.30f, "" },
	{ "丝绒", GuiStyleMode::Velvet,  CG_RGB(24, 12, 28),   CG_RGB(58, 34, 64),   CG_RGB(226, 188, 214), CG_RGB(253, 246, 250), 1.35f, 0.07f, 0.14f, 0.40f, "" },
	{ "极简", GuiStyleMode::Minimal, CG_RGB(16, 16, 18),   CG_RGB(28, 28, 32),   CG_RGB(180, 180, 190), CG_RGB(238, 238, 242), 0.26f, 0.015f, 0.02f, 0.10f, "" },
	{ "MC像素", GuiStyleMode::Pixel, CG_RGB(30, 32, 40),   CG_RGB(62, 64, 74),   CG_RGB(42, 42, 48),    CG_RGB(248, 248, 244), 0.00f, 0.05f, 0.10f, 0.45f, "SimSun" },
};

const std::vector<SkinPreset>& skinPresets() {
	static const std::vector<SkinPreset> presets = [] {
		std::vector<SkinPreset> out;
		const int nf = (int)(sizeof(kSkinFamilies) / sizeof(kSkinFamilies[0]));
		const int nc = (int)(sizeof(kSkinColorways) / sizeof(kSkinColorways[0]));
		out.reserve((size_t)(nf * nc));
		for (int fi = 0; fi < nf; ++fi) {
			const SkinFamily& fam = kSkinFamilies[fi];
			for (int ci = 0; ci < nc; ++ci) {
				const SkinColorway& col = kSkinColorways[ci];
				SkinPreset p;
				p.name = std::string(fam.name) + "·" + col.name;
				p.accent = col.accent;
				p.accent2 = col.accent2;
				p.panelTint = mixRgb(fam.panel, col.accent, fam.panelMix);
				p.surfaceTint = mixRgb(mixRgb(fam.surface, col.accent, fam.surfaceMix), col.accent2, 0.04f);
				p.border = mixRgb(fam.border, col.accent, fam.borderMix);
				p.bg = scaleRgb(p.panelTint, 0.88f);
				p.text = fam.text;
				p.radiusScale = fam.radius;
				p.mode = fam.mode;
				p.fontName = fam.fontName;
				p.colorway = ci;
				out.push_back(std::move(p));
			}
		}
		return out;
	}();
	return presets;
}

int findSkinIndex(const char* name) {
	if (!name || !*name) return -1;
	const auto& presets = skinPresets();
	for (size_t i = 0; i < presets.size(); ++i)
		if (presets[i].name == name) return (int)i;
	return -1;
}

const SkinPreset* findSkinPreset(const char* name) {
	int idx = findSkinIndex(name);
	return idx < 0 ? nullptr : &skinPresets()[(size_t)idx];
}

// 主题开放状态：默认仅启用第一套「流光·紫罗兰」，其余需要手动开启
std::vector<bool>& skinEnabledFlags() {
	static std::vector<bool> flags = [] {
		std::vector<bool> f(skinPresets().size(), false);
		if (!f.empty()) f[0] = true;
		return f;
	}();
	return flags;
}

bool skinPresetEnabled(const SkinPreset& p) {
	int idx = findSkinIndex(p.name.c_str());
	if (idx < 0) return false;
	auto& flags = skinEnabledFlags();
	return idx < (int)flags.size() && flags[(size_t)idx];
}

void applyPreset(const SkinPreset& p) {
	UIStyle st = GetStyle();
	st.custom = true;
	st.guiAccent = p.accent;
	st.guiAccent2 = p.accent2;
	st.guiBorder = p.border;
	st.guiBg = p.bg;
	st.guiText = p.text;
	st.guiPanelTint = p.panelTint;
	st.guiSurfaceTint = p.surfaceTint;
	st.guiRadiusScale = p.radiusScale;
	st.guiStyleMode = p.mode;
	st.guiFontName = (p.fontName && *p.fontName) ? p.fontName : "Microsoft YaHei UI";
	g_currentColorway = p.colorway;
	ApplyStyle(st);
}

} // anonymous namespace

bool SetGuiSkinPreset(const char* presetName) {
	const SkinPreset* p = findSkinPreset(presetName);
	if (!p || !skinPresetEnabled(*p)) return false;
	applyPreset(*p);
	return true;
}

std::vector<std::string> GetGuiSkinPresetNames() {
	std::vector<std::string> names;
	const auto& presets = skinPresets();
	const auto& flags = skinEnabledFlags();
	for (size_t i = 0; i < presets.size() && i < flags.size(); ++i)
		if (flags[i]) names.push_back(presets[i].name);
	return names;
}

std::vector<std::string> GetAllGuiSkinPresetNames() {
	std::vector<std::string> names;
	const auto& presets = skinPresets();
	names.reserve(presets.size());
	for (const auto& p : presets) names.push_back(p.name);
	return names;
}

bool EnableGuiSkinPreset(const char* presetName, bool enabled) {
	int idx = findSkinIndex(presetName);
	if (idx < 0) return false;
	if (idx == 0 && !enabled) return false;   // 默认主题始终保持开启，保证至少有一套可用
	auto& flags = skinEnabledFlags();
	if (idx >= (int)flags.size()) flags.resize(skinPresets().size(), false);
	flags[(size_t)idx] = enabled;
	return true;
}

void EnableAllGuiSkinPresets(bool enabled) {
	auto& flags = skinEnabledFlags();
	flags.assign(skinPresets().size(), enabled);
	if (!flags.empty()) flags[0] = true;      // 默认主题始终可用
}

bool IsGuiSkinPresetEnabled(const char* presetName) {
	int idx = findSkinIndex(presetName);
	if (idx < 0) return false;
	auto& flags = skinEnabledFlags();
	return idx < (int)flags.size() && flags[(size_t)idx];
}

bool SetGuiStyleMode(GuiStyleMode mode) {
	const auto& presets = skinPresets();
	const size_t nc = sizeof(kSkinColorways) / sizeof(kSkinColorways[0]);
	int cw = g_currentColorway;
	if (cw < 0 || cw >= (int)nc) cw = 0;
	for (const auto& p : presets) {
		if (p.mode == mode && p.colorway == cw && skinPresetEnabled(p)) { applyPreset(p); return true; }
	}
	for (const auto& p : presets) {
		if (p.mode == mode && skinPresetEnabled(p)) { applyPreset(p); return true; }
	}
	return false;
}

GuiStyleMode GetGuiStyleMode() {
	return detail::ctx().style.custom ? detail::ctx().style.guiStyleMode : GuiStyleMode::Glass;
}

std::vector<std::string> GetGuiStyleModeNames() {
	return { "流光", "霓虹", "霜白", "丝绒", "极简", "MC像素" };
}

NotifyStyle GetNotifyStyle() { return detail::ctx().notifyStyle; }
void SetNotifyStyle(const NotifyStyle& ns) { detail::ctx().notifyStyle = ns; }

void ShutdownAllFeatures() {
	static std::atomic<bool> s_done{ false };
	if (s_done.exchange(true)) return;
	for (auto* f : Registry::instance().allFeatures())
		if (f && f->enabled.load()) f->setEnabled(false);
	s_done.store(false);
}

} // namespace cgui
