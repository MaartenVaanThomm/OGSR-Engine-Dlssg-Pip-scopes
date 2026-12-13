#pragma once

// N6 M2 (A): shared skin diagnostic shader (native D3D12 + R4 D3D11).
// Standalone: C++ standard headers only, no engine or graphics includes.
// The HLSL text is the single source both backends compile (entries
// VSMain/PSMain, shader model 5.0, strictness + O3); the C++ Constants
// mirror the b0 cbuffer byte for byte (208 bytes, identical layout to
// level_rigid::Constants: vp/world/previous/id/pad), and Palettes mirrors
// the b1 cbuffer (current[128] then previous[128] bones, 12,288 bytes).
// Each bone is 3 consecutive float4 rows uploaded exactly as fill_array
// provides them: xyz dot the input plus w translation. Bone rows come from
// B's level_skin.h when present; until then a layout-identical fallback
// keeps this header compilable on its own. No HLSL leaks outside the
// source string: the C++ side is plain standard-layout data. HLSL note:
// every cbuffer member shares one global scope, and b0 already declares
// previous (identical to rigid), so the second b1 array is previousPalette
// to keep the shared source compilable; the C++ Palettes members stay
// current/previous per the frozen contract.

#if __has_include("level_skin.h")
#include "level_skin.h"
#endif

#include <cstddef>
#include <cstdint>

namespace level_skin
{

#if !__has_include("level_skin.h")
struct Bone { float rows[12]{}; }; // 48 bytes: 3 consecutive float4 rows
#endif

inline constexpr char source[] = R"(
cbuffer LevelSkinConstants : register(b0)
{
    row_major float4x4 vp;
    row_major float4x4 world;
    row_major float4x4 previous;
    uint id;
    uint3 pad;
};

cbuffer LevelSkinPalettes : register(b1)
{
    float4 current[384];
    float4 previousPalette[384];
};

struct VSInput
{
    float3 position : POSITION0;
    float3 normal : NORMAL0;
    uint4 joints : BLENDINDICES0;
    float4 weights : BLENDWEIGHT0;
};

struct VSOutput
{
    float4 position : SV_Position;
    precise float3 normal : TEXCOORD0;
    precise float motion : TEXCOORD1;
};

precise float orderedDot3(precise float3 lhs, precise float3 rhs)
{
    precise float3 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumXYZ = sumXY + product.z;
    return sumXYZ;
}

precise float orderedDot4(precise float4 lhs, precise float4 rhs)
{
    precise float4 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumZW = product.z + product.w;
    return sumXY + sumZW;
}

precise float3 normalizedNormal(precise float3 value)
{
    precise float lengthSquared = orderedDot3(value, value);
    precise float3 result = float3(0.0f, 0.0f, 1.0f);
    [branch] if (lengthSquared > 0.000000000001f)
    {
        precise float inverseLength = rsqrt(lengthSquared);
        result = value * inverseLength;
    }
    return result;
}

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    precise float4 pin = float4(input.position, 1.0f);
    precise float4 nin = float4(input.normal, 0.0f);
    precise float3 skinned = float3(0.0f, 0.0f, 0.0f);
    precise float3 skinnedPrevious = float3(0.0f, 0.0f, 0.0f);
    precise float3 skinnedNormal = float3(0.0f, 0.0f, 0.0f);
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        uint bone = input.joints[k];
        float weight = input.weights[k];
        uint base = bone * 3;
        skinned += weight * float3(
            orderedDot4(pin, current[base]),
            orderedDot4(pin, current[base + 1]),
            orderedDot4(pin, current[base + 2]));
        skinnedPrevious += weight * float3(
            orderedDot4(pin, previousPalette[base]),
            orderedDot4(pin, previousPalette[base + 1]),
            orderedDot4(pin, previousPalette[base + 2]));
        skinnedNormal += weight * float3(
            orderedDot4(nin, current[base]),
            orderedDot4(nin, current[base + 1]),
            orderedDot4(nin, current[base + 2]));
    }
    precise float4 worldPosition = mul(float4(skinned, 1.0f), world);
    output.position = mul(worldPosition, vp);
    precise float4 previousPosition = mul(float4(skinnedPrevious, 1.0f), previous);
    precise float3 delta = worldPosition.xyz - previousPosition.xyz;
    output.motion = saturate(orderedDot3(delta, delta) * 1024.0f);
    output.normal = float3(
        orderedDot3(skinnedNormal, float3(world[0][0], world[1][0], world[2][0])),
        orderedDot3(skinnedNormal, float3(world[0][1], world[1][1], world[2][1])),
        orderedDot3(skinnedNormal, float3(world[0][2], world[1][2], world[2][2])));
    return output;
}

struct PSOutput
{
    uint id : SV_Target0;
    float4 color : SV_Target1;
};

PSOutput PSMain(VSOutput input)
{
    precise float3 normal = normalizedNormal(input.normal);
    precise float3 lightDirection = float3(0.4472f, 0.7155f, 0.5367f);
    precise float facing =
        saturate(orderedDot3(normal, lightDirection) * 0.5f + 0.5f);
    precise float3 base =
        lerp(float3(1.0f, 0.20f, 0.55f), float3(1.0f, 1.0f, 1.0f), facing);
    precise float3 color =
        lerp(base, float3(1.0f, 0.55f, 0.10f), input.motion * 0.85f);
    PSOutput output;
    output.id = id;
    output.color = float4(color, 1.0f);
    return output;
}
)";

struct Constants
{
    float vp[16];
    float world[16];
    float previous[16];
    std::uint32_t id;
    std::uint32_t pad[3];
};

static_assert(sizeof(Constants) == 208, "level_skin::Constants must be 208 bytes");
static_assert(offsetof(Constants, vp) == 0, "vp must start at 0");
static_assert(offsetof(Constants, world) == 64, "world must start at 64");
static_assert(offsetof(Constants, previous) == 128, "previous must start at 128");
static_assert(offsetof(Constants, id) == 192, "id must start at 192");

struct Palettes
{
    Bone current[128]{};
    Bone previous[128]{};
};

static_assert(sizeof(Bone) == 48, "level_skin::Bone must be 48 bytes");
static_assert(sizeof(Palettes) == 12288, "level_skin::Palettes must be 12288 bytes");
static_assert(offsetof(Palettes, current) == 0, "current must start at 0");
static_assert(offsetof(Palettes, previous) == 6144, "previous must start at 6144");

} // namespace level_skin
