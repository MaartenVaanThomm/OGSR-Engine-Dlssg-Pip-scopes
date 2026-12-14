#pragma once

#include <cstddef>
#include <cstdint>

#include "level_view.h"

namespace level_surface
{

inline constexpr char source[] = R"(
cbuffer LevelConstants : register(b0)
{
    row_major float4x4 vp;
    uint visual;
    uint material;
    uint kind;
    float scale;
    float alphaRef;
    uint lit;
#ifdef LEVEL_SURFACE_DEFERRED
    float materialValue;
    float pad;
#else
    float2 pad;
#endif
    float3 sky;
    float fogNear;
    float3 fog;
    float fogFar;
    float3 sun;
    float padSun;
    float3 direction;
    float padDirection;
    float3 ambient;
    float padAmbient;
#ifdef LEVEL_SURFACE_DEFERRED
    row_major float4x4 view;
#endif
};

Texture2D baseTexture : register(t0);
Texture2D maskTexture : register(t1);
Texture2D detailRTexture : register(t2);
Texture2D detailGTexture : register(t3);
Texture2D detailBTexture : register(t4);
Texture2D detailATexture : register(t5);
SamplerState smp_base : register(s0);

struct VSInput
{
    float3 position : POSITION0;
    float4 normal : NORMAL0;
    float4 tangent : TANGENT0;
    float4 binormal : BINORMAL0;
    int2 texcoord : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD1;
    float3 normal : TEXCOORD2;
    // Carry actual clip W explicitly because SV_Position does not guarantee
    // the same value through its system-semantic handling in every path.
    float viewDepth : TEXCOORD3;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    output.position = mul(float4(input.position, 1.0f), vp);
    output.texcoord =
        (float2(input.texcoord) + float2(input.tangent.w, input.binormal.w)) / 1024.0f;
    precise float3 objectNormal = 2.0f * input.normal.bgr - 1.0f;
    output.normal = objectNormal;
    output.viewDepth = output.position.w;
    return output;
}

float orderedDot3(float3 lhs, float3 rhs)
{
    precise float3 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumXYZ = sumXY + product.z;
    return sumXYZ;
}

struct VSTreeInput
{
    float3 position : POSITION0;
    float4 normal : NORMAL0;
    int4 texcoord : TEXCOORD0;
    float4 instance0 : TEXCOORD1;
    float4 instance1 : TEXCOORD2;
    float4 instance2 : TEXCOORD3;
    float4 instance3 : TEXCOORD4;
};

VSOutput VSTree(VSTreeInput input)
{
    VSOutput output;
    precise float4 position = float4(input.position, 1.0f);
    precise float3 instancePosition = float3(
        dot(input.instance0, position),
        dot(input.instance1, position),
        dot(input.instance2, position));
    precise float2 texcoord = float2(input.texcoord.xy) * input.instance3.xy;
    precise float3 objectNormal = 2.0f * input.normal.bgr - 1.0f;
    output.position = mul(float4(instancePosition, 1.0f), vp);
    output.texcoord = texcoord;
    output.normal = float3(
        orderedDot3(input.instance0.xyz, objectNormal),
        orderedDot3(input.instance1.xyz, objectNormal),
        orderedDot3(input.instance2.xyz, objectNormal));
    output.viewDepth = output.position.w;
    return output;
}

#ifdef LEVEL_SURFACE_DEFERRED
// First-instrumentation provisional G-buffer pack inputs. Neither the
// 32-byte static vertex layout nor the tree vertex + 16-float instance
// rows in this file carry a hemisphere channel: R4 static hemi comes from
// the lightmap s_hemi textures (not in the level catalog) and R4 object
// hemi (o_hemi/o_sun from renderable ROS smoothing) is not in View/Draw,
// so no sourced hemi exists in the inputs available here. Gloss has no
// sourced channel either (no specular map in the surface bindings), so hemi
// and gloss stay provisional: hemi 1.0 is the fully open hemisphere and
// gloss 0.0 is matte code 0. Material is sourced, not provisional: b0
// materialValue at byte 88 carries View.staticMaterial[draw.ordinal], one
// float per static/tree draw validated at enqueue (finite in [0, 4/3]) and
// fail-closed per bind. Revisit hemi/gloss when a sourced channel lands in
// View/Draw.
static const float kProvisionalHemi = 1.0f;
static const float kProvisionalGloss = 0.0f;
#endif

// Shared real-texture albedo: base sample, terrain detail blend (kind 2)
// and cutout clip (kind 3) with the exact N4 math. Kind 0 emits the magenta
// diagnostic in the forward path; the deferred path keeps the real base
// sample instead so no diagnostic tint is baked into the G-buffer albedo.
float4 SurfaceAlbedo(float2 texcoord)
{
    float4 base = baseTexture.Sample(smp_base, texcoord);
    precise float4 color = base;
    if (kind == 0u)
    {
#ifdef LEVEL_SURFACE_DEFERRED
        color = base;
#else
        color = float4(1.0f, 0.0f, 1.0f, 1.0f);
#endif
    }
    else if (kind == 2u)
    {
        float4 weights = maskTexture.Sample(smp_base, texcoord);
        precise float weight = weights.r + weights.g + weights.b + weights.a;
        precise float2 detailUv = texcoord * scale;
        float4 detailR = detailRTexture.Sample(smp_base, detailUv);
        float4 detailG = detailGTexture.Sample(smp_base, detailUv);
        float4 detailB = detailBTexture.Sample(smp_base, detailUv);
        float4 detailA = detailATexture.Sample(smp_base, detailUv);
        if (weight > 0.0f)
        {
            precise float4 detail = detailR * weights.r;
            detail += detailG * weights.g;
            detail += detailB * weights.b;
            detail += detailA * weights.a;
            precise float3 terrainColor = 2.0f * base.rgb * (detail.rgb / weight);
            color.rgb = terrainColor;
            color.a = base.a;
        }
    }
    else if (kind == 3u)
    {
        clip(base.a - alphaRef);
    }
    return color;
}

#ifdef LEVEL_SURFACE_DEFERRED
struct PSOutput
{
    uint id : SV_Target0;
    float4 albedoGloss : SV_Target1;
    float4 positionData : SV_Target2;
};
#else
struct PSOutput
{
    uint id : SV_Target0;
    precise float4 color : SV_Target1;
};
#endif

float3 normalized(float3 value)
{
    precise float lengthSquared = orderedDot3(value, value);
    precise float3 result = float3(0.0f, 1.0f, 0.0f);
    [branch] if (lengthSquared > 0.000000000001f)
    {
        precise float inverseLength = rsqrt(lengthSquared);
        result = value * inverseLength;
    }
    return result;
}

PSOutput PSMain(VSOutput input)
{
#ifdef LEVEL_SURFACE_DEFERRED
    // Geometry G-buffer writer: no baked N4 lighting and no diagnostic
    // tint. Static draws are already world-space (positions go straight
    // into vp, tree normals are rotated by the instance world rows), so
    // the row-vector view rotation yields the view-space normal the
    // level_gbuffer packer expects. PackPosition comes from the prepended
    // level_gbuffer::source, never duplicated here.
    float4 albedo = SurfaceAlbedo(input.texcoord);
    precise float3 worldNormal = normalized(input.normal);
    precise float3 viewNormal = normalized(mul(worldNormal, (float3x3)view));
    PSOutput output;
    output.id = visual + 1u;
    output.albedoGloss = float4(albedo.rgb, kProvisionalGloss);
    output.positionData =
        PackPosition(viewNormal, input.viewDepth, kProvisionalHemi, materialValue);
    return output;
#else
    precise float4 color = SurfaceAlbedo(input.texcoord);

    if (lit != 0u && kind != 0u)
    {
        precise float3 normal = normalized(input.normal);
        precise float3 lightDirection = -normalized(direction);
        precise float3 irradiance =
            saturate(0.35f + 2.0f * ambient +
            sky * (0.2f + 0.2f * saturate(normal.y)) +
            sun * saturate(orderedDot3(normal, lightDirection)));
        precise float fogFactor =
            saturate((input.viewDepth - fogNear) / (fogFar - fogNear));
        precise float3 litColor = color.rgb * irradiance;
        color.rgb = lerp(litColor, fog, fogFactor);
    }

    PSOutput output;
    output.id = visual + 1u;
    output.color = float4(color.rgb, 1.0f);
    return output;
#endif
}

struct VSSkyOutput
{
    float4 position : SV_Position;
    float2 ndc : TEXCOORD0;
};

VSSkyOutput VSSky(uint vertexId : SV_VertexID)
{
    float2 ndc;
    if (vertexId == 0u)
        ndc = float2(-1.0f, -1.0f);
    else if (vertexId == 1u)
        ndc = float2(3.0f, -1.0f);
    else
        ndc = float2(-1.0f, 3.0f);

    VSSkyOutput output;
    output.position = float4(ndc, 0.0f, 1.0f);
    output.ndc = ndc;
    return output;
}

#ifdef LEVEL_SURFACE_DEFERRED
// Deferred sky target: scene colour only, no ID. Distinct from the legacy
// id + colour sky PSO.
struct PSSkyOutput
{
    float4 scene : SV_Target0;
};
#endif

#ifdef LEVEL_SURFACE_DEFERRED
PSSkyOutput
#else
PSOutput
#endif
PSSky(VSSkyOutput input)
{
    precise float3 column0 =
        float3(vp[0][0], vp[1][0], vp[2][0]);
    precise float3 column1 =
        float3(vp[0][1], vp[1][1], vp[2][1]);
    precise float3 column3 =
        float3(vp[0][3], vp[1][3], vp[2][3]);
    precise float3 x =
        column0 - input.ndc.x * column3;
    precise float3 y =
        column1 - input.ndc.y * column3;
    precise float3 ray = normalized(cross(x, y));
    if (orderedDot3(ray, column3) < 0.0f)
        ray = -ray;
    precise float3 lightDirection = -normalized(direction);
    precise float gradientFactor =
        saturate(0.20f + 1.6f * ray.y);
    precise float3 gradient = lerp(fog, 2.0f * sky, gradientFactor);
    precise float cosine =
        saturate(orderedDot3(ray, lightDirection));
    precise float3 color = gradient + sun *
        (0.25f * pow(cosine, 128.0f) +
        smoothstep(0.99992f, 0.99997f, cosine));

#ifdef LEVEL_SURFACE_DEFERRED
    // Provisional sky: the previous N4 gradient model only, kept in
    // scene-linear without the final saturation so values above 1 survive
    // into the Scene plane. No R4 cubemap/raymarch parity is claimed here.
    PSSkyOutput output;
    output.scene = float4(color, 1.0f);
    return output;
#else
    color = saturate(color);

    PSOutput output;
    output.id = 0u;
    output.color = float4(color, 1.0f);
    return output;
#endif
}
)";

