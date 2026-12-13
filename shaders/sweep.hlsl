// ============================================================================
// 扫描光带（演示用）：一道沿对角线扫过 GUI 内容的提亮光带，
// 加上内容边缘的柔和光晕。效果醒目，适合验证 shader 管线是否生效。
// ============================================================================

float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
    float4 c = SampleInput(uv);
    float2 px = uv * cguiTime.zw;   // 像素坐标

    if (c.a > 0.001) {
        // 沿对角线周期性扫过的光带（周期约 2.9 秒）
        float span = cguiTime.z + cguiTime.w;
        float d = px.x + px.y - frac(cguiTime.x * 0.35) * span;
        float band = pow(saturate(1.0 - abs(d) / 110.0), 2.0);
        c.rgb += float3(0.30, 0.22, 0.48) * band * c.a;
        return float4(min(c.rgb, 1.0), c.a);
    }

    // 透明区域：采样 3x3 邻域检测内容边缘，做柔光外溢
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
