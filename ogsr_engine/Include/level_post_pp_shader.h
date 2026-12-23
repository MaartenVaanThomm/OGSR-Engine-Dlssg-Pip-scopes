#pragma once

namespace level_post_pp_shader
{
inline constexpr char source[] = R"(
cbuffer PostPpConstants : register(b0)
{
    float4 rightUv;
    float4 leftUv;
    float4 noiseUv;
    float3 brightness;
    float noiseMipBias;
    float2 inverseExtent;
    uint color;
    uint grayColor;
    uint applyPhasePp;
};

Texture2D<float4> scene : register(t0);
Texture2D<float4> noiseImage : register(t1);
SamplerState rtLinear : register(s0);
SamplerState linearWrap : register(s1);

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 1u ? 3.0f : -1.0f, id == 2u ? 3.0f : -1.0f, 0.0f, 1.0f);
}

float4 unpackArgb(uint value)
{
    return float4((value >> 16u) & 255u, (value >> 8u) & 255u,
        value & 255u, value >> 24u) * (1.0f / 255.0f);
}

float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    // The fallback still performs the sole FP16 -> SDR store.
    if (applyPhasePp == 0u)
        return scene.Load(int3(int2(position.xy), 0));

    // stub_notransform_postpr.vs adds +0.5 to quad positions before
    // projection. Pixel (0,0) lands on the UV start, not at a half step.
    const float2 quad = (position.xy - 0.5f) * inverseExtent;
    const float3 right = scene.SampleLevel(rtLinear, lerp(rightUv.xy, rightUv.zw, quad), 0).rgb;
    const float3 left = scene.SampleLevel(rtLinear, lerp(leftUv.xy, leftUv.zw, quad), 0).rgb;
    const float3 noise = noiseImage.SampleBias(linearWrap, lerp(noiseUv.xy, noiseUv.zw, quad), noiseMipBias).rgb;
    const float4 base = unpackArgb(color);
    const float4 gray = unpackArgb(grayColor);

    float3 image = (right + left) * 0.5f;
    const float grayValue = dot(image, gray.rgb);
    image = lerp(grayValue, image, gray.a);
    image = lerp(image * noise * 2.0f, image, base.a);
    return float4((image * base.rgb + brightness) * 2.0f, 1.0f);
}
)";
} // namespace level_post_pp_shader
