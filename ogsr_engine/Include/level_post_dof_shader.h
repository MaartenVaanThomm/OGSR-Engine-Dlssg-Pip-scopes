#pragma once

namespace level_post_dof_shader
{
// ogsr_dof.ps and screenspace_dof.h on the native FP16 post route.
inline constexpr char source[] = R"(
cbuffer DofConstants : register(b0)
{
    float4 dof1;
    float2 hudProjection;
    float peripheral;
    float ca;
    float2 inverseRaster;
    float screenAspect;
};

Texture2D<float4> scene : register(t0);
Texture2D<float4> blur2 : register(t1);
Texture2D<float> depthTexture : register(t2);
SamplerState pointClamp : register(s0);
SamplerState linearClamp : register(s1);

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 1u ? 3.0f : -1.0f, id == 2u ? 3.0f : -1.0f, 0.0f, 1.0f);
}

float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    const float2 uv = position.xy * inverseRaster;
    const float deviceDepth = depthTexture.SampleLevel(pointClamp, uv, 0);
    const float depth = hudProjection.x * rcp(min(1.0f, deviceDepth * 50.0f) - hudProjection.y);
    const float skyEpsilon = 0.001f;
    float3 image = scene.SampleLevel(pointClamp, uv, 0).rgb;
    float3 farBlur;
    farBlur.r = blur2.SampleLevel(linearClamp, uv + ca, 0).r;
    farBlur.g = blur2.SampleLevel(linearClamp, uv, 0).g;
    farBlur.b = blur2.SampleLevel(linearClamp, uv - ca, 0).b;

    float nearBlur = lerp(dof1.w, 0.0f, smoothstep(dof1.x, dof1.y, depth));
    nearBlur *= depth > skyEpsilon;
    float edgeBlur = 0.0f;
    if (peripheral > 0.0f)
    {
        edgeBlur = pow(smoothstep(0.0f, saturate(1.0f - peripheral), length(uv - 0.5f)), 1.5f) * 1.33f;
        nearBlur = saturate(nearBlur + edgeBlur) * dof1.w;
    }

    if (nearBlur > 0.0f)
    {
        const float2 radius = nearBlur * float2(0.001f * screenAspect, 0.001f);
        const float2 taps[8] = {
            float2(-1, -1), float2(1, 1), float2(1, -1), float2(-1, 1),
            float2(0, -1), float2(1, 0), float2(-1, 0), float2(0, 1)
        };
        float3 closeBlur = 0.0f;
        [unroll]
        for (int i = 0; i < 8; ++i)
        {
            const float2 offset = radius * taps[i];
            closeBlur += scene.SampleLevel(linearClamp, uv + offset, 0).rgb;
            closeBlur += scene.SampleLevel(linearClamp, uv + offset * 2.0f, 0).rgb;
        }
        image = lerp(closeBlur / 16.0f, farBlur, saturate(0.4f - (1.0f - edgeBlur)));
    }
    if (dof1.z > 0.0f)
        image = lerp(image, farBlur, saturate(smoothstep(1.0f, 2.4f, abs(depth)) + int(depth <= skyEpsilon)) * dof1.z);
    return float4(image, 1.0f);
}
)";
} // namespace level_post_dof_shader
