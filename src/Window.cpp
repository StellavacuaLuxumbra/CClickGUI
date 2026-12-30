// CClickGUI 窗口层：全屏分层覆盖窗口（逐像素 Alpha 点击穿透）、
// GPU 渲染 → 脏区域读回 → UpdateLayeredWindow 呈现、
// Per-Monitor V2 DPI 感知、按需重绘、生命周期与主循环。

#include "Internal.h"
#include "Util.h"
#include "Rhi.h"

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#endif

namespace cgui {
namespace detail {

namespace {

// 包围盒合并（并集）
void unionInto(c_rect& a, const c_rect& b) {
	if (util::rectIsEmpty(b)) return;
	if (util::rectIsEmpty(a)) { a = b; return; }
	a.l = std::min(a.l, b.l); a.t = std::min(a.t, b.t);
	a.r = std::max(a.r, b.r); a.b = std::max(a.b, b.b);
}

// 启用 Per-Monitor V2 DPI 感知（失败则回退系统感知）
void enableDpiAwareness() {
	if (SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return;
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE);
	SetProcessDPIAware();
}

[[nodiscard]] float dpiScaleForWindow(HWND hwnd) {
	UINT dpi = 0;
	if (hwnd) dpi = GetDpiForWindow(hwnd);   // Win10 1607+
	if (dpi == 0) {
		HDC hdc = GetDC(nullptr);
		if (hdc) { dpi = GetDeviceCaps(hdc, LOGPIXELSX); ReleaseDC(nullptr, hdc); }
	}
	if (dpi == 0) dpi = 96;
	return dpi / 96.0f;
}

// ---- 桌面遮罩窗口：位于主覆盖层下方，半透明黑色 LWA_ALPHA，点击穿透 ----
void createBackdropWindow(GuiContext& c) {
	if (c.backdropHwnd || !c.hwnd) return;
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = DefWindowProcW;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
	wc.lpszClassName = L"CClickGuiBackdrop";
	RegisterClassExW(&wc);
	RECT wr = {};
	GetWindowRect(c.hwnd, &wr);
	int bw = std::max(1, (int)(wr.right - wr.left));
	int bh = std::max(1, (int)(wr.bottom - wr.top));
	c.backdropHwnd = CreateWindowExW(
		WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
		L"CClickGuiBackdrop", L"", WS_POPUP, wr.left, wr.top, bw, bh,
		nullptr, nullptr, wc.hInstance, nullptr);
	if (c.backdropHwnd) {
		c.backdropRect.set(wr.left, wr.top, bw, bh);
		c.backdropAlpha = -1;
		ShowWindow(c.backdropHwnd, SW_HIDE);
	}
}

void updateBackdropWindow(GuiContext& c) {
	if (!c.hwnd) return;
	if (!c.backdropHwnd) createBackdropWindow(c);
	if (!c.backdropHwnd) return;
	float dim = std::clamp(c.appearance.backdropDim, 0.0f, 0.92f);
	float ease = util::easeOutCubic(std::clamp(c.guiAnim, 0.0f, 1.0f));
	int alpha = (int)(dim * ease * 255.0f + 0.5f);
	if (alpha <= 0) {
		if (c.backdropAlpha != 0) {
			ShowWindow(c.backdropHwnd, SW_HIDE);
			c.backdropAlpha = 0;
		}
		return;
	}
	RECT wr = {};
	GetWindowRect(c.hwnd, &wr);
	int ww = std::max(1, (int)(wr.right - wr.left));
	int hh = std::max(1, (int)(wr.bottom - wr.top));
	c_rect want(wr.left, wr.top, ww, hh);
	bool needPlace = (want != c.backdropRect) || !IsWindowVisible(c.backdropHwnd);
	if (needPlace) {
		// 保持主覆盖层在遮罩之上，遮罩紧随其后
		SetWindowPos(c.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
		SetWindowPos(c.backdropHwnd, c.hwnd, want.l, want.t, want.width(), want.height(),
			SWP_NOACTIVATE | SWP_SHOWWINDOW);
		c.backdropRect = want;
		InvalidateRect(c.backdropHwnd, nullptr, TRUE);
		UpdateWindow(c.backdropHwnd);
	}
	if (alpha != c.backdropAlpha) {
		SetLayeredWindowAttributes(c.backdropHwnd, 0, (BYTE)alpha, LWA_ALPHA);
		c.backdropAlpha = alpha;
	}
}

} // anonymous namespace

// ----------------------------------------------------------------------------
// 帧呈现：脏检查 → GPU 渲染 → HLSL 后处理 → 脏区域读回 → UpdateLayeredWindow
// ----------------------------------------------------------------------------
void updateLayered() {
	GuiContext& c = ctx();
	if (!c.hwnd || c.w <= 0 || c.h <= 0) return;

	// 鼠标位置（悬停高亮依赖）
	POINT pt;
	GetCursorPos(&pt);
	ScreenToClient(c.hwnd, &pt);
	static int s_lastMouseX = -1, s_lastMouseY = -1;
	int mx = pt.x, my = pt.y;
	bool mouseMoved = (mx != s_lastMouseX || my != s_lastMouseY);
	s_lastMouseX = mx; s_lastMouseY = my;
	c.mouseX = mx; c.mouseY = my;

	// 先推进动画（面板开合 / 展开 / 开关等），再据此决定脏检查、背景区域与是否绘制。
	// 必须在背景着色器之前更新 guiAnim，否则关闭动画最后一帧可能只画出背景却没有 GUI，
	// 导致关闭后残留一层面板背景。renderAll() 不再重复推进动画。
	anim::updateAnims();

	// 桌面遮罩：随开合动画淡入淡出，独立分层窗口置于主覆盖层下方
	updateBackdropWindow(c);

	bool hasToasts = false;
	{
		std::lock_guard<std::recursive_mutex> lock(c.mtx);
		hasToasts = !c.toasts.empty() || !c.queue.empty();
	}
	bool hasPendingAnim = (c.guiAnim > 0.001f && c.guiAnim < 0.999f)
		|| (c.catSwitchT < 0.999f && c.catSwitchT > 0.001f)
		|| (c.filterAnim < 0.999f && c.filterAnim > 0.001f);
	bool guiDrawRequested = c.guiVisible || hasPendingAnim;
	// 上一帧仍有内容区域时，即使动画刚结束也需要再渲染并读回一次空帧，
	// 把消失的 GUI / 背景 / Toast 区域清成透明，避免关闭后残留残影。
	bool hasLastContent = !util::rectIsEmpty(c.lastContentRect);
	// 有可见内容时，启用的 HLSL pass（可能基于时间做动画）驱动逐帧重绘
	bool dirty = guiDrawRequested || hasToasts || c.editReq.pending || mouseMoved || hasLastContent
		|| ((guiDrawRequested || hasToasts) && anyShaderPassEnabled());
	if (!dirty) return;

	std::lock_guard<std::recursive_mutex> lock(c.mtx);

	if (!rhi::ensureSize(c.w, c.h)) return;
	if (!rhi::beginFrame()) return;

	// 着色器时间基准（背景 / 后处理共用）
	float dtSec = c.animDt / 1000.0f;
	if (dtSec <= 0.0f) dtSec = 0.016f;
	if (dtSec > 0.25f) dtSec = 0.25f;
	c.shaderClock += dtSec;

	// 背景着色器：GUI 绘制前在 GPU 上绘制面板 / 竖条背景
	float openEase = 0.0f;
	std::vector<ShaderRegion> regions = computeShaderRegions(openEase);
	if (c.guiAnim > 0.001f && !regions.empty()) {
		if (c.guiMode == GuiMode::Columns) {
			runBackgroundRegions(c, regions, openEase, c.shaderClock, dtSec);
		} else {
			rhi::setPanelInfo(regions[0].rect, regions[0].radius, openEase);
			runBackgroundPass(c, regions[0].rect, c.shaderClock, dtSec);
		}
	}

	rhi::beginDraw();
	render::renderAll();
	if (!rhi::endFrame()) return;

	// GPU HLSL 后处理（直通 Alpha ping-pong，最终预乘回 RT0）
	runShaderPasses(c, c.shaderClock, dtSec);

	// 读回本帧与上一帧内容包围盒的并集（防止内容消失处残留旧像素）
	c_rect readRegion = c.lastContentRect;
	unionInto(readRegion, c.contentRect);
	c.lastContentRect = c.contentRect;
	if (!util::rectIsEmpty(readRegion))
		rhi::readbackRegion(readRegion, c.preFb);

	// 帧内容与鼠标均未变化则跳过呈现
	static std::vector<unsigned int> s_lastFb;
	size_t requiredSize = (size_t)c.w * c.h;
	if (s_lastFb.size() != requiredSize) s_lastFb.assign(requiredSize, 0);
	bool fbIdentical = (requiredSize > 0 && requiredSize == s_lastFb.size()
		&& !memcmp(s_lastFb.data(), c.preFb.data(), requiredSize * sizeof(unsigned int)));
	if (fbIdentical && !mouseMoved) return;
	if (requiredSize == s_lastFb.size() && !c.preFb.empty()) {
		memcpy(s_lastFb.data(), c.preFb.data(), requiredSize * sizeof(unsigned int));
	}

	HDC screen = GetDC(nullptr);
	HDC mem = CreateCompatibleDC(screen);

	BITMAPINFO bmi = {};
	bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth = c.w;
	bmi.bmiHeader.biHeight = -c.h;
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 32;

	void* bits = nullptr;
	HBITMAP dib = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);

