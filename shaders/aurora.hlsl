// ============================================================================
// NOVA 鑳屾櫙锛堝唴缃粯璁よ儗鏅殑鍚屾鍓湰锛?//   SetBackgroundShaderFile("shaders/aurora.hlsl");
//
// 鑳屾櫙鐫€鑹插櫒鍦?GUI 缁樺埗鍓嶆墽琛岋紝浣跨敤 cguiPanel / cguiPanel2 鑾峰緱闈㈡澘鍑犱綍锛?// 鎸夊渾瑙掔煩褰?SDF 瑁佸壀鍚庣粯鍒跺姩鎬佽儗鏅€俢guiMouse 鎻愪緵榧犳爣鍍忕礌鍧愭爣涓庨潰鏉垮唴鏍囪銆?// 杈撳嚭鐩撮€?Alpha锛岀绾胯嚜鍔ㄩ涔樸€?// ============================================================================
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
