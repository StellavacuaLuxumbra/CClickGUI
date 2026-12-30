#ifndef CCLICKGUI_H
#define CCLICKGUI_H

// ============================================================================
//  版本
// ============================================================================
#define CGUI_VERSION_MAJOR 3
#define CGUI_VERSION_MINOR 5
#define CGUI_VERSION_PATCH 0
#define CGUI_VERSION_STRING "3.5.0"

// ============================================================================
//  CClickGUI 3.5 「NOVA / Canvas」— 现代化 C++20 ClickGUI 框架（Win32，GPU 渲染）
//  提取自 LuxumbraCilent 3.0 的 ClickGUI 子系统并重构为独立框架。
//
//  架构：
//    • Win32 分层窗口（WS_EX_LAYERED，逐像素 Alpha）覆盖屏幕，
//      透明像素自动点击穿透
//    • GPU 渲染：Direct3D 11 + Direct2D / DirectWrite（硬件加速、
//      高质量抗锯齿文字），不再依赖 GDI 文字与 CPU 光栅化
//    • NOVA 界面：品牌侧栏 + 分类滑轨 + 大标题工作区 + 玻璃模块卡片 +
//      设置井 + 底部状态栏；布局 / 命中 / 滚动共用 computeLayout()
//    • 彗星式竖条多列（GuiMode::Columns）：每个分类一条独立竖栏，
//      每栏各自拥有 GPU 背景、独立滚动与列内设置展开
//    • 6 种显示模式（流光 / 霓虹 / 霜白 / 丝绒 / 极简 / MC像素）× 10 配色
//      = 60 套皮肤预设，实时切换；滑条平滑假精度小数；多列下拉网格
//    • 现代 Shader：HLSL 背景 / 全屏后处理管线（D3DCompile 运行时编译
//      ps_4_0），背景支持 cguiMouse 鼠标聚光
//    • 渲染时构建命中区域（Hit）列表，点击时逆序遍历命中测试
//    • 全套动画：面板开合缩放、分类滑块、行展开、开关滑块、Toast 进出场
//    • C++20，Per-Monitor V2 DPI 感知
//
//  系统要求：Windows 10+（D3D11 + d3dcompiler_47，均为系统组件，
//  无第三方库依赖；无硬件加速时自动回退 WARP 软件光栅化）。
//
//  快速开始：
//    cgui::InitGui();                    // 初始化（注册 ClickGUI 功能，Alt+C 呼出）
//    cgui::AddShaderPass("示例", myHlslSource);  // 可选：注册 HLSL 后处理着色器
//    // 注册你自己的功能（Feature）到 Registry::instance()
//    cgui::RefreshAllHotkeys();
//    while (running) { cgui::Tick(); Sleep(1); }
//    cgui::ShutdownGui();
// ============================================================================

#if defined(_WIN32) || defined(WIN32)
#  ifdef CCLICKGUI_BUILD_DLL
#    define CGUI_API __declspec(dllexport)
#  else
#    define CGUI_API
#  endif
#else
#  define CGUI_API
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

namespace cgui {

// ============================================================================
// 颜色宏（ARGB，直通 Alpha 非预乘；预乘由渲染管线内部处理）
// ============================================================================
#define CG_ARGB(a,r,g,b) ((((unsigned int)(a))<<24)|(((unsigned int)(r))<<16)|(((unsigned int)(g))<<8)|((unsigned int)(b)))
#define CG_RGB(r,g,b) CG_ARGB(255,r,g,b)
#define CG_A(c) (((unsigned int)(c)>>24)&0xFF)
#define CG_R(c) (((unsigned int)(c)>>16)&0xFF)
#define CG_G(c) (((unsigned int)(c)>>8)&0xFF)
#define CG_B(c) (((unsigned int)(c))&0xFF)

// 文字对齐标志
#define ALIGN_LEFT    0x01000000L
#define ALIGN_RIGHT   0x02000000L
#define ALIGN_HCENTER 0x00000000L
#define ALIGN_TOP     0x00100000L
#define ALIGN_BOTTOM  0x00200000L
#define ALIGN_VCENTER 0x00000000L

// ============================================================================
// 基础整数矩形（constexpr）
// ============================================================================
class c_rect {
public:
	int l = 0, t = 0, r = 0, b = 0;
	constexpr c_rect() = default;
	constexpr c_rect(int x, int y, int w, int h) { set(x, y, w, h); }
	constexpr void set(int x, int y, int w, int h) {
		l = x; t = y; r = x + w - 1; b = y + h - 1;
		if (r < l) r = l;
		if (b < t) b = t;
	}
	[[nodiscard]] constexpr int width() const { return r - l + 1; }
	[[nodiscard]] constexpr int height() const { return b - t + 1; }
	[[nodiscard]] constexpr bool contains(int x, int y) const { return x >= l && x <= r && y >= t && y <= b; }
	[[nodiscard]] friend constexpr bool operator==(const c_rect& a, const c_rect& b) noexcept {
		return a.l == b.l && a.t == b.t && a.r == b.r && a.b == b.b;
	}
	[[nodiscard]] friend constexpr bool operator!=(const c_rect& a, const c_rect& b) noexcept { return !(a == b); }
};

enum class Theme { Dark, Blue, Success, Warning, Error, Purple };
enum class Icon { None, Info, Success, Warning, Error, Bell, Star };
enum class SettingType { Bool, Int, Float, String, Select };

// ============================================================================
// 设置值（可变类型，基于 std::variant）
// ============================================================================
struct CGUI_API SettingValue {
	enum Kind : std::size_t { KBool, KInt, KFloat, KString };
	std::variant<bool, int, float, std::string> v;

