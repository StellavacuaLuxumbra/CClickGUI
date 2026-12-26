// CClickGUI GPU 后端：D3D11 设备（硬件 → WARP 回退）+ Direct2D 渲染目标 +
// DirectWrite 文字工厂 + 全屏 HLSL pass 运行 + 脏区域 GPU→CPU 读回。
//
// 呈现链路：D2D 绘制 GUI（预乘 Alpha）→ HLSL 后处理（直通 Alpha ping-pong）
//          → 预乘回 RT0 → 按内容包围盒读回 CPU → UpdateLayeredWindow。

#include "Rhi.h"

#ifdef _MSC_VER
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "d3dcompiler.lib")
#endif

#include <memory>
#include <vector>

namespace cgui {
namespace detail {
namespace rhi {

namespace {

// 全屏三角形顶点着色器（SV_VertexID 免顶点缓冲）
constexpr const char kVsSource[] =
	"struct VSOut { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };\n"
	"VSOut main(uint id : SV_VertexID) {\n"
	"    VSOut o;\n"
	"    o.uv = float2((id << 1) & 2, id & 2);\n"
	"    o.pos = float4(o.uv.x * 2.0 - 1.0, 1.0 - o.uv.y * 2.0, 0.0, 1.0);\n"
	"    return o;\n"
	"}\n";

// 内置 pass：直通 → 预乘 / 预乘 → 直通
constexpr const char kPsUnpremultiplyTail[] =
	"float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {\n"
	"    return cguiUnpremultiply(SampleInput(uv));\n"
	"}\n";
constexpr const char kPsPremultiplyTail[] =
	"float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {\n"
	"    return cguiPremultiply(SampleInput(uv));\n"
	"}\n";

struct RhiState {
	bool initialized = false;
	ID3D11Device* dev = nullptr;
	ID3D11DeviceContext* ctx = nullptr;
	D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_10_0;
	ID3D11Texture2D* tex[2] = { nullptr, nullptr };
	ID3D11RenderTargetView* rtv[2] = { nullptr, nullptr };
	ID3D11ShaderResourceView* srv[2] = { nullptr, nullptr };
	ID3D11Texture2D* staging = nullptr;
	IDXGISurface* surface = nullptr;         // RT0 的 DXGI 表面（D2D 渲染目标）
	ID2D1Factory* d2dFactory = nullptr;
	ID2D1RenderTarget* d2d = nullptr;
	IDWriteFactory* dwrite = nullptr;
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader* psUnpremultiply = nullptr;
	ID3D11PixelShader* psPremultiply = nullptr;
	ID3D11Buffer* cb = nullptr;
	ID3D11SamplerState* sampler = nullptr;
	ID3D11BlendState* blendPremul = nullptr;
	int w = 0, h = 0;
	unsigned long long generation = 0;
	std::vector<c_rect> clipStack;
	// 面板几何（背景着色器用）
	float panelX = 0.0f, panelY = 0.0f, panelW = 0.0f, panelH = 0.0f;
	float panelRadius = 0.0f, panelEase = 0.0f;
};

RhiState g;

template <typename T> void safeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

void releaseTargets() {
	safeRelease(g.d2d);
	safeRelease(g.surface);
	for (int i = 0; i < 2; ++i) { safeRelease(g.rtv[i]); safeRelease(g.srv[i]); safeRelease(g.tex[i]); }
	safeRelease(g.staging);
}

void releaseDeviceObjects() {
	releaseTargets();
	safeRelease(g.cb);
	safeRelease(g.sampler);
	safeRelease(g.blendPremul);
	safeRelease(g.vs);
	safeRelease(g.psUnpremultiply);
	safeRelease(g.psPremultiply);
	safeRelease(g.ctx);
	safeRelease(g.dev);
	g.initialized = false;
	g.w = 0; g.h = 0;
}

// ---- 内部 HLSL 编译 ----
HRESULT compileInternalShader(const std::string& source, const char* entry, const char* profile, ID3DBlob** blob) {
	return D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr,
		entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, blob, nullptr);
}

bool buildInternalShaders(std::string& err) {
	ID3DBlob* blob = nullptr;
	if (FAILED(compileInternalShader(kVsSource, "main", "vs_4_0", &blob))) { err = "vs_4_0 编译失败"; return false; }
	HRESULT hr = g.dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &g.vs);
	blob->Release();
	if (FAILED(hr)) { err = "顶点着色器创建失败"; return false; }

	std::string src = std::string(kShaderPrologue) + kPsUnpremultiplyTail;
	if (FAILED(compileInternalShader(src, "main", "ps_4_0", &blob))) { err = "预乘转换着色器编译失败"; return false; }
	hr = g.dev->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &g.psUnpremultiply);
	blob->Release();
	if (FAILED(hr)) { err = "预乘转换着色器创建失败"; return false; }

