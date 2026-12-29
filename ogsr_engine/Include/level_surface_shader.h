#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "level_gloss.h"
#include "level_shadow_tree_shader.h"
#include "level_view.h"

namespace level_surface
{

// Reuse N7 wind constants and deformation in the deferred tree VS for
// MAIN and PiP. The shadow shader keeps its own register layout.
namespace pip_wind_shader
{
inline constexpr std::string_view shadowText = level_shadow_tree::source;
inline constexpr auto constantsBegin = shadowText.find("cbuffer TreeWind");
inline constexpr auto constantsEnd = shadowText.find("Texture2D albedoMap");
inline constexpr auto mathBegin = shadowText.find("float3 TreeTrunk(");
inline constexpr auto mathEnd = shadowText.find("TreeDepthOut VSMain(");
static_assert(constantsBegin < constantsEnd && constantsEnd < mathBegin &&
    mathBegin < mathEnd && mathEnd < shadowText.size());
inline constexpr auto constants = shadowText.substr(constantsBegin, constantsEnd - constantsBegin);
inline constexpr auto math = shadowText.substr(mathBegin, mathEnd - mathBegin);
inline constexpr char resources[] = R"(
Texture2D windWaves : register(t12);
SamplerState linearWrap : register(s2);
)";
} // namespace pip_wind_shader

// The HLSL SurfaceGloss branches below switch on these exact LEVELGBGLOSS
// mode words; they must track level_gloss::Mode, whose values never change.
static_assert(static_cast<std::uint32_t>(level_gloss::Mode::Flat) == 1u);
static_assert(static_cast<std::uint32_t>(level_gloss::Mode::Foliage) == 2u);
static_assert(static_cast<std::uint32_t>(level_gloss::Mode::Bump) == 3u);
static_assert(static_cast<std::uint32_t>(level_gloss::Mode::Detail) == 4u);
static_assert(static_cast<std::uint32_t>(level_gloss::Mode::DetailBump) == 5u);
static_assert(static_cast<std::uint32_t>(level_gloss::Mode::Terrain) == 6u);
static_assert(static_cast<std::uint32_t>(level_gloss::Mode::TerrainFlat) == 7u);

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
    uint hemiSource;
#else
    float2 pad;
#endif
    float3 sky;
    float fogNear;
    float3 fog;
    float fogFar;
    float3 sun;
#ifdef LEVEL_SURFACE_DEFERRED
    float staticArefFinalUv;
#else
    float padSun;
#endif
    float3 direction;
    float padDirection;
    float3 ambient;
    float padAmbient;
#ifdef LEVEL_SURFACE_DEFERRED
    row_major float4x4 view;
    uint glossMode;
    float glossScale;
    float floraGloss;
    float wetness;
#endif
};

Texture2D baseTexture : register(t0);
Texture2D maskTexture : register(t1);
Texture2D detailRTexture : register(t2);
Texture2D detailGTexture : register(t3);
Texture2D detailBTexture : register(t4);
Texture2D detailATexture : register(t5);
#ifdef LEVEL_SURFACE_DEFERRED
Texture2D hemiTexture : register(t6);
Texture2D glossTexture0 : register(t7);
Texture2D glossTexture1 : register(t8);
Texture2D glossTexture2 : register(t9);
Texture2D glossTexture3 : register(t10);
// Deferred-only height texture for static parallax (N7 M1 static parallax
// v1): pixel stage 2 of the same pass on Classic/Steep, the base texture
// everywhere else. Sampled with the existing s0.
Texture2D heightTexture : register(t11);
#endif
SamplerState smp_base : register(s0);
#ifdef LEVEL_SURFACE_DEFERRED
SamplerState smp_hemi : register(s1);
#endif
#ifdef LEVEL_SURFACE_DEFERRED
// SSFX_PUDDLES terrain (deffer_impl_flat.ps, settings_screenspace_PUDDLES.h
// defaults). enabled 0: the two slots hold the base texture and nothing changes.
cbuffer LevelPuddles : register(b3)
{
    float puddleRain;
    float puddleTime;
    float puddleEnabled;
    float puddlePad;
};
Texture2D puddlePerlinTexture : register(t13);
Texture2D puddleNormalTexture : register(t14);
// Rain splashes (s_rainsplash, smp_linear) and <terrain>_puddles_mask.
Texture2D puddleSplashTexture : register(t15);
Texture2D puddleMaskTexture : register(t16);
SamplerState puddleLinear : register(s3);
#endif
static float2 terrainRefraction = float2(0.0f, 0.0f);

