// CClickGUI 交互层：命中点击分发、面板拖拽、滚动（滚轮 + 滚动条拖拽）、
// 滑条拖拽取值、原地搜索的键盘输入（焦点借取 / 归还）。

#include "Internal.h"
#include "Util.h"

namespace cgui {
namespace detail {

using namespace util;
using namespace draw;
using namespace render;

// ----------------------------------------------------------------------------
// 设置值步进（右键 / 无滑条时）
// ----------------------------------------------------------------------------
void changeSetting(Setting* s, int dir) {
	if (!s) return;
	if (s->type == SettingType::Bool) s->setBool(!s->asBool());
	else if (s->type == SettingType::Int) { int v = s->asInt() + (int)s->step * dir; v = std::max((int)s->minVal, std::min((int)s->maxVal, v)); s->setInt(v); }
	else if (s->type == SettingType::Float) { float v = s->asFloat() + s->step * dir; v = std::max(s->minVal, std::min(s->maxVal, v)); s->setFloat(v); }
	else if (s->type == SettingType::Select) { s->cycleSelect(dir); }
	autoSaveIfEnabled();
}

// ----------------------------------------------------------------------------
// 让指定分类在左侧分类栏中可见（仅在选中项变化时调用，滚轮滚动位置不会被抢回）
// ----------------------------------------------------------------------------
// 切换分类：记录动画起点，让侧栏滑块从旧位置滑到新位置
static void selectCategory(GuiContext& c, int catIndex) {
	if (c.selCat == catIndex) return;
	c.prevSelCat = c.selCat;
	c.selCat = catIndex;
	c.catSwitchT = 0.0f;
}

static void ensureCategoryVisible(int catIndex) {
	GuiContext& c = ctx();
	auto cats = Registry::instance().categories();
	if (catIndex < 0 || catIndex >= (int)cats.size()) return;
	GuiLayout L = computeLayout();
	int stride = L.navItemH + L.navGap;
	int clipH = L.navClip.height();
	int totalH = (int)cats.size() * stride - L.navGap;
	if (totalH <= clipH) { c.catScrollY = 0; return; }
	int top = catIndex * stride;
	int bottom = top + L.navItemH;
	if (top < c.catScrollY) c.catScrollY = top;
	if (bottom > c.catScrollY + clipH) c.catScrollY = bottom - clipH;
	c.catScrollY = std::clamp(c.catScrollY, 0, totalH - clipH);
}

// ----------------------------------------------------------------------------
// 滑条取值：x 坐标 → 区间值
//   • 视觉 uiValue 连续跟随鼠标（假高精度小数，显示两位小数）
//   • 实际 value 仍按 step 量化，模块逻辑不受影响
// ----------------------------------------------------------------------------
static void setSliderValueFromX(Setting* s, int x, const c_rect& track) {
	if (!s || track.r <= track.l) return;
	float floorV = std::min(s->minVal, s->maxVal);
	float ceilV = std::max(s->minVal, s->maxVal);
	float frac = std::clamp((float)(x - track.l) / (float)(track.r - track.l), 0.0f, 1.0f);
	float raw = s->minVal + frac * (s->maxVal - s->minVal);
	raw = std::clamp(raw, floorV, ceilV);
	float quant = raw;
	if (s->step > 0.0f) quant = std::floor(quant / s->step + 0.5f) * s->step;
	quant = std::clamp(quant, floorV, ceilV);
	float actual = quant;
	if (s->type == SettingType::Int) {
		int iv = (int)(quant + (quant >= 0 ? 0.5f : -0.5f));
		s->setInt(iv);
		actual = (float)iv;
	} else {
		s->setFloat(quant);
	}
	// 平滑视觉：拖动期间不重置，填充/手柄/数值直接取 uiValue
	s->uiValue = std::clamp(raw, floorV, ceilV);
	s->uiLastActual = actual;
	s->uiSmooth = true;
	autoSaveIfEnabled();
}

// ----------------------------------------------------------------------------
// 键盘焦点借用（搜索框与快捷键捕获共用）：临时移除 WS_EX_NOACTIVATE、
// 激活覆盖窗口并取得焦点；退出时归还给先前的前台窗口。
// ----------------------------------------------------------------------------
static HWND s_prevForeground = nullptr;
static bool s_focusStolen = false;
static wchar_t s_pendingSurrogate = 0;

static void stealKeyboardFocus() {
	if (s_focusStolen) return;
	GuiContext& c = ctx();
	if (!c.hwnd) return;
	DWORD cur = GetCurrentThreadId();
	s_prevForeground = GetForegroundWindow();
	DWORD prev = s_prevForeground ? GetWindowThreadProcessId(s_prevForeground, nullptr) : 0;
	if (prev && prev != cur) AttachThreadInput(cur, prev, TRUE);
	LONG_PTR ex = GetWindowLongPtrW(c.hwnd, GWL_EXSTYLE);
	SetWindowLongPtrW(c.hwnd, GWL_EXSTYLE, ex & ~WS_EX_NOACTIVATE);
	SetForegroundWindow(c.hwnd);
	SetFocus(c.hwnd);
	if (prev && prev != cur) AttachThreadInput(cur, prev, FALSE);
	s_focusStolen = true;
}

static void restoreKeyboardFocus() {
	if (!s_focusStolen) return;
	s_focusStolen = false;
	GuiContext& c = ctx();
	if (c.hwnd) {
		DWORD cur = GetCurrentThreadId();
		DWORD prev = s_prevForeground ? GetWindowThreadProcessId(s_prevForeground, nullptr) : 0;
		if (prev && prev != cur) AttachThreadInput(cur, prev, TRUE);
		LONG_PTR ex = GetWindowLongPtrW(c.hwnd, GWL_EXSTYLE);
		SetWindowLongPtrW(c.hwnd, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
		if (s_prevForeground && IsWindow(s_prevForeground)) {
			SetForegroundWindow(s_prevForeground);
			SetFocus(s_prevForeground);
		} else {
			SetFocus(nullptr);
		}
		if (prev && prev != cur) AttachThreadInput(cur, prev, FALSE);
	}
	s_prevForeground = nullptr;
}

void enterSearchMode() {
	GuiContext& c = ctx();
	if (!c.hwnd || c.searchActive) return;
	c.searchActive = true;
	c.lastCursorBlink = nowMs();
	c.cursorVisible = true;
	stealKeyboardFocus();
}

void exitSearchMode() {
	GuiContext& c = ctx();
	if (!c.searchActive) return;
	c.searchActive = false;
	s_pendingSurrogate = 0;
	restoreKeyboardFocus();
}

// ----------------------------------------------------------------------------
// 快捷键捕获（面板内浮层，非阻塞）
// ----------------------------------------------------------------------------
void startHotkeyCapture(Feature* target) {
	GuiContext& c = ctx();
	if (!target || c.hotkeyCapture.active) return;
	exitSearchMode();   // 互斥：同一时刻只占用一处键盘
	c.hotkeyCapture.active = true;
	c.hotkeyCapture.target = target;
	stealKeyboardFocus();
	updateLayered();
}

void cancelHotkeyCapture() {
	GuiContext& c = ctx();
	if (!c.hotkeyCapture.active) return;
	c.hotkeyCapture.active = false;
	c.hotkeyCapture.target = nullptr;
	restoreKeyboardFocus();
}

static void searchAppendChar(wchar_t ch) {
	wchar_t pair[3];
	std::string utf8;
	if (ch >= 0xD800 && ch <= 0xDBFF) { s_pendingSurrogate = ch; return; }
	if (ch >= 0xDC00 && ch <= 0xDFFF) {
		if (s_pendingSurrogate) { pair[0] = s_pendingSurrogate; pair[1] = ch; pair[2] = 0; s_pendingSurrogate = 0; }
		else return;
	} else { pair[0] = ch; pair[1] = 0; }
	int n = WideCharToMultiByte(CP_UTF8, 0, pair, -1, nullptr, 0, nullptr, nullptr);
	if (n <= 1) return;
	std::vector<char> buf(n);
	WideCharToMultiByte(CP_UTF8, 0, pair, -1, buf.data(), n, nullptr, nullptr);
	searchText.append(buf.data(), n - 1);
	if (searchText.size() > 128) searchText.resize(128);
}

// ----------------------------------------------------------------------------
// 点击处理（dir: 1=左键, -1=右键）。逆序遍历命中区域。
// ----------------------------------------------------------------------------
bool handleClick(int x, int y, int dir) {
	GuiContext& c = ctx();
	std::lock_guard<std::recursive_mutex> lock(c.mtx);

	// 点击搜索框之外 → 先退出搜索输入模式（保留过滤文本）
	if (c.searchActive && !c.searchBoxRect.contains(x, y)) exitSearchMode();

	for (auto it = c.hits.rbegin(); it != c.hits.rend(); ++it) {
		if (!it->rect.contains(x, y)) continue;
		switch (it->type) {
		case GuiContext::Hit::SelectDropdown:
			if (it->feat && it->set) {
				if (c.selectDropdown.active && c.selectDropdown.set == it->set) {
					c.selectDropdown.active = false;
					c.selectDropdown.feat = nullptr;
					c.selectDropdown.set = nullptr;
				} else {
					c.selectDropdown.active = true;
					c.selectDropdown.feat = it->feat;
					c.selectDropdown.set = it->set;
					c.selectDropdown.hoveredOption = -1;
				}
			}
			return true;
		case GuiContext::Hit::SelectOption:
			if (it->set) {
				it->set->selectIndex(it->optionIndex);
				c.selectDropdown.active = false;
				c.selectDropdown.feat = nullptr;
				c.selectDropdown.set = nullptr;
				autoSaveIfEnabled();
			}
			return true;
		case GuiContext::Hit::ToggleFeat:
			if (it->feat) {
				if (dir > 0) {
					it->feat->toggle();
					if (!searchText.empty()) {
						// 搜索模式下点击功能 → 跳转到其所在分类
						auto cats = Registry::instance().categories();
						for (size_t i = 0; i < cats.size(); ++i) {
							if (cats[i] == it->feat->category) {
								selectCategory(c, (int)i);
								ensureCategoryVisible(c.selCat);
								break;
							}
						}
						exitSearchMode();
						searchText.clear();
					}
				} else {
					it->feat->expanded = !it->feat->expanded;
				}
			}
			return true;
		case GuiContext::Hit::ExpandFeat:
			if (it->feat) it->feat->expanded = !it->feat->expanded;
			return true;
		case GuiContext::Hit::ToggleSetting:
			changeSetting(it->set, 1);
			return true;
		case GuiContext::Hit::StepSetting:
			// String：左键弹编辑框；数值：左键弹编辑框 / 右键步进
			if (dir > 0) { c.editReq.feat = it->feat; c.editReq.set = it->set; c.editReq.pending = true; c.editReq.isColor = false; }
			else changeSetting(it->set, -1);
			return true;
		case GuiContext::Hit::DragSlider: {
			if (it->set) {
				c_rect track = it->track;
				if (track.width() <= 1 || track.height() <= 1) {
					float s = std::max(0.6f, c.style.guiScale * c.systemScale);
					int inset = (int)(12 * s + 0.5f);
					track.l = it->rect.l + inset; track.r = it->rect.r - inset;
					track.t = it->rect.t; track.b = it->rect.b;
				}
				if (dir > 0) {
					setSliderValueFromX(it->set, x, track);
					c.sliderDrag.active = true;
					c.sliderDrag.feat = it->feat;
					c.sliderDrag.set = it->set;
					c.sliderDrag.track = track;
					SetCapture(c.hwnd);
				} else {
					c.editReq.feat = it->feat; c.editReq.set = it->set; c.editReq.pending = true; c.editReq.isColor = false;
				}
			}
			return true;
		}
		case GuiContext::Hit::PickColor:
			if (it->feat && it->set) { c.editReq.feat = it->feat; c.editReq.set = it->set; c.editReq.pending = true; c.editReq.isColor = true; }
			return true;
		case GuiContext::Hit::SelectCat:
			exitSearchMode();
			searchText.clear();
			selectCategory(c, it->dir);
			c.scrollY = 0;
			ensureCategoryVisible(c.selCat);
			return true;
		case GuiContext::Hit::ToggleGuiMode:
			SetGuiMode(c.guiMode == GuiMode::Panel ? GuiMode::Columns : GuiMode::Panel);
			return true;
		case GuiContext::Hit::ColumnScrollBar: {
			ColumnsLayout L = computeColumnsLayout();
			for (const auto& col : L.columns) {
				if (col.catIndex != it->dir) continue;
				int viewH = col.viewport.height();
				if (col.totalH <= viewH || viewH <= 0) break;
				int barW = std::max(3, (int)(4 * L.s));
				int barH = std::max((int)(22 * L.s), viewH * viewH / col.totalH);
				int barPos = (viewH - barH) * col.scrollY / std::max(1, col.totalH - viewH);
				c_rect bar(col.rect.r - (int)(7 * L.s), col.viewport.t + barPos, barW, barH);
				if (bar.contains(x, y)) {
					c.draggingColScrollBar = true;
					c.colScrollCat = col.catIndex;
					c.colScrollDragStartY = y;
					c.colScrollDragStartScroll = col.scrollY;
					c.colScrollBarInfo = { col.viewport.t, viewH, col.totalH, barH };
					SetCapture(c.hwnd);
				} else {
					int newScroll = (col.totalH - viewH) * (y - col.viewport.t - barH / 2) / (viewH - barH);
					newScroll = std::max(0, std::min(col.totalH - viewH, newScroll));
					if (col.catIndex >= 0 && col.catIndex < (int)c.colScrollY.size())
						c.colScrollY[col.catIndex] = newScroll;
				}
				break;
			}
			return true;
		}
		case GuiContext::Hit::FilterModules: {
			int nf = (it->dir == 1) ? 1 : 0;
			if (nf != c.moduleFilter) {
				c.prevFilter = c.moduleFilter;
				c.moduleFilter = nf;
				c.filterAnim = 0.0f;
			}
			c.scrollY = 0;
			return true;
		}
		case GuiContext::Hit::ClearSearch:
			searchText.clear();
			updateLayered();
			return true;
		case GuiContext::Hit::CloseGui:
			exitSearchMode();
			searchText.clear();
			GetGuiFeature().setEnabled(false);
			return true;
		case GuiContext::Hit::CloseToast:
			for (size_t i = 0; i < c.toasts.size(); ++i) if (c.toasts[i].id == it->toastId) { c.toasts.erase(c.toasts.begin() + i); break; }
			return true;
		case GuiContext::Hit::CaptureShortcut:
			if (it->feat) {
				if (dir < 0) {
					// 右键清除快捷键
					auto* target = it->feat;
					if (auto* vkS = target->findSetting("HotkeyVK")) vkS->setInt(0);
					if (auto a = target->findSetting("HotkeyAlt")) a->setBool(false);
					if (auto a = target->findSetting("HotkeyCtrl")) a->setBool(false);
					if (auto a = target->findSetting("HotkeyShift")) a->setBool(false);
					if (auto* txtS = target->findSetting("ShortcutText")) txtS->setString("无");
					Notify("快捷键已清除", target->name.c_str(), 1500, Theme::Dark, Icon::Info);
					RefreshHotkeyForFeature(target);
					autoSaveIfEnabled();
				} else {
					startHotkeyCapture(it->feat);   // 面板内捕获浮层
				}
			}
			return true;
		case GuiContext::Hit::CancelHotkeyCapture:
			cancelHotkeyCapture();
			updateLayered();
			return true;
		case GuiContext::Hit::NoopHit:
		case GuiContext::Hit::DragCategory:
			return true;
		case GuiContext::Hit::DragPanel:
			c.draggingPanel = true; c.dragStartX = x; c.dragStartY = y; SetCapture(c.hwnd);
			return true;
		case GuiContext::Hit::RestartFeat:
			if (it->feat) it->feat->restart();
			return true;
		case GuiContext::Hit::PageSelect:
			if (it->feat) it->feat->currentPage = it->pageName;
			return true;
		case GuiContext::Hit::ScrollBar: {
			GuiLayout L = computeLayout();
			float s = L.s;
			auto cats = Registry::instance().categories();

			// dir == 1：分类栏滚动条
			if (it->dir == 1) {
				int stride = L.navItemH + L.navGap;
				int clipH = L.navClip.height();
				int totalH = std::max(0, (int)cats.size() * stride - L.navGap);
				if (totalH > clipH && clipH > 0) {
					int barW = std::max(3, (int)(3 * s));
					int barH = std::max((int)(24 * s), clipH * clipH / totalH);
					int barPos = (clipH - barH) * c.catScrollY / (totalH - clipH);
					c_rect bar(L.navX + L.navW + (int)(2 * s), L.navClip.t + barPos, barW, barH);
					if (bar.contains(x, y)) {
						c.draggingCatScrollBar = true;
						c.catScrollDragStartY = y;
						c.catScrollDragStartScroll = c.catScrollY;
						c.catScrollBarInfo = { L.navClip.t, clipH, totalH, barH };
						SetCapture(c.hwnd);
					} else {
						int newScroll = (totalH - clipH) * (y - L.navClip.t - barH / 2) / (clipH - barH);
						c.catScrollY = std::max(0, std::min(totalH - clipH, newScroll));
					}
				}
				return true;
			}

			// 与渲染共用高度测量（不再临时绘制一遍）
			int clipH = L.listClip.height();
			int totalH = 0;
			std::string currentSearch = searchText;
			if (c.selCat >= 0 && c.selCat < (int)cats.size()) {
				for (auto* f : Registry::instance().allFeatures()) {
					if (!f || !f->visibleInClickGui) continue;
					if (!currentSearch.empty()) {
						if (!featureMatchesSearch(f, currentSearch)) continue;
					} else {
						if (f->category != cats[c.selCat]) continue;
					}
					if (c.moduleFilter == 1 && !f->enabled.load()) continue;
					totalH += measureFeatureHeight(f, L.listW, s, currentSearch);
				}
			}

			if (totalH > clipH && clipH > 0) {
				int barW = std::max(3, (int)(5 * s));
				int barH = std::max((int)(26 * s), clipH * clipH / totalH);
				int barPos = (clipH - barH) * c.scrollY / (totalH - clipH);
				c_rect bar(L.listX + L.listW + (int)(4 * s), L.listClip.t + barPos, barW, barH);
				if (bar.contains(x, y)) {
					c.draggingScrollBar = true;
					c.scrollDragStartY = y;
					c.scrollDragStartScroll = c.scrollY;
					c.scrollBarInfo = { L.listClip.t, clipH, totalH, barH };
					SetCapture(c.hwnd);
				} else {
					int newScroll = (totalH - clipH) * (y - L.listClip.t - barH / 2) / (clipH - barH);
					newScroll = std::max(0, std::min(totalH - clipH, newScroll));
					c.scrollY = newScroll;
				}
			}
			return true;
		}
		case GuiContext::Hit::SearchBoxClick:
			enterSearchMode();
			return true;
		default: break;
		}
	}
	if (c.selectDropdown.active) {
		c.selectDropdown.active = false;
		c.selectDropdown.feat = nullptr;
		c.selectDropdown.set = nullptr;
	}
	return false;
}

bool isInteractive(int x, int y) {
	if (ctx().guiVisible) return true;
	if (ctx().hotkeyCapture.active) return true;
	for (auto& h : ctx().hits) if (h.rect.contains(x, y)) return true;
	return false;
}

// ----------------------------------------------------------------------------
// 分类拖动排序（侧栏分类项 / 竖条模式列头）
// ----------------------------------------------------------------------------
static void beginCategoryDrag(GuiContext& c, int catIndex, bool columns, int x, int y) {
	auto cats = Registry::instance().categories();
	if (catIndex < 0 || catIndex >= (int)cats.size()) return;
	c.draggingCategory = true;
	c.catDragColumns = columns;
	c.catDragCurrent = catIndex;
	c.catDragStartX = x;
	c.catDragStartY = y;
	SetCapture(c.hwnd);
}

static void updateCategoryDrag(GuiContext& c, int x, int y) {
	if (!c.draggingCategory) return;
	auto cats = Registry::instance().categories();
	if (cats.empty()) return;
	c.catDragCurrent = std::clamp(c.catDragCurrent, 0, (int)cats.size() - 1);
	std::string draggedName = cats[c.catDragCurrent];
	std::string selName = (c.selCat >= 0 && c.selCat < (int)cats.size()) ? cats[c.selCat] : draggedName;
	int target = c.catDragCurrent;
	if (c.catDragColumns) {
		ColumnsLayout L = computeColumnsLayout();
		int best = INT_MAX;
		for (const auto& col : L.columns) {
			if (col.catIndex < 0 || col.catIndex >= (int)cats.size()) continue;
			if (col.rect.contains(x, y)) { target = col.catIndex; break; }
			int cx = (col.rect.l + col.rect.r) / 2;
			int d = std::abs(x - cx);
			if (d < best) { best = d; target = col.catIndex; }
		}
	} else {
		GuiLayout L = computeLayout();
		int stride = L.navItemH + L.navGap;
		if (stride > 0) {
			int rel = y - L.navTop + c.catScrollY;
			target = rel < 0 ? 0 : rel / stride;
			target = std::clamp(target, 0, (int)cats.size() - 1);
		}
	}
	if (target == c.catDragCurrent) return;
	Registry::instance().moveCategory(c.catDragCurrent, target);
	auto nc = Registry::instance().categories();
	c.catDragCurrent = target;
	for (int i = 0; i < (int)nc.size(); ++i) {
		if (nc[i] == selName) { c.selCat = i; break; }
	}
	c.prevSelCat = c.selCat;
	c.catSwitchT = 1.0f;
	c.colScrollY.assign(nc.size(), 0);
}

// ----------------------------------------------------------------------------
// 覆盖层窗口过程
// ----------------------------------------------------------------------------
LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
	GuiContext& c = ctx();
	switch (msg) {
		case WM_MOUSEACTIVATE: {
			if (!c.guiVisible) return MA_NOACTIVATE;
			if (c.hotkeyCapture.active) return MA_ACTIVATE;   // 捕获浮层期间允许保持激活
			// 点击搜索框才允许激活（借键盘焦点），其余点击不抢焦点
			DWORD pos = GetMessagePos();
			POINT pt = { GET_X_LPARAM(pos), GET_Y_LPARAM(pos) };
			ScreenToClient(hwnd, &pt);
			if (c.searchBoxRect.contains(pt.x, pt.y)) return MA_ACTIVATE;
			return MA_NOACTIVATE;
		}
		case WM_LBUTTONDOWN: {
			int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
			// 命中最上层命中区后决定是否开始分类拖动（侧栏分类项 / 竖条列头）
			for (auto it = c.hits.rbegin(); it != c.hits.rend(); ++it) {
				if (!it->rect.contains(x, y)) continue;
				if (it->type == GuiContext::Hit::SelectCat)
					beginCategoryDrag(c, it->dir, false, x, y);
				else if (it->type == GuiContext::Hit::DragCategory)
					beginCategoryDrag(c, it->dir, true, x, y);
				break;
			}
			handleClick(x, y, 1);
			updateLayered();
			return 0;
		}
		case WM_RBUTTONDOWN: handleClick(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), -1); updateLayered(); return 0;
		case WM_LBUTTONDBLCLK: {
			int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
			for (auto it = c.hits.rbegin(); it != c.hits.rend(); ++it) {
				if (!it->rect.contains(x, y)) continue;
				if ((it->type == GuiContext::Hit::StepSetting || it->type == GuiContext::Hit::PickColor || it->type == GuiContext::Hit::DragSlider) && it->feat && it->set) {
					c.editReq.feat = it->feat; c.editReq.set = it->set; c.editReq.pending = true;
					c.editReq.isColor = (it->type == GuiContext::Hit::PickColor);
					return 0;
				}
			}
			break;
		}
		case WM_MOUSEMOVE: {
			int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
			if (c.draggingCategory) {
				updateCategoryDrag(c, x, y);
				updateLayered();
			} else if (c.draggingPanel) {
				c.panelOffsetX += x - c.dragStartX;
				c.panelOffsetY += y - c.dragStartY;
				c.panelOffsetX = std::clamp(c.panelOffsetX, -c.w * 2, c.w * 2);
				c.panelOffsetY = std::clamp(c.panelOffsetY, -c.h * 2, c.h * 2);
				c.dragStartX = x;
				c.dragStartY = y;
				updateLayered();
			} else if (c.draggingScrollBar) {
				int deltaY = y - c.scrollDragStartY;
				int denom = c.scrollBarInfo.clipH - c.scrollBarInfo.barH;
				int newScroll = c.scrollDragStartScroll;
				if (denom > 0) newScroll = c.scrollDragStartScroll + (c.scrollBarInfo.totalH - c.scrollBarInfo.clipH) * deltaY / denom;
				newScroll = std::max(0, std::min(c.scrollBarInfo.totalH - c.scrollBarInfo.clipH, newScroll));
				c.scrollY = newScroll;
				updateLayered();
			} else if (c.draggingCatScrollBar) {
				int deltaY = y - c.catScrollDragStartY;
				int denom = c.catScrollBarInfo.clipH - c.catScrollBarInfo.barH;
				int newScroll = c.catScrollDragStartScroll;
				if (denom > 0) newScroll = c.catScrollDragStartScroll + (c.catScrollBarInfo.totalH - c.catScrollBarInfo.clipH) * deltaY / denom;
				newScroll = std::max(0, std::min(c.catScrollBarInfo.totalH - c.catScrollBarInfo.clipH, newScroll));
				c.catScrollY = newScroll;
				updateLayered();
			} else if (c.draggingColScrollBar) {
				int deltaY = y - c.colScrollDragStartY;
				int denom = c.colScrollBarInfo.clipH - c.colScrollBarInfo.barH;
				int newScroll = c.colScrollDragStartScroll;
				if (denom > 0) newScroll = c.colScrollDragStartScroll + (c.colScrollBarInfo.totalH - c.colScrollBarInfo.clipH) * deltaY / denom;
				newScroll = std::max(0, std::min(c.colScrollBarInfo.totalH - c.colScrollBarInfo.clipH, newScroll));
				if (c.colScrollCat >= 0 && c.colScrollCat < (int)c.colScrollY.size())
					c.colScrollY[c.colScrollCat] = newScroll;
				updateLayered();
			} else if (c.sliderDrag.active && c.sliderDrag.set) {
				setSliderValueFromX(c.sliderDrag.set, x, c.sliderDrag.track);
				updateLayered();
			}
			return 0;
		}
		case WM_LBUTTONUP:
		case WM_RBUTTONUP:
			if (c.draggingCategory) c.draggingCategory = false;
			if (c.draggingScrollBar) c.draggingScrollBar = false;
			if (c.draggingCatScrollBar) c.draggingCatScrollBar = false;
			if (c.draggingColScrollBar) c.draggingColScrollBar = false;
			if (c.sliderDrag.active) c.sliderDrag.active = false;
			c.draggingPanel = false;
			ReleaseCapture();
			updateLayered();
			return 0;
		case WM_CAPTURECHANGED:
			if (lp != (LPARAM)hwnd) {
				c.draggingCategory = false;
				c.draggingPanel = false;
				c.draggingScrollBar = false;
				c.draggingCatScrollBar = false;
				c.draggingColScrollBar = false;
				c.sliderDrag.active = false;
			}
			return 0;
		case WM_MOUSEWHEEL: {
			int delta = GET_WHEEL_DELTA_WPARAM(wp);
			// Shift + 滚轮：左右移动界面（竖条 / 面板模式通用）
			if (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) {
				int step = (int)(48.0f * std::max(0.6f, c.systemScale));
				c.panelOffsetX = std::clamp(c.panelOffsetX + (delta > 0 ? -step : step), -c.w * 2, c.w * 2);
				updateLayered();
				return 0;
			}
			if (c.guiMode == GuiMode::Columns) {
				POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
				ScreenToClient(hwnd, &pt);
				ColumnsLayout L = computeColumnsLayout();
				for (const auto& col : L.columns) {
					if (!col.rect.contains(pt.x, pt.y)) continue;
					int viewH = col.viewport.height();
					if (col.maxScroll > 0) {
						int step = std::max(20, viewH / 5);
						int ns = std::clamp(col.scrollY + (delta > 0 ? -step : step), 0, col.maxScroll);
						if (col.catIndex >= 0 && col.catIndex < (int)c.colScrollY.size())
							c.colScrollY[col.catIndex] = ns;
						updateLayered();
					}
					return 0;
				}
				return 0;
			}
			GuiLayout L = computeLayout();
			float s = L.s;
			auto cats = Registry::instance().categories();

			POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
			ScreenToClient(hwnd, &pt);

			// 滚轮位于左侧分类栏时优先滚动分类列表
			if (pt.x >= L.navClip.l && pt.x <= L.navClip.r &&
				pt.y >= L.navClip.t && pt.y <= L.navClip.b) {
				int stride = L.navItemH + L.navGap;
				int clipH = L.navClip.height();
				int catsTotalH = std::max(0, (int)cats.size() * stride - L.navGap);
				if (catsTotalH > clipH) {
					int scrollStep = std::max(20, clipH / 5);
					if (delta > 0) c.catScrollY -= scrollStep;
					else c.catScrollY += scrollStep;
					c.catScrollY = std::max(0, std::min(catsTotalH - clipH, c.catScrollY));
					updateLayered();
					return 0;
				}
			}

			int clipH = L.listClip.height();
			int totalH = 0;
			std::string currentSearch = searchText;
			if (c.selCat >= 0 && c.selCat < (int)cats.size()) {
				for (auto* f : Registry::instance().allFeatures()) {
					if (!f || !f->visibleInClickGui) continue;
					if (!currentSearch.empty()) {
						if (!featureMatchesSearch(f, currentSearch)) continue;
					} else {
						if (f->category != cats[c.selCat]) continue;
					}
					if (c.moduleFilter == 1 && !f->enabled.load()) continue;
					totalH += measureFeatureHeight(f, L.listW, s, currentSearch);
				}
			}

			if (totalH > clipH) {
				int scrollStep = std::max(20, clipH / 5);
				if (delta > 0) c.scrollY -= scrollStep;
				else c.scrollY += scrollStep;
				c.scrollY = std::max(0, std::min(totalH - clipH, c.scrollY));
				updateLayered();
			}
			return 0;
		}
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
			if (c.hotkeyCapture.active) {
				// 快捷键捕获：ESC 取消，修饰键忽略，其余按键即绑定
				int vk = (int)wp;
				if (vk == VK_ESCAPE) { cancelHotkeyCapture(); updateLayered(); return 0; }
				bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
				bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
				bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
				if (vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
					vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
					vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) return 0;
				Feature* target = c.hotkeyCapture.target;
				cancelHotkeyCapture();
				applyCapturedHotkey(target, vk, alt, ctrl, shift);
				updateLayered();
				return 0;
			}
			if (c.searchActive) {
				if (wp == VK_ESCAPE) {
					if (!searchText.empty()) { searchText.clear(); updateLayered(); }
					else exitSearchMode();
					return 0;
				}
				if (wp == VK_RETURN) { exitSearchMode(); return 0; }
				return 0;
			}
			// Ctrl+K：面板打开时快速聚焦搜索
			if (c.guiVisible && wp == 'K' && (GetAsyncKeyState(VK_CONTROL) & 0x8000)) {
				enterSearchMode();
				updateLayered();
				return 0;
			}
			// 方向键：上下左右移动界面（条目过多 / 列超屏时也可拖动空白处移动）
			if (c.guiVisible) {
				int step = (int)(24.0f * std::max(0.6f, c.systemScale));
				bool moved = true;
				switch (wp) {
				case VK_LEFT: c.panelOffsetX -= step; break;
				case VK_RIGHT: c.panelOffsetX += step; break;
				case VK_UP: c.panelOffsetY -= step; break;
				case VK_DOWN: c.panelOffsetY += step; break;
				default: moved = false; break;
				}
				if (moved) {
					c.panelOffsetX = std::clamp(c.panelOffsetX, -c.w * 2, c.w * 2);
					c.panelOffsetY = std::clamp(c.panelOffsetY, -c.h * 2, c.h * 2);
					updateLayered();
				}
				return 0;
			}
			break;
		case WM_CHAR:
		case WM_SYSCHAR:
			if (c.hotkeyCapture.active) return 0;   // 捕获期间吞掉字符输入
			if (c.searchActive) {
				wchar_t ch = (wchar_t)wp;
				if (ch == L'\r' || ch == 27) return 0;
				if (ch == L'\b') {
					if (!searchText.empty()) {
						// 回退一个 UTF-8 字符（回溯跳过全部后续字节 0x80..0xBF）
						size_t cut = searchText.size() - 1;
						while (cut > 0 && ((unsigned char)searchText[cut] & 0xC0) == 0x80) --cut;
						searchText.resize(cut);
						updateLayered();
					}
					return 0;
				}
				if (ch >= 32) { searchAppendChar(ch); updateLayered(); }
				return 0;
			}
			if (c.guiVisible) return 0;
			break;
		case WM_KILLFOCUS:
			exitSearchMode();
			cancelHotkeyCapture();   // 失去焦点即放弃捕获（模态语义）
			return 0;
		case WM_SETFOCUS:
			if (c.searchActive) { s_pendingSurrogate = 0; }
			return 0;
		case WM_DPICHANGED: {
			// Per-Monitor V2：跟随显示器 DPI 变化重建覆盖窗口与 GPU 帧缓冲
			RECT* prc = (RECT*)lp;
			UINT dpi = LOWORD((DWORD)wp);
			if (dpi) c.systemScale = dpi / 96.0f;
			SetWindowPos(hwnd, nullptr, prc->left, prc->top,
				prc->right - prc->left, prc->bottom - prc->top,
				SWP_NOZORDER | SWP_NOACTIVATE);
			{
				std::lock_guard<std::recursive_mutex> lock(c.mtx);
				c.w = prc->right - prc->left;
				c.h = prc->bottom - prc->top;
				c.preFb.resize((size_t)c.w * c.h, 0);
				c.clipRect = c_rect(0, 0, c.w - 1, c.h - 1);
				c.lastContentRect = c_rect(0, 0, 0, 0);
				rhi::ensureSize(c.w, c.h);
			}
			updateLayered();
			return 0;
		}
		default: break;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace detail
} // namespace cgui
