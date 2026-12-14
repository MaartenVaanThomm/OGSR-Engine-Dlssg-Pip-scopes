#pragma once

// N7 M1 deferred-lighting candidate diagnostic (C). Header-only C++20,
// C++ standard library only plus the quoted sibling headers below: no
// D3D/DXGI/Vulkan/engine types appear here. A prepends
// std::string(level_gbuffer::source) + "\n" + level_deferred::source before
// compiling, so this HLSL must NOT redefine the packing helpers.
//
// What this is: the first unshadowed candidate-light diagnostic. Caller
// invokes on an active validated level_lighting::Stream, independent per
// retired frame slot AND view. Keeps all earlier modes byte-identical. No
// HDR display, no R4 rendered input, no arbitrary exposure/colour clamp
// before the SDR display map; scene output is linear Rec.709/D65 (the
// stream's scene pre-exposure is 1 for M1).
//
// R4 meaning checked against Game/Resources_SoC_1.0006/gamedata/shaders/r3
// (accum_omni_unshadowed, accum_base/spot, combine_1, lmodel, hmodel,
// common_brdf, pbr_brdf, srgb, common_functions gbuffer/fog blocks) and the
// CPU R4 source (level_lighting_bridge, r4_rendertarget_accum_*,
// r4_rendertarget_phase_combine, r2_types u_diffuse2s, light.cpp face
// export). No R4 text or private assets are copied here; the HLSL below is
// an original diagnostic simplification with the exact math documented.
//
// Input meaning honoured:
// - t1 albedoGloss: RGB is the R4 s_diffuse base colour C (gamma-space),
//   A is gloss. Resolve linearizes RGB with R4's cheap curve pow(c, 2.2);
//   gloss/roughness/metalness/rain/foliage paths are NOT evaluated (gap).
// - t2 positionData: xy oct-encoded unit view normal, z positive view depth,
//   w hemi/material word (bit 30 set, hemi code = trunc(saturate(h)*255.9)
//   in bits 13..20 reading back as code/254.8 so 255 decodes to ~1.0008,
//   material code in bits 21..25/31 reading back as code/31*1.3333). Decoded
//   via the prepended level_gbuffer helpers, which mirror the CPU packing.
// - Light colours are already LOD-adjusted by the producer (colour = R4
//   Ldynamic_color.rgb, specular = u_diffuse2s of that); nothing here
//   rescales or clamps them.
// - Hemisphere: R4 hmodel samples dual environment cubemaps lerped by
//   env_color.w, adds L_ambient, scales by hemi and the world-normal term.
//   Cubemaps/AO/rain are not in the stream, so resolve uses the documented
//   approximation hemiLight = lerp(ambient, environment.rgb, env.w) * hemi
//   * (0.5 + 0.5 * worldN.y), all linearised with pow(c, 2.2) like R4's own
//   SRGBToLinear of those terms. Remaining R4 gap: cubemap ambient/specular,
//   GTAO/SSDO, rain darkening, flora SSS.
// - Fog: R4 combine_1 lerps post-gamma with fog_color using
//   saturate(dist * fog_params.w + fog_params.x). Here fog uses the explicit
//   endpoints fogNear/fogFar (b0 final row, set by the caller after
//   constants(); real fogDensity is dimensionless ~0.9, so saturate(dist *
//   fogDensity) would erase the scene past ~1.1 m): fogF = saturate((dist -
//   fogNear) / (fogFar - fogNear)), and zero fog when both endpoints are
//   zero (standalone synthetic only). The lerp happens pre-display in
//   linear with linearised fog colour; both differences to R4 are
//   documented gaps, not parity.
// - Sun: unshadowed plight_infinity N.L core only; cascades/shadow/lightmap
//   absent (gap). sunDirection is view-space light-travel direction, so the
//   vector to the sun is -sunDirection.xyz (unit when active).
// - Specular: accumulated only for frontfacing pixels (nDotL > 0, so
//   backfaces and grazing hits contribute none); the half-vector divide is
//   floored (H /= max(length(H), 1e-6)) so an exactly opposed H yields 0,
//   never NaN. The accumulated spec scalar is modulated by the real gloss
//   channel in resolve (t1 is not bound in the accum pass).
// - Local: R4 q-linear attenuation att = SRGBToLinear(saturate(1 - rsqr *
//   invRange2)) with the rsqr floor (atteps) 0.1, so zero distance yields 0
//   contribution, never NaN; attenuation keeps max(rsqr, 0.1). The light
//   direction itself is normalize(-L2P) on the TRUE distance (guarded: a
//   near-zero offset contributes nothing, never NaN), so the cone gate and
//   both local dots below use the true direction even at close range.
//   Measured R4 foliage rule: material within 0.05 of 0.15 shades local
//   lights with the light-facing normal, other materials with the geometry
//   normal; sun and resolve always use the geometry normal. Remaining R4
//   gap: flora SSS, gloss/roughness/metalness response. Spot cone is
//   geometry-clipped in R4, hence the hard shader cut
//   dot(light2point, axis) >= cosHalf here (no smooth R4 equivalent in the
//   unshadowed path). OmniFace faces share one light each with overlapping
//   cones (cone = pi/2 + 0.5), so exactly one face shades a pixel via the
//   deterministic dominant-axis gate below.
// - OmniFace axis convention: the engine exports the six faces with world
//   axes +X,-X,+Y,-Y,+Z,-Z (light.cpp cmDir table) and the stream stores
//   each face direction in VIEW space (Device.mView.transform_dir +
//   normalize). transform_dir is the row-vector product view = world * M,
//   so world is recovered by dotting d with each view ROW (orthonormal
//   transpose: mul(d, transpose((float3x3)view))). The gate compares the
//   dominant world axis of the pixel offset against that of the face
//   direction with the fixed tie priority X > Y > Z, so every boundary
//   pixel has exactly one winner and no seam double-counts.
// - Display: provisional SDR map pow(saturate(c), 1/2.2) (R4's cheap
//   LinearTosRGB), no tonemap/exposure; kept in the separate SDRDisplayMap
//   function.
//
// Author: Muse Spark 1.3 (T3 Code harness).
// AI-Model: muse-spark-1.3

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "level_lighting.h"
#include "level_gbuffer_shader.h"