struct VSInput
{
    float3 position : POSITION0;
    float4 normal : NORMAL0;
    float4 tangent : TANGENT0;
    float4 binormal : BINORMAL0;
    int2 texcoord : TEXCOORD0;
#if defined(LEVEL_SURFACE_DEFERRED) && !defined(LEVEL_SURFACE_UV28)
    int2 hemiCoord : TEXCOORD1;
#endif
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD1;
    float3 normal : TEXCOORD2;
    // Carry actual clip W explicitly because SV_Position does not guarantee
    // the same value through its system-semantic handling in every path.
    float viewDepth : TEXCOORD3;
#ifdef LEVEL_SURFACE_DEFERRED
    // Sourced hemisphere helpers: hemiVert carries the perspective-correct
    // vertex value (static normal alpha for source 0, tree
    // normal.w * instance3.z + instance3.w for source 3); hemiUv carries
    // the lightmap second-coordinate UV for source 1 (0,0 when the layout
    // has no second coordinate). Source 2 reads SurfaceAlbedo alpha.
    float hemiVert : TEXCOORD4;
    float2 hemiUv : TEXCOORD5;
    // Terrain basis only (2*.bgr-1, as normal); trees write zero.
    float3 tangent : TEXCOORD6;
    float3 binormal : TEXCOORD7;
    // Deferred-only view-space position (view matrix applied to the actual
    // world position, mesh or instance; clip arithmetic untouched). Feeds the
    // static parallax eye and distance test; sky and forward omit it.
    float3 viewPos : TEXCOORD8;
#endif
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
#ifdef LEVEL_SURFACE_DEFERRED
    output.hemiVert = input.normal.w;
#if defined(LEVEL_SURFACE_UV28)
    output.hemiUv = float2(0.0f, 0.0f);
#else
    output.hemiUv = float2(input.hemiCoord) / 32768.0f;
#endif
    output.tangent = 2.0f * input.tangent.bgr - 1.0f;
    output.binormal = 2.0f * input.binormal.bgr - 1.0f;
    // View-space position for parallax: the same actual world position that
    // feeds vp above, rotated by the lighting view matrix only.
    output.viewPos = mul(float4(input.position, 1.0f), view).xyz;
#endif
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
#ifdef LEVEL_SURFACE_DEFERRED
    float4 tangent : TANGENT0;
    float4 binormal : BINORMAL0;
#endif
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
#if defined(LEVEL_SURFACE_PIP_WIND_BRANCH)
    instancePosition += TreeBranches(input.instance1, instancePosition,
        instancePosition.y - input.instance1.w, texcoord.y);
#elif defined(LEVEL_SURFACE_PIP_WIND_TRUNK)
    float3 trunk = TreeTrunk(input.instance1.w, instancePosition.y - input.instance1.w);
    instancePosition.xz += trunk.xy;
#endif
    precise float3 objectNormal = 2.0f * input.normal.bgr - 1.0f;
    output.position = mul(float4(instancePosition, 1.0f), vp);
    output.texcoord = texcoord;
    output.normal = float3(
        orderedDot3(input.instance0.xyz, objectNormal),
        orderedDot3(input.instance1.xyz, objectNormal),
        orderedDot3(input.instance2.xyz, objectNormal));
    output.viewDepth = output.position.w;
#ifdef LEVEL_SURFACE_DEFERRED
    output.hemiVert = input.normal.w * input.instance3.z + input.instance3.w;
    output.hemiUv = float2(0.0f, 0.0f);
    // Deferred-only tree TBN: the same 2*.bgr-1 decode and instance-row
    // rotation as the mesh normal above; only modes 3-5 consume it.
    precise float3 objectTangent = 2.0f * input.tangent.bgr - 1.0f;
    precise float3 objectBinormal = 2.0f * input.binormal.bgr - 1.0f;
    output.tangent = float3(
        orderedDot3(input.instance0.xyz, objectTangent),
        orderedDot3(input.instance1.xyz, objectTangent),
        orderedDot3(input.instance2.xyz, objectTangent));
    output.binormal = float3(
        orderedDot3(input.instance0.xyz, objectBinormal),
        orderedDot3(input.instance1.xyz, objectBinormal),
        orderedDot3(input.instance2.xyz, objectBinormal));
    // View-space position for parallax: the actual instance world position
    // that feeds vp above, rotated by the lighting view matrix only.
    output.viewPos = mul(float4(instancePosition, 1.0f), view).xyz;
#endif
    return output;
}

