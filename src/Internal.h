#ifndef CCLICKGUI_INTERNAL_H
#define CCLICKGUI_INTERNAL_H

// CClickGUI 内部实现头：GuiContext 状态结构与 detail 命名空间声明。
// 仅供框架源码内部使用，使用者只需包含 <CClickGUI.h>。

#include "../include/CClickGUI.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00   // Windows 10+（Per-Monitor V2 DPI / GetDpiForWindow）
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif

#include <windows.h>
#include <windowsx.h>
#include <deque>
#include <map>
#include <cstring>

namespace cgui {

namespace detail {

// ============================================================================
// GuiContext — GUI 全部运行时状态（单例，ctx() 获取）
// ============================================================================
struct GuiContext {
	int w, h;
	bool init, guiVisible;
	int selCat, scrollY, catScrollY;     // 当前分类索引 / 列表滚动偏移 / 分类栏滚动偏移
	int moduleFilter;                    // 0=全部 1=仅已启用
	int prevFilter;
	float filterAnim;                    // 筛选滑块的过渡动画
	GuiMode guiMode = GuiMode::Panel;    // 面板 / 竖条多列
	std::vector<int> colScrollY;         // 竖条模式下每个分类列的独立滚动偏移
	std::map<std::string, POINT> colFreeOffsets; // 竖条模式：单个分类列相对自动槽位的自由 XY 偏移（按分类名保存）
	HWND hwnd;
	HWND backdropHwnd = nullptr;         // 桌面遮罩窗口（位于主覆盖层下方，半透明暗化桌面）
	int backdropAlpha = -1;              // 当前遮罩透明度（0..255，-1 = 尚未应用）
	c_rect backdropRect;                 // 遮罩窗口当前矩形

	std::vector<unsigned int> preFb;     // 预乘 Alpha 帧缓冲（GPU 读回，UpdateLayeredWindow 呈现）

	// ---- Toast 通知 ----
	struct Toast {
		std::string key, title, msg, prevTitle, prevMsg;
		int dur; Theme theme; Icon icon;
		unsigned long long start, lastUpdate;
		bool active; int id; c_rect rect;
		float progress, contentT;
		int prevBaseH, prevBaseW;
		int targetBaseW, targetBaseH;
		float visualY;
	};
	std::deque<Toast> queue;
	std::vector<Toast> toasts;
	int nextId;

	// ---- 命中区域（渲染时构建，点击时逆序遍历）----
	struct Hit {
		enum Type {
			ToggleFeat, ExpandFeat, ToggleSetting, StepSetting,
			CloseGui, CloseToast, SelectCat, CaptureShortcut,
			DragPanel, PickColor, RestartFeat, PageSelect,
			SearchBoxClick, ClearSearch, ScrollBar, SelectDropdown, SelectOption, DragSlider,
			FilterModules, ToggleGuiMode, ColumnScrollBar, CancelHotkeyCapture, NoopHit,
			DragCategory
		} type;
		c_rect rect;
		c_rect track;                    // DragSlider：精确滑轨（渲染时写入）
		Feature* feat; Setting* set;
		int dir; int toastId;
		std::string pageName; int optionIndex;
	};
	std::vector<Hit> hits;

	std::recursive_mutex mtx;
	UIStyle style;
	AppearanceOptions appearance;
	NotifyStyle notifyStyle;

	// ---- 设置值编辑请求（弹 Win32 对话框）----
	struct EditRequest { Feature* feat; Setting* set; bool pending; bool isColor; };
	EditRequest editReq;

	// ---- 面板拖拽（面板 / 竖条模式通用，自由拖动整条界面上下左右位移）----
	bool draggingPanel;
	int dragStartX, dragStartY, panelOffsetX, panelOffsetY;

	// ---- 竖条模式：鼠标自由拖动单个分类列到桌面任意 XY 位置 ----
	bool draggingCategory = false;
	int catDragCurrent = -1;
	int catDragStartX = 0, catDragStartY = 0;

