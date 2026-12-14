#ifndef CCLICKGUI_RHI_H
#define CCLICKGUI_RHI_H

// CClickGUI GPU 后端内部接口：D3D11 设备 / 渲染目标与暂存纹理、
// Direct2D 渲染目标（GUI 绘图）、DirectWrite 文字工厂、全屏 pass 运行与读回。
// 仅供框架源码内部使用（Draw.cpp / Shaders.cpp / Window.cpp / Toasts.cpp）。

#include "Internal.h"

#include <d2d1.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dwrite.h>

namespace cgui {
namespace detail {
namespace rhi {

// ---- HLSL 前置注入源码（背景 / 后处理着色器公共声明与辅助函数）----
inline constexpr const char kShaderPrologue[] =
	"Texture2D InputTexture : register(t0);\n"
	"SamplerState InputSampler : register(s0);\n"
	"cbuffer CguiPerFrame : register(b0) {\n"
	"    float4 cguiTime;\n"      // x=累计秒 y=帧间隔 z=帧宽 w=帧高
	"    float4 cguiRegion;\n"    // (l, t, r, b) 内容包围盒，像素坐标
	"    float4 cguiPanel;\n"     // (x, y, w, h) 面板矩形，像素坐标；w/h<=0 表示面板不可见
	"    float4 cguiPanel2;\n"    // x=圆角半径 y=开合进度 0..1 z=面板内可用 w=保留
	"    float4 cguiMouse;\n"     // xy=鼠标像素坐标 z=是否在面板内 w=保留
	"    float4 cguiConfig;\n"    // x=背景速度 y=亮度 z=鼠标聚光 w=保留
	"};\n"
	"float4 cguiUnpremultiply(float4 c) {\n"
	"    float a = clamp(c.a, 0.0, 1.0);\n"
	"    return a < 0.0001 ? float4(0, 0, 0, 0) : float4(c.rgb / a, a);\n"
	"}\n"
	"float4 cguiPremultiply(float4 c) {\n"
	"    float a = clamp(c.a, 0.0, 1.0);\n"
	"    return float4(c.rgb * a, a);\n"
	"}\n"
	"bool cguiInRegion(float2 pos) {\n"
	"    return pos.x >= cguiRegion.x && pos.x <= cguiRegion.z &&\n"
	"           pos.y >= cguiRegion.y && pos.y <= cguiRegion.w;\n"
	"}\n"
	"bool cguiInPanel(float2 pos) {\n"
	"    return cguiPanel.z > 0.0 && cguiPanel.w > 0.0 &&\n"
	"           pos.x >= cguiPanel.x && pos.x <= cguiPanel.x + cguiPanel.z &&\n"
	"           pos.y >= cguiPanel.y && pos.y <= cguiPanel.y + cguiPanel.w;\n"
	"}\n"
	"float cguiPanelMask(float2 px) {\n"
	"    float2 sz = cguiPanel.zw;\n"
	"    if (sz.x < 2.0 || sz.y < 2.0) return 0.0;\n"
	"    float2 halfSz = sz * 0.5;\n"
	"    float rad = clamp(cguiPanel2.x, 0.0, min(halfSz.x, halfSz.y));\n"
	"    float2 d = abs(px - (cguiPanel.xy + halfSz)) - (halfSz - rad);\n"
	"    float dist = length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - rad;\n"
	"    return saturate(0.5 - dist);\n"
	"}\n"
	"float4 SampleInput(float2 uv) { return InputTexture.Sample(InputSampler, uv); }\n";

// ---- 设备生命周期 ----
bool init();
void shutdown();
bool ensureSize(int w, int h);
unsigned long long generation();     // 设备代际：设备重建后递增（着色器据此重编译）

// ---- 帧流程（单线程，须在 ctx() 互斥锁内调用）----
bool beginFrame();                   // 清空 RT0/RT1（不清屏时不可用于绘制）
void beginDraw();                    // Direct2D BeginDraw
bool endFrame();                     // 弹空裁剪栈 + D2D EndDraw
void syncClip(const c_rect& r);      // 将 D2D 裁剪同步到目标矩形（内部维护裁剪栈）

// ---- 面板几何（供背景着色器 cbuffer 使用）----
void setPanelInfo(const c_rect& panel, float radiusPx, float openEase);

// ---- 绘图句柄 ----
ID2D1RenderTarget* d2d();
IDWriteFactory* dwrite();

// ---- HLSL 全屏 pass ----
// 将 srcTex 采样后经 ps 写入 dstTex（0/1 两块等大纹理 ping-pong）。
// 每次调用更新 CguiPerFrame 常量缓冲。
bool runFullscreenPass(ID3D11PixelShader* ps, int srcTex, int dstTex,
	float timeSec, float dtSec, const c_rect& region, bool blend = false);
// 编译像素着色器（ps_4_0）。source 应为「前置声明 + 用户源码」的完整文本。
bool compilePixelShader(const std::string& source, const std::string& entry,
	const char* profile, ID3D11PixelShader** out, std::string& err);
void copyTexture(int srcTex, int dstTex);
void unbindTargets();                // 解绑 RTV/SRV（D2D 重绘前必须调用）

// 内置 pass：预乘 ↔ 直通 Alpha 转换
ID3D11PixelShader* psUnpremultiply();
ID3D11PixelShader* psPremultiply();

// ---- GPU → CPU 读回（写入 full 缓冲对应区域，预乘 BGRA）----
bool readbackRegion(const c_rect& reg, std::vector<unsigned int>& full);

} // namespace rhi
} // namespace detail
} // namespace cgui

#endif // CCLICKGUI_RHI_H