#ifdef LEVEL_SURFACE_DEFERRED
// Sourced hemisphere and sourced gloss. hemiSource (b0 byte 92) selects:
// 0 vertex normal alpha (static input.normal.w, perspective-correct),
// 1 mean RGB of the hemi texture (lightmap second coordinate at byte 28
// scaled by 1/32768, uvOffset24 non-tree layout only; other layouts bind
// a legal zero UV through the separate UV28 compile), 2 terrain base
// texture alpha (SurfaceAlbedo preserved .a), 3 tree per-vertex
// normal.w * instance3.z + instance3.w interpolated by the rasterizer.
// Sourced gloss (N7 M1 static gloss v1): glossMode (b0 byte 240) carries
// View.staticGloss[draw.ordinal].mode (1 Flat, 2 Foliage, 3 Bump, 4 Detail,
// 5 DetailBump, 6 Terrain, 7 TerrainFlat, the level_gloss::Mode words);
// glossScale (byte 244) the binding scale, floraGloss (byte 248) the CPU
// lerp of dry/wet with the actual view wetness on Foliage, wetness
// (byte 252) the raw view wetness for the Foliage normal. Base bump red
// uses the final UV (modes 3-5); the detail factor (4-5) and all four
// terrain reds (6) use the scaled final UV. Gloss only, albedo untouched;
// normals live in PSMain (modes 2 and 6 below), never here.
float SurfaceGloss(float2 texcoord)
{
    if (glossMode == 1u)
        return 2.0f / 255.0f;
    if (glossMode == 2u)
        return floraGloss;
    if (glossMode == 3u)
        return glossTexture0.Sample(smp_base, texcoord).r;
    precise float2 detailUv = texcoord * glossScale;
    if (glossMode == 4u)
    {
        precise float red = glossTexture0.Sample(smp_base, texcoord).r;
        precise float alpha = glossTexture1.Sample(smp_base, detailUv).a;
        return red * alpha * 2.0f;
    }
    if (glossMode == 5u)
    {
        precise float red = glossTexture0.Sample(smp_base, texcoord).r;
        precise float redBump = glossTexture1.Sample(smp_base, detailUv).r;
        return red * redBump * 2.0f;
    }
    if (glossMode == 6u)
    {
        precise float4 reds = float4(
            glossTexture0.Sample(smp_base, detailUv).r,
            glossTexture1.Sample(smp_base, detailUv).r,
            glossTexture2.Sample(smp_base, detailUv).r,
            glossTexture3.Sample(smp_base, detailUv).r);
        precise float4 mask = maskTexture.Sample(smp_base, texcoord);
        precise float maskSum = mask.r + mask.g + mask.b + mask.a;
        precise float gloss = 0.0f;
        [branch] if (maskSum > 0.0f)
        {
            gloss = (reds.r * mask.r + reds.g * mask.g +
                reds.b * mask.b + reds.a * mask.a) / maskSum;
        }
        return gloss;
    }
    if (glossMode == 7u)
        return 0.001f;
    return 0.0f;
}

// Static parallax (N7 M1 static parallax v1). Deferred geometry only: the b0
// atmosphere bytes carry the parallax words on geometry draws (sky binds the
// same struct with the real atmosphere and never reads these aliases):
//   bytes 96..108  sky.rgb + fogNear  -> pom x, y, z, w (Steep only)
//   bytes 112..116  fog.r              -> parallaxHeight (Classic only)
//   bytes 116..120  fog.g              -> parallax mode as float (0/1/2)
// Every other atmosphere byte keeps the real atmosphere. The numeric mode
// words track level_gloss::Parallax (0 None, 1 Classic, 2 Steep).
float ParallaxMode()
{
    return fog.g;
}

float4 ParallaxPom()
{
    return float4(sky, fogNear);
}

float ParallaxHeight()
{
    return fog.r;
}

// Classic bump offset (mode 1): height from t11 alpha at the original UV,
// offset = (H * parallaxHeight - 0.5 * parallaxHeight) * eye.xy.
float2 ClassicParallaxUv(float2 uv, float3 eye, float parallaxHeight, out float heightOut)
{
    precise float height = heightTexture.Sample(smp_base, uv).a;
    heightOut = height;
    precise float biased = height * parallaxHeight - 0.5f * parallaxHeight;
    return uv + biased * eye.xy;
}

