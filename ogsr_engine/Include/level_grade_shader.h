#pragma once

#include "level_r4_aces_shader.h"
#include "level_lens_display_shader.h"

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
    float casIntensity; // R4 CAS on the display value; read only with R5_GRADE_CAS
};

Texture2D<float4> t_scene : register(t0);
Texture2D<float4> t_bloom : register(t1);
Texture2D<float4> t_lensBack : register(t2);
Texture2D<float4> t_lensScope1 : register(t3);
Texture2D<float4> t_lensScope2 : register(t4);
#ifdef R5_SHAFTS_TERM
Texture2D<float4> t_shaftsTerm : register(t6);
#endif
SamplerState linearClamp : register(s0);
#ifdef S6_LENS_FLARE
cbuffer LensFlareConstants : register(b1)
{
    float2 flareSunUv;
    float flareBlend;
    float flarePad;
    float3 flareSunColor;
    float flareHeightOverWidth;
    float2 flareInverseExtent;
    float2 flarePad2;
};
Texture2D<float4> t_flareNoise : register(t5);
SamplerState linearWrap : register(s1);
#endif

)",
    level_r4_aces_shader::source,
    level_lens_display_shader::source,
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

#ifdef S6_LENS_FLARE
// R4 r3/effects_flare.h generate_flare, quirks included.
float flareWindow(float x, float center, float radius)
{
    x = min(abs(x - center) / radius, 1.0);
    return 1.0 - x * x * (3.0 - 2.0 * x);
}

float3 flareImage(float2 uv)
{
    const float2 aspect = float2(1.0 / flareHeightOverWidth, 1.0);
    uv = (uv - 0.5) * aspect;
    const float2 circlePos = (flareSunUv - 0.5) * aspect;
    return float3(1.0, 0.656, 0.3) * smoothstep(0.02, 0.0, length(uv + circlePos));
}

float flareStarburst(float2 uv)
{
    uv *= float2(1.0 / flareHeightOverWidth, 1.0);
    const float angle = atan2(uv.y, uv.x);
    const float2 sbUv = float2(cos(angle), sin(angle)) / 3.14;
    const float noise = t_flareNoise.Sample(linearWrap, sbUv * 64.0).x;
    return smoothstep(0.0, noise, length(uv / 4.0)) * length(uv / 2.0);
}

float3 flareGhosts(float2 uv)
{
    float3 ghosts = 0.0;
    uv = 1.0 - uv;
    const float2 ghostVec = (0.5 - uv) * 0.35;
    for (int i = 0; i < 7; ++i)
    {
        const float2 suv = frac(uv + ghostVec * float(i));
        float intensity = float(i) / 7.0;
        intensity = pow(intensity, 2.0); // computed and unused, as in R4
        const float weight = 1.0 - smoothstep(0.0, 0.15, distance(suv, 0.5));
        ghosts += flareImage(suv) * weight;
    }

    float2 haloVec = 0.5 - uv;
    haloVec.x /= flareHeightOverWidth;
    haloVec = normalize(haloVec);
    haloVec.x *= flareHeightOverWidth;
    const float2 wuv = (uv - float2(0.5, 0.0)) / float2(flareHeightOverWidth, 1.0) + float2(0.5, 0.0);
    const float haloWeight = flareWindow(distance(wuv, 0.5), 0.3, 0.165);
    haloVec *= 0.3;
    float3 halo = flareImage(uv + haloVec) * haloWeight;
    halo *= flareStarburst(uv);
    return ghosts + halo;
}

float3 lensFlare(float2 uv)
{
    const float offset = distance(uv, 0.5) * 0.0085;
    float3 col;
    col.x = flareGhosts(uv + offset).x;
    col.y = flareGhosts(uv).y;
    col.z = flareGhosts(uv - offset).z;
    col /= 1.0 + col;
    col = pow(col, 0.5);
    return col * (flareSunColor * 0.2) * flareBlend;
}
#endif

