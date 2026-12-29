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
// B's level_skin.h (frozen N6 M2 interface, included unconditionally).
// No HLSL leaks outside the source string: the C++ side is plain
// standard-layout data. HLSL note: every cbuffer member shares one global
// scope, and b0 already declares previous (identical to rigid), so the
// second b1 array is previousPalette to keep the shared source compilable;
// the C++ Palettes members stay current/previous per the frozen contract.
// deferredSource is the separate G-buffer variant (same rules as the rigid
// one); DeferredConstants extend b0 to 256 bytes, b1 is unchanged.

#include "level_skin.h"
#include "level_gbuffer_shader.h"
#include "level_model_shader.h"
#include "level_model_pn_shader.h"
#include "level_pip_eyecup_shader.h"
#include "level_r4_aces_shader.h" // join

#include <cstddef>
#include <cstdint>
#include <string>

namespace level_skin
{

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

// N7 M1 deferred animated-model G-buffer variant (Worker C; N6 Worker K text
// kept below for history). Compile ONLY as level_gbuffer::source + "\n" +
// level_model_shader::source + "\n" + deferredSource (entries
// VSDeferred/PSDeferred, shader model 5.0, strictness + O3); never appended
// to level_skin::source, which redeclares b0 LevelSkinConstants and the
// entry names. Deltas vs the N6 default, all intentional: three MRTs
// (Target0 uint id from b0, Target1 albedo/gloss, Target2 PackPosition of
// the mapped view-space normal, the interpolated clip W adjusted by height
// as positive view depth, and per-vertex hemi/material), no motion tint and
// no skinned-previous/motion computation (previous matrices and both
// palettes are still uploaded byte-identically), one extra b0 tail
// (viewRotation[3], padded float4 rows, xyz used), per-draw model data in b2
// LevelModelConstants (16 inline root DWORDs, VS+PS), and six pixel-only
// model textures t0..t5 with the s0 sampler (see level_model_shader::source).
// The caller passes view.lighting.view row-major; only the rotation rows
// are consumed (translation never applies to normals). The same rows also
// rotate HUD (hands) normals, while the b2 modelTranslation
// (deferredView[12..14], zero on hands) shifts viewPos. Second vertex stream
// (slot 1, stride 32, per vertex): TEXCOORD0 float2 @0, TANGENT0 float3 @8,
// BINORMAL0 float3 @20; the caller appends the matching deferred-only IA
// elements. Byte-identical hardware coverage vs N6: clip, skin precision,
// worldPosition, VP assignment, id and depth assignment math are untouched;
// Aref keeps coverage (no clip). Tangent/binormal rotate like the normal:
// skin palette with w=0 and the same weights, then world, then view.
// Original N6 Worker K note: three MRTs carried neutral calibration
// constants ONLY (base RGB 0.5, gloss 0, hemi 0.5, material 0); real
// per-draw material data arrived with this N7 variant.
// Author: Muse Spark 1.3 (T3 Code).
inline constexpr char deferredHead[] = R"(
cbuffer LevelSkinConstants : register(b0)
{
    row_major float4x4 vp;
    row_major float4x4 world;
    row_major float4x4 previous;
    uint id;
#ifdef HUD_PN_VELOCITY
    float2 hudJitter; // raster jitter in current HUD clips, NDC
    uint pad;
#else
    uint3 pad;
#endif
    float4 viewRotation[3];
    float4 pip_eyecup_c;
    float4 pip_eyecup_a;
    float4 pip_eyecup_s;
    float4 pip_eyecup_t;
    float4 pip_eyecup_b;
    float4 pip_eyecup_d;
    float4 pip_eyecup_c_old;
    float4 pip_eyecup_a_old;
#ifdef HUD_PN_VELOCITY
    row_major float4x4 prevHudVp;
#endif
};

cbuffer LevelSkinPalettes : register(b1)
{
    float4 current[384];
    float4 previousPalette[384];
};

)";
inline constexpr char deferredBody[] = R"(
struct VSInput
{
    float3 position : POSITION0;
    float3 normal : NORMAL0;
    uint4 joints : BLENDINDICES0;
    float4 weights : BLENDWEIGHT0;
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
#ifdef HUD_PN_VELOCITY
    float4 curClip : TEXCOORD7;
    float4 prevClip : TEXCOORD8;
#endif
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

VSOutput VSDeferred(VSInput input)
{
    VSOutput output;
    precise float4 pin = float4(input.position, 1.0f);
    precise float4 nin = float4(input.normal, 0.0f);
    precise float4 tin = float4(input.tangent, 0.0f);
    precise float4 bin = float4(input.binormal, 0.0f);
    precise float3 skinned = float3(0.0f, 0.0f, 0.0f);
    precise float3 skinnedNormal = float3(0.0f, 0.0f, 0.0f);
    precise float3 skinnedTangent = float3(0.0f, 0.0f, 0.0f);
    precise float3 skinnedBinormal = float3(0.0f, 0.0f, 0.0f);
#ifdef HUD_PN_VELOCITY
    precise float3 skinnedPrevious = float3(0.0f, 0.0f, 0.0f);
#endif
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        uint bone = input.joints[k];
        float weight = input.weights[k];
        uint base = bone * 3;
        skinned += weight * float3(
            orderedDot4(pin, current[base]),
            orderedDot4(pin, current[base + 1]),
            orderedDot4(pin, current[base + 2]));
#ifdef HUD_PN_VELOCITY
        skinnedPrevious += weight * float3(
            orderedDot4(pin, previousPalette[base]),
            orderedDot4(pin, previousPalette[base + 1]),
            orderedDot4(pin, previousPalette[base + 2]));
#endif
        skinnedNormal += weight * float3(
            orderedDot4(nin, current[base]),
            orderedDot4(nin, current[base + 1]),
            orderedDot4(nin, current[base + 2]));
        skinnedTangent += weight * float3(
            orderedDot4(tin, current[base]),
            orderedDot4(tin, current[base + 1]),
            orderedDot4(tin, current[base + 2]));
        skinnedBinormal += weight * float3(
            orderedDot4(bin, current[base]),
            orderedDot4(bin, current[base + 1]),
            orderedDot4(bin, current[base + 2]));
    }
    precise float4 worldPosition = mul(float4(skinned, 1.0f), world);
    output.position = mul(worldPosition, vp);
    precise float3 worldNormal = float3(
        orderedDot3(skinnedNormal, float3(world[0][0], world[1][0], world[2][0])),
        orderedDot3(skinnedNormal, float3(world[0][1], world[1][1], world[2][1])),
        orderedDot3(skinnedNormal, float3(world[0][2], world[1][2], world[2][2])));
    output.viewNormal = float3(
        orderedDot3(worldNormal, viewRotation[0].xyz),
        orderedDot3(worldNormal, viewRotation[1].xyz),
        orderedDot3(worldNormal, viewRotation[2].xyz));
    // Tangent frame skinned like the normal (palette, w=0, same weights),
    // then world, then view. Ordinary math only; clip keeps its legacy
    // precise chain.
    float3 worldTangent = float3(
        dot(skinnedTangent, float3(world[0][0], world[1][0], world[2][0])),
        dot(skinnedTangent, float3(world[0][1], world[1][1], world[2][1])),
        dot(skinnedTangent, float3(world[0][2], world[1][2], world[2][2])));
    float3 worldBinormal = float3(
        dot(skinnedBinormal, float3(world[0][0], world[1][0], world[2][0])),
        dot(skinnedBinormal, float3(world[0][1], world[1][1], world[2][1])),
        dot(skinnedBinormal, float3(world[0][2], world[1][2], world[2][2])));
    // 3D eyecup / scope body growth, as R4 deffer_model_hud_*.vs.
    [branch] if (pip_eyecup_active())
    {
        float3 grown, q, n;
        float scale, scaleH, scaleQ;
        pip_eyecup_eval(worldPosition.xyz, pip_eyecup_c, pip_eyecup_a, grown, scale, scaleH, scaleQ, q, n);
        worldPosition.xyz = grown;
        output.position = mul(worldPosition, vp);
        worldNormal = pip_eyecup_normal(worldNormal, scale, scaleH, scaleQ, q, n);
        worldTangent = pip_eyecup_tangent(worldTangent, scale, scaleH, scaleQ, q, n);
        worldBinormal = pip_eyecup_tangent(worldBinormal, scale, scaleH, scaleQ, q, n);
        output.viewNormal = float3(
            orderedDot3(worldNormal, viewRotation[0].xyz),
            orderedDot3(worldNormal, viewRotation[1].xyz),
            orderedDot3(worldNormal, viewRotation[2].xyz));
    }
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
    // model_distort.vs uses the skinned local position for fog. These
    // passes need no tangent frame, so keep the shared VS/DS signature.
    if (modelMode == 16u || modelMode == 17u)
    {
        output.viewTangent.x = 1.0f - abs(dot(ModelSafeNormal(output.viewPos), ModelSafeNormal(output.viewNormal)));
        output.viewTangent.y = saturate(dot(float4(skinned, 1.0f), modelPositive));
    }
    output.uv = input.uv;
    output.viewDepth = output.position.w;
#ifdef HUD_PN_VELOCITY
    output.curClip = output.position;
    precise float4 previousPosition = mul(float4(skinnedPrevious, 1.0f), previous);
    [branch] if (pip_eyecup_active())
    {
        float3 grown, q, n;
        float scale, scaleH, scaleQ;
        pip_eyecup_eval(previousPosition.xyz, pip_eyecup_c_old, pip_eyecup_a_old, grown, scale, scaleH, scaleQ, q, n);
        previousPosition.xyz = grown;
    }
    output.prevClip = mul(previousPosition, prevHudVp);
#endif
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
    // R4 binds position then colour during mapHUD. Native binds ID,
    // colour then position. Neither particle pass writes ID or depth.
    [branch] if (modelMode == 16u || modelMode == 17u)
    {
        float4 value = input.viewTangent.x * modelTex0.Sample(modelSampler, input.uv);
        float fog = input.viewTangent.y;
        if (modelMode == 16u)
            clip(value.a - (0.01f / 255.0f));
        value.a *= fog * fog;
        if (modelMode == 16u)
            value.a *= 1.0f - modelNegative.y;
        output.positionData = modelMode == 17u ? value.aaaa : value;
        output.albedoGloss = float4(0, 0, modelNegative.x, 1); // particle_hard additional
        return output;
    }
    ModelPsResult shaded = ModelShadePixel(
        input.uv, input.hemi, input.viewDepth, input.viewPos,
        input.viewTangent, input.viewBinormal, input.viewNormal,
        (float3x3)world, viewRotation); // Preview foliage by GPT-6.3 Astra (Codex)
    output.albedoGloss = shaded.albedoGloss;
    output.positionData = shaded.positionData;
    return output;
}

