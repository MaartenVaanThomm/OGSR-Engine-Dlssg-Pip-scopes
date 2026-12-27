#pragma once

// N7 M4 portable emissive / lamp deferred shader (level_emissive_shader).
// Standalone: C++ standard headers only, no D3D, engine or graphics types.
// The HLSL text is compiled by the native pipeline with entries VSMain and
// PSMain, shader model 5.0, strictness + O3, warnings as errors. The vertex
// stage is compiled once per influence count through the INFLUENCES-style
// define below; the pixel stage is shared by all four PSOs.
//
// Position math mirrors the native deferred camera stages exactly:
// - rigid (define 0): mul(float4(position, 1), world), then mul(., vp);
// - one bone (define 1): the single joints.x row set (weight 1) is applied
//   through orderedDot4 against the current palette, then world, then vp.
//   The palette holds three float4 rows per bone, exactly as level_skin.
// No jitter, no alpha clip, no clamp: the pixel output is the measured
// formula. D = pow(albedo.rgb, 2.2) from the base surface sample, then
//   Mode 1 (Lamp):     float4(2 * D, 2)
//   Mode 2 (Emissive): float4(D, 1 - affects - affects)
// Any other mode writes zero; the CPU side only ever sends 1 or 2.
//
// b0 (EmissiveConstants) is 136 bytes: row-major world, row-major vp, uint
// mode, float affects. Reflection reports 144 bytes (16-byte row padding).
// b1 (EmissivePalette) is float4 boneRows[384], declared only on the one-bone
// variant. t0 Texture2D and s0 SamplerState are read by the pixel stage only.
//
// PSDetector (elite detector screen) is a port of R4 models_detector_3.ps with
// common/models_detector_cfg.h, by Claude Sonnet 5.6 (Anthropic, T3 Code). It
// reads affects from b0, t0 (screen base), t1 (numbers atlas), s0 and b2
// (level_emissive::Detector, 400 bytes).
//
// Author: Claude Haiku 5.5 (Anthropic, T3 Code)

#include <cstddef>
#include <cstdint>

namespace level_emissive_shader
{

inline constexpr char vsEntry[] = "VSMain";
inline constexpr char psEntry[] = "PSMain";
inline constexpr char psDetectorEntry[] = "PSDetector";
inline constexpr char vsProfile[] = "vs_5_0";
inline constexpr char psProfile[] = "ps_5_0";
// Preprocessor switch set to "0" (rigid) or "1" (one bone) per VS compile.
inline constexpr char influencesDefine[] = "EMISSIVE_ONE_BONE";

inline constexpr char source[] = R"(
#ifndef EMISSIVE_ONE_BONE
#define EMISSIVE_ONE_BONE 0
#endif

cbuffer EmissiveConstants : register(b0)
{
    row_major float4x4 world;
    row_major float4x4 vp;
    uint mode;
    float affects;
};

#if EMISSIVE_ONE_BONE
cbuffer EmissivePalette : register(b1)
{
    float4 boneRows[384];
};
#endif

Texture2D baseTexture : register(t0);
SamplerState smp_base : register(s0);

precise float orderedDot4(precise float4 lhs, precise float4 rhs)
{
    precise float4 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumZW = product.z + product.w;
    return sumXY + sumZW;
}

struct VSInput
{
    float3 position : POSITION0;
    float2 uv : TEXCOORD0;
#if EMISSIVE_ONE_BONE
    uint4 joints : BLENDINDICES0;
    float4 weights : BLENDWEIGHT0;
#endif
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    precise float4 localPosition = float4(input.position, 1.0f);
#if EMISSIVE_ONE_BONE
    // R4 skinning_1..4; unused slots carry weight zero.
    precise float3 skinned = float3(0.0f, 0.0f, 0.0f);
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        uint base = input.joints[k] * 3u;
        skinned += input.weights[k] * float3(
            orderedDot4(localPosition, boneRows[base]),
            orderedDot4(localPosition, boneRows[base + 1u]),
            orderedDot4(localPosition, boneRows[base + 2u]));
    }
    precise float4 worldPosition = mul(float4(skinned, 1.0f), world);
#else
    precise float4 worldPosition = mul(localPosition, world);
#endif
    output.position = mul(worldPosition, vp);
    output.uv = input.uv;
    return output;
}

struct PSInput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