	if (dib && bits && !c.preFb.empty()) {
		size_t copySize = std::min(c.preFb.size(), requiredSize) * sizeof(unsigned int);
		memcpy(bits, c.preFb.data(), copySize);
		HGDIOBJ old = SelectObject(mem, dib);

		POINT dst = { 0, 0 };
		SIZE size = { c.w, c.h };
		POINT src = { 0, 0 };
		BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };

		UpdateLayeredWindow(c.hwnd, screen, &dst, &size, mem, &src, 0, &blend, ULW_ALPHA);

		SelectObject(mem, old);
	}

	if (dib) DeleteObject(dib);
	DeleteDC(mem);
	ReleaseDC(nullptr, screen);
}

// ----------------------------------------------------------------------------
// 消息泵
// ----------------------------------------------------------------------------
void pumpMessages() {
	MSG msg;
	while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
}

// ----------------------------------------------------------------------------
// 创建全屏分层覆盖窗口（置顶、不抢焦点、不出现在任务栏）
// ----------------------------------------------------------------------------
bool ensureWindow() {
	GuiContext& c = ctx(); if (c.hwnd) return true;
	WNDCLASSEXW wc = {}; wc.cbSize = sizeof(wc); wc.lpfnWndProc = OverlayWndProc; wc.hInstance = GetModuleHandleW(nullptr);
	wc.lpszClassName = L"CClickGuiOverlay"; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassExW(&wc);

	RECT workArea;
	SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0);
	int w = workArea.right - workArea.left;
	int h = workArea.bottom - workArea.top;
	if (w <= 0 || h <= 0) { w = GetSystemMetrics(SM_CXSCREEN); h = GetSystemMetrics(SM_CYSCREEN); }
	if (w <= 0) w = 1920;
	if (h <= 0) h = 1080;

