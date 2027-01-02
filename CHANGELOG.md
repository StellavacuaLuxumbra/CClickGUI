# 更新日志

## 3.5.1 — 2027-01-02 「NOVA / Manual Themes」

### 调整 / 修复

- **主题默认不再全部开放，改为手动开启**：
  - 默认仅开放 `流光·紫罗兰`；`SetGuiSkinPreset` 与 `SetGuiStyleMode` 对未开启的主题返回失败。
  - 新增公开 API：`EnableGuiSkinPreset(name, enabled)`、`EnableAllGuiSkinPresets(enabled)`、
    `IsGuiSkinPresetEnabled(name)`、`GetAllGuiSkinPresetNames()`（全部 60 套目录）。
  - `GetGuiSkinPresetNames()` 现在只返回当前已开启的主题；`EnableAllGuiSkinPresets(false)`
    恢复为仅默认主题可用（默认主题始终保留）。
  - 演示程序新增「开放全部主题」开关（默认关闭），关闭时「显示模式 / 主题风格」仅列出已开启项；
    打开后解锁全部 6 种显示模式 × 10 套配色（60 套）。
- **方向键移动整体界面 + 鼠标自由拖动单个分类（XY 桌面坐标）**：
  - 方向键 `← ↑ → ↓` 与 `Shift + 滚轮` 移动整条界面；拖动面板 / 竖条界面任意空白处
    也可自由上下左右平移。竖条模式的顶栏与全部竖列作为一个刚性整体一起移动
    （`computeColumnsLayout` 统一计算整体平移范围与可见范围夹取），不再各自夹取错位。
  - 竖条模式下，鼠标按住单个分类列头可在**整个桌面范围内按 XY 坐标自由拖动**该分类列，
    可拖到任意位置、任意重叠，不再局限于相对顺序；每个分类的自由位置按分类名保存
    （`colFreeOffsets`），支持拖到屏幕边缘（始终保留可抓取区域），拖动时显示跟随鼠标的
    分类浮动标签；分类注册顺序始终不变。
  - 面板侧栏分类项保持点击选中，不再做相对顺序重排。
  - 两类操作互不冲突：拖动竖条列头 = 单个分类自由 XY 移动；拖动空白处 / 方向键 / Shift+滚轮 = 移动整体界面。

## 3.5.0 — 2026-12-31 「NOVA / Canvas」

### 新增

- **桌面遮罩**：打开 GUI 时在桌面与主覆盖层之间显示独立的半透明黑色遮罩窗口
  （分层窗口 `LWA_ALPHA`，位于主覆盖层正下方、点击穿透），不再让面板外桌面完全透明裸露。
  - `AppearanceOptions` 新增 `backdropDim`（0..0.92，默认 0.45，0 = 关闭恢复全透明），
    随开合动画淡入淡出，关闭后自动隐藏。
  - 演示程序外观页新增「桌面遮罩」滑条，实时调节暗化浓度。
- **界面平移（条目过多时上下左右移动界面）**：
  - 拖拽面板 / 竖条界面的任意空白处（含桌面遮罩可见后的面板外区域命中）可自由上下左右移动界面；
    竖条多列模式在分类列超出屏幕时同样可拖动浏览。
  - 方向键 `← ↑ → ↓` 可按步长移动界面，`Shift + 滚轮` 可左右平移。
  - 面板与竖条布局共用偏移并带可见范围夹取，不会把界面拖出屏幕丢失。
- **鼠标拖动分类排序**：
  - 面板侧栏分类项：按住拖动即可实时调整分类顺序，选中分类跟随移动。
  - 竖条多列模式：按住列头（表头）左右拖动可重新排序分类列。
  - 拖动时显示跟随鼠标的分类浮动标签；`Registry::categories()` 按自定义顺序返回，
    分类顺序与当前列滚动状态自动同步。

### 修复

- 修复演示程序切换「显示模式」时按 UTF-8 分隔符解析预设名不正确的问题。
- 加大 Toast / 下拉浮层 / 面板等阴影的内容包围盒余量，避免关闭后残留阴影边缘像素。

