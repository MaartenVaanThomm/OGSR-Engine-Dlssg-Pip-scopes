#pragma once

// N6 M1 (A): shared rigid-body diagnostic shader (native D3D12 + R4 D3D11).
// Standalone: C++ standard headers only, no engine or graphics includes.
// The HLSL text is the single source both backends compile (entries
// VSMain/PSMain, shader model 5.0, strictness + O3); the C++ Constants
// mirror the b0 cbuffer byte for byte (208 bytes).
// The deferredSource below is the separate N6 G-buffer variant (Worker K):
// compile ONLY as level_gbuffer::source + "\n" + deferredSource (entries
// VSDeferred/PSDeferred, same flags); never appended to source. The C++
// DeferredConstants mirror its b0 byte for byte (256 bytes).

#include <cstddef>
#include <cstdint>

namespace level_rigid
{

inline constexpr char source[] = R"(
cbuffer LevelRigidConstants : register(b0)
{
    row_major float4x4 vp;
    row_major float4x4 world;
    row_major float4x4 previous;
    uint id;
    uint3 pad;
};

struct VSInput
{
    float3 position : POSITION0;
    float3 normal : NORMAL0;
};

struct VSOutput
{
    float4 position : SV_Position;
    precise float3 normal : TEXCOORD0;
    precise float motion : TEXCOORD1;
};

precise float orderedDot3(float3 lhs, float3 rhs)
{
    precise float3 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumXYZ = sumXY + product.z;
    return sumXYZ;
}

precise float3 normalizedNormal(float3 value)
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
    precise float4 worldPosition = mul(float4(input.position, 1.0f), world);
    output.position = mul(worldPosition, vp);
    precise float4 previousPosition = mul(float4(input.position, 1.0f), previous);
    precise float3 delta = worldPosition.xyz - previousPosition.xyz;
    output.motion = saturate(orderedDot3(delta, delta) * 1024.0f);
    output.normal = float3(
        orderedDot3(input.normal, float3(world[0][0], world[1][0], world[2][0])),
        orderedDot3(input.normal, float3(world[0][1], world[1][1], world[2][1])),
        orderedDot3(input.normal, float3(world[0][2], world[1][2], world[2][2])));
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
        lerp(float3(0.15f, 0.30f, 1.0f), float3(1.0f, 1.0f, 1.0f), facing);
    precise float3 color =
        lerp(base, float3(0.10f, 1.0f, 0.30f), input.motion * 0.85f);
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

static_assert(sizeof(Constants) == 208, "level_rigid::Constants must be 208 bytes");
static_assert(offsetof(Constants, vp) == 0, "vp must start at 0");
static_assert(offsetof(Constants, world) == 64, "world must start at 64");
static_assert(offsetof(Constants, previous) == 128, "previous must start at 128");
static_assert(offsetof(Constants, id) == 192, "id must start at 192");

// N6 deferred G-buffer variant (Worker K, first instrumentation only).
// Compile ONLY prepended with level_gbuffer::source (which provides
// EncodeNormal/PackPosition); never appended to level_rigid::source, which
// redeclares b0 LevelRigidConstants and the entry names. Behavior deltas
// vs the N6 default, all intentional: three MRTs (Target0 uint id, Target1
// neutral base/gloss, Target2 PackPosition of the view-space normal, the
// interpolated clip W as positive view depth, and neutral hemi/material),
// no motion tint, and one extra b0 tail (viewRotation[3], padded float4
// rows, xyz used). The caller passes view.lighting.view row-major; only
// the rotation rows are consumed (translation never applies to normals).
// The same rows also rotate HUD (hands) normals as an approximation.
// No dynamic material inputs exist in N6 streams, so Target1/Target2 carry
// explicit neutral calibration constants ONLY (base RGB 0.5, gloss 0,
// hemi 0.5, material 0). Real per-draw material data and a full HUD
// view/projection reconstruction chain are still missing (see the native
// pass notes); they must extend the stream, receipts and uploads together.
// Author: Muse Spark 1.3 (T3 Code).
inline constexpr char deferredSource[] = R"(
cbuffer LevelRigidConstants : register(b0)
{
    row_major float4x4 vp;
    row_major float4x4 world;
    row_major float4x4 previous;
    uint id;
    uint3 pad;
    float4 viewRotation[3];
};

struct VSInput
{
    float3 position : POSITION0;
    float3 normal : NORMAL0;
};

struct VSOutput
{
    float4 position : SV_Position;
    precise float3 viewNormal : TEXCOORD0;
    float viewDepth : TEXCOORD1; // ordinary clip W: non-precise keeps legacy clip math
};

precise float orderedDot3(float3 lhs, float3 rhs)
{
    precise float3 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumXYZ = sumXY + product.z;
    return sumXYZ;
}

precise float3 normalizedNormal(float3 value)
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

VSOutput VSDeferred(VSInput input)
{
    VSOutput output;
    precise float4 worldPosition = mul(float4(input.position, 1.0f), world);
    output.position = mul(worldPosition, vp);
    precise float3 worldNormal = float3(
        orderedDot3(input.normal, float3(world[0][0], world[1][0], world[2][0])),
        orderedDot3(input.normal, float3(world[0][1], world[1][1], world[2][1])),
        orderedDot3(input.normal, float3(world[0][2], world[1][2], world[2][2])));
    output.viewNormal = float3(
        orderedDot3(worldNormal, viewRotation[0].xyz),
        orderedDot3(worldNormal, viewRotation[1].xyz),
        orderedDot3(worldNormal, viewRotation[2].xyz));
    output.viewDepth = output.position.w;
    return output;
}

struct PSOutput
{
    uint id : SV_Target0;
    float4 albedoGloss : SV_Target1;
    float4 positionData : SV_Target2;
};

PSOutput PSDeferred(VSOutput input)
{
    precise float3 normal = normalizedNormal(input.viewNormal);
    PSOutput output;
    output.id = id;
    output.albedoGloss = float4(0.5f, 0.5f, 0.5f, 0.0f);
    output.positionData = PackPosition(normal, input.viewDepth, 0.5f, 0.0f);
    return output;
}
)";

struct DeferredConstants
{
    float vp[16];
    float world[16];
    float previous[16];
    std::uint32_t id;
    std::uint32_t pad[3];
    float viewRotation[3][4]{};
};

static_assert(sizeof(DeferredConstants) == 256, "level_rigid::DeferredConstants must be 256 bytes");
static_assert(offsetof(DeferredConstants, vp) == 0, "vp must start at 0");
static_assert(offsetof(DeferredConstants, world) == 64, "world must start at 64");
static_assert(offsetof(DeferredConstants, previous) == 128, "previous must start at 128");
static_assert(offsetof(DeferredConstants, id) == 192, "id must start at 192");
static_assert(offsetof(DeferredConstants, viewRotation) == 208, "viewRotation must start at 208");

} // namespace level_rigid