	src = std::string(kShaderPrologue) + kPsPremultiplyTail;
	if (FAILED(compileInternalShader(src, "main", "ps_4_0", &blob))) { err = "预乘转换着色器编译失败"; return false; }
	hr = g.dev->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &g.psPremultiply);
	blob->Release();
	if (FAILED(hr)) { err = "预乘转换着色器创建失败"; return false; }
	return true;
}

// ---- 设备 + 固定资源创建 ----
bool createDevice(std::string& err) {
	releaseDeviceObjects();

	UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
	D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
		D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
	HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
		levels, 4, D3D11_SDK_VERSION, &g.dev, &g.level, &g.ctx);
	if (FAILED(hr)) {
		// 无硬件加速（远程桌面 / 虚拟机等）回退到 WARP 软件光栅化
		hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
			levels, 4, D3D11_SDK_VERSION, &g.dev, &g.level, &g.ctx);
	}
	if (FAILED(hr)) { err = "D3D11 设备创建失败（硬件与 WARP 均不可用）"; return false; }

	if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
		reinterpret_cast<IUnknown**>(&g.dwrite)))) {
		err = "DirectWrite 工厂创建失败"; releaseDeviceObjects(); return false;
	}
	if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g.d2dFactory))) {
		err = "Direct2D 工厂创建失败"; releaseDeviceObjects(); return false;
	}

	D3D11_SAMPLER_DESC sd = {};
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	if (FAILED(g.dev->CreateSamplerState(&sd, &g.sampler))) {
		err = "采样器创建失败"; releaseDeviceObjects(); return false;
	}

	D3D11_BUFFER_DESC bd = {};
	bd.ByteWidth = 96;   // 6 × float4：time / region / panel / panel2 / mouse / config
	bd.Usage = D3D11_USAGE_DEFAULT;
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	if (FAILED(g.dev->CreateBuffer(&bd, nullptr, &g.cb))) {
		err = "常量缓冲创建失败"; releaseDeviceObjects(); return false;
	}

	// 预乘 Alpha 合成状态（竖条模式逐栏背景叠加到 RT0）
	D3D11_BLEND_DESC blendDesc = {};
	blendDesc.RenderTarget[0].BlendEnable = TRUE;
	blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
	blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
	blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	if (FAILED(g.dev->CreateBlendState(&blendDesc, &g.blendPremul))) {
		err = "混合状态创建失败"; releaseDeviceObjects(); return false;
	}

	if (!buildInternalShaders(err)) { releaseDeviceObjects(); return false; }

	g.initialized = true;
	++g.generation;
	return true;
}

} // anonymous namespace

// ---- 按尺寸重建渲染目标 / 暂存纹理 / D2D 目标 ----
bool ensureSize(int w, int h) {
	if (!g.initialized) return false;
	if (w <= 0 || h <= 0) return false;
	if (w == g.w && h == g.h && g.tex[0] && g.d2d) return true;

	releaseTargets();
	g.clipStack.clear();

	D3D11_TEXTURE2D_DESC td = {};
	td.Width = (UINT)w; td.Height = (UINT)h; td.MipLevels = 1; td.ArraySize = 1;
	td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_DEFAULT;
	td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	for (int i = 0; i < 2; ++i) {
		if (FAILED(g.dev->CreateTexture2D(&td, nullptr, &g.tex[i]))) { releaseTargets(); return false; }
		if (FAILED(g.dev->CreateRenderTargetView(g.tex[i], nullptr, &g.rtv[i]))) { releaseTargets(); return false; }
		if (FAILED(g.dev->CreateShaderResourceView(g.tex[i], nullptr, &g.srv[i]))) { releaseTargets(); return false; }
	}

	D3D11_TEXTURE2D_DESC sd = td;
	sd.BindFlags = 0;
	sd.Usage = D3D11_USAGE_STAGING;
	sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	if (FAILED(g.dev->CreateTexture2D(&sd, nullptr, &g.staging))) { releaseTargets(); return false; }

	if (FAILED(g.tex[0]->QueryInterface(__uuidof(IDXGISurface), (void**)&g.surface))) { releaseTargets(); return false; }
	D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
		D2D1_RENDER_TARGET_TYPE_DEFAULT,
		D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
	if (FAILED(g.d2dFactory->CreateDxgiSurfaceRenderTarget(g.surface, &props, &g.d2d))) { releaseTargets(); return false; }

	g.w = w; g.h = h;
	return true;
}

