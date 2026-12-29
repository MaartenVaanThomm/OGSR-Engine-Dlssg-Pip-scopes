#pragma once

// N7 M4 native transparent fixed-function shader (level_transparent_shader).
// Standalone: C++ standard headers plus level_forward_shader.h only; no D3D,
// engine, game or asset types. The HLSL text is compiled by the native
// pipeline with entries VSMain and PSMain, shader model 5.0, strictness plus
// O3 with warnings as errors. The vertex stage is compiled once per family
// (TRANSPARENT_FAMILY 1..6) and influence count (TRANSPARENT_ONE_BONE 0 or 1);
// the pixel stage is compiled once per family and never depends on the
// influence count.
//
// Position math mirrors the measured R4 transparent stages exactly, in
// original wording: row-vector skinning through the current palette (three
// rows per bone, ordered dot products, implicit single-joint weight), then
// mul(skinned, world), then mul(., viewProjection). View-space position and
// normals use direction transforms (w = 0). No jitter, no added gamma or
// clamps beyond the measured formulas.
//
// b0 (TransparentConstants) is 336 bytes: the 176 forward bytes, then
// row-major world, row-major view, eyeTime (camera XYZ plus Device time in
// w), and material (x already-scaled hemi weight, y already-scaled sun
// weight, z affects, w reserved). Reflection reports 336 bytes with no
// padding. b1 (TransparentPalette) is float4 boneRows[384], declared on the
// one-bone variants only. t0 base, t1 hemi, t2 lightmap and t3 environment
// cube are read by the pixel stage only (family 6 samples t0 through the
// trilinear wrap sampler s2, every other family through the level sampler
// s0; environment and lightmap reads use the point-mip sampler s1); no
// texture or sampler is read by any vertex stage.
//
// Measured per-family output math, reproduced without game asset copying:
// - Families 1/4/6 fade in the vertex stage as
//   abs(dot(normalize(view position), normalize(view normal))).
// - Families 2/3 light in the vertex stage as material.x * max(0, N.y) *
//   hemi + ambient + material.y * sunColor * saturate(dot(N, sun dir)),
//   with N = up (0, 1, 0) for family 2 lighting only and the normalized
//   world normal otherwise; fog repeats level_forward_shader.h exactly,
//   except the height correction reads the LOCAL skinned position.y while
//   the plane dot product reads the world position.
// - Families 2/5 reflect the view vector about the normalized world normal
//   for the environment lookup; family 3 uses the base colour directly.
// - Family 4 zeroes alpha when the measured time hash exceeds 1 - 2*affects.
// - Family 5 decodes N = normalize(2 * normal - 1), maps tc from the short
//   UV0 plus the tangent/binormal w bias over 1024 and lm from the short
//   UV1 over 32768, and lights in the pixel stage as ambient + lightmap +
//   sun * lightmap.a + hemi * mean(hemi sample).
//
// Author - Muse Spark 1.3 (Meta MSL, T3 Code)

#include <cstddef>
#include <cstdint>

#include "level_forward_shader.h"

