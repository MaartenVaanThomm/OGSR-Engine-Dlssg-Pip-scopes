#pragma once

// N7 M2 C: model sun-shadow depth HLSL for the native D3D12 level path.
//
// Standalone: C++ standard headers only, no engine or graphics includes,
// no level_shadow_model.h dependency. The text below is the single source
// the r5 native model pipeline compiles eleven times (entries VSMain for
// the ten vertex variants and PSMain for the one shared cutout pixel
// stage, SM 5.0, strict + O3, warnings as errors); each compile selects
// its variant through defines, mirroring the R4 model shadow pairs:
//
// * influences 0 (rigid): the vertex stage forwards the unmodified input
//   xyz with homogeneous 1 and never touches the palette, so the b1 root
//   slot stays unbound on rigid draws;
// * influences 1: one palette row triple indexed by joints.x;
// * influences 2: lerp of the two row triples by weights.y;
// * influences 3/4: sum of the weighted row triples;
// * USE_AREF (cutout): the vertex stage forwards the stage-0 UV and the
//   pixel stage samples the albedo through a linear wrap sampler and
//   clips against the exact b0 threshold, like the R4 aref pair; the
//   opaque pixel stage is null (depth only), like the R4 dumb pair.
//
// Vertex math mirrors the R4 shadow_direct_model vertex stages without
// history: the current palette only (no _old rows), position only (no
// normals/tangents), then the homogeneous skinned position transformed by
// wvp. Original text and names; no engine shader is quoted here.
//
// Author -- Muse Spark 1.3 (T3 Code harness).

#include <cstddef>
#include <cstdint>

namespace level_shadow_model
{

inline constexpr char vsEntry[] = "VSMain";
inline constexpr char psEntry[] = "PSMain";
inline constexpr char vsProfile[] = "vs_5_0";
inline constexpr char psProfile[] = "ps_5_0";

// Vertex compiles: INFLUENCES="0".."4", plus USE_AREF for the cutout
// vertex stage. Pixel compile (shared by all cutout PSOs): USE_AREF.
inline constexpr char influencesDefine[] = "INFLUENCES";
inline constexpr char arefDefine[] = "USE_AREF";

// Root slot 0 (register b0) carries the row-major world-view-projection
// matrix plus the exact alpha threshold: 17 DWORDs. Root slot 1
// (register b1, vertex stage only, skinned draws only) carries the
// current palette: at most 384 float4s, three float4 rows per bone, so
// joint ids below 128. Pixel slot 2 is the t0 albedo table; s0 is the
// shared trilinear wrap sampler.
inline constexpr char source[] = R"(
cbuffer ShadowConstants : register(b0)
{
    row_major float4x4 wvp;
    float alphaRef;
};

#if INFLUENCES > 0
cbuffer ModelPalette : register(b1)
{
    float4 boneRows[384];
};
#endif

Texture2D albedoMap : register(t0);
SamplerState linearWrap : register(s0);

// One palette row triple per joint: three float4 rows, matching the R4
// sbones three-row layout without the history copy.
#if INFLUENCES > 0
float4 BoneRow(uint joint, uint row)
{
    return boneRows[joint * 3u + row];
}
#endif

struct ModelVertex
{
    float3 position : POSITION;
#ifdef USE_AREF
    float2 uv : TEXCOORD0;
#endif
#if INFLUENCES > 0
    uint4 joints : BLENDINDICES0;
    float4 weights : BLENDWEIGHT0;
#endif
};

struct ModelDepthOut
{
    float4 hpos : SV_Position;
#ifdef USE_AREF
    float2 uv : TEXCOORD0;
#endif
};

ModelDepthOut VSMain(ModelVertex input)
{
    float4 homogeneous = float4(input.position, 1.0f);
    float4 local = homogeneous;
#if INFLUENCES == 1
    float4 row0 = BoneRow(input.joints.x, 0u);
    float4 row1 = BoneRow(input.joints.x, 1u);
    float4 row2 = BoneRow(input.joints.x, 2u);
    local = float4(dot(row0, homogeneous), dot(row1, homogeneous), dot(row2, homogeneous), 1.0f);
#elif INFLUENCES == 2
    float4 a0 = BoneRow(input.joints.x, 0u);
    float4 a1 = BoneRow(input.joints.x, 1u);
    float4 a2 = BoneRow(input.joints.x, 2u);
    float4 b0 = BoneRow(input.joints.y, 0u);
    float4 b1 = BoneRow(input.joints.y, 1u);
    float4 b2 = BoneRow(input.joints.y, 2u);
    float4 row0 = lerp(a0, b0, input.weights.y);
    float4 row1 = lerp(a1, b1, input.weights.y);
    float4 row2 = lerp(a2, b2, input.weights.y);
    local = float4(dot(row0, homogeneous), dot(row1, homogeneous), dot(row2, homogeneous), 1.0f);
#elif INFLUENCES == 3
    float4 row0 = BoneRow(input.joints.x, 0u) * input.weights.x
                + BoneRow(input.joints.y, 0u) * input.weights.y
                + BoneRow(input.joints.z, 0u) * input.weights.z;
    float4 row1 = BoneRow(input.joints.x, 1u) * input.weights.x
                + BoneRow(input.joints.y, 1u) * input.weights.y
                + BoneRow(input.joints.z, 1u) * input.weights.z;
    float4 row2 = BoneRow(input.joints.x, 2u) * input.weights.x
                + BoneRow(input.joints.y, 2u) * input.weights.y
                + BoneRow(input.joints.z, 2u) * input.weights.z;
    local = float4(dot(row0, homogeneous), dot(row1, homogeneous), dot(row2, homogeneous), 1.0f);
#elif INFLUENCES == 4
    float4 row0 = BoneRow(input.joints.x, 0u) * input.weights.x
                + BoneRow(input.joints.y, 0u) * input.weights.y
                + BoneRow(input.joints.z, 0u) * input.weights.z
                + BoneRow(input.joints.w, 0u) * input.weights.w;
    float4 row1 = BoneRow(input.joints.x, 1u) * input.weights.x
                + BoneRow(input.joints.y, 1u) * input.weights.y
                + BoneRow(input.joints.z, 1u) * input.weights.z
                + BoneRow(input.joints.w, 1u) * input.weights.w;
    float4 row2 = BoneRow(input.joints.x, 2u) * input.weights.x
                + BoneRow(input.joints.y, 2u) * input.weights.y
                + BoneRow(input.joints.z, 2u) * input.weights.z
                + BoneRow(input.joints.w, 2u) * input.weights.w;
    local = float4(dot(row0, homogeneous), dot(row1, homogeneous), dot(row2, homogeneous), 1.0f);
#endif
    ModelDepthOut output;
    output.hpos = mul(local, wvp);
#ifdef USE_AREF
    output.uv = input.uv;
#endif
    return output;
}

struct ModelCutPixel
{
    float4 hpos : SV_Position;
    float2 uv : TEXCOORD0;
};

void PSMain(ModelCutPixel input)
{
    float alpha = albedoMap.Sample(linearWrap, input.uv).a;
    clip(alpha - alphaRef);
}
)";

} // namespace level_shadow_model
