# CClickGUI

> 当前版本：**3.5.1 「NOVA / Canvas」** · [更新日志](CHANGELOG.md)

现代化 C++20 ClickGUI 框架（Win32，GPU 渲染，无第三方依赖），提取自 **LuxumbraCilent 3.0** 的 ClickGUI 子系统并重构为独立框架。

3.0 是一次**彻底重新设计**：新的 NOVA 界面语言、侧栏品牌区、滑轨分类导航、
大标题工作区、玻璃模块卡片、设置井与全新的 GPU 动态背景，几乎重写了整个视觉层。
3.1 继续向现代仪表盘演进：活动环、全部 / 已启用筛选、滚动边缘渐隐、
更真实的滑块过渡与弹簧开合。
3.2 带来三套内置 GPU 背景（NOVA / AURORA / MONO）、域扭曲星云着色器、
完整的强调色 / 缩放 / 玻璃 / 背景速度 / 亮度 / 鼠标聚光个性化 API。
3.3 新增**彗星式竖条多列模式（Columns）**：每个分类是一条独立竖栏，
列内模块紧凑排列并原地展开设置，**每一条竖栏都拥有自己的动态 GPU 背景**，
列间透明可见桌面；顶栏提供品牌 / 搜索 / 筛选 / 模式切换 / 关闭。
3.4 新增 **6 种结构明显不同的显示模式 × 10 套配色 = 60 套皮肤预设**：
`流光 / 霓虹 / 霜白 / 丝绒 / 极简 / MC像素`（方块像素风），不只是换色，
圆角、描边、阴影、纹理、字体与控件形态都会随模式变化；支持 `SetGuiSkinPreset` /
`SetGuiStyleMode` 一键切换与演示程序内**实时更新**。滑条拖动连续平滑并显示两位
「假高精度」小数（实际值仍按 `step` 量化）；Select 下拉选项超过 10 项自动多列网格；
修复搜索光标与文字位置不一致；移除侧栏左下角 GPU 状态提示。
3.4.1 修复关闭 GUI 后因动画 / 背景绘制时序与 GPU 脏区域读回行偏移导致的残影残留。
3.5 新增**桌面暗化遮罩**（`AppearanceOptions::backdropDim`），不再是面板外全透明；
支持**方向键 / 空白处拖动 / Shift+滚轮移动整体界面**（竖条模式顶栏 + 全部竖列整体刚性平移），
以及**竖条模式下鼠标按住单个分类列头在整个桌面范围内按 XY 坐标自由拖动**（任意位置、可重叠）。
3.5.1 起**默认仅开放「流光·紫罗兰」主题**，其余 59 套主题与显示模式需手动调用
`EnableGuiSkinPreset` / `EnableAllGuiSkinPresets` 开启
（演示程序「开放全部主题」开关默认关闭）。

## 特性

- **GPU 渲染**：Direct3D 11 + Direct2D / DirectWrite —— 硬件加速绘图、高质量抗锯齿文字（含 CJK 回退），无硬件加速时自动回退 WARP 软件光栅化。全部依赖均为 Windows 系统组件（D3D11 / D2D1 / DWrite / d3dcompiler_47），零第三方库。
- **NOVA 界面**：256px 品牌侧栏（Logo + 版本徽标 + 分类滑轨 + 快捷键提示卡）、大标题工作区、
  搜索胶囊、模块卡片（图标块 / 状态胶囊 / 开关 / 展开箭头）、玻璃设置井、渐变滑条
  与键帽风格快捷键、底部状态栏。所有尺寸 / 字号 / 间距随 DPI 与面板缩放统一计算。
- **彗星式竖条多列 GUI**：`SetGuiMode(GuiMode::Columns)` 切换为多列竖条布局：
  顶栏胶囊 + 每个分类一条可独立滚动的竖栏；列内紧凑模块行、设置原地展开；
  每条竖栏与顶栏分别运行背景着色器并按圆角裁剪，列间保持透明；
  支持 `SetBackgroundPreset` 的全部三套 GPU 背景。面板模式标题栏也有快捷切换按钮。
- **现代仪表盘组件**：标题旁 12 点活动环实时显示启用比例；`全部 / 已启用` 渐变筛选；
  列表上下滚动渐隐；卡片顶部玻璃高光；弹簧式面板开合。
