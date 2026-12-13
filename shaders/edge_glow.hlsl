// ============================================================================
// 边缘柔光（演示用）：GUI 内容边缘向外溢出的柔和光晕，带缓慢呼吸。
// 效果含蓄，适合喜欢低调风格的场景。
// ============================================================================

float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_Target {
    float4 c = SampleInput(uv);
    if (c.a > 0.001) return c;   // 不透明区域原样保留

    // 透明区域：采样 3x3 邻域检测内容边缘
    float2 step = 1.0 / cguiTime.zw;
    float4 acc = 0;
    [unroll] for (int dy = -1; dy <= 1; ++dy)
        [unroll] for (int dx = -1; dx <= 1; ++dx)
            acc += SampleInput(uv + float2(dx, dy) * step * 2.0);
    acc /= 9.0;

    // 随时间缓慢呼吸
    float pulse = 0.55 + 0.25 * sin(cguiTime.x * 1.5);
    float glow = saturate(acc.a * pulse);
    if (glow <= 0.01) return c;
    return float4(acc.rgb * glow, glow);
}