namespace level_transparent_shader
{

inline constexpr char vsEntry[] = "VSMain";
inline constexpr char psEntry[] = "PSMain";
inline constexpr char vsProfile[] = "vs_5_0";
inline constexpr char psProfile[] = "ps_5_0";
// Preprocessor switches set per compile: TRANSPARENT_FAMILY to "1".."14" and
// TRANSPARENT_ONE_BONE to "0" (rigid) or "1" (one bone).
inline constexpr char familyDefine[] = "TRANSPARENT_FAMILY";
inline constexpr char influencesDefine[] = "TRANSPARENT_ONE_BONE";

// Palette capacity: 384 float4s, three rows per bone, 128 bones.
inline constexpr std::uint32_t kPaletteRows = 384;

inline constexpr char source[] = R"(
#ifndef TRANSPARENT_FAMILY
#define TRANSPARENT_FAMILY 1
#endif
#ifndef TRANSPARENT_ONE_BONE
#define TRANSPARENT_ONE_BONE 0
#endif

cbuffer TransparentConstants : register(b0)
{
    row_major float4x4 viewProjection;
    float4 ambient;
    float4 hemi;
    float4 sunDirection;
    float4 sunColor;
    float4 fogPlane;
    float4 fogColor;
    float4 flags;
    row_major float4x4 world;
    row_major float4x4 view;
    float4 eyeTime;
    float4 material;
    float4 actorParams;
    float4 affectParams;
    float4 hudParams;
    float4 hudDrops;
    float4 screen;
};

#if TRANSPARENT_ONE_BONE
cbuffer TransparentPalette : register(b1)
{
    float4 boneRows[384];
};
#endif

Texture2D<float4> baseTex : register(t0);
Texture2D<float4> hemiTex : register(t1);
Texture2D<float4> lightTex : register(t2);
TextureCube<float4> envCube : register(t3);

SamplerState levelSampler : register(s0);
SamplerState linearPointClamp : register(s1);
SamplerState trilinearWrap : register(s2);

precise float orderedDot4(precise float4 lhs, precise float4 rhs)
{
    precise float4 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumZW = product.z + product.w;
    return sumXY + sumZW;
}

float3 safeNormalize(float3 v)
{
    float lenSq = dot(v, v);
    return lenSq > 1.0e-12f ? v * rsqrt(lenSq) : float3(0.0f, 0.0f, 0.0f);
}

struct VSInput
{
    float3 position : POSITION0;
#if TRANSPARENT_FAMILY == 5
    float4 normal : NORMAL0;
    float4 tangent : TANGENT0;
    float4 binormal : BINORMAL0;
    int2 uv0 : TEXCOORD0;
    int2 uv1 : TEXCOORD1;
#else
    float2 uv : TEXCOORD0;
#if TRANSPARENT_ONE_BONE
    uint4 joints : BLENDINDICES0;
    float4 weights : BLENDWEIGHT0;
#endif
    float3 normal : NORMAL0;
#endif
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float2 lm : TEXCOORD1;
    float3 light : COLOR0;
    float3 hemiV : TEXCOORD2;
    float3 sunV : TEXCOORD3;
    float3 reflection : TEXCOORD4;
    float fade : TEXCOORD5;
    float fog : TEXCOORD6;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    output.position = float4(0.0f, 0.0f, 0.0f, 0.0f);
    output.uv = float2(0.0f, 0.0f);
    output.lm = float2(0.0f, 0.0f);
    output.light = float3(0.0f, 0.0f, 0.0f);
    output.hemiV = float3(0.0f, 0.0f, 0.0f);
    output.sunV = float3(0.0f, 0.0f, 0.0f);
    output.reflection = float3(0.0f, 0.0f, 0.0f);
    output.fade = 0.0f;
    output.fog = 0.0f;
#if TRANSPARENT_FAMILY == 5
    float3 localPos = input.position;
    float3 localN = 2.0f * input.normal.xyz - 1.0f;
    float4 worldPos = mul(float4(localPos, 1.0f), world);
    output.position = mul(worldPos, viewProjection);
    float3 N = safeNormalize(localN);
    output.uv = (float2(input.uv0) +
        float2(input.tangent.w, input.binormal.w)) / 1024.0f;
    output.lm = float2(input.uv1) / 32768.0f;
    output.hemiV = hemi.rgb * (0.5f + 0.5f * N.y);
    output.sunV = sunColor.rgb * dot(N, -sunDirection.xyz);
    float3 wsN = mul(float4(N, 0.0f), world).xyz;
    float3 viewDir = safeNormalize(worldPos.xyz - eyeTime.xyz);
    output.reflection = reflect(viewDir, safeNormalize(wsN));
    output.fog = saturate(dot(worldPos, fogPlane));
#else
    float3 localPos = input.position;
    float3 localN = input.normal;
#if TRANSPARENT_ONE_BONE
    // R4 skinning_1..4; unused slots carry weight zero.
    float3 skinnedPos = float3(0.0f, 0.0f, 0.0f);
    float3 skinnedN = float3(0.0f, 0.0f, 0.0f);
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        uint base = input.joints[k] * 3u;
        skinnedPos += input.weights[k] * float3(
            orderedDot4(float4(localPos, 1.0f), boneRows[base]),
            orderedDot4(float4(localPos, 1.0f), boneRows[base + 1u]),
            orderedDot4(float4(localPos, 1.0f), boneRows[base + 2u]));
        skinnedN += input.weights[k] * float3(
            orderedDot4(float4(localN, 0.0f), boneRows[base]),
            orderedDot4(float4(localN, 0.0f), boneRows[base + 1u]),
            orderedDot4(float4(localN, 0.0f), boneRows[base + 2u]));
    }
    localPos = skinnedPos;
    localN = skinnedN;
#endif
    float4 local4 = float4(localPos, 1.0f);
    float4 worldPos = mul(local4, world);
    output.position = mul(worldPos, viewProjection);
    float3 wsN = mul(float4(localN, 0.0f), world).xyz;
#if TRANSPARENT_FAMILY == 15
    output.reflection = wsN; // models_pda_screen.vs RDrops
#endif
    float3 normWsN = safeNormalize(wsN);
    float3 viewPos = mul(worldPos, view).xyz;
    float3 viewN = mul(float4(wsN, 0.0f), view).xyz;
    output.uv = input.uv;
#if TRANSPARENT_FAMILY == 1 || TRANSPARENT_FAMILY == 4 || TRANSPARENT_FAMILY == 6 || TRANSPARENT_FAMILY >= 11
    output.fade = abs(dot(safeNormalize(viewPos), safeNormalize(viewN)));
#endif
#if TRANSPARENT_FAMILY >= 8 && TRANSPARENT_FAMILY <= 10
    // R4 model_distort.vs: rim fade, fog from the model-space position.
    float facing = abs(dot(safeNormalize(viewPos), safeNormalize(viewN)));
    output.fade = 1.0f - facing;
#if TRANSPARENT_FAMILY == 8
    if (material.y != 0.0f)
        output.fade = facing; // model_distort_inv.vs
#endif
    // model_distort4ghost.vs: 1.3 times the same rim fade.
    if (material.w != 0.0f)
        output.fade *= material.w;
    output.fog = saturate(dot(local4, fogPlane));
#endif
#if TRANSPARENT_FAMILY == 2 || TRANSPARENT_FAMILY == 3
    float3 N =
#if TRANSPARENT_FAMILY == 2
        float3(0.0f, 1.0f, 0.0f);
#else
        normWsN;
#endif
    output.light = material.x * max(0.0f, N.y) * hemi.rgb + ambient.rgb +
        material.y * sunColor.rgb * saturate(dot(N, -sunDirection.xyz));
    float fog = saturate(dot(worldPos, fogPlane));
    if (flags.x != 0.0f)
    {
        float v = 1.0f - fog;
        float h = saturate((8.0f - localPos.y) / 16.0f);
        fog = 1.0f - saturate(
            v + h * h * (3.0f - 2.0f * h) * (v * 1.3f));
    }
    output.fog = fog;
#endif
#if TRANSPARENT_FAMILY == 2
    float3 viewDir = safeNormalize(worldPos.xyz - eyeTime.xyz);
    output.reflection = reflect(viewDir, normWsN);
#endif
#if TRANSPARENT_FAMILY == 6
    output.fog = saturate(dot(local4, fogPlane));
#endif
#endif
    return output;
}