// ============================================================================
// 生命周期
// ============================================================================
bool init() {
	if (g.initialized) return true;
	std::string err;
	if (!createDevice(err)) return false;
	return true;
}

void shutdown() {
	releaseDeviceObjects();
	g.clipStack.clear();
	safeRelease(g.d2dFactory);
	safeRelease(g.dwrite);
}

unsigned long long generation() { return g.generation; }

// ============================================================================
// 帧流程
// ============================================================================
bool beginFrame() {
	if (!g.initialized || !g.d2d) return false;
	// 设备丢失（TDR 等）自动重建
	if (g.dev->GetDeviceRemovedReason() != S_OK) {
		std::string err;
		if (!createDevice(err)) return false;
	}
	const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	g.ctx->OMSetRenderTargets(1, &g.rtv[0], nullptr);
	g.ctx->ClearRenderTargetView(g.rtv[0], clear);
	g.ctx->OMSetRenderTargets(1, &g.rtv[1], nullptr);
	g.ctx->ClearRenderTargetView(g.rtv[1], clear);
	unbindTargets();
	return true;
}

void beginDraw() {
	if (!g.initialized || !g.d2d) return;
	// 竖条背景合成可能留下混合状态；D2D 绘制前恢复默认
	if (g.ctx) g.ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	g.d2d->BeginDraw();
}

void setPanelInfo(const c_rect& panel, float radiusPx, float openEase) {
	g.panelX = (float)panel.l;
	g.panelY = (float)panel.t;
	g.panelW = (float)panel.width();
	g.panelH = (float)panel.height();
	g.panelRadius = radiusPx;
	g.panelEase = openEase;
}

bool endFrame() {
	if (!g.initialized || !g.d2d) return false;
	while (!g.clipStack.empty()) { g.d2d->PopAxisAlignedClip(); g.clipStack.pop_back(); }
	return SUCCEEDED(g.d2d->EndDraw());
}

void syncClip(const c_rect& r) {
	if (!g.d2d) return;
	while (!g.clipStack.empty() && g.clipStack.back() != r) {
		g.d2d->PopAxisAlignedClip();
		g.clipStack.pop_back();
	}
	if (g.clipStack.empty() || g.clipStack.back() != r) {
		g.d2d->PushAxisAlignedClip(
			D2D1::RectF((FLOAT)r.l, (FLOAT)r.t, (FLOAT)r.r + 1.0f, (FLOAT)r.b + 1.0f),
			D2D1_ANTIALIAS_MODE_ALIASED);
		g.clipStack.push_back(r);
	}
}

ID2D1RenderTarget* d2d() { return g.d2d; }
IDWriteFactory* dwrite() { return g.dwrite; }

// ============================================================================
// HLSL 全屏 pass
// ============================================================================
bool compilePixelShader(const std::string& source, const std::string& entry,
	const char* profile, ID3D11PixelShader** out, std::string& err) {
	if (!out) return false;
	*out = nullptr;
	if (!g.initialized) { err = "GPU 后端未初始化"; return false; }
	ID3DBlob* blob = nullptr;
	ID3DBlob* errBlob = nullptr;
	HRESULT hr = D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr,
		entry.c_str(), profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errBlob);
	if (FAILED(hr)) {
		if (errBlob) { err = (const char*)errBlob->GetBufferPointer(); errBlob->Release(); }
		else err = "编译失败";
		return false;
	}
	if (errBlob) errBlob->Release();
	hr = g.dev->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, out);
	blob->Release();
	if (FAILED(hr)) { err = "像素着色器对象创建失败"; return false; }
	return true;
}

