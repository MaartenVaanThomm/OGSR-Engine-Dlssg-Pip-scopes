#pragma once

#include "level_r4_aces_shader.h"
#include "level_lens_display_shader.h"

namespace level_post_bloom_shader
{
// ogsr_bloom.ps build element. Mode 1 maps linear Blur2 here.
// Mode 2 binds an already mapped and quantized Blur2.
inline constexpr auto buildStorage = level_r4_aces_shader::join(R"(
cbuffer BloomConstants : register(b0)
{
    float threshold;
    float skyIntensity;
    float skyEpsilon;
    float responseActive;
    float3 gradeColor;
    float gradeExposure;
    float gradeSaturation;
    float responseExposureScale;
};

Texture2D<float4> blur2 : register(t0);
Texture2D<float4> emissiveBloom : register(t1);
Texture2D<float4> gbufferPosition : register(t2);
Texture2D<float> restoredDepth : register(t3);
Texture2D<float4> glassBack : register(t4);
SamplerState smp_linear : register(s0);
SamplerState smp_nofilter : register(s1);

struct ScreenVertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

ScreenVertex VSMain(uint id : SV_VertexID)
{
    ScreenVertex output;
    output.uv = float2(id == 1u ? 2.0f : 0.0f, id == 2u ? 2.0f : 0.0f);
    output.position = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f),
                            0.0f, 1.0f);
    return output;
}

)",
    level_r4_aces_shader::source,
    R"(
float4 PSMain(ScreenVertex input) : SV_Target0
{
    float3 scene = blur2.SampleLevel(smp_linear, input.uv, 0).rgb;
    [branch] if (responseActive != 0.0f)
        scene = r4MainAcesDisplay(scene * responseExposureScale,
            gradeColor, gradeExposure, gradeSaturation);
    const float depth = gbufferPosition.SampleLevel(smp_nofilter, input.uv, 0).z;
    // The native HUD can leave equipment in Position behind a lens.
    // ScopeDepthPass has already restored the world DSV there. Only
    // generic pure glass uses this correction, never housing or the rim.
    const bool glassSky = glassBack.SampleLevel(smp_nofilter, input.uv, 0).a == 1.0f &&
        restoredDepth.SampleLevel(smp_nofilter, input.uv, 0) == 1.0f;
    scene *= (depth <= skyEpsilon || glassSky) ? skyIntensity : 1.0f;
    const float3 bright = pow(abs(scene), threshold);
    const float3 emissive = emissiveBloom.SampleLevel(smp_linear, input.uv, 0).rgb;
    return float4(saturate(bright + emissive), dot(emissive, float3(1.0f, 1.0f, 1.0f)));
}
)");
inline constexpr auto& source = buildStorage.text;

// Bloom-only mapping at display resolution, before either spiral draw.
// Uses the same screen-triangle VS as build.
inline constexpr auto mapStorage = level_r4_aces_shader::join(R"(
cbuffer MapConstants : register(b0)
{
    float3 gradeColor;
    float gradeExposure;
    float gradeSaturation;
    float responseExposureScale;
    float lensExposure;
    uint lensDisplayInput; // 0 = absent, 1 = generic layers, 2 = compiled work in t4
};

Texture2D<float4> postLensScene : register(t0);
#ifdef R5_SHAFTS_TERM
Texture2D<float4> shaftsTerm : register(t1);
Texture2D<float4> lensBack : register(t2);
Texture2D<float4> lensScope1 : register(t3);
Texture2D<float4> lensScope2 : register(t4);
#endif

)",
    level_r4_aces_shader::source,
    level_lens_display_shader::source,
    R"(
float4 PSMain(float4 position : SV_Position) : SV_Target0
{
#ifdef R5_SHAFTS_TERM
    if (lensDisplayInput == 2u)
    {
        // The work target starts with zero alpha. The compiled lens pass owns
        // exactly the pixels exported by PSLayers (work alpha > 0).
        const float4 work = lensScope2.Load(int3(int2(position.xy), 0));
        if (work.a > 0.0f)
            return float4(work.rgb, 1.0f);
    }
#endif
    const float3 scene = postLensScene.Load(int3(int2(position.xy), 0)).rgb;
    float3 display = r4MainAcesDisplay(scene * responseExposureScale,
        gradeColor, gradeExposure, gradeSaturation);
#ifdef R5_SHAFTS_TERM
    // R4 builds bloom from the image PhaseSSSS has already composited.
    // As in grade, pure glass gets none: R4 draws the lens after the shafts.
    if (lensBack.Load(int3(int2(position.xy), 0)).a != 1.0f)
    {
#ifdef R5_SHAFTS_MANOWAR
        // ss_manowar, as the grade's addShafts (level_grade_shader.h).
        uint w, h;
        shaftsTerm.GetDimensions(w, h);
        const int2 pixel = int2(position.xy);
        const float3 a = max(display + shaftsTerm.Load(int3(pixel, 0)).rgb * (1.0f - display), 0.0f);
        const float3 b = shaftsTerm.Load(int3(pixel + int2(0, h / 2), 0)).rgb;
        const float3 dark = 2.0f * a * b + a * a * (1.0f - 2.0f * b);
        const float3 light = sqrt(a) * (2.0f * b - 1.0f) + 2.0f * a * (1.0f - b);
        display = max(b < 0.5f ? dark : light, 0.0f); // no upper clamp, as addShafts
#else
        display = saturate(display + shaftsTerm.Load(int3(int2(position.xy), 0)).rgb * (1.0f - display));
#endif
    }
    // R4 draws the lens first and builds bloom from that finished image.
    else if (lensDisplayInput == 1u)
        display = r5LensOverlays(r5LensPlain(lensBack.Load(int3(int2(position.xy), 0)).rgb, lensExposure),
            lensScope1.Load(int3(int2(position.xy), 0)), lensScope2.Load(int3(int2(position.xy), 0)), lensExposure);
#endif
    return float4(display, 1.0f);
}
)");
inline constexpr auto& map = mapStorage.text;

