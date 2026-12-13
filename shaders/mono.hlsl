// ============================================================================
// MONO 鑳屾櫙锛堝唴缃璁剧殑鍚屾鍓湰锛?//   SetBackgroundPreset("MONO");
//   鎴?SetBackgroundShaderFile("shaders/mono.hlsl");
// ============================================================================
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
