// ============================================================================
// AURORA 鑳屾櫙锛堝唴缃璁剧殑鍚屾鍓湰锛?//   SetBackgroundPreset("AURORA");
//   鎴?SetBackgroundShaderFile("shaders/aurora_curtains.hlsl");
// ============================================================================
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