// Steep POM offset (mode 2): bounded 40-step march from height 0.5/layer 0
// with explicit-lod fetches (no derivatives), then one interpolation step.
// Samples t11 alpha; the AO height is read separately at the final UV.
float2 SteepParallaxUv(float2 uv, float3 eye, float viewZ, float4 pom)
{
    float2 finalUv = uv;
    precise float absEyeZ = abs(eye.z);
    precise float stepCount = lerp(pom.x, 3.0f, absEyeZ);
    // pom.x 0 at a grazing eye has no step: keep the original UV.
    [branch] if (viewZ < pom.y && stepCount > 1e-4f)
    {
        precise float stepSize = 0.5f / stepCount;
        precise float distAtt = 1.0f -
            smoothstep(0.8f * pom.y, pom.y, viewZ);
        precise float2 duv = stepSize * eye.xy / (absEyeZ + 0.41f) *
            pom.z * distAtt;
        precise float prevHeight = 0.0f;
        precise float height = 0.5f;
        precise float layer = 0.0f;
        precise float2 walkUv = uv;
        for (int step = 0; step < 40; ++step)
        {
            prevHeight = height;
            walkUv -= duv;
            layer += stepSize;
            height = 0.5f -
                heightTexture.SampleLevel(smp_base, walkUv, 0).a;
            [branch] if (height < layer)
                break;
        }
        precise float denom =
            (height - layer) - saturate(prevHeight - layer + stepSize);
        // Exact-zero guard with a finite fallback: a zero denominator
        // keeps the last marched UV instead of producing a NaN.
        precise float t = 0.0f;
        [branch] if (denom != 0.0f)
            t = (height - layer) / denom;
        finalUv = walkUv + t * duv;
    }
    return finalUv;
}
#endif
)"
R"(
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
        precise float2 detailUv = texcoord * scale + terrainRefraction;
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
)"
R"(
#ifdef LEVEL_SURFACE_DEFERRED
// Tangent-space eye: the view-space TBN (world-to-view rotation of the
// interpolated original basis) dotted with the direction to the eye,
// normalized locally. A zero or degenerate vector yields float3(0,0,1),
// hence no UV shift and no NaN; the shared normalized() fallback (0,1,0)
// is not used here because its nonzero XY would shift the UV. Lives here,
// after normalized.
float3 ParallaxEye(float3 viewPos, float3 worldT, float3 worldB, float3 worldN)
{
    precise float3 viewT = mul(worldT, (float3x3)view);
    precise float3 viewB = mul(worldB, (float3x3)view);
    precise float3 viewN = mul(worldN, (float3x3)view);
    precise float3 toEye = -viewPos;
    precise float3 eye = float3(
        orderedDot3(viewT, toEye),
        orderedDot3(viewB, toEye),
        orderedDot3(viewN, toEye));
    precise float lengthSquared = orderedDot3(eye, eye);
    precise float3 result = float3(0.0f, 0.0f, 1.0f);
    [branch] if (lengthSquared > 0.000000000001f)
    {
        result = eye * rsqrt(lengthSquared);
    }
    return result;
}

)"
R"(
// R4 deffer_terrain_high_flat TerrainParallax: xy the shifted S.tc, z the height;
// initial is the unshifted height R4 takes its AO from. TERRAIN_POM_PLANE 0.5.
float3 TerrainLayer(Texture2D heights, float2 tc, float mask, float offset,
    float2 tcStep, float stepSize, bool march, out float initial)
{
    initial = saturate(heights.Sample(smp_base, tc).a + offset);
    [branch] if (!march || mask <= 0.0f)
        return float3(tc, initial);
    float2 parallaxTc = tc;
    float currStep = 0.0f;
    float prevHeight = 0.0f;
    float currHeight = 0.5f - initial * mask;
    float prevSam = 0.0f;
    float currSam = initial;
    uint count = 0u;
    do
    {
        prevHeight = currHeight;
        prevSam = currSam;
        parallaxTc -= tcStep;
        currStep += stepSize;
        currSam = saturate(heights.SampleLevel(smp_base, parallaxTc, 0).a + offset);
        currHeight = 0.5f - currSam * mask;
    } while (currHeight > currStep && ++count < 64u);
    [branch] if (fogNear != 0.0f) // refine
    {
        parallaxTc += tcStep;
        currStep -= stepSize;
        currHeight = prevHeight;
        stepSize /= 3.0f;
        tcStep /= 3.0f;
        count = 0u;
        do
        {
            prevHeight = currHeight;
            prevSam = currSam;
            parallaxTc -= tcStep;
            currStep += stepSize;
            currSam = saturate(heights.SampleLevel(smp_base, parallaxTc, 0).a + offset);
            currHeight = 0.5f - currSam * mask;
        } while (currHeight >= currStep && ++count < 64u);
    }
    float currentDiff = currHeight - currStep;
    float ratio = currentDiff / (currentDiff - saturate(prevHeight - currStep + stepSize));
    return float3(lerp(parallaxTc, parallaxTc + tcStep, ratio), lerp(currSam, prevSam, ratio));
}

)"
R"(
struct TerrainHighResult
{
    float3 albedo;
    float3 normal; // tangent space, unnormalized
    float gloss;
    float depth;
    float weight; // mask sum; zero keeps the mesh material
};