namespace level_deferred {

// b0 mirror: 256 bytes, 16-byte aligned. The final row carries the fog
// endpoints (set explicitly by the D3D12 caller after constants()).
struct alignas(16) Constants {
    float view[16]{};
    float projection[16]{};
    float ambient[4]{};
    float environment[4]{};
    float sunColor[4]{};
    float sunDirection[4]{};
    float fog[4]{};
    float rain = 0.0f;
    float wetness = 0.0f;
    float fogDensity = 0.0f;
    uint32_t sunActive = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t count = 0;
    uint32_t pad = 0;
    float fogNear = 0.0f;
    float fogFar = 0.0f;
    float padFog0 = 0.0f;
    float padFog1 = 0.0f;
};

static_assert(sizeof(Constants) == 256, "level_deferred::Constants must be 256 bytes");
static_assert(alignof(Constants) == 16, "level_deferred::Constants must align as 16");
static_assert(offsetof(Constants, view) == 0, "Constants::view offset");
static_assert(offsetof(Constants, projection) == 64, "Constants::projection offset");
static_assert(offsetof(Constants, ambient) == 128, "Constants::ambient offset");
static_assert(offsetof(Constants, environment) == 144, "Constants::environment offset");
static_assert(offsetof(Constants, sunColor) == 160, "Constants::sunColor offset");
static_assert(offsetof(Constants, sunDirection) == 176, "Constants::sunDirection offset");
static_assert(offsetof(Constants, fog) == 192, "Constants::fog offset");
static_assert(offsetof(Constants, rain) == 208, "Constants::rain offset");
static_assert(offsetof(Constants, sunActive) == 220, "Constants::sunActive offset");
static_assert(offsetof(Constants, width) == 224, "Constants::width offset");
static_assert(offsetof(Constants, fogNear) == 240, "Constants::fogNear offset");

// Bit-copies the stream words into the b0 mirror. No validation, no
// clamping; the caller validates the stream first. Never throws.
inline Constants constants(const level_lighting::Stream& stream, uint32_t width,
                           uint32_t height) noexcept {
    Constants c{};
    std::memcpy(c.view, stream.view, sizeof(c.view));
    std::memcpy(c.projection, stream.projection, sizeof(c.projection));
    std::memcpy(c.ambient, stream.ambient, sizeof(c.ambient));
    std::memcpy(c.environment, stream.environment, sizeof(c.environment));
    std::memcpy(c.sunColor, stream.sunColor, sizeof(c.sunColor));
    std::memcpy(c.sunDirection, stream.sunDirection, sizeof(c.sunDirection));
    std::memcpy(c.fog, stream.fog, sizeof(c.fog));
    c.rain = stream.rain;
    c.wetness = stream.wetness;
    c.fogDensity = stream.fogDensity;
    c.sunActive = stream.sunActive;
    c.width = width;
    c.height = height;
    c.count = static_cast<uint32_t>(stream.lights.size());
    c.pad = 0;
    // Fog endpoints stay zero here; the D3D12 caller sets fogNear/fogFar
    // explicitly after constants() (coordinated separately). Both zero means
    // zero fog for standalone synthetic use.
    c.fogNear = 0.0f;
    c.fogFar = 0.0f;
    c.padFog0 = 0.0f;
    c.padFog1 = 0.0f;
    return c;
}

// Standalone SM5 HLSL (no entry-point helpers from level_gbuffer are
// redefined here; A prepends level_gbuffer::source first for DecodeNormal /
// DecodeSurface). Integer Load only, no samplers. b0 DeferredConstants
// names mirror Constants exactly with row_major matrices; b1
// lightWords is a raw 65536-byte view (1024 64-byte rows in exact
// level_lighting::Light field order) bound at t5. A cbuffer struct array
// here (LightRow lights[1024] or float4 lightWords[4096] at b1) makes FXC
// expand a per-row ieq/movc select ladder over all 1024 rows per loop
// iteration (11670 slots, 265 temps, CB1[4096] immediateIndexed, ~1.1 s
// per frame for 70 lights) and even the flat float4 form slow-compiles
// (>65 s). Raw-buffer loads with a loop-varying byte address stay truly
// dynamic (ld_raw) and compile fast. kind/shadow ride as raw uints; the
// C++ upload is an unchanged bit copy of the Light rows.
inline constexpr char source[] = R"(
cbuffer DeferredConstants : register(b0)
{
    row_major float4x4 view;
    row_major float4x4 projection;
    float4 ambient;
    float4 environment;
    float4 sunColor;
    float4 sunDirection;
    float4 fog;
    float rain;
    float wetness;
    float fogDensity;
    uint sunActive;
    uint width;
    uint height;
    uint count;
    uint pad;
    float fogNear;
    float fogFar;
    float padFog0;
    float padFog1;
};

// Byte offsets per 64-byte row (match level_lighting::Light exactly):
// pos xyz @0, invRange2 @12, dir xyz @16, cosHalf @28, color rgb @32,
// specular @44, kind @48, shadow @52, range @56, lod @60.
ByteAddressBuffer lightWords : register(t5);

Texture2D<uint> gObjectId : register(t0);
Texture2D<float4> gAlbedoGloss : register(t1);
Texture2D<float4> gPositionData : register(t2);
Texture2D<float4> gAccumulated : register(t3);
Texture2D<float4> gScene : register(t4);

// R4 cheap sRGB curves (srgb.h uses pow(c, 2.2) and pow(c, 1/2.2)).
float3 N7Linearize(float3 c)
{
    return pow(max(c, 0.0f), 2.2f);
}

float3 N7ToSdr(float3 c)
{
    return pow(saturate(c), 0.45454545f);
}

// Row-vector view convention (Device.mView): view = world * M, so each
// world component dots d with one view ROW (orthonormal transpose).
float3 N7ToWorld(float3 d)
{
    return mul(d, transpose((float3x3)view));
}

// Deterministic face id 0..5 (axis * 2 + negative-side bit) with the fixed
// tie priority X > Y > Z, shared by face directions and pixel offsets.
int N7FaceId(float3 w)
{
    float ax = abs(w.x);
    float ay = abs(w.y);
    float az = abs(w.z);
    int axis = 0;
    if (ay > ax && ay >= az)
    {
        axis = 1;
    }
    else if (az > ax && az > ay)
    {
        axis = 2;
    }
    float c = (axis == 0) ? w.x : ((axis == 1) ? w.y : w.z);
    return axis * 2 + ((c < 0.0f) ? 1 : 0);
}

// Exact inverse of the row-vector perspective projection including the
// translation row (TAA jitter offset): pixel center via SV_Position.
float3 N7ReconstructViewPos(float2 pixel, float depth)
{
    float2 ndc = float2(pixel.x / float(width), 1.0f - pixel.y / float(height)) * 2.0f - 1.0f;
    float xv = (ndc.x * depth - depth * projection[2][0] - projection[3][0]) / projection[0][0];
    float yv = (ndc.y * depth - depth * projection[2][1] - projection[3][1]) / projection[1][1];
    return float3(xv, yv, depth);
}

float4 VSMain(uint vertexId : SV_VertexID) : SV_Position
{
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    return float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
}

// Unshadowed candidate accumulation: diffuse irradiance RGB + scalar spec A.
// Outputs 0 for sky (id 0) and for non-positive depth on lit pixels.
float4 PSAccum(float4 svPos : SV_Position) : SV_Target0
{
    int2 px = int2(svPos.xy);
    uint id = gObjectId.Load(int3(px, 0));
    if (id == 0)
    {
        return 0.0f;
    }
    float4 posData = gPositionData.Load(int3(px, 0));
    float depth = posData.z;
    if (depth <= 0.0f)
    {
        return 0.0f;
    }
    float3 N = DecodeNormal(posData.xy);
    float material = DecodeSurface(posData.w).y;
    float3 P = N7ReconstructViewPos(svPos.xy, depth);
    float3 V = normalize(-P);

    float3 diff = 0.0f;
    float spec = 0.0f;

    if (sunActive != 0)
    {
        float3 toSun = -sunDirection.xyz;
        float nDotL = saturate(dot(N, toSun));
        diff += N7Linearize(sunColor.rgb) * nDotL;
        if (nDotL > 0.0f)
        {
            float3 H = toSun + V;
            H /= max(length(H), 1e-6f);
            spec += sunColor.w * pow(saturate(dot(N, H)), 16.0f);
        }
    }

    for (uint i = 0; i < count; ++i)
    {
        // Raw loads at a loop-varying byte address: truly dynamic
        // (ld_raw), one fetch per field, no per-row select ladder.
        uint base = i * 64u;
        float3 lightPos = asfloat(lightWords.Load3(base));
        float invRange2 = asfloat(lightWords.Load(base + 12u));
        float3 lightDir = asfloat(lightWords.Load3(base + 16u));
        float cosHalf = asfloat(lightWords.Load(base + 28u));
        float3 lightColor = asfloat(lightWords.Load3(base + 32u));
        float lightSpec = asfloat(lightWords.Load(base + 44u));
        uint kind = lightWords.Load(base + 48u);
        float3 L2P = P - lightPos;
        float rsqrTrue = dot(L2P, L2P);
        if (rsqrTrue < 1e-12f)
        {
            continue;
        }
        float rsqr = max(rsqrTrue, 0.1f);
        float att = saturate(1.0f - rsqr * invRange2);
        att = pow(att, 2.2f);
        if (att <= 0.0f)
        {
            continue;
        }
        float3 toLight = -L2P * rsqrt(rsqrTrue);
        float gate = 1.0f;
        if (kind == 2)
        {
            float axial = dot(-toLight, lightDir);
            gate = (axial >= cosHalf) ? 1.0f : 0.0f;
        }
        else if (kind == 3)
        {
            gate = (N7FaceId(N7ToWorld(L2P)) == N7FaceId(N7ToWorld(lightDir))) ? 1.0f : 0.0f;
        }
        if (gate == 0.0f)
        {
            continue;
        }
        float3 localN = (abs(material - 0.15f) <= 0.05f) ? toLight : N;
        float nDotL = saturate(dot(localN, toLight));
        diff += att * gate * nDotL * N7Linearize(lightColor);
        if (nDotL > 0.0f)
        {
            float3 H = toLight + V;
            H /= max(length(H), 1e-6f);
            spec += att * gate * lightSpec * pow(saturate(dot(localN, H)), 16.0f);
        }
    }

    return float4(diff, spec);
}

// Scene resolve: albedo * (diffuse + hemisphere) plus gloss-modulated spec
// with linear fog, alpha 1. Discards sky (already in scene) and requires
// positive depth for lit pixels.
float4 PSResolve(float4 svPos : SV_Position) : SV_Target0
{
    int2 px = int2(svPos.xy);
    uint id = gObjectId.Load(int3(px, 0));
    if (id == 0)
    {
        discard;
    }
    float4 posData = gPositionData.Load(int3(px, 0));
    float depth = posData.z;
    if (depth <= 0.0f)
    {
        discard;
    }
    float4 albGloss = gAlbedoGloss.Load(int3(px, 0));
    float3 albedo = N7Linearize(albGloss.rgb);
    float2 surf = DecodeSurface(posData.w);
    float3 N = DecodeNormal(posData.xy);
    float3 P = N7ReconstructViewPos(svPos.xy, depth);
    float4 acc = gAccumulated.Load(int3(px, 0));

    float worldNy = dot(N, view[1].xyz);
    float3 hemiBase = lerp(N7Linearize(ambient.rgb), N7Linearize(environment.rgb), saturate(environment.w));
    float3 hemiLight = hemiBase * surf.x * (0.5f + 0.5f * worldNy);

    float gloss = albGloss.a;
    float3 scene = albedo * (acc.rgb + hemiLight) + acc.a * gloss * albedo;

    float dist = length(P);
    float fogF = 0.0f;
    if (fogNear != 0.0f || fogFar != 0.0f)
    {
        fogF = saturate((dist - fogNear) / (fogFar - fogNear));
    }
    scene = lerp(scene, N7Linearize(fog.rgb), fogF);

    return float4(scene, 1.0f);
}

// Provisional SDR display map (separate): cheap inverse transfer only, no
// tonemap or exposure. Alpha 1.
float4 PSDisplay(float4 svPos : SV_Position) : SV_Target0
{
    int2 px = int2(svPos.xy);
    float3 s = gScene.Load(int3(px, 0)).rgb;
    return float4(N7ToSdr(s), 1.0f);
}
)";

} // namespace level_deferred
