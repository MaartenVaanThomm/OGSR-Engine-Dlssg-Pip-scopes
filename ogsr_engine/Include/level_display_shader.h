#pragma once

// N7 V5 display units that the DX12 headers don't provide as R4 runs them:
// the old bloom build, the three luminance steps, combine_tonemap and the
// final combine (combine_2_naa). DX12 (d1c6ee9f0) reduces exposure in one pass
// and fuses tone mapping with the final combine; R4 is the reference here.
// Each function is translated from gamedata/shaders/r3 (file named per unit).
// ACES functions come from level_r4_aces_shader.h.
//
// R4 draws the first four with pre-transformed quads shifted by half a pixel,
// so a UV at pixel index i is (first vertex UV) + i / size, not + (i+0.5)/size.
//
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.

#include "level_r4_aces_shader.h"

namespace level_display_shader
{
#define LEVEL_DISPLAY_VS                                                                            \
    "float4 VSMain(uint id : SV_VertexID) : SV_Position\n"                                          \
    "{\n"                                                                                           \
    "    return float4(id == 1u ? 3.0f : -1.0f, id == 2u ? 3.0f : -1.0f, 0.0f, 1.0f);\n"            \
    "}\n"

// bloom_build.ps + r4_rendertarget_phase_bloom.cpp. Target 256x256.
// t0 $user$generic0, t1 the scale image (still the one of two frames ago).
// Alpha (R4: luma minus r2_ls_bloom_threshold) has no reader and is 0.
inline constexpr char lumBuild[] = R"(
cbuffer BuildConstants : register(b0) { float2 renderExtent; };
Texture2D<float4> t_scene : register(t0);
Texture2D<float4> t_scale : register(t1);
SamplerState linearClamp : register(s0);
)" LEVEL_DISPLAY_VS R"(
float3 tonemapHigh(float2 uv, float scale)
{
    float3 rgb = t_scene.Sample(linearClamp, uv).rgb;
    rgb = pow(max(0.0f, rgb), 2.2f) * scale;
    return pow(max(0.0f, rgb), 0.45454545f) / 9.0f;
}
float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    const float scale = t_scale.Load(int3(0, 0, 0)).x;
    const float2 uv = 0.5f / renderExtent + floor(position.xy) / 256.0f;
    const float one = 1.0f / 512.0f;
    const float3 s0 = tonemapHigh(uv, scale);
    const float3 s1 = tonemapHigh(uv + float2(one, 0.0f), scale);
    const float3 s2 = tonemapHigh(uv + float2(0.0f, one), scale);
    const float3 s3 = tonemapHigh(uv + float2(one, one), scale);
    return float4(((s0 + s1) + (s2 + s3)) / 2.0f, 0.0f);
}
)";

// bloom_luminance_1.ps. 256x256 -> 64x64. t0 bloom build image.
inline constexpr char lumFirst[] = R"(
Texture2D<float4> t_image : register(t0);
SamplerState linearClamp : register(s0);
)" LEVEL_DISPLAY_VS R"(
float luminance(float2 uv)
{
    return dot(t_image.Sample(linearClamp, uv).rgb, float3(0.2125f, 0.7154f, 0.0721f) * 9.0f);
}
float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    const float2 uv = 1.0f / 256.0f + floor(position.xy) / 64.0f;
    const float two = 2.0f / 256.0f;
    return float4(luminance(uv), luminance(uv + float2(two, 0.0f)),
                  luminance(uv + float2(0.0f, two)), luminance(uv + float2(two, two)));
}
)";

// Build_filter_kernel of r4_rendertarget_phase_luminance.cpp and the 16 taps
// shared by bloom_luminance_2.ps and _3.ps: four groups of four.
#define LEVEL_DISPLAY_TAPS                                                                          \
    "float tap(float2 uv) { return dot(t_image.Sample(linearClamp, uv), 0.25f); }\n"                \
    "float4 taps(float2 cell, float source, float size)\n"                                          \
    "{\n"                                                                                           \
    "    float4 result = 0.0f;\n"                                                                   \
    "    [unroll] for (int group = 0; group < 4; ++group)\n"                                        \
    "        [unroll] for (int i = 0; i < 4; ++i)\n"                                                \
    "        {\n"                                                                                   \
    "            const int k = group * 4 + i;\n"                                                    \
    "            const float2 a = float2((k * 2 + 1) % 8, (k / 4) * 2 + 1) / source;\n"             \
    "            result[group] += tap(a + cell / size) * 0.25f;\n"                                  \
    "        }\n"                                                                                   \
    "    return result;\n"                                                                          \
    "}\n"

