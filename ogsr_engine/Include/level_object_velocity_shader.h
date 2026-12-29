#pragma once

// level_object_velocity_shader.h — per-object velocity overlay shader
// (Rest-of-M1, closing the 1C writer gap). One constexpr HLSL source.
//
// The camera velocity pass (level_velocity_shader.h) fills the whole
// velocity target from depth. This overlay then re-issues only the
// rigid, skinned, hands and equipment draws into the same target with
// depth testing (EQUAL against the G-buffer depth, writes off; the
// clip math is identical, and EQUAL also rejects alpha-cutout
// fragments the G-buffer discarded), so a moving object writes
// its own velocity exactly where it won the depth test and every
// other pixel keeps the fullscreen fill. Velocity is
// currentNDC - previousNDC (level_motion::computeVelocityNdc): the
// vertex shader projects the same local point through the current
// transform and view-projection and through the previous transform
// (previous palette for skinned draws) and the previous
// view-projection, and the pixel shader divides both clips. Draws
// without history carry previous == current by contract, so they
// reproduce the fullscreen camera term for world draws. HUD draws
// without history also reuse the current VP, giving view-locked zero.
//
// b0: row_major vp, world, previous, prevViewProjection, id, pads
// (272 bytes, mirrored by Constants below). b1 (skin only): the
// level_skin palettes, current then previous, 384 float4 each.
// Author: Muse Wonder (muse-wonder-1.0, T3 Code)

#include "level_pip_eyecup_shader.h"
#include "level_r4_aces_shader.h" // join

#include <cstddef>
#include <cstdint>

namespace level_object_velocity
{

inline constexpr char sourceHead[] = R"(
cbuffer ObjectVelocityConstants : register(b0)
{
    row_major float4x4 vp;
    row_major float4x4 world;
    row_major float4x4 previous;
    row_major float4x4 prevVp;
    uint id;
#ifdef HUD_VELOCITY
    float2 hudJitter; // raster jitter in current HUD clips, NDC
    uint pad;
#else
    uint3 pad;
#endif
    float4 pip_eyecup_c;
    float4 pip_eyecup_a;
    float4 pip_eyecup_s;
    float4 pip_eyecup_t;
    float4 pip_eyecup_b;
    float4 pip_eyecup_d;
    float4 pip_eyecup_c_old;
    float4 pip_eyecup_a_old;
};

cbuffer ObjectVelocityPalettes : register(b1)
{
    float4 current[384];
    float4 previousPalette[384];
};

)";
inline constexpr char sourceBody[] = R"(
struct VSOutput
{
    float4 position : SV_Position;
    float4 curClip : TEXCOORD0;
    float4 prevClip : TEXCOORD1;
};

VSOutput VSRigid(float3 position : POSITION0)
{
    VSOutput output;
    float4 local = float4(position, 1.0f);
    output.curClip = mul(mul(local, world), vp);
    output.prevClip = mul(mul(local, previous), prevVp);
    output.position = output.curClip;
    return output;
}

// Match the G-buffer skinning arithmetic for exact depth testing.
precise float orderedSkinDot(precise float4 lhs, precise float4 rhs)
{
    precise float4 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumZW = product.z + product.w;
    return sumXY + sumZW;
}
#ifdef HUD_VELOCITY
#define skinDot orderedSkinDot
#define SKIN_PRECISE precise
#else
#define skinDot dot
#define SKIN_PRECISE
#endif

VSOutput VSSkin(float3 position : POSITION0,
                uint4 joints : BLENDINDICES0,
                float4 weights : BLENDWEIGHT0)
{
    SKIN_PRECISE float4 pin = float4(position, 1.0f);
    SKIN_PRECISE float3 skinned = float3(0.0f, 0.0f, 0.0f);
    SKIN_PRECISE float3 skinnedPrevious = float3(0.0f, 0.0f, 0.0f);
#ifndef HUD_VELOCITY
    precise float3 rasterSkinned = float3(0.0f, 0.0f, 0.0f);
#endif
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        uint base = joints[k] * 3;
        float w = weights[k];
        skinned += w * float3(skinDot(pin, current[base]),
                              skinDot(pin, current[base + 1]),
                              skinDot(pin, current[base + 2]));
        skinnedPrevious += w * float3(skinDot(pin, previousPalette[base]),
                                      skinDot(pin, previousPalette[base + 1]),
                                      skinDot(pin, previousPalette[base + 2]));
#ifndef HUD_VELOCITY
        rasterSkinned += w * float3(orderedSkinDot(pin, current[base]),
                                    orderedSkinDot(pin, current[base + 1]),
                                    orderedSkinDot(pin, current[base + 2]));
#endif
    }
    VSOutput output;
    SKIN_PRECISE float4 worldPosition = mul(float4(skinned, 1.0f), world);
    SKIN_PRECISE float4 previousPosition = mul(float4(skinnedPrevious, 1.0f), previous);
#ifdef HUD_VELOCITY
    [branch] if (pip_eyecup_active())
    {
        float3 grown, q, n;
        float scale, scaleH, scaleQ;
        pip_eyecup_eval(worldPosition.xyz, pip_eyecup_c, pip_eyecup_a, grown, scale, scaleH, scaleQ, q, n);
        worldPosition.xyz = grown;
        pip_eyecup_eval(previousPosition.xyz, pip_eyecup_c_old, pip_eyecup_a_old, grown, scale, scaleH, scaleQ, q, n);
        previousPosition.xyz = grown;
    }
#endif
    output.curClip = mul(worldPosition, vp);
    output.prevClip = mul(previousPosition, prevVp);
#ifdef HUD_VELOCITY
    output.position = output.curClip;
#else
    // Keep the existing motion clips and match the G-buffer for raster depth.
    precise float4 rasterWorld = mul(float4(rasterSkinned, 1.0f), world);
    output.position = mul(rasterWorld, vp);
#endif
    return output;
}

float2 PSMain(VSOutput input) : SV_Target0
{
    if (abs(input.curClip.w) < 1e-8f || abs(input.prevClip.w) < 1e-8f)
        return float2(0.0f, 0.0f);
    // Far-plane tie leak: LESS_EQUAL admits fragments whose depth
    // equals the 1.0 clear on sky pixels the object never won in
    // the G-buffer (LESS there). Sky keeps the camera pass's zero.
    if (input.curClip.z / input.curClip.w >= 0.99999f)
        return float2(0.0f, 0.0f);
    float2 curNdc = input.curClip.xy / input.curClip.w;
    float2 prevNdc = input.prevClip.xy / input.prevClip.w;
#ifdef HUD_VELOCITY
    curNdc -= hudJitter;
#endif
    return curNdc - prevNdc;
}
)";
inline constexpr auto sourceJoined = level_r4_aces_shader::join(sourceHead, level_pip_eyecup::source, sourceBody);
inline constexpr auto& source = sourceJoined.text;

struct Constants
{
    float vp[16];
    float world[16];
    float previous[16];
    float prevVp[16];
    std::uint32_t id;
    std::uint32_t pad[3];
    float eyecup[8][4]{};
};

static_assert(sizeof(Constants) == 400,
    "level_object_velocity::Constants must be 400 bytes");
static_assert(offsetof(Constants, vp) == 0, "vp must start at 0");
static_assert(offsetof(Constants, world) == 64, "world must start at 64");
static_assert(offsetof(Constants, previous) == 128, "previous must start at 128");
static_assert(offsetof(Constants, prevVp) == 192, "prevVp must start at 192");
static_assert(offsetof(Constants, id) == 256, "id must start at 256");

} // namespace level_object_velocity