// ogsr_bloom_downsample.ps with the same screen-triangle VS as build.
inline constexpr char downsample[] = R"(
cbuffer DownsampleConstants : register(b0)
{
    float4 blur_setup;
};

Texture2D<float4> bloom : register(t0);
SamplerState smp_rtlinear : register(s0);

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    const float2 halfPixel = ((1.0f / blur_setup.xy) * 0.5f) * blur_setup.w;
    float4 color = bloom.SampleLevel(smp_rtlinear, uv, 0) * 4.0f;
    color += bloom.SampleLevel(smp_rtlinear, uv + float2(-halfPixel.x,  halfPixel.y), 0);
    color += bloom.SampleLevel(smp_rtlinear, uv + float2( halfPixel.x,  halfPixel.y), 0);
    color += bloom.SampleLevel(smp_rtlinear, uv + float2( halfPixel.x, -halfPixel.y), 0);
    color += bloom.SampleLevel(smp_rtlinear, uv + float2(-halfPixel.x, -halfPixel.y), 0);
    return color / 8.0f;
}
)";

// ogsr_bloom_upsample.ps with the same screen-triangle VS as build.
inline constexpr char upsample[] = R"(
cbuffer UpsampleConstants : register(b0)
{
    float4 blur_setup;
};

Texture2D<float4> bloom : register(t0);
Texture2D<float4> downsample : register(t1);
SamplerState smp_rtlinear : register(s0);

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    const float2 pixelSize = (1.0f / blur_setup.xy) * blur_setup.w;
    const float2 offsets[9] = {
        float2(-pixelSize.x,  pixelSize.y), float2(0.0f,  pixelSize.y), float2(pixelSize.x,  pixelSize.y),
        float2(-pixelSize.x,  0.0f),        float2(0.0f,  0.0f),        float2(pixelSize.x,  0.0f),
        float2(-pixelSize.x, -pixelSize.y), float2(0.0f, -pixelSize.y), float2(pixelSize.x, -pixelSize.y)
    };

    float4 color = 0.0f;
    [unroll]
    for (int i = 0; i < 9; ++i)
        color += bloom.SampleLevel(smp_rtlinear, uv + offsets[i], 0);
    color += downsample.SampleLevel(smp_rtlinear, uv + offsets[1], 0);
    color += downsample.SampleLevel(smp_rtlinear, uv + offsets[3], 0);
    color += downsample.SampleLevel(smp_rtlinear, uv + offsets[5], 0);
    color += downsample.SampleLevel(smp_rtlinear, uv + offsets[7], 0);
    return saturate(color / 13.0f);
}
)";
// ogsr_bloom_combine.ps, with the mask-off branch's graded black computed per draw.
inline constexpr char combine[] = R"(
cbuffer CombineConstants : register(b0)
{
    float2 screenSize;
    float exposure;
    float vibrance;
    float3 gradedBlack;
};

Texture2D<float4> up2 : register(t0);
SamplerState smp_rtlinear : register(s0);

float3 unchartedCurve(float3 x)
{
    const float A = 0.15f, B = 0.50f, C = 0.10f, D = 0.20f, E = 0.02f, F = 0.30f;
    return (x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F) - E / F;
}

float3 blendSoftMaskOff(float3 color)
{
    float3 linearColor = pow(max(0.0f, color), 2.2f);
    linearColor /= max(0.004f, 1.0f - linearColor);
    const float mid = 0.18f;
    linearColor = pow(linearColor, 0.7f) * mid / pow(mid, 0.7f);
    linearColor += gradedBlack;
    // ACES grading can produce negative channels; fractional pow requires nonnegative input.
    linearColor = pow(max(0.0f, linearColor), 1.42857f) * mid / pow(mid, 1.42857f);
    return pow(max(0.0f, linearColor / (1.0f + linearColor)), 0.45454545f);
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    float4 bloom = up2.SampleLevel(smp_rtlinear, uv, 0);
    bloom.r = up2.SampleLevel(smp_rtlinear, uv + float2(4.5f, 5.3f) / screenSize, 0).r;
    bloom.b = up2.SampleLevel(smp_rtlinear, uv - float2(3.2f, 4.1f) / screenSize, 0).b;
    bloom = pow(abs(bloom), 0.5f);
    bloom.rgb = saturate(bloom.rgb * (1.0f + bloom.a));
    const float3 mapped = unchartedCurve(bloom.rgb * exposure) / unchartedCurve(float3(11.2f, 11.2f, 11.2f));
    const float luma = dot(mapped, float3(0.2125f, 0.7154f, 0.0721f));
    return float4(blendSoftMaskOff(lerp(luma, mapped, vibrance)), 1.0f);
}
)";
} // namespace level_post_bloom_shader