#ifdef HUD_PN_VELOCITY
float2 PSPnVelocity(VSOutput input) : SV_Target0
{
    if (abs(input.curClip.w) < 1e-8f || abs(input.prevClip.w) < 1e-8f ||
        input.curClip.z / input.curClip.w >= 0.99999f)
        return float2(0.0f, 0.0f);
    return input.curClip.xy / input.curClip.w - hudJitter - input.prevClip.xy / input.prevClip.w;
}
#endif
)";
inline constexpr auto deferredJoined =
    level_r4_aces_shader::join(deferredHead, level_pip_eyecup::source, deferredBody);
inline constexpr auto& deferredSource = deferredJoined.text;

struct DeferredConstants
{
    float vp[16];
    float world[16];
    float previous[16];
    std::uint32_t id;
    std::uint32_t pad[3];
    float viewRotation[3][4]{};
    float eyecup[8][4]{}; // c, a, s, t, b, d, c_old, a_old in HUD world space
};

static_assert(sizeof(DeferredConstants) == 384, "level_skin::DeferredConstants must be 384 bytes");
static_assert(offsetof(DeferredConstants, vp) == 0, "vp must start at 0");
static_assert(offsetof(DeferredConstants, world) == 64, "world must start at 64");
static_assert(offsetof(DeferredConstants, previous) == 128, "previous must start at 128");
static_assert(offsetof(DeferredConstants, id) == 192, "id must start at 192");
static_assert(offsetof(DeferredConstants, viewRotation) == 208, "viewRotation must start at 208");

struct PnVelocityConstants
{
    DeferredConstants draw;
    float previousVp[16];
};
static_assert(offsetof(PnVelocityConstants, previousVp) == 384);
static_assert(sizeof(PnVelocityConstants) == 448);

// Compile the same geometry stages as the deferred pass, with motion clips.
inline std::string pnVelocitySource()
{
    std::string shader = "#define HUD_PN_VELOCITY 1\n";
    shader += level_gbuffer::source;
    shader += level_model_shader::source;
    shader += deferredSource;
    shader += level_model_pn::source;
    return shader;
}

} // namespace level_skin
