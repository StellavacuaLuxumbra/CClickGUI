// CClickGUI HLSL 着色器管线：
//   • 背景着色器：GUI 绘制前在 GPU 上绘制面板背景（内置「极光」，可替换）
//   • 后处理 pass：GUI 绘制后的全屏效果，按注册顺序串接
//   • 源码在运行时经 D3DCompile 编译为 ps_4_0（缓存；设备重建后自动重编译）
//   • 输入 / 输出均为直通 Alpha，管线自动完成预乘转换

#include "Rhi.h"
#include "Util.h"

#include <cctype>
#include <mutex>

namespace cgui {

// ============================================================================
// 内置极光背景（默认启用；SetBackgroundShader 可整体替换）
// ============================================================================
namespace {

// ============================================================================
// 内置背景预设 1：NOVA — 域扭曲星云 + 星点 + 轨道光团 + 体积光束
// ============================================================================
constexpr const char kNovaSource[] = R"(
float nhash(float2 p) {
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}
float vnoise(float2 p) {
    float2 i = floor(p), f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = nhash(i);
    float b = nhash(i + float2(1, 0));
    float c = nhash(i + float2(0, 1));
    float d = nhash(i + float2(1, 1));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}
float fbm3(float2 p) {
    float v = 0.0, a = 0.5;
    [unroll] for (int i = 0; i < 3; ++i) {
        v += a * vnoise(p);
        p = p * 2.07 + float2(1.7, 9.2);
        a *= 0.5;
    }
    return v;
}

float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
    float2 sz = cguiPanel.zw;
    if (sz.x < 2.0 || sz.y < 2.0) discard;
    float2 px = pos.xy;
    float mask = cguiPanelMask(px);
    if (mask <= 0.0) discard;
    float2 q = (px - cguiPanel.xy) / sz;
    float aspect = sz.x / max(sz.y, 1.0);
    float t = cguiTime.x * max(cguiConfig.x, 0.0);

    // 深空底色：左上偏蓝紫，右下近黑
    float3 col = lerp(float3(0.110, 0.120, 0.195), float3(0.022, 0.026, 0.055),
                      saturate(q.y * 0.90 + q.x * 0.08));

    // 域扭曲星云（3 次 fbm 采样，形成有体积感的云团）
    float2 wp = float2(q.x * aspect, q.y) * 3.1;
    float2 warp = float2(
        fbm3(wp + float2(t * 0.035, 0.0)),
        fbm3(wp + float2(5.2, -t * 0.028)));
    float neb = fbm3(wp * 1.35 + warp * 1.75 + float2(-t * 0.02, t * 0.016));
    float n1 = smoothstep(0.36, 0.72, neb);
    float n2 = smoothstep(0.55, 0.90, neb);
    col += lerp(float3(0.32, 0.13, 0.82), float3(0.05, 0.42, 0.86),
                saturate(q.x * 0.8 + q.y * 0.2)) * n1 * 0.42;
    col += float3(0.76, 0.14, 0.54) * n2 * 0.24;

    // 四个缓慢公转的柔光团
    float2 p1 = float2(0.20 + 0.13 * sin(t * 0.33), 0.22 + 0.11 * cos(t * 0.27));
    float2 p2 = float2(0.81 + 0.10 * cos(t * 0.37 + 1.3), 0.26 + 0.12 * sin(t * 0.23 + 2.1));
    float2 p3 = float2(0.55 + 0.22 * sin(t * 0.24 + 3.2), 0.88 + 0.08 * cos(t * 0.29));
    float2 p4 = float2(0.64 + 0.14 * cos(t * 0.20 + 4.0), 0.52 + 0.12 * sin(t * 0.31 + 1.0));
    float2 a1 = (q - p1) * float2(aspect, 1.0);
    float2 a2 = (q - p2) * float2(aspect, 1.0);
    float2 a3 = (q - p3) * float2(aspect, 1.0);
    float2 a4 = (q - p4) * float2(aspect, 1.0);
    col += float3(0.44, 0.25, 1.00) * exp(-dot(a1, a1) * 4.4) * 0.55;
    col += float3(0.05, 0.40, 0.88) * exp(-dot(a2, a2) * 6.4) * 0.40;
    col += float3(0.74, 0.13, 0.54) * exp(-dot(a3, a3) * 6.8) * 0.38;
    col += float3(0.10, 0.50, 0.60) * exp(-dot(a4, a4) * 8.2) * 0.18;