	// ---- 滚动条拖拽 ----
	bool draggingScrollBar;
	int scrollDragStartY, scrollDragStartScroll;
	struct ScrollBarInfo { int viewTop, clipH, totalH, barH; } scrollBarInfo;

	// ---- 分类栏滚动条拖拽 ----
	bool draggingCatScrollBar;
	int catScrollDragStartY, catScrollDragStartScroll;
	ScrollBarInfo catScrollBarInfo;

	// ---- 竖条模式列滚动条拖拽 ----
	bool draggingColScrollBar;
	int colScrollCat, colScrollDragStartY, colScrollDragStartScroll;
	ScrollBarInfo colScrollBarInfo;

	// ---- 滑条拖拽（Int/Float 设置）----
	struct SliderDrag { bool active; Feature* feat; Setting* set; c_rect track; } sliderDrag;

	int mouseX, mouseY;
	std::string hoveredDesc;
	unsigned long long lastFrameTime;
	unsigned long long lastTickTime;
	c_rect clipRect;
	c_rect contentRect;                  // 本帧非透明内容包围盒（GPU 读回 + 后处理作用区域）
	c_rect lastContentRect;              // 上一帧内容包围盒（与 contentRect 并集读回，避免残留）
	float systemScale;

	// ---- 原地搜索 ----
	bool searchActive;
	c_rect searchBoxRect;
	unsigned long long lastCursorBlink;
	bool cursorVisible;

	// ---- 动画 ----
	bool guiAnimTarget;
	float guiAnim;
	float catSwitchT;
	int prevSelCat;
	float animDt;
	float shaderClock = 0.0f;            // 后处理 / 背景着色器累计时间（秒）

	// ---- Select 下拉框 ----
	struct SelectDropdownState {
		bool active;
		Feature* feat;
		Setting* set;
		c_rect triggerRect;
		int hoveredOption;
		SelectDropdownState() : active(false), feat(nullptr), set(nullptr), hoveredOption(-1) {}
	} selectDropdown;

	// ---- 快捷键捕获浮层（面板内 GPU 渲染，替代旧 Win32 对话框）----
	struct HotkeyCaptureState {
		bool active = false;
		Feature* target = nullptr;
	} hotkeyCapture;

	GuiContext() : w(0), h(0), init(false), guiVisible(false), selCat(0), scrollY(0), catScrollY(0),
		moduleFilter(0), prevFilter(0), filterAnim(1.0f), hwnd(nullptr),
		nextId(1), draggingPanel(false), dragStartX(0), dragStartY(0), panelOffsetX(0), panelOffsetY(0),
		draggingScrollBar(false), scrollDragStartY(0), scrollDragStartScroll(0), scrollBarInfo{ 0,0,0,0 },
		draggingCatScrollBar(false), catScrollDragStartY(0), catScrollDragStartScroll(0), catScrollBarInfo{ 0,0,0,0 },
		draggingColScrollBar(false), colScrollCat(0), colScrollDragStartY(0), colScrollDragStartScroll(0), colScrollBarInfo{ 0,0,0,0 },
		mouseX(-1), mouseY(-1), lastFrameTime(0), lastTickTime(0), clipRect(0, 0, 0, 0), systemScale(1.0f),
		searchActive(false), lastCursorBlink(0), cursorVisible(true),
		guiAnimTarget(false), guiAnim(0.0f), catSwitchT(1.0f), prevSelCat(0), animDt(16.6f) {
		editReq.pending = false; editReq.isColor = false; editReq.feat = nullptr; editReq.set = nullptr;
		sliderDrag.active = false; sliderDrag.feat = nullptr; sliderDrag.set = nullptr;
	}
};

CGUI_API GuiContext& ctx();
CGUI_API bool& initialized();

struct ThemeColor { unsigned int bg, panel, text, sub, accent, border; };

// 主面板布局（渲染与输入共用，保证命中区域 / 滚动 / 裁剪完全一致）
struct GuiLayout {
	c_rect panel;
	float radius = 0.0f;      // 面板圆角（px）
	float openEase = 0.0f;    // 开合缓动 0..1
	float s = 1.0f;           // 有效缩放（guiScale × DPI × 开合缩放）

