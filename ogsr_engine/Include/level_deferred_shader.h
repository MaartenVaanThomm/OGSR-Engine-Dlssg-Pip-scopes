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
// export). The native quality filter also uses the project's shadow.h
// disk offsets. No private assets are included.
//
// Input meaning honoured:
// - t1 albedoGloss: RGB is the R4 s_diffuse base colour C (gamma-space),
//   A is gloss. PSAccum reads it and evaluates the R4 PBR material path
//   (albedo boost, metalness, F0, roughness) per light; resolve no longer
//   applies albedo or gloss to acc. Rain is NOT evaluated (gap).
// - t2 positionData: xy oct-encoded unit view normal, z positive view depth,
//   w hemi/material word (bit 30 set, hemi code = trunc(saturate(h)*255.9)
//   in bits 13..20 reading back as code/254.8 so 255 decodes to ~1.0008,
//   material code in bits 21..25/31 reading back as code/31*1.3333). Decoded
//   via the prepended level_gbuffer helpers, which mirror the CPU packing.
// - Light colours are already LOD-adjusted by the producer (colour = R4
//   Ldynamic_color.rgb, specular = u_diffuse2s of that); nothing here
//   rescales or clamps them.
// - Hemisphere: measured ambient BRDF reimplemented from the R4 hmodel /
//   pbr_brdf formulas in own form (no R4 text copied). Dual environment
//   cubes at t6/t7 sampled with the R4 Valve 3-axis gather (axis weights
//   from the original world normal squared, remapped axis plus epsilon)
//   and one dominant-direction specular fetch per cube; cubes lerped by
//   environment.w, tinted by environment.rgb, scaled by hemi, offset by
//   ambient.rgb, then linearised with pow(c, 2.2). PBR albedo, F0, Burley
//   diffuse, GGX specular, metalness, albedo boost and roughness follow R4
//   (settings USE_BURLEY_DIFFUSE / USE_GGX_SPECULAR, sunColor.w stands in
//   for Ldynamic_color.w); terrain shades as material zero, flora zeroes the
//   whole linearized specular input, SSFX_NEWGLOSS is active so no distance
//   gloss fade.
//   Documented gaps vs R4: every fetch at mip 0 (R4 uses CUBE_MIPS 6 for
//   diffuse and a roughness mip for specular), no AO/GTAO/SSDO, no rain or
//   foliage albedo/roughness adjustments, no ssfx_lightsetup tint on the
//   direct specular path (ambient BRDF never used it), linear fog and the
//   separate SDR display map unchanged.
// - Fog: R4 combine_1 lerps post-gamma with fog_color using
//   saturate(dist * fog_params.w + fog_params.x). Here fog uses the explicit
//   endpoints fogNear/fogFar (set by the caller after
//   constants(); real fogDensity is dimensionless ~0.9, so saturate(dist *
//   fogDensity) would erase the scene past ~1.1 m): fogF = saturate((dist -
//   fogNear) / (fogFar - fogNear)), and zero fog when both endpoints are
//   zero (standalone synthetic only). Graded live MAIN follows the R4 SSFX
//   height-fog flag and uses its gamma-space lerp. OGSR_N8_MAIN_HEIGHT_FOG=0
//   restores the linear fog lerp.
// - Sun: unshadowed plight_infinity path with the full R4 direct BRDF
//   (Burley diffuse + GGX specular, response.xy dynamic specular scale with
//   the raw sun RGB, flora SSS); cascades/shadow/lightmap absent (gap).
//   sunDirection is view-space light-travel direction, so the vector to the
//   sun is -sunDirection.xyz (unit when active). Sun uses P + 0.015 * N and
//   the mesh normal, with the view direction from the shifted point.
// - Direct: each light evaluates (diffuse + specular) * nDotL^2 * PI with
//   its own specular weight driving roughness, plus flora SSS * albedo for
//   material 0.15 +/- 0.04 (f0 forced to albGloss.g * 0.05), all multiplied
//   by the light RGB and linearized attenuation; summed in float, alpha 0.
//   Graded live MAIN uses raw RGB for unshadowed points unless OGSR_N8_POINT_RAW=0.
//   Backfaces and grazing hits contribute no BRDF (nDotL 0 gate); half-vector and direction normalizes are floored so an exactly
//   opposed H yields 0, never NaN; no negative fractional powers and no
//   intermediate SDR saturation.
// - Local: R4 q-linear attenuation att = SRGBToLinear(saturate(1 - rsqr *
//   invRange2)) with the rsqr floor (atteps) 0.1, so zero distance yields 0
//   contribution, never NaN; attenuation keeps max(rsqr, 0.1). The light
//   direction itself is normalize(-L2P) on the TRUE distance (guarded: a
//   near-zero offset contributes nothing, never NaN), so the cone gate and
//   both local dots below use the true direction even at close range.
//   Measured R4 foliage rule: material within 0.05 of 0.15 shades local
//   lights with the light-facing normal, other materials with the geometry
//   normal (and gloss * 0.3 before the BRDF), other materials with the
//   geometry normal; sun always uses the geometry normal. Spot cone is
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