#ifdef R5_SHAFTS_TERM
#ifdef R5_SHAFTS_MANOWAR
// ss_manowar (level_post_manowar_shader.h): the added light in the term's upper half, the soft
// light colour in the lower one. Added by Claude Sonnet 5.6.
float3 addShafts(float3 display, int2 pixel)
{
    uint w, h;
    t_shaftsTerm.GetDimensions(w, h);
    const float3 a = max(display + t_shaftsTerm.Load(int3(pixel, 0)).rgb * (1.0f - display), 0.0f);
    const float3 b = t_shaftsTerm.Load(int3(pixel + int2(0, h / 2), 0)).rgb;
    const float3 dark = 2.0f * a * b + a * a * (1.0f - 2.0f * b);
    const float3 light = sqrt(a) * (2.0f * b - 1.0f) + 2.0f * a * (1.0f - b);
    // R4 keeps the range in FP16; never negative here, the guard is for the compiler.
    return max(b < 0.5f ? dark : light, 0.0f);
}
#else
// R4 PhaseSSSS: img + shafts * (1 - img), img being the display image.
float3 addShafts(float3 display, int2 pixel)
{
    return saturate(display + t_shaftsTerm.Load(int3(pixel, 0)).rgb * (1.0f - display));
}
#endif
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

#ifdef R5_GRADE_CAS
// Native-only (lead item 69): R4 runs CAS (ProcessCAS, postprocess_cas.ps) on the
// tonemapped display image, before the shafts, lens and bloom blend. The taps
// are this pass's own display map in float; no 8-bit step and no history write.
// Added by Claude Sonnet 5.6.
float3 casTap(int2 p, bool aces, bool glass, int2 limit)
{
    p = clamp(p, int2(0, 0), limit);
    float3 rgb = t_scene.Load(int3(p, 0)).rgb;
    [branch] if (glass)
    {
        const float4 back = t_lensBack.Load(int3(p, 0));
        if (back.a == 1.0f)
            rgb = back.rgb;
    }
    rgb = max(rgb * exposureScale, 0.0f);
    float3 display;
    [branch] if (aces)
        display = r4MainAcesDisplay(rgb, gradeColor, gradeExposure, gradeSaturation);
    else
        display = float3(encodeSrgb(displayMap(rgb.r)), encodeSrgb(displayMap(rgb.g)),
            encodeSrgb(displayMap(rgb.b)));
    return display * rcp(1.0f + display);
}

// Returns sharpened minus unsharpened display value at this pixel.
float3 casDelta(int2 p, bool aces)
{
    uint w, h;
    t_scene.GetDimensions(w, h);
    const int2 limit = int2(w, h) - 1;
    const bool glass = consumeLensLayers != 0u;
    const float3 a = casTap(p + int2(-1, -1), aces, glass, limit), b = casTap(p + int2(0, -1), aces, glass, limit),
        c = casTap(p + int2(1, -1), aces, glass, limit);
    const float3 d = casTap(p + int2(-1, 0), aces, glass, limit), e = casTap(p, aces, glass, limit),
        f = casTap(p + int2(1, 0), aces, glass, limit);
    const float3 g = casTap(p + int2(-1, 1), aces, glass, limit), hh = casTap(p + int2(0, 1), aces, glass, limit),
        i = casTap(p + int2(1, 1), aces, glass, limit);
    float3 mnRGB = min(min(min(d, e), min(f, b)), hh);
    mnRGB += min(mnRGB, min(min(a, c), min(g, i)));
    float3 mxRGB = max(max(max(d, e), max(f, b)), hh);
    mxRGB += max(mxRGB, max(max(a, c), max(g, i)));
    const float3 ampRGB = rsqrt(saturate(min(mnRGB, 2.0 - mxRGB) * rcp(max(mxRGB, 1e-6))));
    const float3 wRGB = -rcp(ampRGB * 5.0);
    const float3 window = (b + d) + (f + hh);
    float3 o = saturate((window * wRGB + e) * rcp(4.0 * wRGB + 1.0));
    o = lerp(e, o, max(casIntensity, 0.01f));
    return o * rcp(max(0.00001f, 1.0 - o)) - e * rcp(max(0.00001f, 1.0 - e));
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
#ifdef R5_GRADE_CAS
    [branch] if (mainAces)
        mapped = saturate(mapped + casDelta(pixel, true));
#endif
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
#ifdef R5_GRADE_CAS
    [branch] if (!mainAces)
        mapped = saturate(mapped + casDelta(pixel, false));
#endif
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
        mapped = r5LensOverlays(mapped, scope1, scope2, exposureScale);
    }
#ifdef S6_LENS_FLARE
    // combine_2_naa: after blend_soft, before img_corrections.
    mapped += lensFlare(input.position.xy * flareInverseExtent);
#endif
    [branch] if (applyImageCorrections != 0u)
        mapped = imgCorrections(mapped);
    return float4(mapped, c.a);
}
)");
inline constexpr auto& source = sourceStorage.text;

} // namespace level_grade_shader