    // 两条缓慢起伏的极光丝带
    float w1 = q.y - 0.34 - 0.14 * sin(q.x * 2.8 + t * 0.85) - 0.05 * sin(q.x * 6.1 - t * 0.61);
    float w2 = q.y - 0.72 - 0.10 * sin(q.x * 3.4 - t * 0.72 + 2.4);
    col += float3(0.12, 0.44, 0.98) * exp(-w1 * w1 * 20.0) * 0.22;
    col += float3(0.56, 0.18, 0.94) * exp(-w2 * w2 * 28.0) * 0.20;

    // 星点（两层，轻微闪烁）
    float2 sp = px / 6.0;
    float2 cell = floor(sp);
    float2 fp = frac(sp) - 0.5;
    float h1 = nhash(cell);
    float tw1 = 0.55 + 0.45 * sin(t * 1.7 + h1 * 41.0);
    float star1 = smoothstep(0.10, 0.0, length(fp)) * step(0.9965, h1) * tw1;
    float h2 = nhash(cell + 31.7);
    float tw2 = 0.5 + 0.5 * sin(t * 1.3 + h2 * 33.0);
    float star2 = smoothstep(0.06, 0.0, length(frac(sp * 0.73) - 0.5)) * step(0.9985, h2) * tw2;
    col += float3(0.78, 0.84, 1.00) * (star1 * 0.9 + star2 * 0.5);

    // 顶部体积光束
    float2 rq = q - float2(0.18, -0.08);
    float ang = atan2(rq.y, rq.x);
    float rays = pow(saturate(0.5 + 0.5 * sin(ang * 9.0 +
        fbm3(float2(ang * 1.6, t * 0.08)) * 4.0)), 5.0);
    rays *= exp(-length(rq) * 2.4) * 0.16;
    col += float3(0.36, 0.30, 0.66) * rays;

    // 鼠标聚光（仅在鼠标位于面板内时生效）
    float2 mq = (cguiMouse.xy - cguiPanel.xy) / sz;
    float2 md = (q - mq) * float2(aspect, 1.0);
    col += float3(0.28, 0.25, 0.48) * exp(-dot(md, md) * 7.5) *
           cguiMouse.z * cguiConfig.z * 0.55;

    // 缓慢斜扫的柔光
    float sheen = exp(-pow((frac(t * 0.075) * 1.8 - 0.4 - (q.x * 0.7 + q.y * 0.3)) * 4.2, 2.0));
    col += float3(0.22, 0.20, 0.40) * sheen * 0.16;

    // 细颗粒 + 顶部玻璃高光 + 暗角
    float grain = frac(sin(dot(px, float2(12.9898, 78.233))) * 43758.5453);
    col += (grain - 0.5) * 0.013;
    col += float3(0.10, 0.11, 0.17) * pow(saturate(1.0 - q.y * 2.3), 2.0) * 0.8;
    float2 dq = (q - 0.5) * 2.0;
    col *= 1.0 - 0.14 * saturate((length(dq) * 1.15 - 0.55) * 1.6);
    col *= 1.0 - 0.08 * saturate(dq.y * 0.5 + 0.5);
    col *= max(cguiConfig.y, 0.0);

    float alpha = mask * saturate(cguiPanel2.y) * 0.985;
    return float4(col, alpha);
}
)";

// ============================================================================
// 内置背景预设 2：AURORA — 流动极光帷幕（青绿 / 天蓝 / 紫罗兰）
// ============================================================================
constexpr const char kAuroraCurtainSource[] = R"(
float ahash(float2 p) {
    p = frac(p * float2(127.1, 311.7));
    p += dot(p, p + 34.5);
    return frac(p.x * p.y);
}