	constexpr SettingValue() noexcept : v(false) {}
	constexpr SettingValue(bool x) noexcept : v(x) {}
	constexpr SettingValue(int x) noexcept : v(x) {}
	constexpr SettingValue(float x) noexcept : v(x) {}
	SettingValue(const std::string& x) : v(x) {}
	SettingValue(std::string_view x) : v(std::string(x)) {}
	SettingValue(const char* x) : v(std::string(x ? x : "")) {}
	SettingValue& operator=(bool x) { v = x; return *this; }
	SettingValue& operator=(int x) { v = x; return *this; }
	SettingValue& operator=(float x) { v = x; return *this; }
	SettingValue& operator=(const std::string& x) { v = x; return *this; }
	SettingValue& operator=(const char* x) { v = std::string(x ? x : ""); return *this; }

	[[nodiscard]] Kind kind() const { return static_cast<Kind>(v.index()); }
	[[nodiscard]] bool isBool() const { return std::holds_alternative<bool>(v); }
	[[nodiscard]] bool isInt() const { return std::holds_alternative<int>(v); }
	[[nodiscard]] bool isFloat() const { return std::holds_alternative<float>(v); }
	[[nodiscard]] bool isString() const { return std::holds_alternative<std::string>(v); }

	[[nodiscard]] bool asBool() const {
		if (const auto* p = std::get_if<bool>(&v)) return *p;
		if (const auto* p = std::get_if<int>(&v)) return *p != 0;
		if (const auto* p = std::get_if<float>(&v)) return *p != 0.0f;
		const auto& s = std::get<std::string>(v);
		return s == "true" || s == "开启";
	}
	[[nodiscard]] int asInt() const {
		if (const auto* p = std::get_if<bool>(&v)) return *p ? 1 : 0;
		if (const auto* p = std::get_if<int>(&v)) return *p;
		if (const auto* p = std::get_if<float>(&v)) return static_cast<int>(*p);
		try { return std::stoi(std::get<std::string>(v)); } catch (...) { return 0; }
	}
	[[nodiscard]] float asFloat() const {
		if (const auto* p = std::get_if<bool>(&v)) return *p ? 1.0f : 0.0f;
		if (const auto* p = std::get_if<int>(&v)) return static_cast<float>(*p);
		if (const auto* p = std::get_if<float>(&v)) return *p;
		try { return std::stof(std::get<std::string>(v)); } catch (...) { return 0.0f; }
	}
	[[nodiscard]] std::string asString() const {
		char buf[32];
		if (const auto* p = std::get_if<std::string>(&v)) return *p;
		if (const auto* p = std::get_if<bool>(&v)) return *p ? "开启" : "关闭";
		if (const auto* p = std::get_if<int>(&v)) { snprintf(buf, 32, "%d", *p); return buf; }
		snprintf(buf, 32, "%.2f", std::get<float>(v));
		return buf;
	}
};

// ============================================================================
// 设置项（Bool / Int / Float / String / Select）
// ============================================================================
struct Setting {
	std::string name, desc;
	SettingType type = SettingType::Bool;
	SettingValue value;
	SettingValue defaultValue;
	float minVal = 0.0f, maxVal = 1.0f, step = 1.0f;
	std::string page;                      // 非空时只显示在指定分页
	std::vector<std::string> options;      // SettingType::Select 候选列表
	// 仅用于滑条 UI 的平滑视觉值（高精度假小数，不参与配置保存 / 模块逻辑）
	float uiValue = 0.0f;
	float uiLastActual = 0.0f;
	bool uiSmooth = false;