	c.w = w;
	c.h = h;
	c.preFb.resize((size_t)w * h, 0);
	c.clipRect = c_rect(0, 0, w - 1, h - 1);
	c.lastContentRect = c_rect(0, 0, 0, 0);

	c.hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
		L"CClickGuiOverlay", L"CClickGUI", WS_POPUP,
		workArea.left, workArea.top, w, h,
		nullptr, nullptr, wc.hInstance, nullptr);
	if (!c.hwnd) return false;

	// Per-Monitor V2：按窗口所在显示器 DPI 缩放
	c.systemScale = dpiScaleForWindow(c.hwnd);

	ShowWindow(c.hwnd, SW_SHOWNOACTIVATE);
	SetWindowPos(c.hwnd, HWND_TOPMOST, workArea.left, workArea.top, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
	createBackdropWindow(c);
	return true;
}

} // namespace detail

// ============================================================================
// 公开 API：生命周期
// ============================================================================
bool InitGui(int w, int h) {
	detail::enableDpiAwareness();
	RegisterCoreFeatures();
	detail::StartHotkeyThread();
	auto& c = detail::ctx();
	std::lock_guard<std::recursive_mutex> lock(c.mtx);
	if (c.init) return true;

	if (w <= 0 || h <= 0) {
		RECT workArea;
		SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0);
		w = workArea.right - workArea.left;
		h = workArea.bottom - workArea.top;
		if (w <= 0) w = GetSystemMetrics(SM_CXSCREEN);
		if (h <= 0) h = GetSystemMetrics(SM_CYSCREEN);
		if (w <= 0) w = 1920;
		if (h <= 0) h = 1080;
	}

	// GPU 后端（D3D11 硬件 → WARP 回退）
	if (!detail::rhi::init()) return false;
	// 注册内置极光背景（用户可用 SetBackgroundShader 替换）
	detail::registerBuiltinBackgroundShader();
	c.w = w;
	c.h = h;
	c.preFb.resize((size_t)w * h, 0);
	c.clipRect = c_rect(0, 0, w - 1, h - 1);
	c.systemScale = detail::dpiScaleForWindow(nullptr);

	detail::initialized() = true;
	c.init = true;
	return true;
}

void ShutdownGui() {
	detail::exitSearchMode();
	detail::StopHotkeyThread();
	auto& c = detail::ctx(); HWND hwnd = nullptr, backdrop = nullptr;
	{
		std::lock_guard<std::recursive_mutex> lock(c.mtx);
		hwnd = c.hwnd; c.hwnd = nullptr;
		backdrop = c.backdropHwnd; c.backdropHwnd = nullptr;
		c.backdropAlpha = -1; c.backdropRect = c_rect(0, 0, 0, 0);
		c.init = false; c.preFb.clear();
	}
	if (hwnd) DestroyWindow(hwnd);
	if (backdrop) DestroyWindow(backdrop);
	detail::rhi::shutdown();
	detail::initialized() = false;
}

void Tick() {
	auto& c = detail::ctx();
	unsigned long long now = detail::util::nowMs();
	if (now - c.lastTickTime < 16) return;   // ~60fps 限流
	c.lastTickTime = now;
	if (!c.init) return;
	detail::pumpMessages();
	{ std::lock_guard<std::recursive_mutex> lock(c.mtx); detail::ensureWindow(); }
	detail::processEditRequest();
	detail::updateLayered();

	// 统一驱动「无 worker 线程」视觉类 Feature 的 onTick（UI 线程节奏）
	try {
		for (Feature* f : Registry::instance().allFeatures()) {
			if (!f) continue;
			if (!f->enabled) continue;
			if (!f->onTick) continue;
			if (f->isThreadRunning()) continue;   // 有 worker 线程的自己会调
			try { f->onTick(*f); } catch (...) {}
		}
	} catch (...) {}
}

} // namespace cgui
