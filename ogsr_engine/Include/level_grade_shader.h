#pragma once

#include "level_r4_aces_shader.h"

// level_grade_shader.h — native presentation grade pass shader
// (N8 M1 1I-GPU). Assembles a single HLSL source at compile time.
//
// Fullscreen triangle (SV_VertexID, no input layout, no depth) that
// starts with the exposure-scaled scene colour (t0) and applies one
// display map (x / (1 + x) on exposure-scaled linear) followed by the
// sRGB encode. Live image corrections act on the resulting display RGB.
// The stage order grade -> display map -> encode -> UI is
// validated on the CPU with level_grade::validateOrder before the draw
// is recorded; UI is drawn by the caller afterwards and never passes
// through this shader. The live main ACES opt-in uses R4's display
// transform and its display-domain blend_soft when bloom is consumed.
//
// Opt-in only (-level_grade_present). Rest-of-M1: with the token on,
// the deferred display pass writes linear colour (PSDisplayLinear),
// so this pass owns display mapping on that path. Without the token
// the deferred provisional gamma remains the frame's display map.
//
// The main scene is loaded at mip 0. When the current frame has eligible
// SSFX bloom, the half-res combine is sampled at display UVs.
// Author: Muse Wonder (muse-wonder-1.0, T3 Code)

namespace level_grade_shader
{

inline constexpr auto sourceStorage = level_r4_aces_shader::join(R"(
cbuffer GradeConstants : register(b0)
{
    float exposureScale;
    float2 inverseDisplayExtent;
    uint consumeBloom;
    float3 gradeColor;
    float gradeExposure;
    float gradeSaturation;
    uint useAces;
    uint consumeLensLayers;
    uint useMainAces;
    float3 pp_img_corrections; // exposure, gamma, saturation
    uint applyImageCorrections;
    float3 pp_img_cg;
    uint imageCorrectionsPadding;
};

Texture2D<float4> t_scene : register(t0);
Texture2D<float4> t_bloom : register(t1);
Texture2D<float4> t_lensBack : register(t2);
Texture2D<float4> t_lensScope1 : register(t3);
Texture2D<float4> t_lensScope2 : register(t4);
#ifdef R5_SHAFTS_TERM
Texture2D<float4> t_shaftsTerm : register(t5);
#endif
SamplerState linearClamp : register(s0);

)",
    level_r4_aces_shader::source,
    R"(
struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    VSOutput output;
    float x = vertexId == 1u ? 3.0f : -1.0f;
    float y = vertexId == 2u ? 3.0f : -1.0f;
    output.position = float4(x, y, 0.0f, 1.0f);
    return output;
}

float3 acesLmt(float3 linearBloom)
{
    float3 rgb = useAces != 0u ? mul(ap0ToAp1, linearBloom) : linearBloom;
    rgb = contrast(applyCdl(rgb, gradeColor, gradeExposure, gradeSaturation), contrastReduce);
    return useAces != 0u ? mul(blueFix, mul(ap1ToAp0, rgb)) : rgb;
}

float3 r4BlendSoft(float3 display, float3 decodedBloom)
{
    const float3 displayLinear = pow(display, 2.2f);
    const float3 reconstructed = displayLinear / max(0.004f, 1.0f - displayLinear);
    const float3 sum = contrast(reconstructed, contrastReduce) +
        r4AcesLmt(decodedBloom, gradeColor, gradeExposure, gradeSaturation);
    const float3 boosted = contrast(sum, contrastBoost);
    return r4DisplayEncode(boosted / (1.0f + boosted));
}

float displayMap(float value)
{
    if (!(value > 0.0f))
        return 0.0f;
    return value / (1.0f + value);
}

float encodeSrgb(float v)
{
    if (!(v > 0.0f))
        return 0.0f;
    v = min(v, 1.0f);
    return v <= 0.0031308f ? 12.92f * v
        : 1.055f * pow(saturate(v), 1.0f / 2.4f) - 0.055f;
}

// R4 reticle RGB response, using the exposure applied by this grade draw.
float3 lensOverlayResponse(float3 rgb)
{
    const float3 x = rgb * exposureScale;
    return x * (1.0f + x / (1.7f * 1.7f)) / (1.0f + x);
}

// R4 r3/img_corrections.h, as called by combine_2_naa after blend_soft.
float3 imgCorrections(float3 rgb)
{
    const float3 luminance = float3(0.2125f, 0.7154f, 0.0721f);
    rgb *= pp_img_corrections.x;
    if (any(pp_img_cg > 0.0f))
    {
        const float luma = dot(rgb, luminance);
        float3 color = lerp(0.0f, pp_img_cg, saturate(luma * 2.0f));
        color = lerp(color, 1.0f, saturate(luma - 0.5f) * 2.0f);
        rgb = saturate(lerp(rgb, color, saturate(luma * 0.15f)));
    }
    rgb = saturate(lerp(rgb, dot(rgb, luminance), 1.0f - pp_img_corrections.z));
    return pow(rgb, 1.0f / pp_img_corrections.y);
}