// R4 deffer_terrain_high_flat without puddles. Geometry draws carry no lighting:
// direction+padDirection hold ssfx_terrain_offset, padAmbient the path (2 shifted,
// 3 unshifted colour). Depth: d1 = -0.11 (1 - 1.5 h) along the eye ray by d1 / min(dot(ray, N), -0.3).
TerrainHighResult TerrainHigh(float2 texcoord, float3 viewPos, float3 T, float3 B, float3 N, float viewDepth)
{
    float4 terrainOffset = float4(direction, padDirection);
    float4 mask = maskTexture.Sample(smp_base, texcoord);
    float sum = mask.r + mask.g + mask.b + mask.a;
    mask = sum > 0.0f ? mask / sum : float4(0.0f, 0.0f, 0.0f, 0.0f);
    float2 tc = texcoord * scale;
    float3 eye = ParallaxEye(viewPos, T, B, N);
    float stepSize = 0.5f * rcp(lerp(sky.x, 3.0f, abs(eye.z)));
    float2 viewDir = eye.xy / (abs(eye.z) + 0.41f);
    float attenuation = 1.0f - smoothstep(16.0f, 20.0f, viewPos.z); // TERRAIN_POM_RANGE 20
    float2 tcStep = stepSize * viewDir * sky.z * attenuation;
    bool march = viewPos.z < sky.y;
    float4 initial;
    float3 r = TerrainLayer(detailRTexture, tc, mask.r, terrainOffset.r, tcStep, stepSize, march, initial.r);
    float3 g = TerrainLayer(detailGTexture, tc, mask.g, terrainOffset.g, tcStep, stepSize, march, initial.g);
    float3 b = TerrainLayer(detailBTexture, tc, mask.b, terrainOffset.b, tcStep, stepSize, march, initial.b);
    float3 a = TerrainLayer(detailATexture, tc, mask.a, terrainOffset.a, tcStep, stepSize, march, initial.a);
    float height = dot(float4(r.z, g.z, b.z, a.z), mask);
    if (padAmbient > 2.5f) // test switch: material at the unshifted coordinate
        r.xy = g.xy = b.xy = a.xy = tc;
    float4 lit = 1.0f - (0.125f - initial * initial * 0.125f); // TERRAIN_POM_AO
    float3 detail = detailRTexture.Sample(smp_base, r.xy).rgb * lit.r * mask.r +
        detailGTexture.Sample(smp_base, g.xy).rgb * lit.g * mask.g +
        detailBTexture.Sample(smp_base, b.xy).rgb * lit.b * mask.b +
        detailATexture.Sample(smp_base, a.xy).rgb * lit.a * mask.a;
    float4 nr = glossTexture0.Sample(smp_base, r.xy);
    float4 ng = glossTexture1.Sample(smp_base, g.xy);
    float4 nb = glossTexture2.Sample(smp_base, b.xy);
    float4 na = glossTexture3.Sample(smp_base, a.xy);
    TerrainHighResult result;
    result.albedo = detail * baseTexture.Sample(smp_base, texcoord).rgb * 2.0f;
    result.normal = (nr.abg * 2.0f - 1.0f) * mask.r + (ng.abg * 2.0f - 1.0f) * mask.g +
        (nb.abg * 2.0f - 1.0f) * mask.b + (na.abg * 2.0f - 1.0f) * mask.a;
    result.gloss = dot(float4(nr.r, ng.r, nb.r, na.r), mask);
    float3 ray = normalize(viewPos);
    float3 geometric = normalized(mul(N, (float3x3)view));
    result.depth = viewDepth + ray.z * (-0.11f * (1.0f - height * 1.5f) / min(dot(ray, geometric), -0.3f));
    result.weight = sum;
    return result;
}
#endif

#ifdef LEVEL_SURFACE_DEFERRED
// ssfx_process_ripples (screenspace_common_ripples.h); layer: x fade, yz normal,
// w time offset. Intensity 1, ripple frequency 10.
float2 PuddleSplashLayer(float4 ripples, float speed)
{
    float phase = frac(ripples.w + puddleTime * speed);
    float ring = clamp((phase - 1.0f + ripples.x) * 10.0f, 0.0f, 4.0f);
    float amount = saturate(0.7f - phase) * ripples.x * sin(ring * 3.141592f) *
        smoothstep(4.0f, 0.0f, ring);
    return (ripples.yz * 2.0f - 1.0f) * amount;
}
#endif