- **6 种显示模式 / 60 套主题皮肤（3.4）**：
  - `流光` 玻璃拟态、`霓虹` 赛博描边发光 + 扫描线、`霜白` 浅色磨砂 + 深色文字、
    `丝绒` 大圆角双层描边、`极简` 扁平无阴影细线、`MC像素` 方块像素风
    （直角 + 黑色粗边 + 斜面高光 + 抖动砖块纹理 + 宋体 + 方块控件）。
  - 每种模式搭配 `紫罗兰 / 青空 / 薄荷 / 琥珀 / 绯红 / 樱花 / 金盏 / 深海 / 苔原 / 星云`
    10 套配色，共 60 套预设；面板与竖条多列模式均实时生效。
- **桌面遮罩与自由画布（3.5）**：打开 GUI 时桌面自动叠加可调暗度的半透明遮罩
  （`backdropDim` 默认 0.45，0 为关闭）；使用方向键、拖动界面空白处或 `Shift+滚轮`
  可自由上下左右平移整条界面（竖条模式顶栏 + 全部竖列作为刚性整体移动）；
  竖条模式按住单个分类列头可在整个桌面按 XY 坐标自由拖动该分类（可任意重叠，不改变分类顺序）。
- **主题手动开启（3.5.1）**：默认仅开放 `流光·紫罗兰`；`EnableGuiSkinPreset` 单套开启、
  `EnableAllGuiSkinPresets` 全部开启/关闭、`GetAllGuiSkinPresetNames` 查看 60 套目录。
  未开启的主题无法通过 `SetGuiSkinPreset` / `SetGuiStyleMode` 应用。
- **外观测试台**：演示程序打开即显示「外观」页，实时切换显示模式、60 套主题皮肤、
  背景预设、玻璃浓度、桌面遮罩、背景速度 / 亮度、鼠标聚光与整体缩放，全部走公开 API。
- **着色器背景**：三套内置 GPU 预设 —— `NOVA`（域扭曲星云 + 星点 + 体积光束）、
  `AURORA`（流动极光帷幕）、`MONO`（极简石墨银光）。`SetBackgroundPreset` 一行切换，
  `SetBackgroundShader` 可整体替换；背景在 GUI 绘制前于 GPU 上渲染，自动按面板圆角
  裁剪。着色器可读取 `cguiMouse` / `cguiConfig` 做鼠标响应与参数调节。
- **个性化 API**：`AppearanceOptions` 控制玻璃浓度、背景速度 / 亮度 / 鼠标聚光；
  `ApplyStyle` 的强调色 + `guiScale` 实时改变整个 NOVA 界面（Logo、导航、筛选、
  活动环、滑条、按钮都会跟随）。`ApplyStyle` 配合自定义主题时副文字颜色自动派生。
- **分层窗口**：`WS_EX_LAYERED` 逐像素 Alpha，透明区域自动点击穿透；GPU 渲染结果按脏区域读回呈现，动画着色器驱动逐帧重绘。
- **现代 Shader**：HLSL 全屏后处理管线（`D3DCompile` 运行时编译 `ps_4_0`），`AddShaderPass` 注册任意自定义全屏着色器，多个 pass 按注册顺序串接，管线自动处理 Alpha 预乘转换。
- **完整控件集**：功能开关（动画滑块）、可拖拽数值滑条（Int/Float 实际值按 step 量化，拖动时视觉连续平滑并显示两位假高精度小数）、下拉选择框（浮层 + 悬停高亮，选项超过 10 项自动 10 行多列网格）、颜色选择（设置名含 `色` / `RGB` / `color` 即识别，弹出系统取色器）、文本编辑（双击弹框）、分页设置、子功能嵌套、每功能独立快捷键（左键绑定 / 右键清除）。
- **现代交互**：方向键 / 拖动空白处 / `Shift+滚轮` 自由上下左右平移整条界面；
  竖条模式下鼠标按住单个分类列头可在整个桌面按 XY 坐标任意拖动（可重叠）、分类滑轨与功能列表滚轮 + 可拖拽滚动条、
  竖条模式每条竖栏独立滚轮 / 可拖拽滚动条、`Ctrl+K` 聚焦搜索（双模式共享搜索与筛选）、
  全部 / 已启用筛选、点击卡片开关、点击箭头展开设置、悬停描述提示。
- **全套动画**：弹簧式面板开合、分类与筛选滑块平滑移动、行展开裁剪动画、
  开关滑块、Toast 进出场 / 内容交叉淡入 / 底部向上堆叠。
