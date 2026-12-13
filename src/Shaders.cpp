// CClickGUI HLSL 着色器管线：
//   • 背景着色器：GUI 绘制前在 GPU 上绘制面板背景（内置「极光」，可替换）
//   • 后处理 pass：GUI 绘制后的全屏效果，按注册顺序串接
//   • 源码在运行时经 D3DCompile 编译为 ps_4_0（缓存；设备重建后自动重编译）
//   • 输入 / 输出均为直通 Alpha，管线自动完成预乘转换

#include "Rhi.h"
#include "Util.h"

#include <mutex>

namespace cgui {

// ============================================================================
// 内置极光背景（默认启用；SetBackgroundShader 可整体替换）
// ============================================================================
namespace {

constexpr const char kAuroraSource[] = R"(
// NOVA 背景：深空网格光晕 + 轨道光团 + 极光丝带 + 鼠标聚光
float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
    float2 sz = cguiPanel.zw;
    if (sz.x < 2.0 || sz.y < 2.0) discard;

    float2 px = uv * cguiTime.zw;
    float2 q = (px - cguiPanel.xy) / sz;              // 面板内 0..1

    // 圆角矩形 SDF 裁剪（1px 抗锯齿）
    float2 half = sz * 0.5;
    float rad = clamp(cguiPanel2.x, 0.0, min(half.x, half.y));
    float2 d2 = abs(px - (cguiPanel.xy + half)) - (half - rad);
    float dist = length(max(d2, 0.0)) + min(max(d2.x, d2.y), 0.0) - rad;
    float mask = saturate(0.5 - dist);
    if (mask <= 0.0) discard;

    float t = cguiTime.x;
    float aspect = sz.x / max(sz.y, 1.0);

    // 深空底色：左上偏蓝紫，右下近黑
    float3 col = lerp(float3(0.165, 0.172, 0.260), float3(0.058, 0.064, 0.108),
                      saturate(q.y * 0.88 + q.x * 0.10));

    // 四个缓慢公转的网格光团（各向同性像素距离）
    float2 p1 = float2(0.20 + 0.13 * sin(t * 0.33), 0.22 + 0.11 * cos(t * 0.27));
    float2 p2 = float2(0.81 + 0.10 * cos(t * 0.37 + 1.3), 0.26 + 0.12 * sin(t * 0.23 + 2.1));
    float2 p3 = float2(0.55 + 0.22 * sin(t * 0.24 + 3.2), 0.88 + 0.08 * cos(t * 0.29));
    float2 p4 = float2(0.64 + 0.14 * cos(t * 0.20 + 4.0), 0.52 + 0.12 * sin(t * 0.31 + 1.0));
    float2 a1 = (q - p1) * float2(aspect, 1.0);
    float2 a2 = (q - p2) * float2(aspect, 1.0);
    float2 a3 = (q - p3) * float2(aspect, 1.0);
    float2 a4 = (q - p4) * float2(aspect, 1.0);
    col += float3(0.42, 0.24, 1.00) * exp(-dot(a1, a1) * 4.2) * 0.92;   // 紫罗兰
    col += float3(0.05, 0.38, 0.86) * exp(-dot(a2, a2) * 6.5) * 0.56;   // 天青
    col += float3(0.70, 0.12, 0.50) * exp(-dot(a3, a3) * 6.6) * 0.72;   // 品红
    col += float3(0.10, 0.48, 0.58) * exp(-dot(a4, a4) * 8.0) * 0.28;   // 青绿

    // 两条缓慢起伏的极光丝带
    float w1 = q.y - 0.34 - 0.14 * sin(q.x * 2.8 + t * 0.85) - 0.05 * sin(q.x * 6.1 - t * 0.61);
    float w2 = q.y - 0.72 - 0.10 * sin(q.x * 3.4 - t * 0.72 + 2.4);
    col += float3(0.12, 0.44, 0.98) * exp(-w1 * w1 * 20.0) * 0.27;
    col += float3(0.56, 0.18, 0.94) * exp(-w2 * w2 * 28.0) * 0.28;

    // 缓慢斜扫的柔光（约 12 秒一个周期）
    float sheen = exp(-pow((frac(t * 0.085) * 1.8 - 0.4 - (q.x * 0.7 + q.y * 0.3)) * 4.2, 2.0));
    col += float3(0.22, 0.20, 0.40) * sheen * 0.20;

    // 鼠标聚光（仅在鼠标位于面板内时生效）
    float2 mq = (cguiMouse.xy - cguiPanel.xy) / sz;
    float2 md = (q - mq) * float2(aspect, 1.0);
    col += float3(0.26, 0.24, 0.46) * exp(-dot(md, md) * 7.0) * cguiMouse.z * 0.55;

    // 细颗粒（避免大面积渐变出现色带）
    float grain = frac(sin(dot(px, float2(12.9898, 78.233))) * 43758.5453);
    col += (grain - 0.5) * 0.012;

    // 顶部玻璃高光
    col += float3(0.11, 0.12, 0.19) * pow(saturate(1.0 - q.y * 2.3), 2.0) * 0.9;

    // 边缘暗角 + 底部压暗
    float2 dq = (q - 0.5) * 2.0;
    col *= 1.0 - 0.14 * saturate((length(dq) * 1.15 - 0.55) * 1.6);
    col *= 1.0 - 0.08 * saturate(dq.y * 0.5 + 0.5);

    float alpha = mask * saturate(cguiPanel2.y) * 0.985;
    return float4(col, alpha);
}
)";

} // anonymous namespace

namespace {

// ---------------- 背景着色器状态 ----------------
struct BackgroundState {
	std::string source, error;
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
	s_bg.userOverride = true;
	s_bg.enabled = true;
	return compileBackground();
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

// InitGui 调用（幂等）：未设置过用户背景时注册内置极光
void registerBuiltinBackgroundShader() {
	std::lock_guard<std::recursive_mutex> lock(s_mtx);
	if (s_bg.userOverride) return;
	if (!s_bg.source.empty()) return;
	s_bg.source = kAuroraSource;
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
