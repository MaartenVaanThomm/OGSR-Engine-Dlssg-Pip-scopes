#ifndef SHADOW_H
#define SHADOW_H

#include "common.h"

Texture2D s_smap : register(ps, t0); // 2D/cube shadowmap

SamplerComparisonState smp_smap; //	Special comare sampler
sampler smp_jitter;

uniform float4 ssfx_shadow_bias;

Texture2D jitter0;
Texture2D jitter1;

#define PCSS_PIXEL int(4)
#define PCSS_STEP int(2)
#define PCSS_PIXEL_MIN float(1.0)
#define PCSS_SUN_WIDTH float(150.0)

float sample_hw_pcf(float4 tc, float4 shift)
{
    // Simp: TODO: может быть попробовать тут 1.0? Код юзается в volumetric_sun и rain_patch_normal
    // #ifndef USE_ULTRA_SHADOWS
    static const float KERNEL = 0.6f;
    // #else
    //     static const float KERNEL = 1.0f;
    // #endif
    static const float ts = KERNEL / float(SMAP_size);

    tc.xyz /= tc.w;
    tc.xy += shift.xy * ts;

    return s_smap.SampleCmpLevelZero(smp_smap, tc.xy, tc.z).x;
}

// PCSS shadows
static const float2 poissonDisk[32] = {
    float2(0.0617981, 0.07294159),  float2(0.6470215, 0.7474022),   float2(-0.5987766, -0.7512833), float2(-0.693034, 0.6913887),   float2(0.6987045, -0.6843052),
    float2(-0.9402866, 0.04474335), float2(0.8934509, 0.07369385),  float2(0.1592735, -0.9686295),  float2(-0.05664673, 0.995282),  float2(-0.1203411, -0.1301079),
    float2(0.1741608, -0.1682285),  float2(-0.09369049, 0.3196758), float2(0.185363, 0.3213367),    float2(-0.1493771, -0.3147511), float2(0.4452095, 0.2580113),
    float2(-0.1080467, -0.5329178), float2(0.1604507, 0.5460774),   float2(-0.4037193, -0.2611179), float2(0.5947998, -0.2146744),  float2(0.3276062, 0.9244621),
    float2(-0.6518704, -0.2503952), float2(-0.3580975, 0.2806469),  float2(0.8587891, 0.4838005),   float2(-0.1596546, -0.8791054), float2(-0.3096867, 0.5588146),
    float2(-0.5128918, 0.1448544),  float2(0.8581337, -0.424046),   float2(0.1562584, -0.5610626),  float2(-0.7647934, 0.2709858),  float2(-0.3090832, 0.9020988),
    float2(0.3935608, 0.4609676),   float2(0.3929337, -0.5010948),
};

// Quality tokens --Fine
#if !defined(SUN_QUALITY)
#define PCSS_NUM_SAMPLES int(1)
#elif SUN_QUALITY == 1
#define PCSS_NUM_SAMPLES int(8)
#elif SUN_QUALITY == 2
#define PCSS_NUM_SAMPLES int(12)
#elif SUN_QUALITY == 3
#define PCSS_NUM_SAMPLES int(20)
#elif (SUN_QUALITY == 4 || SUN_QUALITY == 5)
#define PCSS_NUM_SAMPLES int(32)
#endif

float shadow_pcss(float4 tc)
{
    // - Small modification to fix flickering and black squares.
    // - Added a extra performance option with lower SUN_QUALITY settings.
    // - Extended the blocker search from 3x3 to 4x4 for better results.
    // https://www.moddb.com/mods/stalker-anomaly/addons/screen-space-shaders/

    tc.xyz /= tc.w;

#if SUN_QUALITY > 3 // Blocker search ( Penumbra ) and filter

    int3 uv = int3(tc.xy * float(SMAP_size), 0);
    float zBlock = tc.z - 0.0001;
    float avgBlockerDepth = 0.0;
    float blockerCount = 0.0;

    [unroll] for (int row = -PCSS_PIXEL; row <= PCSS_PIXEL; row += PCSS_STEP)
    {
        [unroll] for (int col = -PCSS_PIXEL; col <= PCSS_PIXEL; col += PCSS_STEP)
        {
            float shadowMapDepth = s_smap.Load(uv, int2(col, row)).x;
            float b1 = (shadowMapDepth < zBlock) ? 1.0 : 0.0;
            blockerCount += b1;
            avgBlockerDepth += shadowMapDepth * b1;
        }
    }

    if (blockerCount < 1)
        return 1.0;

    avgBlockerDepth /= blockerCount;
    float fRatio = saturate(((tc.z - avgBlockerDepth) * PCSS_SUN_WIDTH) / avgBlockerDepth);
    fRatio *= fRatio;
    fRatio = max(PCSS_PIXEL_MIN, fRatio * float(PCSS_PIXEL)) / float(SMAP_size);

    float s = 0.0;
    [unroll] for (uint i = 0; i < PCSS_NUM_SAMPLES; ++i)
    {
        float2 offset = poissonDisk[i] * fRatio;
        s += s_smap.SampleCmpLevelZero(smp_smap, tc.xy + offset, tc.z).x;
    }
    return s / PCSS_NUM_SAMPLES;

#else // No blocker search ( Penumbra ), just filter

    float fRatio = max(PCSS_PIXEL_MIN, 0.5f * float(PCSS_PIXEL)) / float(SMAP_size);

    float s = 0.0;
    [unroll] for (uint i = 0; i < PCSS_NUM_SAMPLES; ++i)
    {
        float2 offset = poissonDisk[i] * fRatio;
        s += s_smap.SampleCmpLevelZero(smp_smap, tc.xy + offset, tc.z).x;
    }
    return s / PCSS_NUM_SAMPLES;

#endif
}