	c_rect sidebar, main, header, brand;
	c_rect searchBox, closeBtn, modeBtn;
	c_rect navClip;           // 分类导航可见区域
	int navX = 0, navTop = 0, navW = 0, navItemH = 0, navGap = 0;

	c_rect listClip;          // 功能列表可见区域
	int listX = 0, listW = 0, listTop = 0;
	int footerY = 0;          // 底部状态栏分隔线
};
CGUI_API GuiLayout computeLayout();

// 彗星式竖条多列布局：顶栏 + 每个分类一条竖栏（每栏独立滚动 / GPU 背景）
struct ColumnLayout {
	int catIndex = 0;
	c_rect rect, header, viewport;
	int totalH = 0;
	int scrollY = 0;
	int maxScroll = 0;
};
struct ColumnsLayout {
	bool valid = false;
	float s = 1.0f;
	float openEase = 0.0f;
	c_rect topBar, brand, searchBox, filterBar, filterAll, filterActive, modeBtn, closeBtn;
	std::vector<ColumnLayout> columns;
};
CGUI_API ColumnsLayout computeColumnsLayout();

// 背景着色器需要绘制的区域（面板模式 1 个；竖条模式 = 顶栏 + 每一条竖栏）
struct ShaderRegion { c_rect rect; float radius = 0.0f; };
CGUI_API std::vector<ShaderRegion> computeShaderRegions(float& openEase);

// ---- util：纯工具（混色 / 编码 / 插值 / 时间）----
namespace util {
ThemeColor getTheme(Theme th, unsigned char alpha);
std::wstring toWide(const std::string& s);
}

// ---- draw：GPU 绘图基元（D3D11 + Direct2D/DirectWrite）----
namespace draw {
void drawText(c_rect r, const std::string& text, unsigned int color, unsigned int align, int fontSize = 15, int weight = FW_NORMAL);
void putPixel(int x, int y, unsigned int col);
void fillRect(c_rect r, unsigned int col);
void drawRect(c_rect r, unsigned int col, int w = 1);
void drawLine(float x1, float y1, float x2, float y2, unsigned int col, float thickness = 1.0f);   // 直线
void drawRoundRect(c_rect r, int rad, unsigned int col);                       // 填充圆角矩形
void drawRoundRectGradient(c_rect r, int rad, unsigned int topColor, unsigned int bottomColor, bool vertical = true);  // 渐变填充
void strokeRoundRect(c_rect r, int rad, float thickness, unsigned int col);    // 圆角描边
void drawSoftShadow(c_rect r, int rad, int blur, unsigned int col);            // 柔和投影（多层圆角衰减）
void drawRoundedIconBox(c_rect iconRc, int radius, unsigned int iconBg, const std::string& ch, int chFont, unsigned int chColor = CG_RGB(255, 255, 255));
void drawFadingText2(int x, int y, int w, int h,
	float ctEase, float progressEase, unsigned int baseTextColor,
	const std::string& prevTitle, const std::string& prevMsg,
	const std::string& title, const std::string& msg,
	int fontTitle, int fontMsg,
	bool expandedNow, bool expandedPrev,
	int linePadY = 0, int titlePadYTop = 0,
	bool multiLineMsg = false, int* outMsgLines = nullptr);
void drawToggle(c_rect r, float onFrac, unsigned int borderCol);
int measureWrappedLines(const std::string& text, int fontPx, int widthPx);     // DWrite 换行测量
int measureTextWidth(const std::string& text, int fontPx, int weight = 400);   // DWrite 单行宽度测量（光标定位）
void addHit(int type, c_rect rect, Feature* f, Setting* s, int dir, int tid, const std::string& page);
inline void addHit(int type, c_rect rect, Feature* f = nullptr, Setting* s = nullptr, int dir = 0, int tid = 0) { addHit(type, rect, f, s, dir, tid, std::string()); }
}

// ---- anim：状态推进（无绘制）----
namespace anim {
void updateToasts();
void updateAnims();
}

// ---- render：渲染（调用 draw，构建命中区域）----
namespace render {
void renderToast();
bool featureMatchesSearch(Feature* f, const std::string& query);
void renderPageTabs(Feature* f, int x, int y, int w, const ThemeColor& tc, float s);
int renderFeatureRow(Feature* f, int x, int y, int w, int indent, const ThemeColor& tc, const std::string& searchFilter, float s);
int measureFeatureHeight(Feature* f, int w, float s, const std::string& searchFilter);   // 与 renderFeatureRow 高度一致（滚动/命中测量）
int measureColumnFeature(Feature* f, int w, float s, const std::string& searchFilter);   // 竖条模式单模块高度
int measureColumnContent(const std::string& category, int w, float s, const std::string& searchFilter);   // 竖条模式整列内容高度
int renderColumnFeature(Feature* f, int x, int y, int w, int indent, const ThemeColor& tc, const std::string& searchFilter, float s);
void renderClickGui();
void renderClickGuiColumns();
void renderSelectDropdownOverlay();
void renderHotkeyCaptureOverlay();   // 快捷键捕获模态浮层
void renderAll();
void computePanelLayout(c_rect& panel, float& radiusPx, float& openEase);   // 面板几何（含开合动画）
}

// ---- 设置值变更 ----
void changeSetting(Setting* s, int dir);
void autoSaveIfEnabled();

// ---- Win32 对话框 ----
COLORREF ShowColorPicker(COLORREF init);
std::string ShowInputDialog(const std::string& title, const std::string& def);
void processEditRequest();

// ---- 快捷键捕获（面板内浮层，Input.cpp）----
void startHotkeyCapture(Feature* target);
void cancelHotkeyCapture();
void applyCapturedHotkey(Feature* target, int vk, bool alt, bool ctrl, bool shift);   // Dialogs.cpp：写入设置并刷新热键

// ---- 命中处理 / 交互 ----
bool handleClick(int x, int y, int dir = 1);
bool isInteractive(int x, int y);
void enterSearchMode();
void exitSearchMode();

// ---- 全局热键线程 ----
void StartHotkeyThread();
void StopHotkeyThread();

// ---- GPU 后端（Rhi.cpp：D3D11 + Direct2D/DirectWrite 设备与呈现）----
// 仅使用基础类型，避免本头依赖 COM 头；完整接口见 Rhi.h。
namespace rhi {
bool init();                                        // 创建 D3D11 设备（硬件 → WARP 回退）与 D2D/DWrite
void shutdown();
bool ensureSize(int w, int h);                      // 帧缓冲尺寸变化时重建纹理
bool beginFrame();                                  // 清屏 + D2D BeginDraw
bool endFrame();                                    // 弹空裁剪栈 + D2D EndDraw
void syncClip(const c_rect& r);                     // 同步 D2D 轴对齐裁剪
void clearRenderTarget(int idx);                    // 清空 RT0/RT1（竖条逐栏背景合成用）
bool readbackRegion(const c_rect& reg, std::vector<unsigned int>& full);   // GPU → CPU 读回（预乘 BGRA）
} // namespace rhi

// ---- HLSL 着色器管线（Shaders.cpp）----
void runBackgroundPass(GuiContext& c, const c_rect& panel, float timeSec, float dtSec);   // GUI 绘制前执行（背景）
void runBackgroundRegions(GuiContext& c, const std::vector<ShaderRegion>& regions, float openEase, float timeSec, float dtSec);   // 竖条模式逐区域背景
void runShaderPasses(GuiContext& c, float timeSec, float dtSec);   // endFrame 之后、readback 之前调用
bool anyShaderPassEnabled();                        // 是否存在启用的 pass（驱动逐帧重绘）
bool backgroundShaderActive();                      // 背景着色器是否启用并编译成功
void registerBuiltinBackgroundShader();             // 注册内置极光背景（InitGui 调用，幂等）

// ---- 窗口层 ----
void updateLayered();
LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
bool ensureWindow();
void pumpMessages();

} // namespace detail

} // namespace cgui

#endif // CCLICKGUI_INTERNAL_H
