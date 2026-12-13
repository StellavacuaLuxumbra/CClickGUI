// ============================================================================
// CClickGUI Hello World（最简示例）
//   • Alt+C 呼出 / 关闭面板
//   • 左键「Hello World」行 → 弹出问候 Toast，内容可在设置里改
//   • 左键「退出程序」行 → 结束演示
//   • 演示现代 HLSL 后处理着色器：边缘柔光（可注释掉 AddShaderPass 关闭）
// ============================================================================

#include <CClickGUI.h>
#include <cstdio>
#include <windows.h>

using namespace cgui;

static bool g_running = true;

static Feature s_hello("Hello World", "示例", "启用后弹出问候 Toast");
static Feature s_exit("退出程序", "示例", "结束演示");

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

static void registerDemoShader() {
	// 内置 NOVA 背景由 InitGui 自动注册并默认启用：面板打开即可看到流动的极光。
	if (IsBackgroundShaderEnabled())
		printf("背景着色器：内置「NOVA」已启用（可用 SetBackgroundShaderFile 替换）\n");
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

int main() {
	SetConsoleOutputCP(CP_UTF8);
	printf("CClickGUI Hello World（Alt+C 呼出面板，D3D11 GPU 渲染）\n");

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

	if (!InitGui()) { printf("InitGui 失败\n"); return 1; }

	// 注册 HLSL 全屏后处理着色器（面板打开即可看到沿对角线扫过的光带）
	registerDemoShader();

	RefreshAllHotkeys();
	s_hello.setEnabled(true);   // 演示：默认启用一个模块，展示活动环 / 卡片状态

	while (g_running) {
		Tick();
		Sleep(1);
	}

	ShutdownAllFeatures();
	ShutdownGui();
	printf("演示结束\n");
	return 0;
}