float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
    float2 sz = cguiPanel.zw;
    if (sz.x < 2.0 || sz.y < 2.0) discard;
    float2 px = pos.xy;
    float mask = cguiPanelMask(px);
    if (mask <= 0.0) discard;
    float2 q = (px - cguiPanel.xy) / sz;
    float aspect = sz.x / max(sz.y, 1.0);
    float t = cguiTime.x * max(cguiConfig.x, 0.0);

    float3 col = lerp(float3(0.022, 0.075, 0.115), float3(0.006, 0.016, 0.038),
                      saturate(q.y * 0.9));

    // 四道流动的极光帷幕
    [unroll] for (int i = 0; i < 4; ++i) {
        float fi = (float)i;
        float bx = 0.14 + fi * 0.22;
        float warp = 0.11 * sin(q.y * 3.4 + t * 0.28 + fi * 1.7)
                   + 0.035 * sin(q.y * 7.2 - t * 0.42 + fi * 2.1);
        float band = exp(-pow((q.x - bx - warp) * (4.2 + fi * 0.9), 2.0));
        float pulse = 0.62 + 0.38 * sin(q.y * 4.2 - t * 0.55 + fi * 1.3);
        float3 c = lerp(float3(0.10, 0.95, 0.62), float3(0.36, 0.42, 1.0), fi / 3.0);
        col += c * band * pulse * (0.24 + fi * 0.03);
    }

    // 中央大面积柔光，避免只有细带
    float broad = exp(-pow((q.x - 0.46 - 0.10 * sin(t * 0.18)) * 1.8, 2.0));
    col += float3(0.04, 0.30, 0.28) * broad * (0.42 + 0.28 * (1.0 - q.y));

    // 顶部辉光 + 稀疏星点
    col += float3(0.07, 0.28, 0.30) * pow(saturate(1.0 - q.y * 2.2), 2.0) * 0.55;
    float2 sp = px / 7.0;
    float2 cell = floor(sp);
    float2 fp = frac(sp) - 0.5;
    float h = ahash(cell);
    float star = smoothstep(0.08, 0.0, length(fp)) * step(0.997, h) *
                 (0.5 + 0.5 * sin(t * 2.0 + h * 40.0));
    col += float3(0.70, 0.95, 1.00) * star * 0.8;

    // 鼠标聚光（青绿）
    float2 mq = (cguiMouse.xy - cguiPanel.xy) / sz;
    float2 md = (q - mq) * float2(aspect, 1.0);
    col += float3(0.16, 0.46, 0.46) * exp(-dot(md, md) * 7.0) *
           cguiMouse.z * cguiConfig.z * 0.45;

    float grain = frac(sin(dot(px, float2(12.9898, 78.233))) * 43758.5453);
    col += (grain - 0.5) * 0.012;
    float2 dq = (q - 0.5) * 2.0;
    col *= 1.0 - 0.16 * saturate((length(dq) * 1.15 - 0.55) * 1.6);
    col *= 1.0 - 0.10 * saturate(dq.y * 0.5 + 0.5);
    col *= max(cguiConfig.y, 0.0);

    return float4(col, mask * saturate(cguiPanel2.y) * 0.985);
}
)";

// ============================================================================
// 内置背景预设 3：MONO — 极简石墨 + 斜扫银光（最低调）
// ============================================================================
constexpr const char kMonoSource[] = R"(
float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
    float2 sz = cguiPanel.zw;
    if (sz.x < 2.0 || sz.y < 2.0) discard;
    float2 px = pos.xy;
    float mask = cguiPanelMask(px);
    if (mask <= 0.0) discard;
    float2 q = (px - cguiPanel.xy) / sz;
    float aspect = sz.x / max(sz.y, 1.0);
    float t = cguiTime.x * max(cguiConfig.x, 0.0);

    float3 col = lerp(float3(0.180, 0.185, 0.230), float3(0.035, 0.038, 0.052),
                      saturate(q.y * 1.05));

    // 缓慢斜扫的银色高光
    float sheen = exp(-pow((q.x * 0.75 + q.y * 0.55 - frac(t * 0.06) * 1.5) * 3.2, 2.0));
    col += float3(0.38, 0.39, 0.48) * sheen * 0.22;

    // 左上冷光 + 大面积银色柔光
    float2 g = q - float2(0.20, 0.14);
    col += float3(0.12, 0.13, 0.18) * exp(-dot(g, g) * 6.0) * 0.70;
    float2 g2 = q - float2(0.48, 0.34);
    col += float3(0.12, 0.12, 0.15) * exp(-dot(g2, g2) * 4.0) * 0.45;

    // 鼠标银光
    float2 mq = (cguiMouse.xy - cguiPanel.xy) / sz;
    float2 md = (q - mq) * float2(aspect, 1.0);
    col += float3(0.34, 0.35, 0.42) * exp(-dot(md, md) * 8.0) *
           cguiMouse.z * cguiConfig.z * 0.45;

    float grain = frac(sin(dot(px, float2(12.9898, 78.233))) * 43758.5453);
    col += (grain - 0.5) * 0.015;
    float2 dq = (q - 0.5) * 2.0;
    col *= 1.0 - 0.18 * saturate((length(dq) * 1.2 - 0.55) * 1.5);
    col *= max(cguiConfig.y, 0.0);

    return float4(col, mask * saturate(cguiPanel2.y) * 0.985);
}
)";