- **高 DPI**：Per-Monitor V2 DPI 感知，`WM_DPICHANGED` 跟随显示器 DPI 变化重建。
- **数据模型**：`Feature`（功能）+ `Setting`（Bool/Int/Float/String/Select）+ `Registry`（分类自动聚合），`onEnable` / `onDisable` / `onTick` 回调，可选独立 worker 线程或 UI 线程驱动。
- **全局热键**：message-only 窗口 + `RegisterHotKey`（须带修饰键），默认 `Alt+C` 呼出面板。
- **配置持久化**：INI 风格文本（`名称.enabled` / `名称.setting.设置名=值`），可开启变更自动保存。
- **Toast 通知**：右下角滑入、按内容自适应尺寸、主题色图标 / 生命周期进度线、同 key 去重更新。

## 快速开始

```cpp
#include <CClickGUI.h>
using namespace cgui;

static Feature s_demo("示例功能", "我的分类", "描述文字");

int main() {
    s_demo.addSetting(Setting::Float("速度", "0.5 ~ 10", 2.0f, 0.5f, 10.0f, 0.1f));
    Registry::instance().add(&s_demo);   // 注册后自动附加快捷键设置

    InitGui();                           // 初始化，Alt+C 呼出面板
    RefreshAllHotkeys();
    LoadConfig("my.cfg");                // 可选：恢复配置
    EnableAutoSave("my.cfg");            // 可选：变更自动保存

    while (running) { Tick(); Sleep(1); } // 主循环驱动 GUI

    ShutdownAllFeatures();
    SaveConfig("my.cfg");
    ShutdownGui();
}
```

### 注册 HLSL 后处理着色器

```cpp
static const char* kTint = R"(
// 已由管线注入：InputTexture/InputSampler/CguiPerFrame/SampleInput 等
float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
    float4 c = SampleInput(uv);
    if (c.a <= 0.001) return c;
    return float4(c.r * 0.9, c.g * 0.8, c.b, c.a);   // 淡紫色调
}
)";

if (!AddShaderPass("淡紫", kTint, true))          // 注册并立即编译
    printf("编译失败：%s\n", GetShaderPassError("淡紫").c_str());
SetShaderPassEnabled("淡紫", false);              // 运行时开关
```

shader 编写约定（详见 [include/CClickGUI.h](include/CClickGUI.h)）：
输入为整帧 GUI（直通 Alpha）；输出同样要求直通 Alpha，管线负责最终预乘。
可用内置辅助：`SampleInput(uv)`、`cguiInRegion(pixelPos)`、`cguiPremultiply/Unpremultiply`。

### 背景预设与个性化

```cpp
SetBackgroundPreset("NOVA");      // NOVA / AURORA / MONO
// 彗星式竖条多列布局：
SetGuiMode(GuiMode::Columns);     // GuiMode::Panel 切回大面板
// 或自定义 HLSL：
SetBackgroundShaderFile("shaders/aurora.hlsl");

AppearanceOptions look;
look.glassOpacity = 0.5f;         // 玻璃遮罩浓度
look.backgroundSpeed = 1.0f;      // 背景动画速度
look.backgroundBrightness = 1.0f; // 背景亮度
look.mouseGlow = 1.0f;            // 鼠标聚光
look.backdropDim = 0.45f;         // 打开 GUI 时桌面暗化遮罩浓度（0 = 全透明）
SetAppearanceOptions(look);
```

### 显示模式与皮肤预设