// R4 `timers`: (t, 10t, t/10, sin t).
float4 timeWords()
{
    float t = eyeTime.w;
    return float4(t, t * 10.0f, t / 10.0f, sin(t));
}

float hudNoise(float2 co)
{
    return frac(sin(dot(co, float2(12.9898f, 78.233f))) * 43758.5453f) * 0.5f;
}

#if TRANSPARENT_FAMILY == 15
// screenspace_hud_raindrops.h ssfx_process_drops intensity (z); hudDrops.z
// carries ssfx_hud_drops_2.x.
float dropAmount(float4 droplets, float speed, float intensity)
{
    float dropsFrac = 1.0f - frac(droplets.w + hudDrops.x * speed);
    return saturate(dropsFrac * droplets.x - hudDrops.z) * intensity;
}
#endif

// Sight flicker during an emission (R4 random(timers.xz) > mig).
bool flicker()
{
    float4 t = timeWords();
    float h = frac(cos(dot(t.xz,
        float2(23.14069263277926, 2.665144142690225f))) * 12345.6789f);
    return h > 1.0f - 2.0f * affectParams.x;
}

float4 PSMain(VSOutput input) : SV_Target0
{
#if TRANSPARENT_FAMILY == 1
    float4 base = baseTex.Sample(levelSampler, input.uv);
    return float4(base.rgb, base.a * input.fade);
#elif TRANSPARENT_FAMILY == 4
    float4 base = baseTex.Sample(levelSampler, input.uv);
    float t = eyeTime.w;
    float affects = material.z;
    float h = frac(cos(dot(float2(t, t / 10.0f),
        float2(23.14069263277926, 2.665144142690225))) * 12345.6789f);
    float alpha = base.a * input.fade *
        (h > 1.0f - 2.0f * affects ? 0.0f : 1.0f);
    return float4(base.rgb, alpha);
#elif TRANSPARENT_FAMILY == 6
    float4 base = baseTex.Sample(trilinearWrap, input.uv);
    float fadeTerm = dot((input.fade * 0.9f).xxx, (0.33f).xxx);
    return float4(base.rgb, base.a * fadeTerm * input.fog * input.fog);
#elif TRANSPARENT_FAMILY == 8
    // R4 particle_hard.ps with c = fade; thermal hotness is not applied.
    float4 result = input.fade * baseTex.Sample(levelSampler, input.uv);
    clip(result.a - (0.01f / 255.0f));
    result.a *= input.fog * input.fog;
    return result;
#elif TRANSPARENT_FAMILY == 9 || TRANSPARENT_FAMILY == 10
    // R4 particle_distort.ps with s_distort = s_base.
    float4 base = baseTex.Sample(trilinearWrap, input.uv);
    float factor = base.a * dot(input.fade.xxx, (0.33f).xxx);
    return float4(base.rgb, factor * input.fog * input.fog);
#elif TRANSPARENT_FAMILY == 2
    float4 base = baseTex.Sample(levelSampler, input.uv);
    float3 b =
        lerp(envCube.Sample(linearPointClamp, input.reflection).rgb,
            base.rgb, base.a);
    float3 color = lerp(fogColor.rgb, input.light * b * 2.0f, input.fog);
    return float4(color, base.a * input.fog * input.fog);
#elif TRANSPARENT_FAMILY == 11
    // R4 models_condition.ps.
    float4 base = baseTex.Sample(levelSampler, input.uv);
    float wear = actorParams.z;
    base.a = input.uv.x < wear ? 1.0f : 0.0f;
    base.r += 0.5f < wear ? 0.0f : 0.5f;
    base.g -= 0.25f < wear ? 0.0f : 0.5f;
    base.rgb += hudNoise(input.uv * timeWords().z) *
        affectParams.x * affectParams.x * 30.0f;
    return base;
#elif TRANSPARENT_FAMILY == 12
    // R4 models_exohealth.ps.
    float4 t = timeWords();
    float problems = cos((frac(t.z * 4.0f) - 0.5f) * 3.1416f) * 2.0f - 0.8f;
    float band = 0.3f;
    float2 uv = input.uv;
    uv.y -= (affectParams.x > 0.15f && uv.x > problems - band && uv.x < problems + band) ?
        cos(4.71f * (uv.x - problems) / band) * sin(frac(t.z) * 6.2831f * 90.0f) *
            (affectParams.x / 10.0f) * (band - abs(uv.x - problems)) / band : 0.0f;
    float4 base = baseTex.Sample(levelSampler, uv);
    base.r += clamp(1.0f - actorParams.y, 0.0f, 0.5f) * base.a;
    base.g += clamp(0.5f - abs(actorParams.y - 0.5f), 0.0f, 0.5f) * base.a;
    base.rgb += hudNoise(uv * t.z) * affectParams.x * 2.0f;
    return float4(base.rgb, 1.0f);
#elif TRANSPARENT_FAMILY == 13
    // R4 models_lfo_light_dot_weapons.ps: screen-centred dot.
    float factor = screen.y / 2160.0f;
    factor = factor * (1.0f / (hudParams.z / 0.45f)) * 0.75f;
    float size = 512.0f * factor;
    float2 pos = input.position.xy - (screen.xy - size) / 2.0f;
    pos = (pos - 0.5f) / factor + 0.5f;
    float4 dot_ = baseTex.Load(int3(int2(pos), 0)) * hudParams.x;
    return float4(dot_.rgb, flicker() ? 0.0f : dot_.a);
#elif TRANSPARENT_FAMILY == 15
    // R4 models_pda_screen.ps without the emission glitches: the screen
    // texture (hemiTex, s_vp2) * 0.7 plus the drops' white; alpha is
    // m_affects.z (screen.z, the screen vision) plus that white. baseTex is fx\hud_rain.
    float4 layer0 = baseTex.Sample(levelSampler,
        (input.uv + float2(0.0f, -hudDrops.x * 0.01f)) * float2(1.5f, 0.75f));
    float4 layer1 = baseTex.Sample(levelSampler, input.uv * float2(5.0f, 3.0f));
    float amount = dropAmount(layer0, 0.1f, 0.2f) + dropAmount(layer1, 0.2f, 1.0f);
    amount *= saturate(input.reflection.y) * hudDrops.y;
    float extra = saturate(layer0.x + layer1.x) * amount * 0.25f;
    float3 vp2 = hemiTex.Sample(levelSampler, input.uv).rgb * 0.7f;
    if (screen.w > 0.41f)
        vp2 = float3(0.0f, 0.0f, 0.0f);
    return float4(vp2 + extra, screen.z + extra);
#elif TRANSPARENT_FAMILY == 14
    // R4 models_exoscreen.ps.
    float4 base = baseTex.Sample(levelSampler, input.uv);
    base.rgb += hudNoise(input.uv * timeWords().z) * affectParams.x * 2.0f;
    return float4(base.rgb, base.a * input.fade);
#elif TRANSPARENT_FAMILY == 3
    float4 base = baseTex.Sample(levelSampler, input.uv);
    float3 color = lerp(fogColor.rgb, input.light * base.rgb * 2.0f,
        input.fog);
    return float4(color, base.a * input.fog * input.fog);
#else
    float4 base = baseTex.Sample(levelSampler, input.uv);
    float3 b =
        lerp(envCube.Sample(linearPointClamp, input.reflection).rgb,
            base.rgb, base.a);
    float4 lmSample = lightTex.Sample(linearPointClamp, input.lm);
    float3 hemiSample = hemiTex.Sample(linearPointClamp, input.lm).rgb;
    float meanHemi =
        (hemiSample.r + hemiSample.g + hemiSample.b) * (1.0f / 3.0f);
    float3 light = ambient.rgb + lmSample.rgb +
        input.sunV * lmSample.a + input.hemiV * meanHemi;
    float3 color = lerp(fogColor.rgb, light * b * 2.0f, input.fog);
    return float4(color, base.a * input.fog * input.fog);
#endif
}