// ---------------- 内置预设表 ----------------
struct PresetEntry { const char* name; const char* source; };
constexpr PresetEntry kPresets[] = {
	{ "NOVA",   kNovaSource },
	{ "AURORA", kAuroraCurtainSource },
	{ "MONO",   kMonoSource },
};

bool sameName(const char* a, const char* b) {
	if (!a || !b) return false;
	while (*a && *b) {
		if (std::tolower((unsigned char)*a) != std::tolower((unsigned char)*b)) return false;
		++a; ++b;
	}
	return *a == 0 && *b == 0;
}

} // anonymous namespace

namespace {

// ---------------- 背景着色器状态 ----------------
struct BackgroundState {
	std::string source, error, preset;
	ID3D11PixelShader* ps = nullptr;
	bool enabled = true;
	bool compiled = false;
	bool userOverride = false;
	unsigned long long gen = 0;
};

std::recursive_mutex s_mtx;
BackgroundState s_bg;

bool compileBackground() {
	if (s_bg.ps) { s_bg.ps->Release(); s_bg.ps = nullptr; }
	s_bg.compiled = false;
	s_bg.error.clear();
	if (s_bg.source.empty()) return false;
	std::string src = std::string(detail::rhi::kShaderPrologue) + s_bg.source;
	if (!detail::rhi::compilePixelShader(src, "main", "ps_4_0", &s_bg.ps, s_bg.error)) return false;
	s_bg.compiled = true;
	s_bg.gen = detail::rhi::generation();
	return true;
}

// ---------------- 后处理 pass 状态 ----------------
struct PassEntry {
	std::string name, source, error;
	ID3D11PixelShader* ps = nullptr;
	bool enabled = true;
	bool compiled = false;
	unsigned long long gen = 0;   // 编译时的设备代际
};

std::vector<PassEntry> s_passes;

[[nodiscard]] PassEntry* findEntry(const std::string& name) {
	for (auto& e : s_passes) if (e.name == name) return &e;
	return nullptr;
}

// 编译（或按设备代际重编译）单个 pass
bool compileOne(PassEntry& e) {
	if (e.compiled && e.gen == detail::rhi::generation()) return true;
	if (e.ps) { e.ps->Release(); e.ps = nullptr; }
	e.compiled = false;
	e.error.clear();
	std::string src = std::string(detail::rhi::kShaderPrologue) + e.source;
	if (!detail::rhi::compilePixelShader(src, "main", "ps_4_0", &e.ps, e.error)) return false;
	e.compiled = true;
	e.gen = detail::rhi::generation();
	return true;
}

} // anonymous namespace

// ============================================================================
// 背景着色器 API
// ============================================================================
bool SetBackgroundShader(const char* hlslSource) {
	if (!hlslSource || !*hlslSource) return false;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	s_bg.source = hlslSource;
	s_bg.preset = "CUSTOM";
	s_bg.userOverride = true;
	s_bg.enabled = true;
	return compileBackground();
}

bool SetBackgroundPreset(const char* presetName) {
	if (!presetName || !*presetName) return false;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	for (const auto& p : kPresets) {
		if (!sameName(p.name, presetName)) continue;
		s_bg.source = p.source;
		s_bg.preset = p.name;
		s_bg.userOverride = true;
		s_bg.enabled = true;
		return compileBackground();
	}
	s_bg.error = std::string("未知背景预设：") + presetName;
	return false;
}

std::vector<std::string> GetBackgroundPresetNames() {
	std::vector<std::string> names;
	names.reserve(sizeof(kPresets) / sizeof(kPresets[0]));
	for (const auto& p : kPresets) names.emplace_back(p.name);
	return names;
}

bool SetBackgroundShaderFile(const char* hlslFilePath) {
	if (!hlslFilePath || !*hlslFilePath) return false;
	FILE* fp = _wfopen(detail::util::toWide(hlslFilePath).c_str(), L"rb");
	if (!fp) return false;
	std::string source;
	char buf[4096];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) source.append(buf, n);
	fclose(fp);
	if (source.empty()) return false;
	if (source.size() >= 3 && (unsigned char)source[0] == 0xEF && (unsigned char)source[1] == 0xBB && (unsigned char)source[2] == 0xBF)
		source.erase(0, 3);
	return SetBackgroundShader(source.c_str());
}