inline constexpr bool pointRawForView(bool requested, bool graded, bool knownMain) noexcept {
    return requested && graded && knownMain;
}

inline constexpr bool heightFogForView(bool requested, bool graded, bool knownMain,
    bool heightFog) noexcept {
    return requested && graded && knownMain && heightFog;
}

// b0 mirror: 288 bytes, 16-byte aligned. The D3D12 caller fills the fog
// endpoints, parity flags, response and unscaledSun after constants().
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
    uint32_t pointRaw = 0;
    float fogNear = 0.0f;
    float fogFar = 0.0f;
    uint32_t heightFog = 0;
    float padFog1 = 0.0f;
    float response[4]{};
    float unscaledSun[4]{};
};

static_assert(sizeof(Constants) == 288, "level_deferred::Constants must be 288 bytes");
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
static_assert(offsetof(Constants, pointRaw) == 236, "Constants::pointRaw offset");
static_assert(offsetof(Constants, fogNear) == 240, "Constants::fogNear offset");
static_assert(offsetof(Constants, heightFog) == 248, "Constants::heightFog offset");
static_assert(offsetof(Constants, response) == 256, "Constants::response offset");
static_assert(offsetof(Constants, unscaledSun) == 272, "Constants::unscaledSun offset");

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
    // Fog endpoints stay zero here; the D3D12 caller sets fogNear/fogFar
    // explicitly after constants() (coordinated separately). Both zero means
    // zero fog for standalone synthetic use.
    c.fogNear = 0.0f;
    c.fogFar = 0.0f;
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
    uint pointRaw;
    float fogNear;
    float fogFar;
    uint heightFog;
    float padFog1;
    float4 response;
    float4 unscaledSun;
};