#ifdef R5_SHAFTS_TERM
// R4 PhaseSSSS: img + shafts * (1 - img), img being the display image.
float3 addShafts(float3 display, int2 pixel)
{
    return saturate(display + t_shaftsTerm.Load(int3(pixel, 0)).rgb * (1.0f - display));
}
#endif

#ifdef R5_LENS_DISPLAY
// Housing and lens edge, as R4's 3DSS pass blends them into the display image:
// three scene samples below the rim, mapped, times the bezel factor.
// back = (centre uv, outer radius px, alpha / 2); scope1 = (factor, seam
// blend); scope2 = glass display colour at the seam.
float3 lensHousing(float3 mapped, int2 pixel)
{
    const float4 back = t_lensBack.Load(int3(pixel, 0));
    if (!(back.a > 0.0f && back.a <= 0.5f))
        return mapped;
    const float4 part = t_lensScope1.Load(int3(pixel, 0));
    float2 extent;
    t_scene.GetDimensions(extent.x, extent.y);
    const float2 offsets[3] = {float2(-0.34f, 1.03f), float2(0.0f, 1.08f), float2(0.34f, 1.03f)};
    float3 sum = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        const float2 uv = back.z > 0.0f
            ? clamp(back.xy + offsets[i] * back.z / extent, 0.002f, 0.998f) : back.xy;
        const float3 scene = t_scene.SampleLevel(linearClamp, uv, 0).rgb * exposureScale;
        float3 display = float3(encodeSrgb(displayMap(scene.r)), encodeSrgb(displayMap(scene.g)),
            encodeSrgb(displayMap(scene.b)));
        [branch] if (useMainAces != 0u)
            display = r4MainAcesDisplay(scene, gradeColor, gradeExposure, gradeSaturation);
#ifdef R5_SHAFTS_TERM
        display = addShafts(display, int2(uv * extent));
#endif
        sum += display;
    }
    const float3 bezel = saturate(sum / 3.0f * part.r);
    const float3 glass = t_lensScope2.Load(int3(pixel, 0)).rgb;
    // A display value: clamped as R4's UNORM target, and so blend_soft's pow is defined.
    return saturate(lerp(mapped, lerp(glass, bezel, part.g), 2.0f * back.a));
}
#endif

float4 PSMain(VSOutput input) : SV_Target0
{
    int2 pixel = int2(input.position.xy);
    float4 c = t_scene.Load(int3(pixel, 0));
    float3 sceneRgb = c.rgb;
    bool pureGlass = false;
    [branch] if (consumeLensLayers != 0u)
    {
        const float4 back = t_lensBack.Load(int3(pixel, 0));
        pureGlass = back.a == 1.0f;
        if (pureGlass)
            sceneRgb = back.rgb;
    }
    float3 sceneLinear = sceneRgb * exposureScale;
    const bool mainAces = useMainAces != 0u && !pureGlass;
    float3 mapped = 0.0f;
    [branch] if (mainAces)
        mapped = r4MainAcesDisplay(sceneLinear, gradeColor, gradeExposure, gradeSaturation);
#ifdef R5_SHAFTS_TERM
    [branch] if (mainAces)
        mapped = addShafts(mapped, pixel);
#endif
#ifdef R5_LENS_DISPLAY
    [branch] if (mainAces)
        mapped = lensHousing(mapped, pixel);
#endif

    [branch] if (consumeBloom != 0u)
    {
        const float4 bloom = t_bloom.SampleLevel(linearClamp, input.position.xy * inverseDisplayExtent, 0);
        const float3 decoded = pow(max(0.0f, bloom.rgb * bloom.a), 2.2f);
        [branch] if (mainAces)
            mapped = r4BlendSoft(mapped, decoded);
        else
            sceneLinear = contrast(contrast(sceneLinear, contrastReduce) + acesLmt(decoded), contrastBoost);
    }
    [branch] if (!mainAces)
        mapped = float3(encodeSrgb(displayMap(sceneLinear.r)),
                        encodeSrgb(displayMap(sceneLinear.g)),
                        encodeSrgb(displayMap(sceneLinear.b)));
#ifdef R5_SHAFTS_TERM
    // R4 draws the lens after the shafts, so pure glass gets none.
    [branch] if (!mainAces && !pureGlass)
        mapped = addShafts(mapped, pixel);
#endif
#ifdef R5_LENS_DISPLAY
    [branch] if (!mainAces && !pureGlass)
        mapped = lensHousing(mapped, pixel);
#endif
    [branch] if (pureGlass)
    {
        const float4 scope1 = t_lensScope1.Load(int3(pixel, 0));
        const float4 scope2 = t_lensScope2.Load(int3(pixel, 0));
        mapped = lerp(mapped, lensOverlayResponse(scope1.rgb), scope1.a);
        mapped = lerp(mapped, lensOverlayResponse(scope2.rgb), scope2.a);
    }
    [branch] if (applyImageCorrections != 0u)
        mapped = imgCorrections(mapped);
    return float4(mapped, c.a);
}
)");
inline constexpr auto& source = sourceStorage.text;

} // namespace level_grade_shader