void ClearBackgroundShader() {
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	if (s_bg.ps) { s_bg.ps->Release(); s_bg.ps = nullptr; }
	s_bg.source.clear();
	s_bg.preset.clear();
	s_bg.error.clear();
	s_bg.compiled = false;
	s_bg.userOverride = true;   // 不再自动回退到内置背景
}

void SetBackgroundShaderEnabled(bool enabled) {
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	s_bg.enabled = enabled;
}

bool IsBackgroundShaderEnabled() {
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	return s_bg.enabled && !s_bg.source.empty();
}

std::string GetBackgroundShaderError() {
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	return s_bg.error;
}

namespace detail {

// InitGui 调用（幂等）：未设置过用户背景时注册内置 NOVA
void registerBuiltinBackgroundShader() {
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	if (s_bg.userOverride) return;
	if (!s_bg.source.empty()) return;
	s_bg.source = kNovaSource;
	s_bg.preset = "NOVA";
	compileBackground();
}

bool backgroundShaderActive() {
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	return s_bg.enabled && !s_bg.source.empty();
}

// GUI 绘制前执行：背景着色器 → RT1（直通），预乘 → RT0
void runBackgroundPass(GuiContext& c, const c_rect& panel, float timeSec, float dtSec) {
	if (c.w <= 0 || c.h <= 0) return;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	if (!s_bg.enabled || s_bg.source.empty()) return;
	if (!s_bg.compiled || s_bg.gen != rhi::generation()) compileBackground();
	if (!s_bg.compiled) return;
	if (dtSec <= 0.0f) dtSec = 0.016f;
	if (dtSec > 0.25f) dtSec = 0.25f;
	if (!rhi::runFullscreenPass(s_bg.ps, 0, 1, timeSec, dtSec, panel)) { rhi::unbindTargets(); return; }
	rhi::runFullscreenPass(rhi::psPremultiply(), 1, 0, timeSec, dtSec, panel);
	rhi::unbindTargets();
}

// 竖条模式：顶栏 + 每一条竖栏各自绘制一份背景，逐区域预乘混合到 RT0
void runBackgroundRegions(GuiContext& c, const std::vector<ShaderRegion>& regions, float openEase, float timeSec, float dtSec) {
	if (c.w <= 0 || c.h <= 0 || regions.empty()) return;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	if (!s_bg.enabled || s_bg.source.empty()) return;
	if (!s_bg.compiled || s_bg.gen != rhi::generation()) compileBackground();
	if (!s_bg.compiled) return;
	if (dtSec <= 0.0f) dtSec = 0.016f;
	if (dtSec > 0.25f) dtSec = 0.25f;
	for (const auto& reg : regions) {
		if (reg.rect.width() <= 0 || reg.rect.height() <= 0) continue;
		rhi::setPanelInfo(reg.rect, reg.radius, openEase);
		rhi::clearRenderTarget(1);
		if (!rhi::runFullscreenPass(s_bg.ps, 0, 1, timeSec, dtSec, reg.rect)) { rhi::unbindTargets(); return; }
		rhi::runFullscreenPass(rhi::psPremultiply(), 1, 0, timeSec, dtSec, reg.rect, true);
	}
	rhi::unbindTargets();
}

// ============================================================================
// 后处理 pass 注册 API
// ============================================================================
} // namespace detail

bool AddShaderPass(const char* name, const char* hlslSource, bool enabled) {
	if (!name || !*name || !hlslSource || !*hlslSource) return false;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	PassEntry* e = findEntry(name);
	if (!e) {
		s_passes.push_back({ std::string(name), std::string(hlslSource), {}, nullptr, enabled, false, 0 });
		e = &s_passes.back();
	}
	else { e->source = hlslSource; e->enabled = enabled; }
	return compileOne(*e);
}