## 3.4.1 — 2026-12-26 「NOVA / Fix」

### 修复

- **修复关闭 GUI 后屏幕残留残影**：
  - 将动画推进移到脏检查与背景着色器之前，保证关闭动画期间背景与 GUI 使用同一帧
    `guiAnim` 状态；`renderAll` 与背景着色器使用同一 `openEase` 阈值，避免出现
    “只画了背景、没画 GUI” 的残影帧。
  - 修复 GPU 脏区域读回行错位：`CopySubresourceRegion` 改为拷贝到 staging 纹理
    `(0,0)`，并按 `(y - r.t)` 读取行偏移；此前非零起始行的脏区域内容错位，
    清理时无法完整擦除面板边缘背景，关闭后留下条状残影。
  - 修复空内容包围盒判断：`c_rect` 零矩形的 `width()/height()` 实际为 1，
    导致 `unionRect` / `unionInto` 总是把 `(0,0)` 并入内容区域；现统一识别零矩形，
    既缩小读回 / 后处理区域，又能正确触发动画结束后的清理帧。
  - 关闭动画结束后确保再渲染并读回一次空帧，把上一帧内容区域完整清成透明。
- 自动化测试新增关闭后 `preFb` 残留像素检查（`residualPixels=0`）。

## 3.4.0 — 2026-12-19 「NOVA / Styles」

### 新增

- **6 种结构明显不同的显示模式 × 10 套配色 = 60 套皮肤预设**：
  `SetGuiSkinPreset(name)` 一行切换，`GetGuiSkinPresetNames()` 枚举全部 60 个名称；
  `SetGuiStyleMode(mode)` / `GetGuiStyleMode()` / `GetGuiStyleModeNames()` 可直接切换显示模式：
  - `流光`（Glass）：现代玻璃拟态 —— 大圆角、渐变卡片、柔和投影、胶囊开关与滑条。
  - `霓虹`（Neon）：赛博霓虹 —— 近黑底、微小圆角、强调色双层发光描边、扫描线与霓虹滑条。
  - `霜白`（Frost）：浅色磨砂 —— 亮色面板 / 白色卡片、深色文字、冷色描边与深色强调文字。
  - `丝绒`（Velvet）：华丽大圆角 —— 1.35× 圆角、双层描边、柔和强调外晕。
  - `极简`（Minimal）：扁平风格 —— 小圆角、无投影、纯色表面、细线与方角滑条。
  - `MC像素`（Pixel）：Minecraft 方块像素风 —— 全直角、黑色粗描边、斜面高光 / 阴影、
    抖动砖块纹理、仿宋体（SimSun）、方块滑条 / 滑块 / 开关 / 下拉框。
  - 配色：`紫罗兰 / 青空 / 薄荷 / 琥珀 / 绯红 / 樱花 / 金盏 / 深海 / 苔原 / 星云`
    （名称形如 `流光·紫罗兰`、`MC像素·薄荷`）。
  - `UIStyle` 新增 `guiAccent2`、`guiPanelTint`、`guiSurfaceTint`、`guiRadiusScale`、
    `guiStyleMode`；全部渲染模式同时支持面板（Panel）与竖条多列（Columns）。
  - 演示程序外观页新增「显示模式」与「主题风格」两个实时设置：切换模式时保留当前配色，
    切换皮肤时同步显示模式，**下一帧生效**；缩放变化时保留当前皮肤扩展字段。
- **滑条平滑拖动 + 假高精度小数**：`Setting` 新增仅用于 UI 的
  `uiValue / uiLastActual / uiSmooth`。拖动时视觉值连续跟随鼠标位置并线性驱动
  填充 / 手柄（移除 `easeOutCubic` 非线性映射），数值统一显示两位小数
  （Int 滑条也显示如 `5.00` 的假精度小数），实际模块值仍按 `step` 精确量化；
  外部修改实际值时视觉值自动重置。