	Setting() = default;
	static Setting Bool(std::string_view n, std::string_view d, bool v, std::string_view pg = {}) {
		Setting s; s.name = std::string(n); s.desc = std::string(d); s.type = SettingType::Bool; s.value = v; s.defaultValue = v; s.page = std::string(pg); return s;
	}
	static Setting Int(std::string_view n, std::string_view d, int v, int minv, int maxv, int stepv = 1, std::string_view pg = {}) {
		Setting s; s.name = std::string(n); s.desc = std::string(d); s.type = SettingType::Int; s.value = v; s.defaultValue = v;
		s.minVal = static_cast<float>(minv); s.maxVal = static_cast<float>(maxv); s.step = static_cast<float>(stepv); s.page = std::string(pg); return s;
	}
	static Setting Float(std::string_view n, std::string_view d, float v, float minv, float maxv, float stepv = 0.1f, std::string_view pg = {}) {
		Setting s; s.name = std::string(n); s.desc = std::string(d); s.type = SettingType::Float; s.value = v; s.defaultValue = v;
		s.minVal = minv; s.maxVal = maxv; s.step = stepv; s.page = std::string(pg); return s;
	}
	static Setting String(std::string_view n, std::string_view d, std::string_view v, std::string_view pg = {}) {
		Setting s; s.name = std::string(n); s.desc = std::string(d); s.type = SettingType::String; s.value = std::string(v); s.defaultValue = std::string(v); s.page = std::string(pg); return s;
	}
	static Setting Select(std::string_view n, std::string_view d, std::string_view v,
		std::initializer_list<std::string> opts, std::string_view pg = {}) {
		Setting s; s.name = std::string(n); s.desc = std::string(d); s.type = SettingType::Select;
		s.value = std::string(v); s.defaultValue = std::string(v); s.page = std::string(pg);
		s.options.assign(opts.begin(), opts.end());
		bool ok = false;
		for (const auto& o : s.options) if (o == v) { ok = true; break; }
		if (!ok && !s.options.empty()) { s.value = s.options[0]; s.defaultValue = s.options[0]; }
		return s;
	}
	[[nodiscard]] int selectIndex() const {
		if (type != SettingType::Select) return -1;
		const std::string cur = value.asString();
		for (size_t i = 0; i < options.size(); ++i) if (options[i] == cur) return static_cast<int>(i);
		return -1;
	}
	void selectIndex(int idx) {
		if (type != SettingType::Select) return;
		if (idx < 0 || idx >= static_cast<int>(options.size())) return;
		value = options[idx];
	}
	void cycleSelect(int dir) {
		if (type != SettingType::Select || options.empty()) return;
		const int n = static_cast<int>(options.size());
		int cur = selectIndex();
		if (cur < 0) cur = 0;
		int nxt = (cur + (dir >= 0 ? 1 : -1) + n * 10) % n;
		value = options[nxt];
	}
	[[nodiscard]] std::string text() const {
		if (type == SettingType::Bool) return value.asBool() ? "开启" : "关闭";
		return value.asString();
	}
	[[nodiscard]] bool asBool() const { return value.asBool(); }
	[[nodiscard]] int asInt() const { return value.asInt(); }
	[[nodiscard]] float asFloat() const { return value.asFloat(); }
	[[nodiscard]] std::string asString() const { return value.asString(); }
	void setBool(bool v) { value = v; }
	void setInt(int v) { value = v; }
	void setFloat(float v) { value = v; }
	void setString(const std::string& v) { value = v; }
};

class Registry;

// ============================================================================
// 功能（模块）。ClickGUI 面板中的每一行即一个 Feature。
// ============================================================================
class Feature {
public:
	std::string name, category, desc;
	std::atomic<bool> enabled{ false };
	bool expanded = false;
	float expandAnim = 0.0f;    // 行展开动画 0→1
	float toggleAnim = 0.0f;    // 开关滑块动画 0→1
	bool visibleInClickGui = true;
	// ===== 线程策略标志 =====
	// true（默认）：setEnabled(true) 自动启动独立 worker 线程，每 16ms 调 onTick。
	// false：从不启动线程，依赖主循环 Tick() 在 UI 线程遍历调用 onTick
	//（适合需要创建 HWND / 绘制 / 窗口消息的视觉类功能）。
	bool useWorkerThread = true;
	std::vector<Setting> settings;
	std::vector<Feature*> children;
	std::function<void(Feature&)> onEnable, onDisable, onTick;
	std::string currentPage;    // 分页设置：当前显示的分页名（空 = 自动选第一页）