#if TRANSPARENT_FAMILY == 8
void PSHeat(VSOutput input, out float4 scene : SV_Target0, out float4 heat : SV_Target1)
{
    scene = PSMain(input);
    scene.a *= 1.0f - actorParams.y;
    heat = float4(0,0,actorParams.x,1);
}
#endif
)";

struct Constants
{
    level_forward_shader::Constants forward;
    float world[16];
    float view[16];
    float eyeTime[4];
    float material[4];
    float actorParams[4];
    float affectParams[4];
    float hudParams[4];
    float hudDrops[4];
    float screen[4];
};

static_assert(sizeof(Constants) == 416,
    "level_transparent_shader::Constants must be 416 bytes");
static_assert(sizeof(Constants) / sizeof(std::uint32_t) == 104,
    "transparent constants must hold 104 32-bit words");
static_assert(offsetof(Constants, forward) == 0,
    "forward must start at 0");
static_assert(offsetof(Constants, world) == 176,
    "world must start at 176");
static_assert(offsetof(Constants, view) == 240,
    "view must start at 240");
static_assert(offsetof(Constants, eyeTime) == 304,
    "eyeTime must start at 304");
static_assert(offsetof(Constants, material) == 320,
    "material must start at 320");
static_assert(offsetof(Constants, actorParams) == 336 && offsetof(Constants, screen) == 400,
    "sight words must start at 336");

} // namespace level_transparent_shader