// The groups above follow the shader's accum0..3: accum0 = t 0..3 (kernel
// 0..3), accum1 = t 4..7 (kernel 4..7), accum2 and accum3 = the .wz halves
// (kernel 8..11 and 12..15).

// bloom_luminance_2.ps. 64x64 -> 8x8.
inline constexpr char lumFilter[] = R"(
Texture2D<float4> t_image : register(t0);
SamplerState linearClamp : register(s0);
)" LEVEL_DISPLAY_VS LEVEL_DISPLAY_TAPS R"(
float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    return taps(floor(position.xy), 64.0f, 8.0f);
}
)";

// bloom_luminance_3.ps. 8x8 -> 1x1. t1 is the previous scale ($user$tonemap_src).
// R4 discards the result of its clamp(), so there is none.
inline constexpr char lumAdapt[] = R"(
cbuffer AdaptConstants : register(b0) { float4 middleGray; };
Texture2D<float4> t_image : register(t0);
Texture2D<float4> t_previous : register(t1);
SamplerState linearClamp : register(s0);
)" LEVEL_DISPLAY_VS LEVEL_DISPLAY_TAPS R"(
float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    float result = dot(taps(floor(position.xy), 8.0f, 1.0f), 0.25f);
    result = pow(max(0.0f, result), 2.2f);
    const float scale = middleGray.x / (result * middleGray.y + middleGray.z);
    const float previous = t_previous.Load(int3(0, 0, 0)).x;
    return lerp(previous, scale, middleGray.w);
}
)";

// ACES_LMT without USE_ACES: the same grade and contrast, no primaries change.
#define LEVEL_DISPLAY_LMT                                                                           \
    "float3 lmt(float3 value)\n"                                                                    \
    "{\n"                                                                                           \
    "    if (aces != 0u) return r4AcesLmt(value, grading, exposure, saturation);\n"    \
    "    value = applyCdl(clamp(value, 0.0f, halfMax), grading, exposure, saturation);\n" \
    "    return contrast(clamp(value, 0.0f, halfMax), contrastReduce);\n"                           \
    "}\n"

// combine_tonemap.ps, common_functions.h tonemap(), tonemap_srgb.h, ACES.H.
// t0 scene, t1 this frame's scale. grading / exposure / saturation are
// pp_img_cg and pp_img_corrections.x / .z (ACES_settings.h).
inline constexpr auto tonemapStorage = level_r4_aces_shader::join(R"(
cbuffer TonemapConstants : register(b0)
{
    float3 grading;
    float exposure;
    float saturation;
    uint aces;
};
Texture2D<float4> t_scene : register(t0);
Texture2D<float4> t_scale : register(t1);
)" LEVEL_DISPLAY_VS,
    level_r4_aces_shader::source,
    LEVEL_DISPLAY_LMT R"(
float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    const float4 color = t_scene.Load(int3(int2(position.xy), 0));
    float3 x = pow(max(0.0f, color.rgb), 2.2f) * t_scale.Load(int3(0, 0, 0)).x;
    x = pow(max(0.0f, x), 0.45454545f);
    x = pow(max(0.0f, x), 2.2f);
    [branch] if (aces != 0u)
        x = r4AcesOdt(r4AcesRrt(lmt(mul(srgbToAp0, x))));
    else
    {
        x = contrast(max(0.0f, lmt(x)), contrastBoost);
        x = x / (x + 1.0f);
        x /= 11.2f / 12.2f;
        x = pow(max(0.0f, x), 0.45454545f);
    }
    return float4(saturate(x), color.a);
}
)");
inline constexpr auto& tonemap = tonemapStorage.text;

// combine_2_naa.ps with SSFX_BLOOM, effects_flare.h, img_corrections.h.
// t0 $user$postprocess0, t1 $user$ssfx_bloom1, t2 fx\blue_noise.
// Not drawn: lamp flares (s_flares), mblur, debanding, indirect light, NVG.
inline constexpr auto combineStorage = level_r4_aces_shader::join(R"(
cbuffer CombineConstants : register(b0)
{
    row_major float4x4 m_VP;
    float3 eyePosition;
    float flareBlend;
    float3 sunDirection;
    float exposure;
    float3 sunColor;
    float gamma;
    float3 grading;
    float saturation;
    float2 screenSize;
    uint flags; // Display::flags: bit 0 USE_ACES, bit 1 add the bloom and flares
};
#define aces (flags & 1u)
Texture2D<float4> t_image : register(t0);
Texture2D<float4> t_bloom : register(t1);
Texture2D<float4> t_noise : register(t2);
SamplerState linearClamp : register(s0);
SamplerState linearWrap : register(s1);
)" LEVEL_DISPLAY_VS,
    level_r4_aces_shader::source,
    LEVEL_DISPLAY_LMT R"(