- **Select 下拉网格**：选项超过 10 项时自动改为 10 行 × `ceil(n/10)` 列
  多列网格（如 60 项皮肤为 10 行 × 6 列），按文本宽度估算列宽并自动约束在屏幕内。

### 修复 / 改进

- **修复搜索框光标与输入文字位置不一致**：新增 DWrite 实测宽度
  `measureTextWidth`，面板与竖条模式搜索框的光标 X 坐标改为使用实际排版宽度，
  替换原先按 UTF-8 字节估算宽度的启发式算法。
- 移除侧栏左下角「D3D11 · 硬件加速」状态提示，底部卡片精简为仅显示呼出面板快捷键；
  品牌副标题改为 `v3.4.0 · NOVA`。
- 网页原型 `design/nova-demo.html` 同步 60 套主题与 v3.4 标识并移除 GPU 状态提示。

### 实现细节

- 版本号提升至 `3.4.0`。
- 新增公开 API：`SetGuiSkinPreset`、`GetGuiSkinPresetNames`、`SetGuiStyleMode`、
  `GetGuiStyleMode`、`GetGuiStyleModeNames`、`UIStyle` 皮肤扩展字段。
- 平滑视觉字段不参与配置保存与模块逻辑，完全兼容旧配置与既有代码。

## 3.3.0 — 2026-12-15 「NOVA / Columns」

### 新增

- **彗星式竖条多列模式（Columns）**：新增 `GuiMode` 与
  `SetGuiMode` / `GetGuiMode`，参考 Meteor（彗星端）的竖栏点击界面重新设计：
  - 顶栏胶囊：品牌、搜索、全部 / 已启用筛选、模式切换按钮、关闭。
  - 每个分类一条独立竖栏，顶部带分类色点、名称与 `启用/总数` 计数。
  - 列内模块采用紧凑行（图标块 / 名称 / 迷你开关 / 展开箭头），
    设置项在列内原地展开（Bool / 滑条 / 下拉框 / 颜色 / 键帽 / 文本 / 分页 / 子模块）。
  - **每条竖栏与顶栏各自运行一份背景着色器**，通过新增的预乘混合合成到同一帧
    （`runBackgroundRegions` + D3D11 混合状态），列间保持透明，点击穿透不变。
  - 每条竖栏独立滚动（滚轮 + 可拖拽滚动条 + 上下渐隐）。
  - 搜索与筛选在竖条模式下同样有效：无匹配的分类列自动隐藏，并显示空状态卡片。
  - 大面板与竖条模式可随时互相切换：标题栏新增布局按钮，竖条顶栏可返回面板；
    演示程序外观页新增「界面布局」设置，也支持 `cgu_demo.exe columns` 直接启动。
- **网页原型同步**：`design/nova-demo.html` 升级到 v3.3，新增竖条多列视图与切换按钮。
- 新增公开 API：`GuiMode`、`SetGuiMode`、`GetGuiMode`。
- 新增演示程序「外观」设置：界面布局（NOVA 面板 / 竖条 Columns）。

### 实现细节

- 新增 `computeColumnsLayout` / `computeShaderRegions`，渲染、输入滚动与 GPU 背景区域
  共用同一份竖条几何。
- D3D11 后端新增预乘混合状态与 `clearRenderTarget`，用于逐区域合成背景。
- 新增紧凑列内设置渲染器与独立列滚动状态。
- 版本号提升至 `3.3.0`。

## 3.2.0 — 2026-12-14 「NOVA / Appearance」

### 新增

- **三套内置 GPU 背景预设**：`SetBackgroundPreset("NOVA" / "AURORA" / "MONO")`，
  `GetBackgroundPresetNames()` 可枚举。
  - `NOVA`：域扭曲 fbm 星云 + 双层闪烁星点 + 轨道光团 + 体积光束 + 鼠标聚光。
  - `AURORA`：四道流动极光帷幕、中央柔光与星点。
  - `MONO`：极简石墨渐变 + 斜扫银光 + 鼠标银光。
