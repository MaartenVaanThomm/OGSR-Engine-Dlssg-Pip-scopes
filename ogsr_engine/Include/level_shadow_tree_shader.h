#pragma once

// N7 M2 C: tree sun-shadow depth HLSL for the native D3D12 level path.
//
// Standalone: C++ standard headers only, no engine or graphics includes,
// no level_shadow.h dependency. The text below is the single source the
// r5 native tree pipeline compiles four times (entries VSMain/PSMain,
// SM 5.0, strict + O3, warnings as errors); each compile enables one
// variant through defines, mirroring the R4 tree shadow pairs:
//
// * Trunk  (no defines):  wind on, opaque, no pixel shader. The trunk
//   sways in XZ only; the gust envelope feeds the branch stage.
// * Still  (DISABLE_WIND): no wind, opaque, no pixel shader.
// * Branch (USE_AREF):     wind on plus alpha test. The pixel stage
//   samples stage-0 albedo through a linear wrap sampler and clips
//   against the threshold, exactly like the static cutout pixel stage.
//
// Vertex math mirrors the R4 tree shadow vertex stage with the current
// wind only (no history): the world position is the dot of the three
// instance rows with the homogeneous object position, the height is
// world.y minus row1.w, and the branch UV is the short UV scaled by
// row3.xy. Root b1 carries the raw wind words (angle, velocity, clock,
// setup quadruple); the shader derives the direction vector and the
// clamped speed in the same order as the R4 wind setup (angle offset,
// max of configured minimum and saturated velocity, square root, gust
// scale). Branch motion samples the wind flow map twice at mip 0, adds
// the trunk sway, and scales by (1 - uv.y) and the wind speed. Original
// text and names; no engine shader is quoted here.
//
// Author -- Muse Spark 1.3 (T3 Code harness).

#include <cstddef>
#include <cstdint>

