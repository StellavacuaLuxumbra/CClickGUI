// ============================================================================
// CClickGUI 3.2 演示（个性化测试台）
//   • Alt+C 呼出 / 关闭面板
//   • 左键「Hello World」行 → 弹出问候 Toast，内容可在设置里改
//   • 左键「退出程序」行 → 结束演示
//   • 「外观」分类：实时切换背景预设 / 强调色 / 缩放 / 玻璃浓度 /
//     背景速度 / 背景亮度 / 鼠标聚光
//   • 演示现代 HLSL 后处理着色器：边缘柔光（可注释掉 AddShaderPass 关闭）
// ============================================================================

#include <CClickGUI.h>
#include <cmath>
#include <cstdio>
#include <windows.h>

using namespace cgui;

static bool g_running = true;

static Feature s_hello("Hello World", "示例", "启用后弹出问候 Toast");
static Feature s_exit("退出程序", "示例", "结束演示");
static Feature s_appearance("NOVA 外观", "外观", "背景预设 / 强调色 / 玻璃 / 缩放");

// ----------------------------------------------------------------------------
// HLSL 后处理示例：优先从 shaders/sweep.hlsl 文件加载（便于直接编辑调参），
// 文件不存在时回退为下面的内嵌源码。效果 = 沿对角线扫过的提亮光带 + 边缘柔光。
// 管线已注入 InputTexture / InputSampler / CguiPerFrame / SampleInput 等声明。
// ----------------------------------------------------------------------------
static const char* kSweepShader = R"(
float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
    float4 c = SampleInput(uv);
    float2 px = uv * cguiTime.zw;
    if (c.a > 0.001) {
        float span = cguiTime.z + cguiTime.w;
        float d = px.x + px.y - frac(cguiTime.x * 0.35) * span;
        float band = pow(saturate(1.0 - abs(d) / 110.0), 2.0);
        c.rgb += float3(0.30, 0.22, 0.48) * band * c.a;
        return float4(min(c.rgb, 1.0), c.a);
    }
    float2 step = 1.0 / cguiTime.zw;
    float4 acc = 0;
    [unroll] for (int dy = -1; dy <= 1; ++dy)
        [unroll] for (int dx = -1; dx <= 1; ++dx)
            acc += SampleInput(uv + float2(dx, dy) * step * 2.0);
    acc /= 9.0;
    float glow = saturate(acc.a * 0.7);
    if (glow <= 0.01) return c;
    return float4(acc.rgb * glow, glow);
}
)";

// ----------------------------------------------------------------------------
// 外观 / 个性化：读取「NOVA 外观」设置并实时应用到框架
// ----------------------------------------------------------------------------
static const char* kAccentNames[] = { "紫罗兰", "青蓝", "翠绿", "琥珀", "粉色" };
struct AccentColor { unsigned int accent, border; };
static const AccentColor kAccents[] = {
	{ CG_RGB(139, 123, 255), CG_RGB(74, 67, 110) },
	{ CG_RGB(85, 217, 255), CG_RGB(48, 91, 110) },
	{ CG_RGB(74, 222, 128), CG_RGB(45, 92, 67) },
	{ CG_RGB(255, 196, 107), CG_RGB(105, 84, 52) },
	{ CG_RGB(255, 122, 184), CG_RGB(108, 62, 83) },
};

static int accentIndex(const std::string& name) {
	for (int i = 0; i < (int)(sizeof(kAccentNames) / sizeof(kAccentNames[0])); ++i)
		if (name == kAccentNames[i]) return i;
	return 0;
}