- **背景配置注入**：新增 `cguiConfig`（速度 / 亮度 / 鼠标聚光）与
  `cguiPanelMask(px)` 圆角遮罩辅助函数，所有预设共享。
- **个性化 API**：
  - `AppearanceOptions` / `SetAppearanceOptions` / `GetAppearanceOptions`：
    玻璃浓度、背景速度、背景亮度、鼠标聚光。
  - `SetBackgroundPreset` / `GetBackgroundPresetNames`。
  - `UIStyle.guiAccent` 现在真正驱动 NOVA 全局强调色：Logo、分类滑块、筛选滑块、
    活动环、标题眉题、滚动条、搜索焦点、滑条等全部跟随。
- **演示程序 = 外观测试台**：启动即打开「外观」页，内置实时设置：
  背景预设、背景开关、背景速度、背景亮度、鼠标聚光、玻璃浓度、强调色、界面缩放。
  所有改动通过公开 API 即时应用。
- 新增 `shaders/aurora_curtains.hlsl`（AURORA）与 `shaders/mono.hlsl`（MONO）；
  `shaders/aurora.hlsl` 同步为新的 NOVA v2 着色器。
- `shaders/template.hlsl` 与公开头文件补充 `cguiConfig` / `cguiPanelMask` 文档。

### 改进

- 自定义主题（`ApplyStyle`）副文字颜色自动派生，不再与正文同色。
- 背景切换会保留当前玻璃浓度 / 速度 / 亮度 / 聚光设置。
- 大输入框 / 设置项在自定义主题下对比度更稳定。

## 3.1.0 — 2026-12-13 「NOVA / Dashboard」

### 新增

- **活动环**：标题旁的 12 点环形仪表按启用比例点亮，配合
  `N 个模块 · M 个已启用` 文案，面板更像现代控制台。
- **全部 / 已启用筛选**：列表标题行新增渐变分段筛选，带平滑滑块、
  实时计数与独立空状态；与搜索、滚动、键盘命中完整联动。
- **滚动边缘渐隐**：功能列表顶部 / 底部根据滚动位置渐隐到深色玻璃，
  避免内容被生硬裁切。
- **细节增强**：卡片顶部玻璃高光、启用开关外发光、分类选中块外光晕。
- **弹簧开合**：面板展开加入轻微过冲（overshoot），更有物理感。

### 修复 / 改进

- 修复分类指示块一直“瞬移”的问题：切换分类时记录旧索引，
  滑块现在会从旧分类平滑移动到新分类，完成后再更新起点。
- 筛选滑块采用同样的过渡逻辑；快速切换也不会叠帧。
- 演示程序默认启用第一个模块，方便直接看到活动环、启用卡片与开关状态。

### 网页原型

- `design/nova-demo.html` 同步到 v3.1：活动环（SVG 进度）、筛选芯片、
  列表 mask 渐隐、窗口弹簧入场。

## 3.0.0 — 2026-12-13 「NOVA」

### 彻底重新设计

- **NOVA 视觉语言**：整个面板结构重做，不再沿用旧版“顶部标题 + 左侧分类 + 右侧列表”的
  简单布局：
  - 224–256px 品牌侧栏：渐变 Logo、`CClickGUI` / `NOVA` 徽标、版本行、
    分类滑轨导航（序号 + 分类色点 + 计数胶囊 + 滑动选中块）、底部 D3D11 / 热键状态卡。
  - 主工作区：`WORKSPACE / 01` 眉题、27px 大标题、模块 / 启用计数、搜索胶囊、
    独立关闭按钮、渐变分隔线。
  - 模块卡片：38px 图标块、名称 / 描述、`ON/OFF` 状态胶囊、动画开关、展开箭头；
    启用时带分类色薄雾与左侧发光条；悬停抬升 + 边框提亮。
  - 设置井：分页页签、毛玻璃内嵌面板、与图标相连的引导线；Bool 使用迷你开关，
    滑条带渐变填充 / 发光手柄 / 数值，Select 为圆角胶囊，Color 为色块 + HEX，
    快捷键为键帽样式。
  - 底部状态栏：悬停描述 / 搜索提示 + `NOVA ENGINE` 签名。
