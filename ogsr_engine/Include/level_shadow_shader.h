#pragma once

// N7 M2 C: shared static-depth shadow HLSL for the native D3D12 level path.
//
// Standalone: C++ standard headers only, no engine or graphics includes,
// no level_shadow.h dependency. The texts below are the single source the
// r5 native shadow pipeline compiles (entries VSMain/PSMain, SM 5.0,
// strict + O3); the C++ Constants mirror the b0 cbuffer byte for byte
// (68 bytes = 17 DWORDs: 16 row-major transform words, then threshold).
//
// Semantics mirror the R4 shadow_direct_base pair (opaque, VS only, depth
// only) and the shadow_direct_base_aref pair (cutout: sample stage-0
// albedo through a linear wrap sampler and clip against the threshold):
// vertex output is mul(float4(position, 1), row_major transform) in world
// coordinates with no extra bias and no precise; cutout UV is
// (int2 uv + float2(tangent.w, binormal.w)) / 1024. Original text; no
// engine shader is quoted here.
//
// Author -- Muse Spark 1.3 (T3 Code harness).

#include <cstddef>
#include <cstdint>

namespace level_shadow
{

struct Constants
{
    float transform[16]{};
    float alphaRef = 0.0f;
};
static_assert(sizeof(Constants) == 68u);
static_assert(offsetof(Constants, transform) == 0u);
static_assert(offsetof(Constants, alphaRef) == 64u);

inline constexpr char vsEntry[] = "VSMain";
inline constexpr char psEntry[] = "PSMain";
inline constexpr char vsProfile[] = "vs_5_0";
inline constexpr char psProfile[] = "ps_5_0";

// Opaque static depth: position only, no pixel shader.
inline constexpr char opaqueVS[] = R"(
cbuffer ShadowConstants : register(b0)
{
    row_major float4x4 transform;
    float alphaRef;
};

struct VSInput
{
    float3 position : POSITION0;
};

struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    output.position = mul(float4(input.position, 1.0f), transform);
    return output;
}
)";

// Cutout static depth: position plus packed tangent/binormal/uv.
inline constexpr char cutoutVS[] = R"(
cbuffer ShadowConstants : register(b0)
{
    row_major float4x4 transform;
    float alphaRef;
};

struct VSInput
{
    float3 position : POSITION0;
    float4 tangent : TANGENT0;
    float4 binormal : BINORMAL0;
    int2 uv : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    output.position = mul(float4(input.position, 1.0f), transform);
    output.uv = (float2(input.uv) + float2(input.tangent.w, input.binormal.w)) / 1024.0f;
    return output;
}
)";

// Cutout alpha test: linear min/mag/mip wrap sample, clip on threshold.
inline constexpr char cutoutPS[] = R"(
cbuffer ShadowConstants : register(b0)
{
    row_major float4x4 transform;
    float alphaRef;
};

Texture2D albedo : register(t0);
SamplerState linearWrap : register(s0);

struct PSInput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

void PSMain(PSInput input)
{
    float alpha = albedo.Sample(linearWrap, input.uv).a;
    clip(alpha - alphaRef);
}
)";

} // namespace level_shadow