```cpp
// 6 种显示模式：流光 / 霓虹 / 霜白 / 丝绒 / 极简 / MC像素
for (const auto& m : GetGuiStyleModeNames()) { /* ... */ }
SetGuiStyleMode(GuiStyleMode::Pixel);   // 切到 MC 像素风（保留当前配色）
SetGuiStyleMode(GuiStyleMode::Frost);   // 切到霜白浅色模式

// 3.5.1：默认仅开放「流光·紫罗兰」，其余主题需手动开启
SetGuiSkinPreset("霓虹·薄荷");     // 未开启时返回 false
EnableGuiSkinPreset("霓虹·薄荷");  // 手动开启单套
SetGuiSkinPreset("霓虹·薄荷");     // 现在可应用
EnableAllGuiSkinPresets(true);     // 或一键开启全部 60 套
// EnableAllGuiSkinPresets(false); // 关闭全部（仅保留默认主题）

SetGuiSkinPreset("流光·紫罗兰");   // 默认玻璃外观（始终可用）
SetGuiSkinPreset("霓虹·薄荷");     // 霓虹描边 + 扫描线
SetGuiSkinPreset("霜白·青空");     // 浅色磨砂
SetGuiSkinPreset("丝绒·绯红");     // 大圆角双层描边
SetGuiSkinPreset("极简·深海");     // 扁平无阴影
SetGuiSkinPreset("MC像素·紫罗兰"); // Minecraft 方块像素风

// 全部 60 套目录 / 当前已开启列表
for (const auto& name : GetAllGuiSkinPresetNames()) { /* ... */ }
for (const auto& name : GetGuiSkinPresetNames()) { /* 仅已开启的主题 */ }

// 演示程序外观页「显示模式」/「主题风格」点选后下一帧自动实时更新；
// 需手动打开「开放全部主题」开关（默认关闭）才解锁全部组合
```

也可以继续通过 `UIStyle` 微调；皮肤扩展字段 `guiAccent2` / `guiPanelTint` /
`guiSurfaceTint` / `guiRadiusScale` / `guiStyleMode` 会与 `guiScale` 一起保留：

```cpp
UIStyle st = GetStyle();
st.custom = true;
st.guiStyleMode = GuiStyleMode::Pixel; // 显示模式（决定圆角 / 描边 / 阴影 / 纹理）
st.guiAccent = CG_RGB(85, 217, 255);   // 主强调色
st.guiAccent2 = CG_RGB(123, 140, 255); // 第二强调色
st.guiPanelTint = CG_RGB(10, 14, 26);  // 面板玻璃底
st.guiSurfaceTint = CG_RGB(34, 44, 62); // 卡片 / 行表面底
st.guiRadiusScale = 1.0f;              // 圆角倍率
st.guiScale = 1.05f;
ApplyStyle(st);
```

内置「NOVA」动态背景默认启用。可用任意 HLSL 替换（可拿到面板几何 `cguiPanel` /
`cguiPanel2` 做圆角裁剪，`cguiMouse` 做鼠标响应）：

```cpp
SetBackgroundShaderFile("shaders/aurora.hlsl");   // 从文件加载（推荐，便于调参）
// 或 SetBackgroundShader(myHlslSource);          // 直接传源码
SetBackgroundShaderEnabled(false);               // 临时关闭 → 回到深色玻璃面板
ClearBackgroundShader();                         // 彻底移除
```

[shaders/](shaders) 目录提供可直接使用的示例：`aurora.hlsl`（NOVA 背景）、
`template.hlsl`（模板，含全部注入符号说明）。

### 网页设计预览

`design/nova-demo.html` 是 NOVA 视觉的可交互网页原型（无依赖，直接打开即可），
用于在把设计落到 C++ 之前快速查看布局、配色、动画与交互；顶部「主题风格」栏可实时
切换 6 种显示模式 × 10 套配色（共 60 套）。

## 构建

系统要求：Windows 10+（Per-Monitor V2 DPI），编译器需支持 C++20。

方式一：快速构建脚本（MinGW g++，推荐本机使用）：

```bat
build.bat D:\mingw64\bin\g++.exe
```

产物为 `build\cgu_demo.exe`：已静态链接 MinGW 运行时，**单文件即可分发**，
双击启动后按 `Alt+C` 呼出面板。

方式二：CMake（适合 MSVC / CI / ASCII 路径环境）：

```bash
cmake -B build
cmake --build build --config Release
# 演示程序：build/examples/cgu_demo.exe（控制台宿主，Alt+C 呼出）
```

仅 MinGW g++ 亦可：

```bash
g++ -std=c++20 -O2 -static -Iinclude src/*.cpp examples/Demo.cpp -o demo.exe \
    -lgdi32 -luser32 -lcomdlg32 -ld3d11 -ldxgi -ld2d1 -ldwrite -ld3dcompiler -ldxguid
```

> 注意：`mingw32-make` 无法处理含中文的工程路径（如 `F:\项目\...`），
> 此情况请用 `build.bat` 或 Ninja / MSVC 生成器。

MSVC 下框架以 `/utf-8` 编译（源码含中文界面字符串）。

## 打包发布

准备好 MinGW-w64 g++ 与 CMake / Ninja 后执行：

```powershell
powershell -ExecutionPolicy Bypass -File release.ps1
```