- **NOVA 动态背景**：内置背景重写为深空网格光晕：
  - 4 个轨道光团（紫罗兰 / 天青 / 品红 / 青绿）+ 2 条极光丝带 + 斜扫柔光 +
    颗粒 + 顶部玻璃高光 + 边缘暗角。
  - **鼠标聚光**：新增 `cguiMouse` 注入符号（xy=像素坐标，z=是否在面板内），
    背景会随鼠标产生柔和光斑。
  - 深色玻璃遮罩 + 侧栏压暗，保证极光可见的同时维持文字对比度。
- **统一布局系统**：新增 `detail::computeLayout()` 与 `GuiLayout`，渲染、命中、
  滚动、分类可见性、滑条轨道全部共用同一份几何，避免旧版两套常量漂移。
- **阴影修复**：`drawSoftShadow` 从“实心多层填充”改为“向外扩散的环形阴影”，
  不再把半透明面板 / 卡片内部压暗——这是旧版极光背景偏暗的根因。
- **Toast 重做**：改为右下角向上堆叠，主题色图标块、底部生命周期进度线、
  新的玻璃渐变与描边；同 key 更新与交叉淡入逻辑保留。
- **快捷键捕获浮层重做**：`KEY` 图标块、目标模块名、居中键帽、说明文字、
  红色渐变取消按钮，与 NOVA 完全统一。
- **下拉浮层重做**：圆角玻璃面板、主题色选中项、悬停高亮。

### 新增 / 改进

- 搜索支持 `Ctrl+K` 聚焦、内置 × 清除按钮、匹配名称 / 描述 / 设置项 / 分类。
- 新增公开视觉组件所需的内部绘图基元：`drawLine`、半粗体字重、文字格式缓存扩大。
- D2D 绘制裁剪现在会与逻辑裁剪区求交，列表滚动与展开动画不再溢出到面板其他区域。
- 演示程序默认只启用 NOVA 背景；扫描光带后处理仍注册但默认关闭。
- 快速构建默认 `-static`：`build\cgu_demo.exe` 为可独立分发的单文件。
- 新增可交互网页原型 `design/nova-demo.html`。

### 兼容性

- 公开 API（生命周期 / Feature / Setting / Registry / 热键 / 配置 / 着色器）
  保持兼容；旧背景 shader 可继续使用，新增的 `cguiMouse` 可忽略。
- 默认布局尺寸、配色、Toast 锚点（右上 → 右下）变化。
- 版本号提升至 `3.0.0`；C++20 / Windows 10+ 要求不变。

## 2.0.0 — 2026-12-05

### 重大变更（破坏性）

- **GPU 渲染后端**：渲染层整体重写为 Direct3D 11 + Direct2D / DirectWrite。
  - 不再使用 CPU 软件光栅化帧缓冲与 GDI 文字，绘图与文字全部 GPU 加速。
  - 无硬件加速环境（远程桌面 / 虚拟机）自动回退 WARP 软件光栅化。
  - 仍为分层窗口逐像素 Alpha，透明区域点击穿透行为不变。
  - GPU 渲染结果按内容包围盒读回呈现（`UpdateLayeredWindow`），
    并集上一帧区域避免残留。
- **现代 Shader 管线**：新的 HLSL 全屏后处理 API（`D3DCompile` 运行时编译 `ps_4_0`）：
  - `AddShaderPass(name, hlslSource, enabled)` — 注册即编译，返回编译结果。
  - `SetShaderPassSource` / `RemoveShaderPass` / `SetShaderPassEnabled` /
    `HasShaderPass` / `IsShaderPassEnabled` / `GetShaderPassNames` / `GetShaderPassError`。
  - 多个 pass 按注册顺序串接，输入 / 输出为直通 Alpha，
    管线自动完成预乘 ↔ 直通转换；内置 `SampleInput` / `cguiInRegion` 等辅助函数。
  - 设备丢失（TDR）自动重建并重编译全部着色器。