cbuffer LevelReceiver : register(b1)
{
    row_major float4x4 recvVolume[3];
    row_major float4x4 recvShadow[3];
    uint recvActive;
    uint recvSamples;
    uint2 recvPad;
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
TextureCube<float4> gEnv0 : register(t6);
TextureCube<float4> gEnv1 : register(t7);
Texture2D<float> recvNear : register(t8);
Texture2D<float> recvMiddle : register(t9);
Texture2D<float> recvFar : register(t10);
Texture2D<float> recvDepth : register(t11);
// PSAccum-only staged local-light graph (N7 M2 recorder): t12 is the tiled
// depth array (slices 0..63), t13 the projected cookie, t14 the raw header
// ([active,volumeCount,arrayEdge,0] at byte 0, then 80 rows of stride 144:
// [edge,hasGeometry,useCookie2,0] at +0, row-major shadow 4x4 at +16, lmap
// at +80) and t15 the second projected cookie selected by useCookie2.
// Sampled with the existing s1 comparison sampler and s0 linear sampler;
// b0/b1/t5 are unchanged.
Texture2DArray<float> localDepth : register(t12);
Texture2D<float4> localCookie : register(t13);
Texture2D<float4> localCookie2 : register(t15);
ByteAddressBuffer localWords : register(t14);
SamplerState gSmp : register(s0);
SamplerComparisonState recvCompare : register(s1);
SamplerComparisonState recvCompareFar : register(s2);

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

// Direct-light PSAccum lives below, after the shared PBR material helpers it
// reuses (N7Metalness / N7PbrAlbedo / N7PbrF0 / N7PbrRough).

// Finite-safe normalize: floors the length, never NaN on a zero vector.
float3 N7SafeNorm(float3 v)
{
    return v / max(length(v), 1e-6f);
}

// Largest-axis divide with the R4 fake vertical remap, in own form.
float3 N7RemapAxis(float3 v)
{
    float peak = max(max(abs(v.x), abs(v.y)), abs(v.z));
    float3 r = v / max(peak, 1e-6f);
    if (r.y < 0.999f)
    {
        r.y = r.y * 2.0f - 1.0f;
    }
    return N7SafeNorm(r);
}

// DICE specular dominant direction: pulls the reflection toward the normal
// for rough surfaces so the single fetch stays representative.
float3 N7DominantDir(float3 n, float3 r, float rough)
{
    float smooth = saturate(1.0f - rough);
    float pull = smooth * (sqrt(max(smooth, 0.0f)) + rough);
    return lerp(n, r, pull);
}

float3 N7SoftLight(float3 base, float3 blend)
{
    float3 root = sqrt(max(base, 0.0f));
    float3 dark = base - (1.0f - 2.0f * blend) * base * (1.0f - base);
    float3 lite = base + (2.0f * blend - 1.0f) * (root - base);
    return lerp(lite, dark, step(blend, 0.5f));
}

// R4 albedo boost: lifts mid tones by an inverse-luminance soft-light pass.
float3 N7BoostAlbedo(float3 c)
{
    float lum = dot(c, float3(0.2125f, 0.7154f, 0.0721f));
    float lift = lerp(0.5f, 1.0f - lum, 0.1f);
    return N7SoftLight(c, float3(lift, lift, lift));
}

// Binary metalness gated by a gloss ramp around the 0.125 threshold.
float N7Metalness(float4 albGloss, float m)
{
    float softBand = max(0.0f, m * 4.0f - 0.5f) / 4.0f;
    float gate = (m > 0.751f) ? 1.0f : 0.0f;
    float edge = pow(0.125f, exp2(softBand));
    float soft = edge * 0.9f;
    return gate * saturate((albGloss.a - (edge - soft)) / max(2.0f * soft, 1e-6f));
}

// PBR albedo: boosted linear colour lerped toward a screen-blend metal tint.
float3 N7PbrAlbedo(float4 albGloss, float m, float metal)
{
    float3 boosted = N7BoostAlbedo(albGloss.rgb);
    float lum = dot(boosted, float3(0.2125f, 0.7154f, 0.0721f));
    float3 screen = 1.0f - (1.0f - boosted) * (1.0f - boosted);
    screen -= lerp(lum, boosted, 0.5f);
    float3 metalTint = N7Linearize(screen);
    return saturate(lerp(N7Linearize(boosted), metalTint, metal));
}

// PBR base reflectivity: 0.01 dielectric lerped toward boosted metal colour
// with the material/gloss exponential boost.
float3 N7PbrF0(float4 albGloss, float m, float metal)
{
    float mat = saturate(m * 1.425f);
    float gloss = sqrt(max(albGloss.a, 0.0f));
    float3 tint = N7Linearize(N7BoostAlbedo(albGloss.rgb));
    float rise = exp2((mat * 2.0f - 1.0f) + (gloss * 2.0f - 1.0f));
    float3 diel = float3(0.01f, 0.01f, 0.01f) * rise;
    return saturate(lerp(diel, tint, metal));
}

// PBR roughness from gloss, sun specular weight, and the metal boost.
float N7PbrRough(float4 albGloss, float m, float metal, float sunW)
{
    float gloss = pow(max(albGloss.a, 0.0f), 1.0f - metal * 0.25f);
    float sharp = 0.5f / max(0.001f, 1.0f - sunW);
    float rough = pow(max(lerp(1.0f, 0.5f, gloss), 0.0f), sharp);
    return saturate(rough * rough);
}

// Disney/Burley diffuse scale for the ambient term (Hill curve fit).
float N7EnvBurley(float rough, float nDotV)
{
    float missing = max(1.0f - nDotV, 0.0f);
    float d0 = 0.97619f - 0.488095f * pow(missing, 5.0f);
    float d1 = 1.55754f + (-2.02221f + (2.56283f - 1.06244f * nDotV) * nDotV) * nDotV;
    return lerp(d0, d1, rough);
}

// UE4 mobile split-sum scale/bias for the GGX ambient specular.
float2 N7EnvScaleBias(float rough, float nDotV)
{
    float4 r = rough * float4(-1.0f, -0.0275f, -0.572f, 0.022f)
        + float4(1.0f, 0.0425f, 1.04f, -0.04f);
    float lump = min(r.x * r.x, exp2(-9.28f * nDotV)) * r.x + r.y;
    return float2(-1.04f, 1.04f) * lump + r.zw;
}

float3 N7EnvGGX(float3 f0, float rough, float nDotV)
{
    float3 f90 = saturate(50.0f * f0);
    float2 ab = N7EnvScaleBias(rough, nDotV);
    return f0 * ab.x + ab.y * f90;
}

// R4 direct-light BRDF pieces (lmodel compute_lighting, pbr_brdf Lit_BRDF,
// pbr_brdf_ggx Lit_GGX, pbr_settings USE_BURLEY_DIFFUSE / USE_GGX_SPECULAR),
// in own form. Roughness is driven per light by that light's own specular
// weight (the Ldynamic_color.w analog); the ssfx_lightsetup_1 response in
// response.xy scales the specular with the RAW light RGB exactly as R4 does
// (saturate for the grey term, raw for the tint lerp). The flora SSS term
// (common_brdf) uses response.zw with the unscaled sun RGB. Terrain shades as
// material zero; flora (0.15 +/- 0.04) forces f0 to albGloss.g * 0.05.
static const float N7PI = 3.14159265f;

float N7Schlick1(float f0, float f90, float vDotH)
{
    return lerp(f0, f90, pow(saturate(1.0f - vDotH), 5.0f));
}

// Disney/Burley diffuse (Hill curve fit), the direct-light twin of
// N7EnvBurley with the R4 Lit_Burley signature.
float N7DirectBurley(float nDotL, float nDotV, float vDotH, float rough)
{
    float fd90 = 0.5f + 2.0f * vDotH * vDotH * rough;
    float lightScatter = N7Schlick1(1.0f, fd90, nDotL);
    float viewScatter = N7Schlick1(1.0f, fd90, nDotV);
    return (lightScatter * viewScatter) / N7PI;
}

// GGX normal distribution (D_GGX in R4: a2 / (PI * denom^2)).
float N7DirectDGGX(float nDotH, float a2)
{
    float denom = (nDotH * a2 - nDotH) * nDotH + 1.0f;
    return a2 / max(N7PI * denom * denom, N7PI * 1e-12f);
}

// Height-correlated Smith joint approximation (R4 G2_SmithJointApprox). The
// only true degeneracy is both dots zero (0/0); that yields no light.
float N7DirectVisJoint(float nDotL, float nDotV, float a)
{
    float visV = nDotL * (nDotV * (1.0f - a) + a);
    float visL = nDotV * (nDotL * (1.0f - a) + a);
    float denom = visV + visL;
    return (denom > 0.0f) ? 0.5f / denom : 0.0f;
}

// Direct specular (R4 Lit_GGX): UE4 Schlick with saturate(50 * f0).
float3 N7DirectSpecGGX(float nDotL, float nDotH, float nDotV, float vDotH, float3 f0, float rough)
{
    float a = rough * rough;
    float a2 = a * a;
    float d = N7DirectDGGX(nDotH, a2);
    float v = N7DirectVisJoint(nDotL, nDotV, a);
    float3 f90 = saturate(50.0f * f0);
    float3 f = lerp(f0, f90, pow(saturate(1.0f - vDotH), 5.0f));
    return (d * v) * f;
}

)"
R"(// Full direct-light BRDF for one light (R4 Lit_BRDF): (diffuse + specular) *
// nDotL^2 * PI, plus flora SSS * albedo. The caller multiplies by the
// linearized light RGB and the existing linearized attenuation. No
// intermediate SDR saturation; pow bases are floored so a zero half-vector,
// an opposed light or an underflowed roughness yields 0, never NaN.
float3 N7DirectShade(float3 N, float3 V, float3 L, float4 ag, float m, float specW, float3 rawRGB)
{
    float me = (abs(m - 0.95f) <= 0.04f) ? 0.0f : m;
    float metal = N7Metalness(ag, me);
    float3 albedo = N7PbrAlbedo(ag, me, metal);
    float3 f0 = N7PbrF0(ag, me, metal);
    bool flora = abs(m - 0.15f) <= 0.04f;
    if (flora)
    {
        f0 = float3(ag.g * 0.05f, ag.g * 0.05f, ag.g * 0.05f);
    }
    float rough = N7PbrRough(ag, me, metal, specW);
    float nDotL = saturate(dot(N, L));
    float3 brdf = 0.0f;
    if (nDotL > 0.0f)
    {
        float3 H = N7SafeNorm(V + L);
        float nDotH = saturate(dot(N, H));
        float nDotV = max(1e-5f, dot(N, V));
        float vDotH = saturate(dot(V, H));
        float3 diffTerm = N7DirectBurley(nDotL, nDotV, vDotH, rough) * albedo;
        float3 specTerm = N7DirectSpecGGX(nDotL, nDotH, nDotV, vDotH, f0, rough);
        float horizon = saturate(dot(N, V) * 2.0f);
        specTerm *= horizon * horizon;
        float3 lightSat = saturate(rawRGB);
        float grey = (lightSat.r + lightSat.g + lightSat.b) / 3.0f;
        specTerm *= 1.0f - grey * (1.0f - response.x);
        specTerm *= lerp(float3(1.0f, 1.0f, 1.0f), rawRGB, response.y);
        brdf = (diffTerm + specTerm) * nDotL * nDotL * N7PI;
    }
    if (flora)
    {
        float s = saturate(dot(V, -(L + N))) * response.z;
        float3 subsurface = s * lerp(float3(1.0f, 1.0f, 1.0f), unscaledSun.rgb, response.w);
        brdf += subsurface * albedo;
    }
    return brdf;
}

)"
R"(
// Native sun quality by GPT-6.3 Astra (Codex). Disk offsets and quality
// schedule from gamedata/shaders/r3/shadow.h. Use each live cascade's
// actual edge for the filter and the Extreme blocker search.
static const float2 N7SunDisk[32] = {
    float2(0.0617981, 0.07294159),  float2(0.6470215, 0.7474022),   float2(-0.5987766, -0.7512833), float2(-0.693034, 0.6913887),   float2(0.6987045, -0.6843052),
    float2(-0.9402866, 0.04474335), float2(0.8934509, 0.07369385),  float2(0.1592735, -0.9686295),  float2(-0.05664673, 0.995282),  float2(-0.1203411, -0.1301079),
    float2(0.1741608, -0.1682285),  float2(-0.09369049, 0.3196758), float2(0.185363, 0.3213367),    float2(-0.1493771, -0.3147511), float2(0.4452095, 0.2580113),
    float2(-0.1080467, -0.5329178), float2(0.1604507, 0.5460774),   float2(-0.4037193, -0.2611179), float2(0.5947998, -0.2146744),  float2(0.3276062, 0.9244621),
    float2(-0.6518704, -0.2503952), float2(-0.3580975, 0.2806469),  float2(0.8587891, 0.4838005),   float2(-0.1596546, -0.8791054), float2(-0.3096867, 0.5588146),
    float2(-0.5128918, 0.1448544),  float2(0.8581337, -0.424046),   float2(0.1562584, -0.5610626),  float2(-0.7647934, 0.2709858),  float2(-0.3090832, 0.9020988),
    float2(0.3935608, 0.4609676),   float2(0.3929337, -0.5010948),
};