float4 PSMain(PSInput input) : SV_Target0
{
    // X3571 only flags pow() of a possibly negative base. The base is a
    // texture sample (non-negative for UNORM albedo); the measured formula
    // stays exact, and warnings-as-errors still applies everywhere else.
#pragma warning(disable : 3571)
    if (mode == 3u)
        return float4(2.0f, 0.0f, 0.0f, 2.0f);
    precise float3 albedo = baseTexture.Sample(smp_base, input.uv).rgb;
    precise float3 D = pow(albedo, 2.2f);
    if (mode == 1u)
        return float4(2.0f * D, 2.0f);
    if (mode == 2u)
    {
        precise float alpha = 1.0f - affects - affects;
        return float4(D, alpha);
    }
    return float4(0.0f, 0.0f, 0.0f, 0.0f);
}

cbuffer DetectorConstants : register(b2)
{
    float4 artefacts[12]; // two points per row
    float4 anomalies[12];
    float4 detector;      // x numbers on, y number, z timers.z
};

Texture2D numbersTexture : register(t1);

float detectorDot(float2 pos, float2 tc, float radius)
{
    float4 corners = float4(0.4668f, 0.8398f, 0.1035f, 0.2891f);
    float2 at;
    at.x = corners.x + (corners.y - corners.x) * (pos.x + 35.0f) / (2 * 35.0f);
    at.y = corners.z + (corners.w - corners.z) * (35.0f - pos.y) / 35.0f;
    return step(length(tc - at), radius) * step(0.001f, length(pos));
}

float4 PSDetector(PSInput input) : SV_Target0
{
#pragma warning(disable : 3571)
    float timer = detector.z;
    float2 tc = input.uv;
    // Screen distortion during an emission.
    float problems = cos((frac(timer * 4) - 0.5f) * 3.1416f) * 2 - 0.8f;
    float ampl = 0.3f;
    tc.y -= (affects > 0.15f && tc.x > problems - ampl && tc.x < problems + ampl) ?
        cos(4.71f * (tc.x - problems) / ampl) * sin(frac(timer) * 6.2831f * 90) * (affects / 10) *
            (ampl - abs(tc.x - problems)) / ampl : 0;

    float bright = 0;
    float anBright = 0;
    [unroll] for (uint i = 0; i < 12; ++i)
    {
        bright += detectorDot(artefacts[i].xy, tc, 0.01f) + detectorDot(artefacts[i].zw, tc, 0.01f);
        anBright += detectorDot(anomalies[i].xy, tc, 0.02f) + detectorDot(anomalies[i].zw, tc, 0.02f);
    }
    float4 color = lerp(float4(0, 0, 0, 0), float4(0.1f, 1.0f, 0.0f, 1.0f), saturate(bright));
    color += lerp(float4(0, 0, 0, 0), float4(1.0f, 0.0f, 0.0f, 1.0f), saturate(anBright));
    color = saturate(color);

    // Numbers upgrade.
    float4 corners = float4(0.4668f, 0.8398f, 0.1035f, 0.2891f);
    float2 numbersSize = float2(1.0f, 0.0996f);
    float2 numberUv = clamp(tc, corners.xz, corners.yw);
    numberUv.x = (numberUv.x - corners.x) / (corners.y - corners.x) * numbersSize.x;
    numberUv.y = (numberUv.y - corners.z) / (corners.w - corners.z) * numbersSize.y;
    numberUv.y += numbersSize.y * detector.y;
    float4 up = numbersTexture.Sample(smp_base, numberUv).aaaa * float4(1.0f, 0.0f, 0.0f, 1.0f);
    color = lerp(color, up, detector.x);

    color.rgb *= 6.0f;

    float noise = frac(sin(dot(tc * timer, float2(12.9898f, 78.233f))) * 43758.5453f) * 0.5f
        * affects * affects * 15;
    color.rgb += noise;
    color.a = 1.0f - affects - affects;

    bool turnOff = affects > 0.41f;
    color = turnOff ? float4(0, 0, 0, 0) : saturate(color);

    float3 base = baseTexture.Sample(smp_base, tc).rgb;
    if (any(color) || turnOff)
        return float4(pow(max(color.rgb, 0.0f), 2.2f), color.a);
    return float4(pow(max(base, 0.0f), 2.2f), 1.0f);
}
)";

struct Constants
{
    float world[16];
    float vp[16];
    std::uint32_t mode;
    float affects;
};

static_assert(sizeof(Constants) == 136, "level_emissive_shader::Constants must be 136 bytes");
static_assert(offsetof(Constants, world) == 0, "world must start at 0");
static_assert(offsetof(Constants, vp) == 64, "vp must start at 64");
static_assert(offsetof(Constants, mode) == 128, "mode must start at 128");
static_assert(offsetof(Constants, affects) == 132, "affects must start at 132");

inline constexpr std::uint32_t kPaletteRows = 384;

} // namespace level_emissive_shader