- **移除旧特效系统**：删除 `PostShader` CPU 回调接口、`effects::RegisterBuiltinEffects`
  与全部内置预设特效（发光/扫描线/噪点/色差/暗角/波浪/像素化），
  「特效」分类 Feature 不再注册。

### 新增

- **着色器背景**：GUI 绘制前在 GPU 上渲染面板背景，内置「极光」动态背景默认启用：
  - `SetBackgroundShader` / `SetBackgroundShaderFile` / `ClearBackgroundShader` /
    `SetBackgroundShaderEnabled` / `IsBackgroundShaderEnabled` / `GetBackgroundShaderError`。
  - 着色器通过 `cguiPanel` / `cguiPanel2` 获得面板几何（矩形 / 圆角 / 开合进度），
    自动按圆角裁剪；输出直通 Alpha，管线自动预乘。
  - 启用背景 / 后处理着色器时驱动逐帧重绘，保证时间动画流畅。
- **窗口样式全面升级**：玻璃质感渐变面板（顶部高光 + 主题描边）、标题强调光点、
  渐变功能卡片 + 启用状态强调条、渐变滑条与发光手柄、渐变搜索框、同风格 Toast 与
  快捷键捕获浮层。
- **快捷键捕获现代化**：移除旧 Win32 模态对话框，改为面板内 GPU 渲染的模态浮层
  （全屏遮罩、ESC / 点击遮罩取消、捕获期间忽略全局热键、失去焦点自动放弃）。
- `shaders/` 示例目录：`aurora.hlsl`（极光背景）、`sweep.hlsl`、`edge_glow.hlsl`、
  `template.hlsl`（含全部注入符号说明）。
- 公开 API 新增 `AddShaderPassFile`（从 .hlsl 文件加载后处理着色器）。
- 示例程序默认加载 `shaders/sweep.hlsl`（文件不存在时回退内嵌源码）。

### 现代化

- **C++20**：构建标准升级为 C++20（`c_rect` constexpr、`operator==`、`SettingValue`
  constexpr 构造等）。
- **API 现代化**：`Setting::*` 工厂、`Feature` 构造、`Registry::find`、
  `Feature::findSetting` 等改用 `std::string_view`（现有 `const char*` / `std::string`
  调用均不受影响）。
- **Per-Monitor V2 DPI**：`SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)`，
  处理 `WM_DPICHANGED` 跟随显示器 DPI 变化重建窗口与 GPU 缓冲；
  缩放改用 `GetDpiForWindow`。
- 系统要求提升至 **Windows 10+**（D3D11 / d3dcompiler_47 / Per-Monitor V2 均为系统组件）。

### 构建

- 链接库：`d3d11 dxgi d2d1 dwrite d3dcompiler dxguid`（MinGW / MSVC 一致）。
- 示例程序新增 HLSL 边缘柔光着色器演示。

## 1.1.0 — 2026-11-08

### 修复

- 修复左侧分类栏在分类项过多时没有滚动条、无法下滑的问题：
  - 分类栏新增独立滚动偏移与视口裁剪，超出面板的分类项不再溢出绘制。
  - 支持鼠标滚轮滚动分类栏（滚轮位于功能列表时仍滚动功能列表）。
  - 新增可拖拽的分类栏滚动条。
  - 切换分类或从搜索结果跳转到分类时，自动将选中分类滚动到可见位置。

### 新增

- 公开版本宏：`CGUI_VERSION_MAJOR`、`CGUI_VERSION_MINOR`、`CGUI_VERSION_PATCH`、`CGUI_VERSION_STRING`。
- `release.ps1` 一键构建并打包发布产物。
- CMake 工程版本号设置为 `1.1.0`。

## 1.0.0 — 2026-10-25

- 初始发布：ClickGUI 框架核心、完整控件集、动画系统、Toast 通知、
  全局热键、配置持久化与后处理特效管线。