bool runFullscreenPass(ID3D11PixelShader* ps, int srcTex, int dstTex,
	float timeSec, float dtSec, const c_rect& region, bool blend) {
	if (!g.initialized || !ps) return false;
	if (srcTex < 0 || srcTex > 1 || dstTex < 0 || dstTex > 1) return false;

	GuiContext& c = ctx();
	bool mouseInPanel = g.panelW > 0.0f && g.panelH > 0.0f &&
		(float)c.mouseX >= g.panelX && (float)c.mouseX <= g.panelX + g.panelW &&
		(float)c.mouseY >= g.panelY && (float)c.mouseY <= g.panelY + g.panelH;

	struct PerFrame {
		float time, dt, w, h;        // cguiTime
		float rl, rt, rr, rb;        // cguiRegion
		float px, py, pw, ph;        // cguiPanel
		float rad, ease, unused0, unused1;  // cguiPanel2
		float mx, my, inside, unused2;      // cguiMouse
		float cfgSpeed, cfgBrightness, cfgGlow, unused3;  // cguiConfig
	} data = { timeSec, dtSec, (float)g.w, (float)g.h,
		(float)region.l, (float)region.t, (float)region.r, (float)region.b,
		g.panelX, g.panelY, g.panelW, g.panelH,
		g.panelRadius, g.panelEase, 0.0f, 0.0f,
		(float)c.mouseX, (float)c.mouseY, mouseInPanel ? 1.0f : 0.0f, 0.0f,
		c.appearance.backgroundSpeed, c.appearance.backgroundBrightness,
		c.appearance.mouseGlow, 0.0f };
	g.ctx->UpdateSubresource(g.cb, 0, nullptr, &data, 0, 0);

	g.ctx->OMSetRenderTargets(1, &g.rtv[dstTex], nullptr);
	g.ctx->OMSetBlendState(blend ? g.blendPremul : nullptr, nullptr, 0xFFFFFFFF);
	D3D11_VIEWPORT vp = { 0.0f, 0.0f, (FLOAT)g.w, (FLOAT)g.h, 0.0f, 1.0f };
	g.ctx->RSSetViewports(1, &vp);
	g.ctx->IASetInputLayout(nullptr);
	g.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	g.ctx->VSSetShader(g.vs, nullptr, 0);
	g.ctx->PSSetShader(ps, nullptr, 0);
	g.ctx->PSSetShaderResources(0, 1, &g.srv[srcTex]);
	g.ctx->PSSetSamplers(0, 1, &g.sampler);
	g.ctx->VSSetConstantBuffers(0, 1, &g.cb);
	g.ctx->PSSetConstantBuffers(0, 1, &g.cb);
	g.ctx->Draw(3, 0);

	ID3D11ShaderResourceView* nullSrv[1] = { nullptr };
	g.ctx->PSSetShaderResources(0, 1, nullSrv);
	return true;
}

void clearRenderTarget(int idx) {
	if (!g.initialized || idx < 0 || idx > 1 || !g.rtv[idx]) return;
	const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	g.ctx->ClearRenderTargetView(g.rtv[idx], clear);
}

void copyTexture(int srcTex, int dstTex) {
	if (!g.initialized) return;
	if (srcTex < 0 || srcTex > 1 || dstTex < 0 || dstTex > 1) return;
	g.ctx->CopyResource(g.tex[dstTex], g.tex[srcTex]);
}

void unbindTargets() {
	if (!g.ctx) return;
	ID3D11RenderTargetView* nullRtv[1] = { nullptr };
	g.ctx->OMSetRenderTargets(1, nullRtv, nullptr);
	ID3D11ShaderResourceView* nullSrv[1] = { nullptr };
	g.ctx->PSSetShaderResources(0, 1, nullSrv);
}

ID3D11PixelShader* psUnpremultiply() { return g.psUnpremultiply; }
ID3D11PixelShader* psPremultiply() { return g.psPremultiply; }

// ============================================================================
// GPU → CPU 读回（预乘 BGRA）
// ============================================================================
bool readbackRegion(const c_rect& reg, std::vector<unsigned int>& full) {
	if (!g.initialized || !g.staging || g.w <= 0 || g.h <= 0) return false;
	if ((size_t)g.w * g.h != full.size()) return false;

	c_rect r = reg;
	r.l = std::max(0, r.l); r.t = std::max(0, r.t);
	r.r = std::min(g.w - 1, r.r); r.b = std::min(g.h - 1, r.b);
	if (r.width() <= 0 || r.height() <= 0) return false;

	D3D11_BOX box = { (UINT)r.l, (UINT)r.t, 0, (UINT)r.r + 1, (UINT)r.b + 1, 1 };
	// 源区域拷贝到 staging 的 (0,0)：staging 第 0 行对应源第 r.t 行，
	// 因此后续按 (y - r.t) 读取行偏移；若把目标偏移写成 (r.l, r.t) 会导致行错位残留。
	g.ctx->CopySubresourceRegion(g.staging, 0, 0, 0, 0, g.tex[0], 0, &box);

	D3D11_MAPPED_SUBRESOURCE m = {};
	if (FAILED(g.ctx->Map(g.staging, 0, D3D11_MAP_READ, 0, &m))) return false;
	const size_t rowBytes = (size_t)r.width() * 4;
	for (int y = r.t; y <= r.b; ++y) {
		const unsigned char* src = (const unsigned char*)m.pData + (size_t)(y - r.t) * m.RowPitch;
		memcpy(full.data() + (size_t)y * g.w + r.l, src, rowBytes);
	}
	g.ctx->Unmap(g.staging, 0);
	return true;
}

} // namespace rhi
} // namespace detail
} // namespace cgui
