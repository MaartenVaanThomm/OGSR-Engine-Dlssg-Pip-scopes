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

// N7 M1 deferred animated-model G-buffer variant (Worker C; N6 Worker K text
// kept below for history). Compile ONLY as level_gbuffer::source + "\n" +
// level_model_shader::source + "\n" + deferredSource (entries
// VSDeferred/PSDeferred, shader model 5.0, strictness + O3); never appended
// to level_rigid::source, which redeclares b0 LevelRigidConstants and the
// entry names. Deltas vs the N6 default, all intentional: three MRTs
// (Target0 uint id from b0, Target1 albedo/gloss, Target2 PackPosition of
// the mapped view-space normal, the interpolated clip W adjusted by height
// as positive view depth, and per-vertex hemi/material), no motion tint,
// one extra b0 tail (viewRotation[3], padded float4 rows, xyz used), per-draw
// model data in b2 LevelModelConstants (16 inline root DWORDs, VS+PS), and
// six pixel-only model textures t0..t5 with the s0 sampler (see
// level_model_shader::source). The caller passes view.lighting.view
// row-major; only the rotation rows are consumed (translation never applies
// to normals). The same rows also rotate HUD (hands) normals, while the b2
// modelTranslation (deferredView[12..14], zero on hands) shifts viewPos.
// Second vertex stream (slot 1, stride 32, per vertex): TEXCOORD0 float2 @0,
// TANGENT0 float3 @8, BINORMAL0 float3 @20; the caller appends the matching
// deferred-only IA elements. Byte-identical hardware coverage vs N6: clip,
// id and depth assignment math are untouched; Aref keeps coverage (no clip).
// Original N6 Worker K note: three MRTs carried neutral calibration
// constants ONLY (base RGB 0.5, gloss 0, hemi 0.5, material 0); real
// per-draw material data arrived with this N7 variant.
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
    // Deferred-only second stream (slot 1, stride 32): uv @0, tangent @8,
    // binormal @20. The caller appends these IA elements per vertex.
    float2 uv : TEXCOORD0;
    float3 tangent : TANGENT0;
    float3 binormal : BINORMAL0;
};

struct VSOutput
{
    float4 position : SV_Position;
    precise float3 viewNormal : TEXCOORD0;
    float viewDepth : TEXCOORD1; // ordinary clip W: non-precise keeps legacy clip math
    float2 uv : TEXCOORD2;
    float hemi : TEXCOORD3;
    float3 viewPos : TEXCOORD4;
    float3 viewTangent : TEXCOORD5;
    float3 viewBinormal : TEXCOORD6;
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
    // Tangent frame follows the normal path: world rotation, then view
    // rotation. Ordinary math only, so clip keeps its legacy precise chain.
    float3 worldTangent = float3(
        dot(input.tangent, float3(world[0][0], world[1][0], world[2][0])),
        dot(input.tangent, float3(world[0][1], world[1][1], world[2][1])),
        dot(input.tangent, float3(world[0][2], world[1][2], world[2][2])));
    float3 worldBinormal = float3(
        dot(input.binormal, float3(world[0][0], world[1][0], world[2][0])),
        dot(input.binormal, float3(world[0][1], world[1][1], world[2][1])),
        dot(input.binormal, float3(world[0][2], world[1][2], world[2][2])));
    output.viewTangent = float3(
        dot(worldTangent, viewRotation[0].xyz),
        dot(worldTangent, viewRotation[1].xyz),
        dot(worldTangent, viewRotation[2].xyz));
    output.viewBinormal = float3(
        dot(worldBinormal, viewRotation[0].xyz),
        dot(worldBinormal, viewRotation[1].xyz),
        dot(worldBinormal, viewRotation[2].xyz));
    output.viewPos = float3(
        dot(worldPosition.xyz, viewRotation[0].xyz),
        dot(worldPosition.xyz, viewRotation[1].xyz),
        dot(worldPosition.xyz, viewRotation[2].xyz)) + modelTranslation.xyz;
    output.hemi = ModelHemi(worldNormal, modelPositive.xyz, modelNegative.xyz);
    output.uv = input.uv;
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
    // Shared dry-calibration body lives in level_model_shader::source
    // (ModelShadePixel); this entry only forwards the interpolants so both
    // variants compile one body. b0 still provides the draw id.
    PSOutput output;
    output.id = id;
    ModelPsResult shaded = ModelShadePixel(
        input.uv, input.hemi, input.viewDepth, input.viewPos,
        input.viewTangent, input.viewBinormal, input.viewNormal,
        (float3x3)world, viewRotation); // Preview foliage by GPT-6.3 Astra (Codex)
    output.albedoGloss = shaded.albedoGloss;
    output.positionData = shaded.positionData;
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

inline constexpr char worldLensSource[] = R"(
// R4 3dss_base on a world mesh. Pass the global coverage parameters
// through the VS so the model root signature still denies GS root access.
cbuffer LensDraw : register(b0)
{
    row_major float4x4 vp;
    row_major float4x4 world;
    row_major float4x4 previous;
    uint id;
    uint hideMarked;
    float holeScale;
    uint reserved;
};
struct Vertex {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float2 coverage : TEXCOORD1;
};
Vertex VSWorldLens(float3 pos : POSITION, float2 uv : TEXCOORD0)
{
    Vertex v;
    precise float4 worldPos = mul(float4(pos, 1), world);
    v.pos = mul(worldPos, vp);
    v.uv = uv;
    v.coverage = float2(hideMarked, holeScale);
    return v;
}
[maxvertexcount(3)]
void GSWorldLens(triangle Vertex v[3], inout TriangleStream<Vertex> stream)
{
    bool marked = max(max(v[0].uv.x, v[1].uv.x), v[2].uv.x) > 1.5;
    if (marked && v[0].coverage.x > 0.5)
        return;
    float2 u = v[0].uv - 0.5;
    float2 a = v[1].uv - v[0].uv;
    float2 b = v[2].uv - v[0].uv;
    float det = a.x*b.y - a.y*b.x;
    float scale = v[0].coverage.y;
    bool expand = !marked && scale > 0 && abs(det) >= 1e-8;
    float4 center = 0;
    if (expand)
    {
        float w1 = -(u.x*b.y - u.y*b.x) / det;
        float w2 = -(-u.x*a.y + u.y*a.x) / det;
        center = (1 - w1 - w2)*v[0].pos + w1*v[1].pos + w2*v[2].pos;
    }
    [unroll] for (int i = 0; i < 3; ++i)
    {
        Vertex o = v[i];
        if (expand)
        {
            o.pos = center + scale*(o.pos - center);
            o.pos.z *= 0.5;
        }
        stream.Append(o);
    }
}
void PSWorldLens(Vertex v)
{
    if (v.coverage.y > 0 && v.uv.x <= 1.5)
        clip(0.48 - length(v.uv - 0.5));
}
)";

} // namespace level_rigid