float N7SunFilter(Texture2D<float> depthMap, SamplerComparisonState comparison,
    float3 uvz, float edge)
{
    // Keep the original one-tap path for Low and strict captures.
    float result = 1.0f;
    if (recvSamples <= 1u || recvSamples > 32u)
    {
        result = depthMap.SampleCmpLevelZero(comparison,
            uvz.xy + float2(0.1235962f, 0.14588318f) / edge, uvz.z);
    }
    else
    {
        float radius = 2.0f;
        bool filterSun = true;
        [branch] if (recvSamples == 32u)
        {
            int2 center = int2(uvz.xy * edge);
            float sum = 0.0f;
            uint count = 0;
            [loop] for (int y = -4; y <= 4; y += 2)
            {
                [loop] for (int x = -4; x <= 4; x += 2)
                {
                    float depth = depthMap.Load(int3(center + int2(x, y), 0));
                    if (depth < uvz.z - 0.0001f)
                    {
                        sum += depth;
                        ++count;
                    }
                }
            }
            filterSun = count != 0u;
            float blocker = sum / float(max(1u, count));
            float width = saturate((uvz.z - blocker) * 150.0f / max(blocker, 1.0e-8f));
            radius = max(1.0f, 4.0f * width * width);
        }
        [branch] if (filterSun)
        {
            float visibility = 0.0f;
            [loop] for (uint tap = 0; tap < recvSamples; ++tap)
                visibility += depthMap.SampleCmpLevelZero(comparison,
                    uvz.xy + N7SunDisk[tap] * (radius / edge), uvz.z);
            result = visibility / float(recvSamples);
        }
    }
    return result;
}

)"
R"(// Direct-light accumulation: full R4 BRDF per light summed in float linear
// RGB with alpha 0; 0 on background (sky id 0, non-positive depth). Reads t1
// albedoGloss plus the prior resources. Sun uses the mesh normal with the
// R4 virtual offset (P + 0.015 * N, view direction from the shifted point);
// Spot and OmniFace use the same offset for the view direction, distance and
// gates; Point uses the unshifted P. Flora local alignment (accum_base /
// accum_omni_unshadowed: |m - 0.15| <= 0.05) replaces N by the light vector
// and scales gloss by 0.3 for locals only, before the BRDF. Prior light
// order, raw t5 loads, cone/face gates and the 0.1 attenuation floor are
// unchanged. Local shadow + projected cookie (N7 M2 graph at t12/t13/t14):
// after the gates, a light with the t5 shadow flag samples one array-slice
// comparison through the tile remap and, for spots, the lmap cookie at mip
// 0 (t13, or t15 when the row useCookie2 flag is nonzero);
// N7Linearize(visibility.xxx) and N7Linearize(cookie.rgb) scale the direct
// term only. Inactive graph, unflagged lights, empty rows and bad projections
// keep the old exact math (zero contribution only inside the armed path).
// N7 M4 sun receiver: when recvActive != 0, clip-volume select cascade 0/1
// else far, sample comparison on recvNear/Middle/Far with cascade-specific
// edge from the bound maps and fixed jitter offset, far cascade lerps visibility
// to edge via four smoothsteps on original projected UV. Sun RGB multiplied
// by N7Linearize(visibility.xxx) before local loop. Local lights and alpha
// unchanged. Pinned low sun quality, SSFX_SSS/SHADOWS and sun mask off.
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
    float4 albGloss = gAlbedoGloss.Load(int3(px, 0));
    float3 N = DecodeNormal(posData.xy);
    float material = DecodeSurface(posData.w).y;
    float3 P = N7ReconstructViewPos(svPos.xy, depth);

    float3 Pcascade = P;
    if (recvActive != 0)
    {
        float rawDepth = recvDepth.Load(int3(px, 0));
        float denom = rawDepth - projection[2][2];
        if (denom != 0.0f)
        {
            float hwDepth = projection[3][2] / denom;
            float3 Praw = N7ReconstructViewPos(svPos.xy, hwDepth);
            Pcascade = Praw;
        }
    }

    float3 acc = 0.0f;

    float3 visibility = 1.0f;
    if (sunActive != 0)
    {
        float3 Ps = P + N * 0.015f;
        float3 toSun = N7SafeNorm(-sunDirection.xyz);
        float3 V = N7SafeNorm(-Ps);

        if (recvActive != 0)
        {
            float mask = dot(toSun, N) * sqrt(dot(sunColor.rgb, float3(0.3f, 0.48f, 0.22f)) + 1e-5f);
            if (mask >= 0.1f / 255.0f)
            {
                int cascade = 2;
                float4 clip0 = mul(float4(Pcascade, 1.0f), recvVolume[0]);
                if (all(abs(clip0.xy) <= clip0.w) && clip0.z >= 0.7f * clip0.w && clip0.z <= clip0.w)
                {
                    cascade = 0;
                }
                else
                {
                    float4 clip1 = mul(float4(Pcascade, 1.0f), recvVolume[1]);
                    if (all(abs(clip1.xy) <= clip1.w) && clip1.z >= 0.7f * clip1.w && clip1.z <= clip1.w)
                    {
                        cascade = 1;
                    }
                }

                float4 sh = mul(float4(Ps, 1.0f), recvShadow[cascade]);
                float3 uvz = sh.xyz / sh.w;

                // The near and middle maps share one edge. Use actual texture
                // dimensions for the sub-texel offset on every preview preset.
                uint width, height;
                if (cascade == 2)
                    recvFar.GetDimensions(width, height);
                else
                    recvNear.GetDimensions(width, height);
                float edge = float(width);
                float cmp;
                [branch] if (cascade == 0)
                    cmp = N7SunFilter(recvNear, recvCompare, uvz, edge);
                else if (cascade == 1)
                    cmp = N7SunFilter(recvMiddle, recvCompare, uvz, edge);
                else
                    cmp = N7SunFilter(recvFar, recvCompareFar, uvz, edge);

                if (cascade == 2)
                {
                    float4 fade = smoothstep(0.0f, 0.1f, float4(uvz.x, 1.0f - uvz.x, uvz.y, 1.0f - uvz.y));
                    float edgeFade = fade.x * fade.y * fade.z * fade.w;
                    visibility = lerp(float3(1.0f, 1.0f, 1.0f), float3(cmp, cmp, cmp), edgeFade);
                }
                else
                {
                    visibility = float3(cmp, cmp, cmp);
                }
            }
            else
            {
                visibility = 0.0f;
            }
        }

        float3 sunTerm = N7Linearize(sunColor.rgb) * N7Linearize(visibility)
            * N7DirectShade(N, V, toSun, albGloss, material, sunColor.w, sunColor.rgb);
        acc += sunTerm;
    }