static void applyAppearance(bool force = false) {
	Setting* presetS = s_appearance.findSetting("背景预设");
	Setting* bgS = s_appearance.findSetting("背景启用");
	Setting* speedS = s_appearance.findSetting("背景速度");
	Setting* brightS = s_appearance.findSetting("背景亮度");
	Setting* glowS = s_appearance.findSetting("鼠标聚光");
	Setting* glassS = s_appearance.findSetting("玻璃浓度");
	Setting* accentS = s_appearance.findSetting("强调色");
	Setting* scaleS = s_appearance.findSetting("界面缩放");
	Setting* layoutS = s_appearance.findSetting("界面布局");
	if (!presetS || !bgS || !speedS || !brightS || !glowS || !glassS || !accentS || !scaleS || !layoutS) return;

	std::string layout = layoutS->asString();
	std::string preset = presetS->asString();
	bool bg = bgS->asBool();
	float speed = speedS->asFloat();
	float bright = brightS->asFloat();
	float glow = glowS->asFloat();
	float glass = glassS->asFloat();
	std::string accent = accentS->asString();
	float scale = scaleS->asFloat();

	struct Cache {
		std::string preset, accent, layout;
		bool bg = true, valid = false;
		float speed = 1.0f, bright = 1.0f, glow = 1.0f, glass = 0.5f, scale = 1.0f;
	};
	static Cache last;

	if (!last.valid || force || layout != last.layout) {
		SetGuiMode(layout == "竖条 Columns" ? GuiMode::Columns : GuiMode::Panel);
	}
	if (!last.valid || force || preset != last.preset) {
		if (!SetBackgroundPreset(preset.c_str()))
			printf("背景预设切换失败：%s\n", GetBackgroundShaderError().c_str());
	}
	if (!last.valid || force || bg != last.bg)
		SetBackgroundShaderEnabled(bg);

	if (!last.valid || force ||
		std::fabs(speed - last.speed) > 0.001f ||
		std::fabs(bright - last.bright) > 0.001f ||
		std::fabs(glow - last.glow) > 0.001f ||
		std::fabs(glass - last.glass) > 0.001f) {
		AppearanceOptions o;
		o.backgroundSpeed = speed;
		o.backgroundBrightness = bright;
		o.mouseGlow = glow;
		o.glassOpacity = glass;
		SetAppearanceOptions(o);
	}

	if (!last.valid || force || accent != last.accent ||
		std::fabs(scale - last.scale) > 0.001f) {
		UIStyle st = GetStyle();
		st.custom = true;
		st.guiBg = CG_RGB(18, 19, 27);
		st.guiText = CG_RGB(244, 245, 251);
		st.guiAccent = kAccents[accentIndex(accent)].accent;
		st.guiBorder = kAccents[accentIndex(accent)].border;
		st.guiScale = scale;
		st.guiAlpha = 235;
		ApplyStyle(st);
	}

	last.preset = preset;
	last.accent = accent;
	last.layout = layout;
	last.bg = bg;
	last.speed = speed;
	last.bright = bright;
	last.glow = glow;
	last.glass = glass;
	last.scale = scale;
	last.valid = true;
}

static void registerDemoShader() {
	// 内置 NOVA 背景由 InitGui 自动注册并默认启用：面板打开即可看到流动的星云。
	if (IsBackgroundShaderEnabled())
		printf("背景着色器：内置预设已启用（NOVA / AURORA / MONO）\n");
	else
		printf("背景着色器未启用：%s\n", GetBackgroundShaderError().c_str());

	// 额外演示后处理 pass（默认关闭，避免叠加过多；可随时开启）：
	//   SetShaderPassEnabled("扫描光带", true);
	bool ok = AddShaderPassFile("扫描光带", "shaders/sweep.hlsl", false);
	if (!ok) ok = AddShaderPass("扫描光带", kSweepShader, false);
	if (ok) printf("后处理着色器「扫描光带」已注册（默认关闭，可用 SetShaderPassEnabled(\"扫描光带\", true) 开启）\n");
	else printf("后处理着色器编译失败：%s\n", GetShaderPassError("扫描光带").c_str());
	fflush(stdout);
}

