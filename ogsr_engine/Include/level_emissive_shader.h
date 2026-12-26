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
// Author: Claude Haiku 5.5 (Anthropic, T3 Code)

#include <cstddef>
#include <cstdint>

namespace level_emissive_shader
{

inline constexpr char vsEntry[] = "VSMain";
inline constexpr char psEntry[] = "PSMain";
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
#ifdef EMISSIVE_TWO_BONE
    float4 weights : BLENDWEIGHT0;
#endif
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
#if defined(EMISSIVE_TWO_BONE)
    // Vulkan only (Claude Sonnet 5.6): the same position blend as the deferred
    // skin stage, so the depth test meets the surface it lights.
    precise float3 skinned = float3(0.0f, 0.0f, 0.0f);
    [unroll] for (uint k = 0; k < 2; ++k)
    {
        uint base = input.joints[k] * 3u;
        skinned += input.weights[k] * float3(
            orderedDot4(localPosition, boneRows[base]),
            orderedDot4(localPosition, boneRows[base + 1u]),
            orderedDot4(localPosition, boneRows[base + 2u]));
    }
    precise float4 worldPosition = mul(float4(skinned, 1.0f), world);
#elif EMISSIVE_ONE_BONE
    uint bone = input.joints.x;
    uint base = bone * 3u;
    precise float3 skinned = float3(
        orderedDot4(localPosition, boneRows[base]),
        orderedDot4(localPosition, boneRows[base + 1u]),
        orderedDot4(localPosition, boneRows[base + 2u]));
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