bool AddShaderPassFile(const char* name, const char* hlslFilePath, bool enabled) {
	if (!name || !*name || !hlslFilePath || !*hlslFilePath) return false;
	FILE* fp = _wfopen(detail::util::toWide(hlslFilePath).c_str(), L"rb");
	if (!fp) return false;
	std::string source;
	char buf[4096];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) source.append(buf, n);
	fclose(fp);
	if (source.empty()) return false;
	// 跳过 UTF-8 BOM（记事本保存的 .hlsl 常见）
	if (source.size() >= 3 && (unsigned char)source[0] == 0xEF && (unsigned char)source[1] == 0xBB && (unsigned char)source[2] == 0xBF)
		source.erase(0, 3);
	return AddShaderPass(name, source.c_str(), enabled);
}

bool SetShaderPassSource(const char* name, const char* hlslSource) {
	if (!name || !*name || !hlslSource || !*hlslSource) return false;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	PassEntry* e = findEntry(name);
	if (!e) { s_passes.push_back({ std::string(name), std::string(hlslSource), {}, nullptr, true, false, 0 }); e = &s_passes.back(); }
	else e->source = hlslSource;
	return compileOne(*e);
}

void RemoveShaderPass(const char* name) {
	if (!name) return;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	for (auto it = s_passes.begin(); it != s_passes.end(); ++it) {
		if (it->name == name) {
			if (it->ps) it->ps->Release();
			s_passes.erase(it);
			return;
		}
	}
}

void SetShaderPassEnabled(const char* name, bool enabled) {
	if (!name) return;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	if (auto* e = findEntry(name)) e->enabled = enabled;
}

bool HasShaderPass(const char* name) {
	if (!name) return false;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	return findEntry(name) != nullptr;
}

bool IsShaderPassEnabled(const char* name) {
	if (!name) return false;
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	auto* e = findEntry(name);
	return e && e->enabled;
}

std::vector<std::string> GetShaderPassNames() {
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	std::vector<std::string> out;
	out.reserve(s_passes.size());
	for (auto& e : s_passes) out.push_back(e.name);
	return out;
}

std::string GetShaderPassError(const char* name) {
	if (!name) return {};
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	auto* e = findEntry(name);
	return e ? e->error : std::string();
}

namespace detail {

// ============================================================================
// 每帧执行（endFrame 之后、readback 之前，持 ctx 互斥锁调用）
// ============================================================================
void runShaderPasses(GuiContext& c, float timeSec, float dtSec) {
	if (c.w <= 0 || c.h <= 0) return;
	if (dtSec <= 0.0f) dtSec = 0.016f;
	if (dtSec > 0.25f) dtSec = 0.25f;

	std::lock_guard<std::recursive_mutex> lock(s_mtx);

	// 是否有启用的 pass
	bool any = false;
	for (auto& e : s_passes) if (e.enabled) { any = true; break; }
	if (!any) return;

	// 设备重建后重编译
	for (auto& e : s_passes) {
		if (!e.enabled) continue;
		if (!e.compiled || e.gen != rhi::generation()) compileOne(e);
	}
	// 全部编译失败则跳过
	bool anyCompiled = false;
	for (auto& e : s_passes) if (e.enabled && e.compiled) { anyCompiled = true; break; }
	if (!anyCompiled) return;

	c_rect reg = c.contentRect;

	// 预乘 → 直通（RT0 → RT1）
	if (!rhi::runFullscreenPass(rhi::psUnpremultiply(), 0, 1, timeSec, dtSec, reg)) return;
	int cur = 1;

	// 用户 pass ping-pong
	for (auto& e : s_passes) {
		if (!e.enabled || !e.compiled) continue;
		if (!rhi::runFullscreenPass(e.ps, cur, 1 - cur, timeSec, dtSec, reg)) return;
		cur = 1 - cur;
	}

	// 直通 → 预乘，最终回到 RT0（读回源）
	if (cur == 0) {
		if (!rhi::runFullscreenPass(rhi::psPremultiply(), 0, 1, timeSec, dtSec, reg)) return;
		rhi::copyTexture(1, 0);
	} else {
		if (!rhi::runFullscreenPass(rhi::psPremultiply(), 1, 0, timeSec, dtSec, reg)) return;
	}

	rhi::unbindTargets();   // 解绑 RTV/SRV，供下一帧 D2D 重绘
}

// 是否存在启用的 pass：着色器可能基于 cguiTime 做动画，需要驱动逐帧重绘
bool anyShaderPassEnabled() {
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	for (auto& e : s_passes) if (e.enabled) return true;
	return s_bg.enabled && !s_bg.source.empty();   // 背景着色器同样是动画驱动
}

} // namespace detail
} // namespace cgui