struct alignas(16) Constants
{
    float viewProjection[16];
    std::uint32_t visual;
    std::uint32_t material;
    std::uint32_t kind;
    float scale;
    float alphaRef;
    std::uint32_t lit;
    float pad[2];
    level_view::Atmosphere atmosphere;
};

static_assert(sizeof(Constants) == 176);
static_assert(offsetof(Constants, viewProjection) == 0);
static_assert(offsetof(Constants, alphaRef) == 80);
static_assert(offsetof(Constants, lit) == 84);
static_assert(offsetof(Constants, atmosphere) == 96);

// Deferred G-buffer b0 mirror (LEVEL_SURFACE_DEFERRED only): the exact 176
// forward bytes above plus the row-major lighting view matrix at byte 176
// (240 bytes total), bit-copied from view.lighting.view with the standard
// headers only, except pad[0] at byte 88 which carries the sourced material
// float (View.staticMaterial[draw.ordinal]) as materialValue; pad[1] stays
// padding. The caller requires a lit view with an active validated
// level_lighting stream; Constants above stays the forward-mode struct and
// is untouched.
struct alignas(16) DeferredConstants
{
    float viewProjection[16];
    std::uint32_t visual;
    std::uint32_t material;
    std::uint32_t kind;
    float scale;
    float alphaRef;
    std::uint32_t lit;
    float materialValue;
    float pad;
    level_view::Atmosphere atmosphere;
    float view[16];
};

static_assert(sizeof(DeferredConstants) == 240);
static_assert(offsetof(DeferredConstants, viewProjection) == 0);
static_assert(offsetof(DeferredConstants, materialValue) == 88);
static_assert(offsetof(DeferredConstants, atmosphere) == 96);
static_assert(offsetof(DeferredConstants, view) == 176);

} // namespace level_surface