int main(int argc, char** argv) {
	SetConsoleOutputCP(CP_UTF8);
	printf("CClickGUI Hello World（Alt+C 呼出面板，D3D11 GPU 渲染）\n");

	// 个性化设置（全部通过公开 API 实时生效）；放在最前，打开面板即可看到
	s_appearance.addSetting(Setting::Select("背景预设", "内置 GPU 背景风格", "NOVA", { "NOVA", "AURORA", "MONO" }));
	s_appearance.addSetting(Setting::Bool("背景启用", "显示 GPU 背景", true));
	s_appearance.addSetting(Setting::Float("背景速度", "动画速度倍率", 1.0f, 0.0f, 2.0f, 0.1f));
	s_appearance.addSetting(Setting::Float("背景亮度", "背景亮度倍率", 1.0f, 0.4f, 1.6f, 0.1f));
	s_appearance.addSetting(Setting::Float("鼠标聚光", "背景跟随鼠标的柔光", 1.0f, 0.0f, 1.0f, 0.1f));
	s_appearance.addSetting(Setting::Float("玻璃浓度", "面板暗色玻璃遮罩", 0.5f, 0.0f, 1.0f, 0.05f));
	s_appearance.addSetting(Setting::Select("强调色", "界面主强调色", "紫罗兰", { "紫罗兰", "青蓝", "翠绿", "琥珀", "粉色" }));
	s_appearance.addSetting(Setting::Float("界面缩放", "NOVA 面板整体缩放", 1.0f, 0.85f, 1.25f, 0.05f));
	s_appearance.addSetting(Setting::Select("界面布局", "NOVA 面板 / 彗星式竖条多列", "NOVA 面板", { "NOVA 面板", "竖条 Columns" }));
	s_appearance.expanded = true;
	s_appearance.useWorkerThread = false;
	s_appearance.setEnabled(true);
	Registry::instance().add(&s_appearance);
	// 外观页不需要快捷热键，移除 Registry 自动附加的快捷键设置，保持页面简洁
	s_appearance.settings.erase(
		std::remove_if(s_appearance.settings.begin(), s_appearance.settings.end(), [](const Setting& st) {
			return st.name == "HotkeyVK" || st.name == "HotkeyAlt" || st.name == "HotkeyCtrl" ||
			       st.name == "HotkeyShift" || st.name == "ShortcutText";
		}),
		s_appearance.settings.end());

	s_hello.addSetting(Setting::String("问候语", "Toast 显示的内容", "Hello, World!"));
	s_hello.addSetting(Setting::Float("时长(秒)", "Toast 停留时间", 5.0f, 0.5f, 10.0f, 0.5f));
	s_hello.onEnable = [](Feature& f) {
		Setting* msg = f.findSetting("问候语");
		Setting* dur = f.findSetting("时长(秒)");
		Notify("Hello World",
			msg ? msg->asString().c_str() : "Hello, World!",
			dur ? (int)(dur->asFloat() * 1000.0f) : 2000,
			Theme::Success, Icon::Star);
	};
	Registry::instance().add(&s_hello);

	s_exit.onEnable = [](Feature&) { g_running = false; };
	Registry::instance().add(&s_exit);

	// 可选启动参数 columns：直接以彗星式竖条多列模式打开
	if (argc > 1 && argv[1] && std::string(argv[1]) == "columns") {
		if (Setting* layout = s_appearance.findSetting("界面布局"))
			layout->setString("竖条 Columns");
	}

	if (!InitGui()) { printf("InitGui 失败\n"); return 1; }

	// 注册 HLSL 全屏后处理着色器（面板打开即可看到沿对角线扫过的光带）
	registerDemoShader();
	applyAppearance(true);      // 应用默认个性化设置

	RefreshAllHotkeys();
	s_hello.setEnabled(true);   // 演示：默认启用一个模块，展示活动环 / 卡片状态

	while (g_running) {
		Tick();
		applyAppearance();      // 设置变化实时生效
		Sleep(1);
	}

	ShutdownAllFeatures();
	ShutdownGui();
	printf("演示结束\n");
	return 0;
}
