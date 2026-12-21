#pragma once

namespace level_post_blur_shader
{
// Ordinary ogsr_blur.ps path. The filter and noise are from screenspace_common.h
// and screenspace_common_noise.h. SV_Position gives the viewport UV used by
// ogsr_blur.vs at each destination pixel center.
inline constexpr char source[] = R"(
cbuffer BlurConstants : register(b0)
{
    float4 screen_res;
    float4 blur_params;
    uint output_conversion;
};

Texture2D<float4> s_image : register(t0);
SamplerState smp_rtlinear : register(s0);

float4 VSMain(uint vertexId : SV_VertexID) : SV_Position
{
    return float4(vertexId == 1u ? 3.0f : -1.0f,
                  vertexId == 2u ? 3.0f : -1.0f, 0.0f, 1.0f);
}

float SSFX_gradient_noise_IGN(float2 uv)
{
    uv = frac(uv);
    float f = 0.06711056f * uv.x + 0.00583715f * uv.y;
    return frac(52.9829189f * frac(f));
}

static const float2x2 pp_rotation_matrix = {-0.666276f, 0.745705f, -0.745705f, -0.666276f};

float4 SSFX_Blur(float2 uv, float radius)
{
    float3 blur = 0.0f;
    radius *= SSFX_gradient_noise_IGN(uv / 2.0f * screen_res.xy) * 6.28f;
    float2 offset = float2(radius, radius);
    float r = 0.9f;
    const float2 ssfx_pixel_size = 1.0f / screen_res.xy;

    [unroll]
    for (int i = 0; i < 16; ++i)
    {
        r += 1.0f / r;
        offset = mul(offset, pp_rotation_matrix);
        blur += s_image.SampleLevel(smp_rtlinear, uv + (offset * (r - 1.0f) * ssfx_pixel_size), 0).rgb;
    }
    return float4(blur / 16.0f, 1.0f);
}

float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    const float2 uv = position.xy / floor(blur_params.zw);
    const float4 filtered = SSFX_Blur(uv, 0.25f);
    if (output_conversion == 2u)
        return round(saturate(filtered) * 255.0f) / 255.0f;
    return output_conversion == 1u ? saturate(filtered) : filtered;
}
)";
} // namespace level_post_blur_shader