#ifdef N7_HELD_WEAPON_LIGHT
    // Held weapon (hardware depth <= 0.02) lies in front of every light volume, so R4's stencil picks the
    // volume by the pixel's ray at the world near plane (point Q), not by the surface point P.
    bool held = recvPad.x != 0u && P.z > 0.0f && recvDepth.Load(int3(px, 0)) <= 0.02f;
    float3 Q = held ? P * ((-projection[3][2] / projection[2][2]) / P.z) : P;
#endif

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
        bool isPoint = (kind == 1u);
        float3 pref = isPoint ? P : (P + N * 0.015f);
        float3 V = N7SafeNorm(-pref);
        float3 L2P = pref - lightPos;
        float rsqrTrue = dot(L2P, L2P);
        if (rsqrTrue < 1e-12f)
        {
            continue;
        }
        float rsqr = max(rsqrTrue, 0.1f);
        float att = saturate(1.0f - rsqr * invRange2);
        att = pow(max(att, 0.0f), 2.2f);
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
#ifdef N7_HELD_WEAPON_LIGHT
        if (held)
        {
            float3 lightToQ = Q - lightPos;
            float qDistance = length(lightToQ);
            // The full range: invRange2 holds 0.95 of it (R4 att_R).
            float range = asfloat(lightWords.Load(base + 56u));
            if (kind == 2)
            {
                // R4 scales du_cone by (s, s, range): its base is flat, at axial = range.
                float axial = dot(lightToQ, lightDir);
                if (axial > range || axial < cosHalf * qDistance)
                {
                    continue;
                }
            }
            else if (qDistance > range)
            {
                continue;
            }
            if (kind == 3)
            {
                // R4 draws Q's face; its shadow test fails for a surface on or behind that face's light plane.
                float3 qWorld = N7ToWorld(lightToQ);
                float3 pWorld = N7ToWorld(P + N * 0.015f - lightPos);
                int face = N7FaceId(qWorld);
                float along = pWorld[face / 2] * ((face & 1) != 0 ? -1.0f : 1.0f);
                if (along <= 0.0f)
                {
                    continue;
                }
            }
        }
