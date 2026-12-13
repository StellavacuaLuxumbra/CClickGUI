// ============================================================================
// CClickGUI 全屏后处理 / 背景着色器模板（HLSL / ps_4_0）
//
// 使用方式：
//   AddShaderPass("我的效果", "shaders/template.hlsl", true);      // 后处理
//   SetBackgroundShaderFile("shaders/template.hlsl");              // 背景
//
// 以下符号已由管线注入（无需也不要重复声明）：
//   Texture2D InputTexture : register(t0);   // 上一阶段的输出（背景 pass 为空纹理）
//   SamplerState InputSampler : register(s0);
//   cbuffer CguiPerFrame : register(b0) {
//       float4 cguiTime;    // x=累计运行秒  y=帧间隔秒  z=帧宽  w=帧高
//       float4 cguiRegion;  // 本帧内容包围盒 (l, t, r, b)，像素坐标
//       float4 cguiPanel;   // 面板矩形 (x, y, w, h)，像素坐标
//       float4 cguiPanel2;  // x=圆角半径  y=开合进度 0..1
//       float4 cguiMouse;   // xy=鼠标像素坐标  z=鼠标是否在面板内
//       float4 cguiConfig;  // x=背景速度  y=背景亮度  z=鼠标聚光强度
//   };
//   float4 cguiUnpremultiply(float4 c);      // 预乘 → 直通
//   float4 cguiPremultiply(float4 c);        // 直通 → 预乘
//   bool   cguiInRegion(float2 pixelPos);    // 像素是否在内容区域内
//   bool   cguiInPanel(float2 pixelPos);     // 像素是否在面板矩形内
//   float  cguiPanelMask(float2 pixelPos);   // 面板圆角 SDF 遮罩（1=内，0=外）
//   float4 SampleInput(float2 uv);           // 采样输入纹理
//
// 约定：输入 / 输出均为直通 Alpha（非预乘），管线负责最终预乘。
//       透明像素 (a == 0) 表示「无 GUI 内容」，通常应原样返回。
// ============================================================================

float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
    float4 c = SampleInput(uv);

    // 只处理不透明的 GUI 内容
    if (c.a <= 0.001) return c;

    // 在此处编写你的效果……
    // float2 pixelPos = uv * cguiTime.zw;   // 像素坐标
    // float  t        = cguiTime.x;         // 累计秒（做动画）
    // 面板几何：cguiPanel.xy / cguiPanel.zw（矩形），cguiPanel2.x（圆角）

    return c;
}