float shadow(float4 tc) { return shadow_pcss(tc); }

uniform float4 lamp_shadow; // x * (depth - depth of the blocker) = width of the penumbra in the map, y * (1/zb - 1/z) the same, z = texel. 0 with r_lamp_softness 0
uniform float4 lamp_tile; // place of the lamp in the map: left, top, right, bottom
uniform float4x4 m_shadow;

// Shadow of a lamp that has a size: sharp where it starts, softer with the distance from what casts it. P, N in the view space, tc = m_shadow * P
float shadow_lamp(float4 P, float3 N, float4 tc, float2 pos2d)
{
    const float3 uvz = tc.xyz / tc.w;

    // The map is flat for a flat surface: how its depth changes in the map. Without it a wide filter puts the surface into its own shadow
    const float3 T = normalize(cross(N, abs(N.y) < 0.9 ? float3(0, 1, 0) : float3(1, 0, 0)));
    const float4 a4 = mul(m_shadow, P + float4(T * 0.05, 0));
    const float4 b4 = mul(m_shadow, P + float4(cross(N, T) * 0.05, 0));
    const float3 a = a4.xyz / a4.w - uvz;
    const float3 b = b4.xyz / b4.w - uvz;
    const float det = a.x * b.y - b.x * a.y;
    float2 slope = float2(a.z * b.y - b.z * a.y, a.x * b.z - b.x * a.z) / (abs(det) > 1e-14 ? det : 1e-14);
    slope *= min(1.0, 0.35 / (lamp_shadow.x * length(slope) + 1e-6)); // a steeper one sees the lamp at a grazing angle, there it does not matter
    const float bias = 0.1 / lamp_shadow.x; // for bumps in N

    // Another turn of the samples for every pixel and frame, temporal AA makes it smooth. Without it (m_taa_jitter.z = -1, also the view through the scope) the same turn everywhere: no grain
    const float turn = 6.2831853 * frac(52.9829189 * frac(dot(pos2d + 5.588238 * floor(m_taa_jitter.z * 64.0), float2(0.06711056, 0.00583715)))) * (m_taa_jitter.z >= 0.0);

    // What stands between the lamp and the surface, no nearer to the lamp than a quarter of the way
    const float search = max(lamp_shadow.y * 3.0 / tc.w, lamp_shadow.z * 1.5);
    float blockers = 0.0, depth = 0.0;
    [loop] for (int i = 0; i < 16; i++)
    {
        const float r = (i + 0.5) / 16.0 * search; // denser in the middle: near blockers matter only there
        float2 o;
        sincos(turn + i * 2.3999632, o.y, o.x);
        o *= r;
        const float d = s_smap.SampleLevel(smp_nofilter, clamp(uvz.xy + o, lamp_tile.xy, lamp_tile.zw), 0).x;
        const float hit = d < uvz.z + min(dot(slope, o), 0.0) - bias * r;
        blockers += hit;
        depth += d * hit;
    }
    if (blockers < 0.5)
        return 1.0;
    if (blockers > 15.5)
        return 0.0;

    const float width = clamp(lamp_shadow.x * (uvz.z - depth / blockers), lamp_shadow.z, search);
    float s = 0.0;
    [loop] for (int k = 0; k < 32; k++)
    {
        const float r = sqrt((k + 0.5) / 32.0) * width;
        float2 o;
        sincos(turn + k * 2.3999632, o.y, o.x);
        o *= r;
        s += s_smap.SampleCmpLevelZero(smp_smap, clamp(uvz.xy + o, lamp_tile.xy, lamp_tile.zw), uvz.z + dot(slope, o) - bias * r).x;
    }
    return s / 32.0;
}

uniform float3x4 m_sunmask; // ortho-projection
uniform float4 cloud_shadows; // x = r_cloud_shadows

// Shadows of the clouds, moved by the wind
float sunmask(float4 P) { return lerp(1.0, s_lmap.SampleLevel(smp_linear, mul(m_sunmask, P).xy, 0).w, cloud_shadows.x); }

#endif