#endif
        float4 ag = albGloss;
        float3 Nl = N;
        if (abs(material - 0.15f) <= 0.05f)
        {
            Nl = toLight;
            ag.a *= 0.3f;
        }
        // Measured local shadow + projected cookie (accum_base formulas in own
        // form; SSFX_SHADOWS is off so no extra normal bias). Runs only when
        // the staged graph is active and this light carries the t5 shadow
        // flag; otherwise both factors stay 1 and the math below is exact.
        uint lightShadow = lightWords.Load(base + 52u);
        float3 shadowLin = float3(1.0f, 1.0f, 1.0f);
        float3 cookieLin = float3(1.0f, 1.0f, 1.0f);
        uint localActive = localWords.Load(0u);
        if (localActive != 0u && lightShadow != 0u)
        {
            uint volumeCount = localWords.Load(4u);
            uint arrayEdge = localWords.Load(8u);
            // Row i doubles as the t5 candidate index and the depth-array
            // slice; only the shadowed prefix carries rows.
            bool localBad = (i >= 80u) || (i >= volumeCount) || (arrayEdge == 0u);
            uint rowBase = 16u + i * 144u;
            uint tileEdge = 0u;
            uint hasGeometry = 0u;
            if (!localBad)
            {
                tileEdge = localWords.Load(rowBase);
                hasGeometry = localWords.Load(rowBase + 4u);
                localBad = (hasGeometry == 0u) || (tileEdge == 0u);
            }
            if (localBad)
            {
                continue;
            }
            float4 shRow0 = asfloat(localWords.Load4(rowBase + 16u));
            float4 shRow1 = asfloat(localWords.Load4(rowBase + 32u));
            float4 shRow2 = asfloat(localWords.Load4(rowBase + 48u));
            float4 shRow3 = asfloat(localWords.Load4(rowBase + 64u));
            // R4 virtual offset for every kind; explicit row-vector product.
            float4 P4 = float4(P + N * 0.015f, 1.0f);
            float4 sh = float4(dot(P4, shRow0), dot(P4, shRow1), dot(P4, shRow2), dot(P4, shRow3));
            if (!(sh.w > 0.0f) || !isfinite(sh.x) || !isfinite(sh.y) || !isfinite(sh.z) || !isfinite(sh.w))
            {
                continue;
            }
            float3 luvz = sh.xyz / sh.w;
            if (!isfinite(luvz.x) || !isfinite(luvz.y) || !isfinite(luvz.z))
            {
                continue;
            }
            // Tile-normalized UV to the physical array; single comparison.
            float2 physUv = (luvz.xy * float(tileEdge) + float2(0.1235962f, 0.14588318f)) / float(arrayEdge);
            float vis = localDepth.SampleCmpLevelZero(recvCompare, float3(physUv, float(i)), luvz.z);
            shadowLin = N7Linearize(float3(vis, vis, vis));
            if (kind == 2)
            {
                // lmap projection is tile-independent and already carries the
                // .5/3072 shift; the divisor is the shadow w above.
                float4 lmapRow0 = asfloat(localWords.Load4(rowBase + 80u));
                float4 lmapRow1 = asfloat(localWords.Load4(rowBase + 96u));
                float2 cookieUv = float2(dot(P4, lmapRow0), dot(P4, lmapRow1)) / sh.w;
                if (!isfinite(cookieUv.x) || !isfinite(cookieUv.y))
                {
                    continue;
                }
                uint useCookie2 = localWords.Load(rowBase + 8u);
                float4 cookie = (useCookie2 != 0u)
                    ? localCookie2.SampleLevel(gSmp, cookieUv, 0)
                    : localCookie.SampleLevel(gSmp, cookieUv, 0);
                cookieLin = N7Linearize(cookie.rgb);
            }
        }
        // A/B transfer for the unshadowed Point path only.
        float3 lightRgb = (pointRaw == 1u && isPoint && lightShadow == 0u)
            ? lightColor : N7Linearize(lightColor);
        acc += att * gate * lightRgb * shadowLin * cookieLin
            * N7DirectShade(Nl, V, toLight, ag, material, lightSpec, lightColor);
    }

    return float4(acc, 0.0f);
}
)"
R"(
// Measured ambient BRDF: dual-cube Valve gather plus one GGX spec fetch per
// cube, all at mip 0, lerped by the environment weight, tinted, scaled by
// hemi, offset by ambient, then linearized; flora zeroes the whole
// linearized specular input (texture plus ambient offset). Terrain shades
// as material zero. SSFX_NEWGLOSS is active so no distance gloss fade
// is applied.
float3 N7HemiAmbient(float4 albGloss, float m, float h, float3 wn, float3 wpnt, float sunW)
{
    bool flora = abs(m - 0.15f) <= 0.04f;
    float me = (abs(m - 0.95f) <= 0.04f) ? 0.0f : m;
    float metal = N7Metalness(albGloss, me);
    float3 pbrAlb = N7PbrAlbedo(albGloss, me, metal);
    float3 f0 = N7PbrF0(albGloss, me, metal);
    float rough = N7PbrRough(albGloss, me, metal, sunW);
    float3 nRemap = N7RemapAxis(wn);
    float3 refl = N7RemapAxis(reflect(wpnt, wn));
    float3 specDir = N7DominantDir(nRemap, refl, rough);
    float3 nSq = wn * wn;
    float3 e0d = nSq.x * gEnv0.SampleLevel(gSmp, float3(nRemap.x, 0.001f, 0.001f), 0).rgb
        + nSq.y * gEnv0.SampleLevel(gSmp, float3(0.001f, nRemap.y, 0.001f), 0).rgb
        + nSq.z * gEnv0.SampleLevel(gSmp, float3(0.001f, 0.001f, nRemap.z), 0).rgb;
    float3 e1d = nSq.x * gEnv1.SampleLevel(gSmp, float3(nRemap.x, 0.001f, 0.001f), 0).rgb
        + nSq.y * gEnv1.SampleLevel(gSmp, float3(0.001f, nRemap.y, 0.001f), 0).rgb
        + nSq.z * gEnv1.SampleLevel(gSmp, float3(0.001f, 0.001f, nRemap.z), 0).rgb;
    float3 e0s = gEnv0.SampleLevel(gSmp, specDir, 0).rgb;
    float3 e1s = gEnv1.SampleLevel(gSmp, specDir, 0).rgb;
    float3 envD = lerp(e0d, e1d, environment.w);
    float3 envS = lerp(e0s, e1s, environment.w);
    envD = envD * environment.rgb * h + ambient.rgb;
    envS = envS * environment.rgb * h + ambient.rgb;
    envD = pow(max(envD, 0.0f), 2.2f);
    envS = pow(max(envS, 0.0f), 2.2f) * (flora ? 0.0f : 1.0f);
    float3 toEye = -wpnt;
    float facing = dot(wn, toEye);
    float nDotV = max(facing, 1e-5f);
    float3 diffuse = N7EnvBurley(rough, nDotV) * envD * pbrAlb;
    float3 spec = N7EnvGGX(f0, rough, nDotV) * envS;
    float horizon = saturate(facing * 2.0f);
    spec *= horizon * horizon;
    return diffuse + spec;
}