脚本会以 Release 配置构建静态库 `libclickgui.a` 和演示程序 `cgu_demo.exe`，
并按当前头文件版本号生成发布包：

```
dist/CClickGUI-3.3.0-win64-mingw.zip
dist/SHA256SUMS.txt
```

可通过 `-Compiler` 指定 g++ 路径，`-SkipBuild` 复用已有构建产物。

## 操作方式

| 操作 | 行为 |
|---|---|
| `Alt+C`（可改） | 呼出 / 关闭面板 |
| 左键模块卡片 | 启用 / 禁用功能 |
| 点击卡片右侧箭头 | 展开 / 收起设置 |
| 右键模块卡片 | 展开 / 收起设置（快捷方式） |
| 拖拽滑条 | 连续调整数值（按 step 量化） |
| 双击数值 / 文本 | 弹框精确输入 |
| 设置名含「色/RGB/color」 | 点击弹系统取色器 |
| 点击快捷键行 / 右键 | 绑定组合键 / 清除 |
| 搜索框点击 / `Ctrl+K` | 聚焦搜索（实时过滤，`ESC` 清空，× 清除） |
| 标题区域 / 顶部把手拖拽 | 移动面板 |
| 滚轮 | 面板模式滚动列表；竖条模式滚动鼠标所在的竖栏 |
| 布局切换按钮 / 外观页「界面布局」 | NOVA 面板 ↔ 彗星式竖条多列 |
| `cgu_demo.exe columns` | 启动时直接以竖条多列模式打开 |

## 目录结构

```
include/CClickGUI.h   公开 API（唯一对外头文件）
src/Internal.h        内部：GuiContext 状态 + detail 声明
src/Util.h            内部：混色 / 缓动 / 编码 / 计时工具
src/Rhi.h/Rhi.cpp     GPU 后端：D3D11 设备 / D2D 目标 / DWrite / 读回
src/Core.cpp          Registry / Feature 生命周期 / GUI 显隐 / 样式
src/Draw.cpp          GPU 绘图基元（D2D 圆角矩形 / 渐变 / DWrite 文字）
src/Shaders.cpp       HLSL 着色器管线（NOVA 背景 + 后处理，运行时编译）
src/Anim.cpp          动画推进
src/Render.cpp        NOVA 面板 / 彗星式竖条多列 / Toast 渲染
src/Input.cpp         点击命中分发 / 拖拽 / 滚动 / 搜索键盘输入
src/Dialogs.cpp       输入框 / 取色器 / 快捷键绑定工具
src/Window.cpp        分层窗口 / GPU 呈现 / Tick / Per-Monitor DPI
src/Hotkeys.cpp       全局热键线程
src/Config.cpp        配置保存 / 加载 / 自动保存
src/Toasts.cpp        Toast 通知
shaders/              HLSL 示例（aurora.hlsl / aurora_curtains.hlsl / mono.hlsl /
                      sweep.hlsl / edge_glow.hlsl / template.hlsl）
design/nova-demo.html NOVA 视觉的可交互网页原型
examples/Demo.cpp     演示程序（含 HLSL shader 示例）
```

## 从 2.x 升级

- **公开 API 不变**：`InitGui` / `Tick` / `Feature` / `Setting` / `Registry` / 热键 /
  配置 / 着色器接口保持兼容，现有集成代码无需修改。
- 视觉层整体替换为 NOVA；默认面板尺寸、布局、配色、字体层级与 Toast 位置
  （右上 → 右下）发生变化。若有依赖旧布局坐标的外部代码，请改用公开的
  `Feature` / `Setting` 数据接口。
- 背景着色器新增 `cguiMouse` 注入符号；旧背景 shader 仍可直接使用（忽略该字段即可）。
- 面板阴影改为向外扩散的环形阴影，半透明背景不再被阴影压暗。
- 快速构建默认 `-static` 静态链接，产物为单文件 exe。

## 从 1.x 升级

- 旧版 `AddPostShader` / `RegisterBuiltinEffects` 已移除，请改用 `AddShaderPass`（HLSL 源码）。
- 内置「特效」分类预设（发光/扫描线/噪点/色差/暗角/波浪/像素化）已全部删除。
- 渲染后端由 CPU 软件光栅化改为 GPU（D3D11），`Tick()` 主循环与其余 API 保持不变。
- 需 C++20 编译器，系统要求 Windows 10+。