float3 blendSoft(float3 a, float3 b)
{
    a = pow(max(0.0f, a), 2.2f);
    a = a / max(0.004f, 1.0f - a);
    a = contrast(a, contrastReduce) + lmt(pow(max(0.0f, b), 2.2f));
    a = contrast(a, contrastBoost);
    return pow(max(0.0f, a / (1.0f + a)), 0.45454545f);
}
float2 sunUv()
{
    const float distanceToSun = 100.0f * sqrt(1.0f - sunDirection.y * sunDirection.y);
    const float4 p = mul(m_VP, float4(distanceToSun * sunDirection + eyePosition, 1.0f));
    const float2 screen = float2(p.x + p.w, p.w - p.y) * 0.5f / p.w;
    return p.w <= 0.0f ? screen : float2(-1.0f, -1.0f);
}
float3 sunImage(float2 uv)
{
    const float2 aspect = float2(screenSize.x / screenSize.y, 1.0f);
    const float2 centre = (sunUv() - 0.5f) * aspect;
    return float3(1.0f, 0.656f, 0.3f) * smoothstep(0.02f, 0.0f, length((uv - 0.5f) * aspect + centre));
}
float starburst(float2 uv)
{
    uv *= float2(screenSize.x / screenSize.y, 1.0f);
    const float angle = atan2(uv.y, uv.x);
    const float noise = t_noise.Sample(linearWrap, float2(cos(angle), sin(angle)) / 3.14f * 64.0f).x;
    return smoothstep(0.0f, noise, length(uv / 4.0f)) * length(uv / 2.0f);
}
float windowCubic(float x, float centre, float radius)
{
    x = min(abs(x - centre) / radius, 1.0f);
    return 1.0f - x * x * (3.0f - 2.0f * x);
}
float3 ghosts(float2 uv)
{
    uv = 1.0f - uv;
    const float2 ghostVector = (0.5f - uv) * 0.35f;
    float3 accumulated = 0.0f;
    for (int i = 0; i < 7; ++i)
    {
        const float2 sampleUv = frac(uv + ghostVector * float(i));
        accumulated += sunImage(sampleUv) * (1.0f - smoothstep(0.0f, 0.15f, distance(sampleUv, 0.5f)));
    }
    const float ratio = screenSize.y / screenSize.x;
    float2 halo = 0.5f - uv;
    halo.x /= ratio;
    halo = normalize(halo);
    halo.x *= ratio;
    const float2 wide = (uv - float2(0.5f, 0.0f)) / float2(ratio, 1.0f) + float2(0.5f, 0.0f);
    const float weight = windowCubic(distance(wide, 0.5f), 0.3f, 0.165f);
    const float3 ring = sunImage(uv + halo * 0.3f) * weight * starburst(uv);
    return accumulated + ring;
}
float3 sunFlare(float2 uv)
{
    const float offset = distance(uv, 0.5f) * 0.0085f;
    float3 color = float3(ghosts(uv + offset).x, ghosts(uv).y, ghosts(uv - offset).z);
    color /= 1.0f + color;
    color = pow(color, 0.5f);
    return color * (sunColor * 0.2f) * flareBlend;
}
float3 imageCorrections(float3 image)
{
    const float3 weights = float3(0.2125f, 0.7154f, 0.0721f);
    image *= exposure;
    if (any(grading > 0.0f))
    {
        const float luma = dot(image, weights);
        float3 tint = lerp(0.0f, grading, saturate(luma * 2.0f));
        tint = lerp(tint, 1.0f, saturate(luma - 0.5f) * 2.0f);
        image = saturate(lerp(image, tint, saturate(luma * 0.15f)));
    }
    image = saturate(lerp(image, dot(image, weights), 1.0f - saturation));
    return pow(image, 1.0f / gamma);
}
float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    const float2 uv = position.xy / screenSize;
    float3 image = t_image.Load(int3(int2(position.xy), 0)).rgb;
    const float4 bloom = t_bloom.Sample(linearClamp, uv);
    // m_hud_params.x < 1 || fakescope.y <= 0: off only skips these two.
    [branch] if ((flags & 2u) != 0u)
    {
        image = blendSoft(image, bloom.rgb * bloom.a);
        [branch] if (flareBlend != 0.0f)
            image += sunFlare(uv);
    }
    return float4(imageCorrections(image), 1.0f);
}
)");
inline constexpr auto& combine = combineStorage.text;

#undef LEVEL_DISPLAY_VS
#undef LEVEL_DISPLAY_TAPS
#undef LEVEL_DISPLAY_LMT
} // namespace level_display_shader