	Feature(std::string_view n, std::string_view c, std::string_view d = {})
		: name(std::string(n)), category(std::string(c)), desc(std::string(d)) {}
	Feature(const Feature&) = delete;
	Feature& operator=(const Feature&) = delete;
	~Feature() { _silentCleanupOnDestroy(); }

	void addSetting(const Setting& s) { settings.push_back(s); }
	void addChild(Feature* c) { if (c) children.push_back(c); }
	[[nodiscard]] Setting* findSetting(std::string_view nm) {
		for (auto& s : settings) if (s.name == nm) return &s;
		return nullptr;
	}
	void resetSettings() {
		for (auto& s : settings) s.value = s.defaultValue;
		for (auto* child : children) if (child) child->resetSettings();
	}
	[[nodiscard]] std::vector<std::string> getPages() const {
		std::set<std::string> pset;
		for (const auto& s : settings) if (!s.page.empty()) pset.insert(s.page);
		return { pset.begin(), pset.end() };
	}

	void setEnabled(bool state);
	void toggle() { setEnabled(!enabled); }
	void restart() {
		bool wasEnabled = enabled.load();
		if (wasEnabled) {
			stopThread();
			bool expected = false;
			if (disableCalled.compare_exchange_strong(expected, true) && onDisable) onDisable(*this);
			disableCalled.store(false);
		}
		if (wasEnabled) {
			startThread();
			if (onEnable) onEnable(*this);
		}
	}
	void startThread() {
		if (!useWorkerThread) return;
		if (threadRunning) return;
		threadRunning = true;
		workerThread = std::thread([this]() {
			while (threadRunning && enabled) { if (onTick) onTick(*this); std::this_thread::sleep_for(std::chrono::milliseconds(16)); }
		});
	}
	void stopThread() {
		if (!threadRunning) return;
		threadRunning = false;
		if (workerThread.joinable()) workerThread.join();
	}
	[[nodiscard]] bool isThreadRunning() const { return threadRunning.load(); }

private:
	std::thread workerThread;
	std::atomic<bool> threadRunning{ false };
	std::atomic<bool> disableCalled{ false };
	void _silentCleanupOnDestroy() {
		bool expected = false;
		if (!disableCalled.compare_exchange_strong(expected, true)) return;
		stopThread();
		try { if (onDisable) onDisable(*this); } catch (...) {}
	}
};

// ============================================================================
// 功能注册表（单例）。add() 会自动为 Feature 附加快捷键设置项。
// ============================================================================
class CGUI_API Registry {
public:
	static Registry& instance();
	void add(Feature* f) {
		if (!f) return;
		if (!f->findSetting("HotkeyVK")) {
			f->addSetting(Setting::Int("HotkeyVK", "虚拟键码", 0, 0, 255, 1));
			f->addSetting(Setting::Bool("HotkeyAlt", "需要Alt", false));
			f->addSetting(Setting::Bool("HotkeyCtrl", "需要Ctrl", false));
			f->addSetting(Setting::Bool("HotkeyShift", "需要Shift", false));
			f->addSetting(Setting::String("ShortcutText", "显示文本", "无"));
		}
		features.push_back(f);
	}
	void remove(Feature* f) {
		for (auto it = features.begin(); it != features.end(); ++it) if (*it == f) { features.erase(it); return; }
	}
	[[nodiscard]] Feature* find(std::string_view name) {
		for (auto f : features) { if (f->name == name) return f; for (auto c : f->children) if (c->name == name) return c; }
		return nullptr;
	}
	[[nodiscard]] std::vector<std::string> categories() const {
		std::vector<std::string> base;
		for (auto f : features) {
			if (!f->visibleInClickGui) continue;
			if (std::find(base.begin(), base.end(), f->category) == base.end())
				base.push_back(f->category);
		}
		if (preferredOrder.empty()) return base;
		// 应用鼠标拖动后的自定义分类顺序；新注册的分类自动追加在末尾
		std::vector<std::string> out;
		for (const auto& name : preferredOrder)
			if (std::find(base.begin(), base.end(), name) != base.end() &&
				std::find(out.begin(), out.end(), name) == out.end())
				out.push_back(name);
		for (const auto& name : base)
			if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
		return out;
	}
	// 调整分类顺序（面板侧栏 / 竖条列头拖动排序），索引基于当前 categories()
	void moveCategory(int from, int to) {
		auto cats = categories();
		if (cats.empty()) return;
		from = std::clamp(from, 0, (int)cats.size() - 1);
		to = std::clamp(to, 0, (int)cats.size() - 1);
		if (from == to) return;
		std::string moved = cats[from];
		cats.erase(cats.begin() + from);
		cats.insert(cats.begin() + to, moved);
		preferredOrder = cats;
	}
	void resetCategoryOrder() { preferredOrder.clear(); }
	[[nodiscard]] const std::vector<Feature*>& allFeatures() const { return features; }
private:
	std::vector<Feature*> features;
	std::vector<std::string> preferredOrder;
};

// ============================================================================
// 样式
// ============================================================================
// 显示模式（风格家族）：每种模式拥有明显不同的渲染结构，而不仅是换色
//   Glass   流光：现代玻璃拟态（大圆角 / 渐变 / 柔光）
//   Neon    霓虹：赛博霓虹（近黑底 / 微小圆角 / 霓虹描边发光 / 扫描线）
//   Frost   霜白：浅色磨砂（亮色面板 / 深色文字 / 冷色描边）
//   Velvet  丝绒：华丽大圆角（双层描边 / 柔和渐变）
//   Minimal 极简：扁平（小圆角 / 无阴影 / 细线与纯色）
//   Pixel   MC像素：方块像素风（直角 / 黑色粗边 / 斜面高光 / 抖动纹理 / 宋体）
enum class GuiStyleMode { Glass = 0, Neon = 1, Frost = 2, Velvet = 3, Minimal = 4, Pixel = 5 };

struct UIStyle {
	bool custom = false;
	unsigned int guiBg = CG_RGB(18, 19, 27), guiText = CG_RGB(244, 245, 251);
	unsigned int guiAccent = CG_RGB(139, 123, 255), guiBorder = CG_RGB(60, 64, 82);
	unsigned int guiAccent2 = 0;        // 第二强调色（0 = 自动由 guiAccent 推导）
	unsigned int guiPanelTint = 0;      // 面板玻璃底 RGB（0 = 默认深色）
	unsigned int guiSurfaceTint = 0;    // 卡片 / 行表面 RGB（0 = 默认深色）
	float guiRadiusScale = 1.0f;        // 圆角倍率（0.5 ~ 1.6）
	GuiStyleMode guiStyleMode = GuiStyleMode::Glass;  // 显示模式
	int guiBorderWidth = 2;
	unsigned char guiAlpha = 235;
	float guiScale = 1.0f;
	float scrollSpeed = 3.0f;
	int guiFontSize = 15;
	std::string guiFontName = "Microsoft YaHei UI";
	std::string title = "CClickGUI";
	int scrollBarWidth = 8;
};

// 外观微调（与 UIStyle 的强调色 / 缩放组合使用）
struct AppearanceOptions {
	float glassOpacity = 0.5f;          // 深色玻璃遮罩浓度 0..1
	float backgroundSpeed = 1.0f;       // 背景动画速度倍率
	float backgroundBrightness = 1.0f;  // 背景亮度倍率
	float mouseGlow = 1.0f;             // 鼠标聚光强度 0..1
	float backdropDim = 0.45f;          // 打开 GUI 时的桌面遮罩暗度 0..1（0 = 全透明）
};

CGUI_API void SetAppearanceOptions(const AppearanceOptions& options);
CGUI_API AppearanceOptions GetAppearanceOptions();

// 界面布局：NOVA 面板（Panel）或彗星式竖条多列（Columns）
enum class GuiMode { Panel, Columns };
CGUI_API void SetGuiMode(GuiMode mode);
CGUI_API [[nodiscard]] GuiMode GetGuiMode();

CGUI_API bool SetGuiStyleMode(GuiStyleMode mode);
CGUI_API [[nodiscard]] GuiStyleMode GetGuiStyleMode();
CGUI_API std::vector<std::string> GetGuiStyleModeNames();

// 皮肤 / 配色预设：6 种显示模式 × 10 套配色 = 60 套
//（如「流光·紫罗兰」「霓虹·薄荷」「MC像素·星云」）
CGUI_API bool SetGuiSkinPreset(const char* presetName);
CGUI_API std::vector<std::string> GetGuiSkinPresetNames();

struct NotifyStyle {
	unsigned int bg = CG_RGB(24, 26, 37), text = CG_RGB(244, 245, 251), accent = CG_RGB(139, 123, 255);
	unsigned int border = CG_RGB(60, 64, 82);
	int borderWidth = 1;
	unsigned char alpha = 235;
	float scale = 1.0f;
	int offsetX = 0, offsetY = 0;
	bool showIcon = true, showText = true;
	float enterSpeed = 0.020f, exitSpeed = 0.022f, contentSpeed = 0.025f, moveYSpeed = 0.040f;
};

// ============================================================================
// GPU 全屏后处理着色器（HLSL）
//   在 GUI 渲染完成后于 GPU 上执行，多个着色器按注册顺序依次串接。
//   着色器源码在运行时由 D3DCompile 编译为 ps_4_0（系统组件
//   d3dcompiler_47.dll，Windows 10+ 自带）。
//
//   输入为整帧 GUI 图像（直通 Alpha 非预乘）；输出同样要求直通 Alpha，
//   管线在全部着色器执行完毕后自动完成 Alpha 预乘。
//
//   以下符号已由管线注入（源码中无需、也不要重复声明）：
//
//     Texture2D InputTexture : register(t0);   // 上一阶段的输出
//     SamplerState InputSampler : register(s0);
//     cbuffer CguiPerFrame : register(b0) {
//         float4 cguiTime;    // x=累计运行秒  y=帧间隔秒  z=帧宽  w=帧高
//         float4 cguiRegion;  // 本帧内容包围盒 (l, t, r, b)，像素坐标
//         float4 cguiPanel;   // 面板矩形 (x, y, w, h)，像素坐标
//         float4 cguiPanel2;  // x=圆角半径  y=开合进度 0..1
//         float4 cguiMouse;   // xy=鼠标像素坐标  z=鼠标是否在面板内
//         float4 cguiConfig;  // x=背景速度  y=背景亮度  z=鼠标聚光强度
//     };
//     float4 cguiUnpremultiply(float4 c);      // 预乘 → 直通
//     float4 cguiPremultiply(float4 c);        // 直通 → 预乘
//     bool   cguiInRegion(float2 pixelPos);    // 像素是否落在内容区域内
//     bool   cguiInPanel(float2 pixelPos);     // 像素是否落在面板矩形内
//     float  cguiPanelMask(float2 pixelPos);   // 面板圆角 SDF 遮罩（1=内部，0=外部）
//     float4 SampleInput(float2 uv);           // 采样输入纹理
//
//   必须实现入口（uv 为 [0,1] 纹理坐标，像素坐标 = uv * cguiTime.zw）：
//
//     float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target;
//
//   示例（淡紫色调）：
//     float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
//         float4 c = SampleInput(uv);
//         if (c.a <= 0.001) return c;
//         return float4(c.r * 0.9, c.g * 0.8, c.b, c.a);
//     }
// ============================================================================
CGUI_API bool AddShaderPass(const char* name, const char* hlslSource, bool enabled = true);
CGUI_API bool AddShaderPassFile(const char* name, const char* hlslFilePath, bool enabled = true);   // 从 .hlsl 文件加载源码并注册
CGUI_API bool SetShaderPassSource(const char* name, const char* hlslSource);   // 更新源码并重新编译
CGUI_API void RemoveShaderPass(const char* name);
CGUI_API void SetShaderPassEnabled(const char* name, bool enabled);
CGUI_API [[nodiscard]] bool HasShaderPass(const char* name);
CGUI_API [[nodiscard]] bool IsShaderPassEnabled(const char* name);
CGUI_API [[nodiscard]] std::vector<std::string> GetShaderPassNames();
CGUI_API [[nodiscard]] std::string GetShaderPassError(const char* name);       // 最近一次编译错误（空 = 无）

// ============================================================================
// GPU 背景着色器（HLSL）—— 绘制在 GUI 内容之前的面板背景
//   内置「NOVA」动态背景默认启用；SetBackgroundShader 可整体替换（传空则清除）。
//   内置预设：SetBackgroundPreset("NOVA" / "AURORA" / "MONO")。
//   写法与后处理着色器一致，额外可用 cguiPanel / cguiPanel2 获得面板几何，
//   cguiMouse 获得鼠标像素坐标与面板内标记，通常需要按圆角矩形裁剪
//   （参考 shaders/aurora.hlsl 的 SDF 写法）。
//   背景输出直通 Alpha，管线自动预乘后作为 GUI 的底层画面。
// ============================================================================
CGUI_API bool SetBackgroundShader(const char* hlslSource);                     // 替换背景（立即编译）
CGUI_API bool SetBackgroundShaderFile(const char* hlslFilePath);               // 从 .hlsl 文件加载
CGUI_API bool SetBackgroundPreset(const char* presetName);                     // 内置预设：NOVA / AURORA / MONO
CGUI_API std::vector<std::string> GetBackgroundPresetNames();                  // 可用内置预设名称
CGUI_API void ClearBackgroundShader();                                         // 移除背景（回到纯渐变面板）
CGUI_API void SetBackgroundShaderEnabled(bool enabled);
CGUI_API [[nodiscard]] bool IsBackgroundShaderEnabled();
CGUI_API [[nodiscard]] std::string GetBackgroundShaderError();                 // 最近一次编译错误（空 = 无）

// ============================================================================
// 公开 API
// ============================================================================

// 生命周期
CGUI_API bool InitGui(int w = 0, int h = 0);   // 初始化（自动注册 ClickGUI 功能，默认 Alt+C 呼出）
CGUI_API void ShutdownGui();
CGUI_API void Tick();                          // 主循环驱动（内部限流 ~60fps），处理消息 / 渲染 / 视觉类 onTick

// GUI 显隐
CGUI_API void ToggleGui();
CGUI_API void ShowGui(bool show);
CGUI_API [[nodiscard]] bool IsGuiVisible();
CGUI_API [[nodiscard]] Feature& GetGuiFeature();  // ClickGUI 自身 Feature（可在其中改呼出热键）
CGUI_API void RegisterCoreFeatures();             // 注册内置功能（幂等）

// 通知（Toast，右下角滑入）
CGUI_API void Notify(const char* title, const char* msg, int ms = 2600, Theme theme = Theme::Dark, Icon icon = Icon::Info);
CGUI_API void NotifyKeyed(const char* key, const char* title, const char* msg, int ms = 2600, Theme theme = Theme::Dark, Icon icon = Icon::Info);

// 样式
CGUI_API void ApplyStyle(const UIStyle& style);
CGUI_API [[nodiscard]] UIStyle GetStyle();
CGUI_API [[nodiscard]] NotifyStyle GetNotifyStyle();
CGUI_API void SetNotifyStyle(const NotifyStyle& ns);

// 配置持久化（简单 INI 格式：名称.enabled / 名称.setting.设置名）
CGUI_API bool SaveConfig(const char* path = "cclickgui.cfg");
CGUI_API bool LoadConfig(const char* path = "cclickgui.cfg");
CGUI_API [[nodiscard]] std::vector<std::string> GetConfigList();   // 当前目录下所有 *.cfg
CGUI_API bool DeleteConfigFile(const char* name);
CGUI_API void EnableAutoSave(const char* path);      // 任何设置变更后自动保存
CGUI_API void DisableAutoSave();

// 全局热键（RegisterHotKey，需至少一个修饰键；无修饰键的热键不注册）
CGUI_API void RefreshHotkeyForFeature(Feature* f);
CGUI_API void RefreshAllHotkeys();

// 便捷查询
CGUI_API [[nodiscard]] Feature* GetFeature(const char* name);
CGUI_API [[nodiscard]] Setting* GetSetting(const char* featName, const char* setName);
CGUI_API [[nodiscard]] bool GetSettingBool(const char* featName, const char* setName, bool defValue = false);
CGUI_API [[nodiscard]] int GetSettingInt(const char* featName, const char* setName, int defValue = 0);
CGUI_API [[nodiscard]] std::string GetSettingString(const char* featName, const char* setName, const std::string& defValue = "");

// 停用并复位所有已启用的 Feature（进程退出前调用）
CGUI_API void ShutdownAllFeatures();

// 搜索文本（高级用法：外部直接读取/清空当前搜索词）
CGUI_API extern std::string searchText;

} // namespace cgui

#endif // CCLICKGUI_H
