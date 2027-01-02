// ============================================================================
// CClickGUI 3.2 演示（个性化测试台）
//   • Alt+C 呼出 / 关闭面板
//   • 左键「Hello World」行 → 弹出问候 Toast，内容可在设置里改
//   • 左键「退出程序」行 → 结束演示
//   • 「外观」分类：实时切换 6 种显示模式（含 MC像素风）/ 60 套主题配色 /
//     背景预设 / 缩放 / 玻璃浓度 / 背景速度 / 背景亮度 / 鼠标聚光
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
static Feature s_appearance("NOVA 外观", "外观", "6 种显示模式 × 10 套配色 / 背景预设 / 玻璃 / 缩放");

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
static void applyAppearance(bool force = false) {
	Setting* presetS = s_appearance.findSetting("背景预设");
	Setting* bgS = s_appearance.findSetting("背景启用");
	Setting* speedS = s_appearance.findSetting("背景速度");
	Setting* brightS = s_appearance.findSetting("背景亮度");
	Setting* glowS = s_appearance.findSetting("鼠标聚光");
	Setting* glassS = s_appearance.findSetting("玻璃浓度");
	Setting* dimS = s_appearance.findSetting("桌面遮罩");
	Setting* skinS = s_appearance.findSetting("主题风格");
	Setting* modeS = s_appearance.findSetting("显示模式");
	Setting* unlockS = s_appearance.findSetting("开放全部主题");
	Setting* scaleS = s_appearance.findSetting("界面缩放");
	Setting* layoutS = s_appearance.findSetting("界面布局");
	if (!presetS || !bgS || !speedS || !brightS || !glowS || !glassS || !dimS || !skinS || !modeS || !unlockS || !scaleS || !layoutS) return;

	struct Cache {
		std::string preset, skin, mode, layout;
		bool bg = true, unlock = false, valid = false;
		float speed = 1.0f, bright = 1.0f, glow = 1.0f, glass = 0.5f, dim = -1.0f, scale = 1.0f;
	};
	static Cache last;

	// 默认仅开放「流光·紫罗兰」，手动开启「开放全部主题」后才解锁全部 60 套
	bool unlockAll = unlockS->asBool();
	if (!last.valid || force || unlockAll != last.unlock) {
		EnableAllGuiSkinPresets(unlockAll);
		std::vector<std::string> enabledSkins = GetGuiSkinPresetNames();
		std::vector<std::string> enabledModes;
		for (const auto& n : enabledSkins) {
			size_t dot = n.find("·");
			std::string fam = (dot == std::string::npos) ? n : n.substr(0, dot);
			if (std::find(enabledModes.begin(), enabledModes.end(), fam) == enabledModes.end())
				enabledModes.push_back(fam);
		}
		if (!enabledSkins.empty()) skinS->options = enabledSkins;
		if (!enabledModes.empty()) modeS->options = enabledModes;
		if (std::find(enabledModes.begin(), enabledModes.end(), modeS->asString()) == enabledModes.end() && !enabledModes.empty())
			modeS->setString(enabledModes[0]);
		if (std::find(enabledSkins.begin(), enabledSkins.end(), skinS->asString()) == enabledSkins.end())
			skinS->setString(enabledSkins.empty() ? "流光·紫罗兰" : enabledSkins[0]);
		last.unlock = unlockAll;
	}

	std::string layout = layoutS->asString();
	std::string preset = presetS->asString();
	std::string skin = skinS->asString();
	std::string mode = modeS->asString();
	bool bg = bgS->asBool();
	float speed = speedS->asFloat();
	float bright = brightS->asFloat();
	float glow = glowS->asFloat();
	float glass = glassS->asFloat();
	float dim = dimS->asFloat();
	float scale = scaleS->asFloat();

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
		std::fabs(glass - last.glass) > 0.001f ||
		std::fabs(dim - last.dim) > 0.001f) {
		AppearanceOptions o;
		o.backgroundSpeed = speed;
		o.backgroundBrightness = bright;
		o.mouseGlow = glow;
		o.glassOpacity = glass;
		o.backdropDim = dim;
		SetAppearanceOptions(o);
	}

	// 换肤 / 切换显示模式实时生效：下一帧轮询到选择变化即应用
	bool skinChanged = !last.valid || force || skin != last.skin;
	bool modeChanged = !last.valid || force || mode != last.mode;
	float scaleChanged = !last.valid || force || std::fabs(scale - last.scale) > 0.001f;
	if (skinChanged) {
		if (!SetGuiSkinPreset(skin.c_str())) {
			// 若目标主题未开启则回退默认主题
			skin = "流光·紫罗兰";
			SetGuiSkinPreset(skin.c_str());
			if (skinS->asString() != skin) skinS->setString(skin);
		}
		size_t dot = skin.find("·");
		std::string fam = (dot == std::string::npos) ? skin : skin.substr(0, dot);
		if (modeS->asString() != fam) modeS->setString(fam);
		mode = fam;
	} else if (modeChanged) {
		// 切换显示模式时保留当前配色：显示模式 + '·' + 配色名
		size_t dot = skin.find("·");
		std::string colorway = (dot == std::string::npos) ? "紫罗兰" : skin.substr(dot);
		std::string target = mode + colorway;
		if (!SetGuiSkinPreset(target.c_str())) {
			std::vector<std::string> enabled = GetGuiSkinPresetNames();
			for (const auto& n : enabled) {
				if (n.rfind(mode + "·", 0) == 0) { target = n; SetGuiSkinPreset(target.c_str()); break; }
			}
		}
		if (skinS->asString() != target) skinS->setString(target);
		skin = target;
	}
	if (skinChanged || modeChanged || scaleChanged) {
		UIStyle st = GetStyle();
		st.guiScale = scale;
		st.guiAlpha = 235;
		ApplyStyle(st);
	}

	last.preset = preset;
	last.skin = skin;
	last.mode = mode;
	last.layout = layout;
	last.bg = bg;
	last.speed = speed;
	last.bright = bright;
	last.glow = glow;
	last.glass = glass;
	last.dim = dim;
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
	s_appearance.addSetting(Setting::Float("桌面遮罩", "打开 GUI 时桌面暗化遮罩浓度（0=全透明）", 0.45f, 0.0f, 0.9f, 0.05f));
	{
		// 显示模式：默认仅开放流光；开启「开放全部主题」后解锁全部 6 种
		Setting mode = Setting::Select("显示模式", "流光 / 霓虹 / 霜白 / 丝绒 / 极简 / MC像素（需开启全部主题）", "流光", { "流光" });
		mode.value = "流光";
		mode.defaultValue = "流光";
		s_appearance.addSetting(mode);
	}
	{
		// 默认仅开放「流光·紫罗兰」；开启「开放全部主题」后解锁全部 60 套
		Setting skin = Setting::Select("主题风格", "默认仅开放流光·紫罗兰；开启「开放全部主题」解锁 60 套", "流光·紫罗兰", { "流光·紫罗兰" });
		skin.value = "流光·紫罗兰";
		skin.defaultValue = "流光·紫罗兰";
		s_appearance.addSetting(skin);
	}
	s_appearance.addSetting(Setting::Bool("开放全部主题", "手动开启：解锁全部 6 种显示模式 × 10 套配色（60 套）", false));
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