PSOutput PSMain(VSOutput input)
{
#ifdef LEVEL_SURFACE_DEFERRED
    // Geometry G-buffer writer: no baked N4 lighting and no diagnostic
    // tint. Static draws are already world-space (positions go straight
    // into vp, tree normals are rotated by the instance world rows), so
    // the row-vector view rotation yields the view-space normal the
    // level_gbuffer packer expects. PackPosition comes from the prepended
    // level_gbuffer::source, never duplicated here.
    // Static parallax (Classic 1 / Steep 2 via the b0 fog.g word, 0 None):
    // final UV plus the G-buffer height H. The draw-uniform branches below
    // keep implicit derivatives defined (no Sample sits in a
    // pixel-varying conditional); steep marching uses explicit lod only.
    precise float parallaxWord = ParallaxMode();
    precise float2 finalUv = input.texcoord;
    precise float parallaxH = 0.0f;
    [branch] if (parallaxWord == 1.0f)
    {
        precise float3 parallaxEye =
            ParallaxEye(input.viewPos, input.tangent, input.binormal, input.normal);
        finalUv = ClassicParallaxUv(input.texcoord, parallaxEye,
            ParallaxHeight(), parallaxH);
    }
    else if (parallaxWord == 2.0f)
    {
        precise float4 pom = ParallaxPom();
        precise float3 parallaxEye =
            ParallaxEye(input.viewPos, input.tangent, input.binormal, input.normal);
        finalUv = SteepParallaxUv(input.texcoord, parallaxEye, input.viewPos.z, pom);
        // Steep height and AO at all ranges: scalar first component, then
        // albedo *= lerp(1, saturate((H + 0.15) * 2), pom.w).
        parallaxH = heightTexture.Sample(smp_base, finalUv).r;
    }
)"
R"(
    // Terrain puddles, before the albedo because of the refraction offset.
    // Mask: 1 - <terrain>_puddles_mask red; a terrain without one binds R4's
    // missing-texture placeholder.
    float puddles = 0.0f;
    float3 puddleRipples = float3(0.0f, 0.0f, 0.0f);
    {
        float rainAmount = saturate(puddleRain * 1.5f);
        float anim = puddleTime * (0.01f + rainAmount * 0.008f);
        float perlin = puddlePerlinTexture.Sample(smp_base, input.texcoord * 15.0f).r;
        float3 wave0 = puddleNormalTexture.Sample(smp_base, input.texcoord * 140.0f + float2(0.0f, anim)).rgb;
        float3 wave1 = puddleNormalTexture.Sample(smp_base, input.texcoord * 140.0f - float2(0.33f, anim)).rgb;
        float2 splashUv = input.texcoord * (140.0f * 1.3f);
        float4 splash0 = puddleSplashTexture.Sample(puddleLinear, splashUv);
        float4 splash1 = puddleSplashTexture.Sample(puddleLinear, splashUv * 0.61f + float2(0.5f, 0.25f));
        float4 splash2 = puddleSplashTexture.Sample(puddleLinear, splashUv * 0.87f + float2(0.31f, 0.5f));
        float maskRed = puddleMaskTexture.Sample(smp_base, input.texcoord).r;
        float wet = saturate(wetness);
        [branch] if (puddleEnabled > 0.0f && glossMode == 6u && kind == 2u && padAmbient < 1.5f &&
            wet > 0.0f && input.viewPos.z < 100.0f)
        {
            float3 ground = normalized(input.normal);
            puddles = saturate((perlin - 0.12f) * wet);
            puddles *= saturate((max(ground.x, ground.y) - 0.997f) * 102.997f) * (1.0f - maskRed);
            puddles = smoothstep(0.0f, 0.09f, puddles);
            if (puddleRain > 0.0f && input.viewPos.z < 25.0f)
            {
                puddleRipples = (wave0 + wave1) - 1.0f;
                puddleRipples *= saturate(0.05f + rainAmount * 0.1f) * 0.666f;
                // ssfx_rain_ripples: three layers, gone at 15 m.
                float falloff = 15.0f - input.viewPos.z;
                if (falloff > 0.0f)
                {
                    float2 rings = PuddleSplashLayer(splash0, 1.05f * 0.85f) +
                        PuddleSplashLayer(splash1, 1.31f * 0.85f) +
                        PuddleSplashLayer(splash2, 1.58f * 0.85f);
                    rings = clamp(rings * (falloff * 0.0666f), -1.0f, 1.0f);
                    puddleRipples.xy += rings * (puddleRain * 3.0f * 0.333f);
                }
            }
            terrainRefraction = puddleRipples.xy * (0.15f * smoothstep(0.6f, 0.8f, wet * puddles));
        }
    }
    // Confirmed static AREF clips the shifted base sample as in R4 sload.
    // Other cutouts use the mesh UV for coverage. Both branches are draw-uniform.
    float4 albedo;
    [branch] if (kind == 3u)
    {
        albedo = baseTexture.Sample(smp_base, finalUv);
        float coverage = albedo.a;
        [branch] if (staticArefFinalUv == 0.0f)
            coverage = baseTexture.Sample(smp_base, input.texcoord).a;
        clip(coverage - alphaRef);
    }
    else if (glossMode == 7u)
    {
        // R4 deffer_impl_flat has no USE_TDETAIL at distance (GPT-6.3 Astra).
        albedo = baseTexture.Sample(smp_base, finalUv);
    }
    else
    {
        albedo = SurfaceAlbedo(finalUv);
    }
    // Static-detail samples hoisted above every data-dependent branch so
    // implicit derivatives stay defined: t7 base bump at the final UV
    // (modes 3-5 tangent-space base, gloss red unchanged), t8 detail at
    // the scaled final UV (mode 4 albedo/gloss, mode 5 normal), t9 detail
    // image at the scaled final UV (mode 5 and Flat-detail albedo), t10
    // correction at the scaled final UV (mode 5 normal). Slots a mode does
    // not use bind the base texture, so the extra fetches stay legal on
    // every mode.
    precise float2 scaledUv = finalUv * glossScale;
    precise float4 baseBump = glossTexture0.Sample(smp_base, finalUv);
    precise float4 scaledDetail = glossTexture1.Sample(smp_base, scaledUv);
    precise float4 detailImage = glossTexture2.Sample(smp_base, scaledUv);
    precise float4 detailCorrection = glossTexture3.Sample(smp_base, scaledUv);
    // Static detail albedo: mode 4 reads t8, mode 5 and Flat-detail mode 1
    // (glossScale carries the real detail scale there, 0 when plain) read
    // t9; rgb only, alpha and the kind-3 cutout above stay untouched.
    if (glossMode == 4u)
        albedo.rgb *= 2.0f * scaledDetail.rgb;
    else if (glossMode == 5u)
        albedo.rgb *= 2.0f * detailImage.rgb;
    else if (glossMode == 1u && glossScale > 0.0f)
        albedo.rgb *= 2.0f * detailImage.rgb;
    // Steep AO at all ranges (draw-uniform branch, no extra fetch: parallaxH
    // already holds the final-UV height above).
    [branch] if (parallaxWord == 2.0f)
    {
        precise float4 pomAo = ParallaxPom();
        albedo.rgb *= lerp(1.0f,
            saturate((parallaxH + 0.15f) * 2.0f), pomAo.w);
    }
    // Static normals: Foliage (2) and Terrain (6) build the world-space
    // vector below; Bump (3), Detail (4) and DetailBump (5) build the
    // tangent-space base from t7 at the final UV, Mode 5 blending
    // the scaled detail normal d = (2*t8.abg-1)+(2*t10.rgb-1) as
    // normalize(base.xy+d.xy, base.z*d.z), the sload NormalBlend with unit
    // strengths. Every blend rotates by the interpolated TBN exactly like
    // mode 6. Other modes keep the mesh normal. Shared view rotation
    // and normalize: ID/raster/clip/Z/zw/albedo/gloss/alpha exact.
    // r_terrain_parallax_enable: near terrain samples at its POM coordinates.
    TerrainHighResult high = (TerrainHighResult)0;
    bool isHigh = padAmbient > 1.5f && glossMode == 6u && kind == 2u;
    [branch] if (isHigh)
    {
        high = TerrainHigh(input.texcoord, input.viewPos, input.tangent,
            input.binormal, input.normal, input.viewDepth);
        if (high.weight > 0.0f)
            albedo.rgb = high.albedo;
    }
    precise float3 rawNormal = input.normal;
    if (glossMode == 2u)
    {
        // Foliage (t7 = foliageNormal, no gloss stage here): XY =
        // sample.ab*2-1, +0.02 both, *max(5*wetness,3). World-space;
        // mesh/instance rotation never applies.
        precise float4 foliageSample =
            glossTexture0.Sample(smp_base, input.texcoord);
        precise float2 foliageXY = foliageSample.ab * 2.0f - 1.0f + 0.02f;
        foliageXY *= max(5.0f * wetness, 3.0f);
        rawNormal = float3(foliageXY.x, 1.0f, foliageXY.y);
    }
    else if (glossMode == 6u)
    {
        // Terrain dry normals: mask/sum weights, t7..t10 at gloss UV,
        // .abg-.5 blended, XY*.6; world = T*x+B*y+N*z. Zero mask or
        // degenerate blend keeps the mesh normal.
        precise float2 terrainUv = input.texcoord * glossScale;
        // Hoisted above the data-dependent branch: implicit-derivative
        // Sample needs defined quad derivatives; the optimizer folds these
        // with the identical mode-6 gloss reds.
        precise float4 terrainSample0 = glossTexture0.Sample(smp_base, terrainUv);
        precise float4 terrainSample1 = glossTexture1.Sample(smp_base, terrainUv);
        precise float4 terrainSample2 = glossTexture2.Sample(smp_base, terrainUv);
        precise float4 terrainSample3 = glossTexture3.Sample(smp_base, terrainUv);
        precise float4 terrainMask = maskTexture.Sample(smp_base, input.texcoord);
        precise float terrainSum =
            terrainMask.r + terrainMask.g + terrainMask.b + terrainMask.a;
        [branch] if (terrainSum > 0.0f)
        {
            precise float4 terrainWeights = terrainMask / terrainSum;
            precise float3 terrainMix =
                (terrainSample0.abg - 0.5f) * terrainWeights.r +
                (terrainSample1.abg - 0.5f) * terrainWeights.g +
                (terrainSample2.abg - 0.5f) * terrainWeights.b +
                (terrainSample3.abg - 0.5f) * terrainWeights.a;
            terrainMix.xy *= 0.6f;
            precise float3 terrainNormal = input.tangent * terrainMix.x +
                input.binormal * terrainMix.y + input.normal * terrainMix.z;
            [branch] if (orderedDot3(terrainNormal, terrainNormal) > 0.000000000001f)
            {
                rawNormal = terrainNormal;
            }
        }
    }
    else if (glossMode == 3u || glossMode == 4u || glossMode == 5u)
    {
        // Bump/detail tangent-space path (t7 base at the unscaled UV, t8
        // and t10 at the scaled UV): Mode 5 blends the detail normal over
        // the base, modes 3-4 keep the base. A zero or degenerate blend
        // keeps the mesh normal, exactly like the terrain path above.
        precise float3 tangentBase = baseBump.abg * 2.0f - 1.0f;
        if (glossMode == 5u)
        {
            // Detail normal blend with the shared safe fallback: a zero or
            // degenerate blend vector keeps the base instead of producing
            // a NaN through a bare normalize.
            precise float3 detailBlend =
                (2.0f * scaledDetail.abg - 1.0f) +
                (2.0f * detailCorrection.rgb - 1.0f);
            precise float3 blended = float3(tangentBase.xy + detailBlend.xy,
                tangentBase.z * detailBlend.z);
            [branch] if (orderedDot3(blended, blended) > 0.000000000001f)
            {
                tangentBase = blended * rsqrt(orderedDot3(blended, blended));
            }
        }
        precise float3 bentNormal = input.tangent * tangentBase.x +
            input.binormal * tangentBase.y + input.normal * tangentBase.z;
        [branch] if (orderedDot3(bentNormal, bentNormal) > 0.000000000001f)
        {
            rawNormal = bentNormal;
        }
    }
    if (isHigh && high.weight > 0.0f)
    {
        float3 bent = input.tangent * high.normal.x + input.binormal * high.normal.y +
            input.normal * high.normal.z;
        rawNormal = orderedDot3(bent, bent) > 0.000000000001f ? bent : input.normal;
    }
    [branch] if (puddles > 0.0f)
    {
        albedo.rgb = lerp(albedo.rgb, albedo.rgb * float3(0.66f, 0.63f, 0.6f), puddles);
        // R4 lerps its unnormalized normal, unpacked with 4v-2: twice this one.
        rawNormal = lerp(rawNormal * 2.0f, float3(puddleRipples.x, 1.0f, puddleRipples.y), puddles);
    }
    precise float3 worldNormal = normalized(rawNormal);
    precise float3 viewNormal = normalized(mul(worldNormal, (float3x3)view));
    float hemi = input.hemiVert;
    if (hemiSource == 1u)
    {
        precise float3 hemiSample = hemiTexture.Sample(smp_hemi, input.hemiUv).rgb;
        hemi = (hemiSample.r + hemiSample.g + hemiSample.b) * (1.0f / 3.0f);
    }
    else if (hemiSource == 2u)
    {
        hemi = albedo.a;
    }
    PSOutput output;
    output.id = visual + 1u;
    float surfaceGloss = SurfaceGloss(finalUv);
    if (isHigh && high.weight > 0.0f)
        surfaceGloss = high.gloss;
    if (puddles > 0.0f)
        surfaceGloss = lerp(surfaceGloss, 0.95f, min(puddles, 0.5f));
    output.albedoGloss = float4(albedo.rgb, surfaceGloss);
    // Packed depth: the interpolated clip W plus the final normalized
    // view-space normal z times the parallax height times 0.05. Hardware
    // depth still comes from SV_Position, untouched above.
    // Flat statics and distant terrain (deffer_base_flat, deffer_impl_flat) move
    // by half of def_virtualh; bump statics by their parallax height.
    precise float virtualH = parallaxH;
    if (padAmbient != 0.0f && (glossMode == 1u || glossMode == 7u ||
        (glossMode == 6u && padAmbient < 1.5f)))
        virtualH = 0.5f;
    precise float packedDepth =
        input.viewDepth + viewNormal.z * virtualH * 0.05f;
    if (isHigh)
        packedDepth = high.depth;
    output.positionData =
        PackPosition(viewNormal, packedDepth, hemi, materialValue);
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

)"
R"(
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
// plus the sourced gloss row at byte 240 (256 bytes total), bit-copied from
// view.lighting.view with the standard headers only, except byte 88 which
// carries the sourced material float (View.staticMaterial[draw.ordinal])
// as materialValue and byte 92 which carries the level_hemi source word as
// hemiSource. Bytes 240..255 carry the sourced gloss words
// (View.staticGloss[draw.ordinal]): glossMode, glossScale, floraGloss and
// the raw view wetness (view.lighting.wetness) as wetness. On geometry draws
// only (never sky), the atmosphere bytes additionally carry the static
// parallax words (View.staticGloss[draw.ordinal] parallax state): bytes
// 96..108 (sky.rgb) carry pom x, y, z, byte 108 (fogNear) carries pom w,
// byte 112 (fog.r) carries parallaxHeight (Classic only, else 0) and byte
// 116 (fog.g) carries the parallax mode as float (0 None, 1 Classic,
// 2 Steep, tracking level_gloss::Parallax). Byte 140 (padSun) carries the
// staticArefFinalUv flag on geometry draws. The sky PSO binds the same struct with the
// real atmosphere untouched. The caller requires a lit view with an active
// validated level_lighting stream; Constants above stays the forward-mode
// struct and is untouched.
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
    std::uint32_t hemiSource;
    level_view::Atmosphere atmosphere;
    float view[16];
    std::uint32_t glossMode;
    float glossScale;
    float floraGloss;
    float wetness;
};

static_assert(sizeof(DeferredConstants) == 256);
static_assert(offsetof(DeferredConstants, viewProjection) == 0);
static_assert(offsetof(DeferredConstants, materialValue) == 88);
static_assert(offsetof(DeferredConstants, hemiSource) == 92);
static_assert(offsetof(DeferredConstants, atmosphere) == 96);
static_assert(offsetof(DeferredConstants, atmosphere) +
    offsetof(level_view::Atmosphere, padSun) == 140);
// Static parallax byte layout inside the atmosphere mirror above: sky.rgb at
// +0, fogNear at +12, fog[0] at +16, fog[1] at +20.
static_assert(offsetof(level_view::Atmosphere, sky) == 0);
static_assert(offsetof(level_view::Atmosphere, fogNear) == 12);
static_assert(offsetof(level_view::Atmosphere, fog) == 16);
static_assert(offsetof(DeferredConstants, view) == 176);
static_assert(offsetof(DeferredConstants, glossMode) == 240);
static_assert(offsetof(DeferredConstants, glossScale) == 244);
static_assert(offsetof(DeferredConstants, floraGloss) == 248);
static_assert(offsetof(DeferredConstants, wetness) == 252);

} // namespace level_surface