namespace level_shadow_tree
{

// Packs root slot 2 (register b1) byte for byte: 12 DWORDs = 3 float4s
// carrying the RAW wind words, never precomputed vectors:
// (directionRadians, velocity, unused, unused), (anim.xyz, unused),
// (setup.xyzw: branch speed, trunk speed, bend, minimum speed).
// The shader derives the direction vector and the clamped speed itself,
// exactly as the R4 wind setup does, so NaN behavior matches R4: no
// division by the speed exists anywhere, and every root stays over a
// non-negative clamped word.
struct WindConstants
{
    float angleVel[4]{};
    float anim[4]{};
    float setup[4]{};
};
static_assert(sizeof(WindConstants) == 48u);
static_assert(offsetof(WindConstants, angleVel) == 0u);
static_assert(offsetof(WindConstants, anim) == 16u);
static_assert(offsetof(WindConstants, setup) == 32u);

inline constexpr char vsEntry[] = "VSMain";
inline constexpr char psEntry[] = "PSMain";
inline constexpr char vsProfile[] = "vs_5_0";
inline constexpr char psProfile[] = "ps_5_0";

// Trunk compile: no extra defines. Still compile: DISABLE_WIND.
// Branch compiles (VS and PS): USE_AREF.
inline constexpr char stillDefine[] = "DISABLE_WIND";
inline constexpr char branchDefine[] = "USE_AREF";

inline constexpr char source[] = R"(
cbuffer ShadowConstants : register(b0)
{
    row_major float4x4 transform;
    float alphaRef;
};

cbuffer TreeWind : register(b1)
{
    float4 windAngleVel;
    float4 windAnim;
    float4 windSetup;
};

// Raw wind words in, derived setup out: direction from the wind angle
// with the R4 offset, speed as the max of the configured minimum and
// the saturated velocity, then the root and gust scales in R4 order.
float2 WindDirection()
{
    float radians = -windAngleVel.x + 1.57079f;
    return float2(cos(radians), sin(radians));
}

float WindSpeed()
{
    return max(windSetup.w, saturate(windAngleVel.y * 0.001f));
}

Texture2D albedoMap : register(t0);
Texture2D windWaves : register(t1);
SamplerState linearWrap : register(s0);

struct TreeVertex
{
    float3 position : POSITION0;
    int4 uvShort : TEXCOORD0;
    float4 row0 : TEXCOORD1;
    float4 row1 : TEXCOORD2;
    float4 row2 : TEXCOORD3;
    float4 row3 : TEXCOORD4;
};

struct TreeDepthOut
{
    float4 hpos : SV_Position;
#ifdef USE_AREF
    float2 uv : TEXCOORD0;
#endif
};

// Trunk sway in XZ plus the gust envelope in z, same algebra as the R4
// tree shadow vertex stage: phase from row1.w and the trunk animation
// speed, wave from the bend factor, gust from the wind speed, and the
// base bend growing with the square of the height.
float3 TreeTrunk(float row1w, float height)
{
    float2 direction = WindDirection();
    float speed = WindSpeed();
    float sqrtSpeed = saturate(sqrt(speed * 1.66f));
    float phase = row1w + windAnim.z * windSetup.y;
    float wave = (cos(phase) * sin(phase * 5.0f) + 0.5f) * windSetup.z;
    float windSpeed = saturate(sqrtSpeed * 1.5f);
    float bend = windSpeed * 0.006f * saturate(1.0f - height * 0.005f);
    bend *= height * height * wave * windSpeed;
    float2 sway = bend * direction;
    return float3(sway, saturate((wave + 1.0f) * 0.5f));
}

// Branch motion in XYZ: two mip-0 flow samples, trunk sway folded in,
// height gust, and the (1 - uv.y) wind scale from the R4 stage.
float3 TreeBranches(float4 row1, float3 world, float height, float tcY)
{
    float2 direction = WindDirection();
    float speed = WindSpeed();
    float2 offset = -windAnim.xy * windSetup.x;
    float3 flowA = windWaves.SampleLevel(linearWrap, (world.xz + offset) * 0.02f, 0.0f).xyz;
    float3 flowB = windWaves.SampleLevel(linearWrap, (world.xz + offset * 0.2f) * 0.1f, 0.0f).xyz;
    float3 motion = float3(flowA.x, flowB.y, flowA.y) * 2.0f - 1.0f;
    float3 trunk = TreeTrunk(row1.w, height);
    motion.xz *= trunk.z * clamp(height * 0.1f, 1.0f, 2.5f);
    motion.xz += flowB.z * direction;
    motion.y *= saturate(height * 0.1f);
    motion *= (1.0f - tcY) * speed;
    motion.xz += trunk.xy;
    return motion;
}

TreeDepthOut VSMain(TreeVertex input)
{
    float4 homogeneous = float4(input.position, 1.0f);
    float3 world = float3(dot(input.row0, homogeneous),
                          dot(input.row1, homogeneous),
                          dot(input.row2, homogeneous));
    float height = world.y - input.row1.w;
#ifdef USE_AREF
    float2 uv = float2(input.uvShort.xy) * input.row3.xy;
    float3 sway = TreeBranches(input.row1, world, height, uv.y);
#else
    float3 sway = float3(0.0f, 0.0f, 0.0f);
#ifndef DISABLE_WIND
    float3 trunk = TreeTrunk(input.row1.w, height);
    sway = float3(trunk.x, 0.0f, trunk.y);
#endif
#endif
    TreeDepthOut output;
    output.hpos = mul(float4(world + sway, 1.0f), transform);
#ifdef USE_AREF
    output.uv = uv;
#endif
    return output;
}

struct TreeCutPixel
{
    float4 hpos : SV_Position;
    float2 uv : TEXCOORD0;
};

void PSMain(TreeCutPixel input)
{
    float alpha = albedoMap.Sample(linearWrap, input.uv).a;
    clip(alpha - alphaRef);
}
)";

} // namespace level_shadow_tree
