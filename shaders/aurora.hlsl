// ============================================================================
// NOVA 鑳屾櫙锛堝唴缃粯璁ら璁剧殑鍚屾鍓湰锛?//   鐩存帴浣跨敤锛歋etBackgroundPreset("NOVA");
//   鎴栦粠鏂囦欢鍔犺浇锛歋etBackgroundShaderFile("shaders/aurora.hlsl");
//
// 鍙敤娉ㄥ叆绗﹀彿锛歝guiPanel / cguiPanel2 / cguiMouse / cguiConfig /
//               cguiPanelMask(px) / cguiTime
// ============================================================================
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