// R4 SSFX height fog for the graded main view. The camera view is rigid:
// subtract its translation before applying the transposed rotation.
float3 N8HeightFog(float3 scene, float3 P, float distanceFog)
{
    if (distanceFog <= 0.0f)
        return scene;

    float worldY = N7ToWorld(P - view[3].xyz).y;
    float height = smoothstep(8.0f, -8.0f, worldY);
    float amount = saturate(distanceFog + height * (distanceFog * 1.3f));
    float sunFacing = saturate(dot(N7SafeNorm(sunDirection.xyz), -normalize(P)));
    float3 sunFog = lerp(fog.rgb, sunColor.rgb, sunFacing);
    float3 fogColor = lerp(fog.rgb, sunFog, height * 0.1f);

    // R4 blends in gamma space. The graded pipeline still receives linear HDR.
    float3 encoded = pow(scene, 1.0f / 2.2f);
    return pow(lerp(encoded, fogColor, amount), 2.2f);
}

// Scene resolve: summed direct term (acc.rgb, already linear) plus the
// independent measured ambient BRDF, with fog and alpha 1. Discards sky
// (already in scene) and requires positive depth for lit pixels.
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
    float2 surf = DecodeSurface(posData.w);
    float3 N = DecodeNormal(posData.xy);
    float3 P = N7ReconstructViewPos(svPos.xy, depth);
    float4 acc = gAccumulated.Load(int3(px, 0));

    float3 scene = acc.rgb;
#ifdef N7_SELF_LIT
    // R4 combine_1: emissive surfaces keep their strength in accum alpha and
    // add it over their own albedo, before the hemisphere light.
    scene += acc.a * N7Linearize(albGloss.rgb);
#endif

    float3 wn = N7ToWorld(N);
    float3 wpnt = N7ToWorld(P / max(length(P), 1e-6f));
    scene += N7HemiAmbient(albGloss, surf.y, surf.x, wn, wpnt, sunColor.w);

    float dist = length(P);
    float fogF = 0.0f;
    if (fogNear != 0.0f || fogFar != 0.0f)
    {
        fogF = saturate((dist - fogNear) / (fogFar - fogNear));
    }
    if (heightFog == 1u)
        scene = N8HeightFog(scene, P, fogF);
    else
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

// Linear display variant (Rest-of-M1): no transfer at all, used only
// when the 1I grade pass will apply the single display map + encode
// later in the frame, so the image is mapped exactly once.
float4 PSDisplayLinear(float4 svPos : SV_Position) : SV_Target0
{
    int2 px = int2(svPos.xy);
    float3 s = gScene.Load(int3(px, 0)).rgb;
    return float4(s, 1.0f);
}
)";

} // namespace level_deferred
