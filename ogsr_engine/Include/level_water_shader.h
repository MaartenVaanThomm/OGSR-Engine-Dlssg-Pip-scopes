#pragma once

// N7 M4 native dry-weather water shader (VSMain/PSMain, SM5).
// Independently implemented from the measured R4 water_regular math with the
// pinned SSFX_MODEXE sky, quality-1 SSR, cheap fresnel, soft water, specular,
// reflections and the old sine watermove_tc; no original shader text is copied.
// The default permutation is the dry one: the rain image (t8) is bound but not
// sampled. R5_WATER_RAIN adds R4's rain ripples (ssfx_rain_ripples as water.ps
// calls it) with rain_density in flags.w. Row-vector matrices (p * M), no
// temporal jitter.
// Author - Claude Sonnet 5.5 (Anthropic).

#include <cstddef>
#include <cstdint>

#include "level_forward_shader.h"

namespace level_water_shader
{

// One flat cbuffer WaterConstants : b0. The first 176 bytes are exactly
// level_forward_shader::Constants (flags.x = height fog); the water pass adds
// flags.y = underground (0/1) and flags.z = lighting.environment[3], the sky
// cube lerp weight. view/projection come from lighting; eyeTime = wallmark eye
// xyz + weather time in seconds; sky = atmosphere sky rgb + raw sky rotation
// (radians); fogParams = (-n/(f-n), n, f, 1/(f-n)); screen = (w, h, 1/w, 1/h).
struct Constants
{
    level_forward_shader::Constants forward;
    float view[16];
    float projection[16];
    float eyeTime[4];
    float sky[4];
    float fogParams[4];
    float screen[4];
};
static_assert(sizeof(Constants) == 368,
    "water constants must contain ninety-two 32-bit words");
static_assert(offsetof(Constants, view) == 176, "water view offset");
static_assert(offsetof(Constants, projection) == 240,
    "water projection offset");
static_assert(offsetof(Constants, eyeTime) == 304, "water eyeTime offset");
static_assert(offsetof(Constants, sky) == 320, "water sky offset");
static_assert(offsetof(Constants, fogParams) == 336,
    "water fogParams offset");
static_assert(offsetof(Constants, screen) == 352, "water screen offset");

// Split so each literal stays below the MSVC string literal limit.
inline constexpr char source[] = R"(
cbuffer WaterConstants : register(b0)
{
    row_major float4x4 viewProjection;
    float4 ambient;
    float4 hemi;
    float4 sunDirection;
    float4 sunColor;
    float4 fogPlane;
    float4 fogColor;
    float4 flags;
    row_major float4x4 view;
    row_major float4x4 projection;
    float4 eyeTime;
    float4 sky;
    float4 fogParams;
    float4 screen;
};

Texture2D<float4> baseTex : register(t0);
Texture2D<float4> positionTex : register(t1);
Texture2D<float4> accumTex : register(t2);
Texture2D<float4> sceneTex : register(t3);
TextureCube<float4> skyCube0 : register(t4);
TextureCube<float4> skyCube1 : register(t5);
Texture2D<float4> normalTex : register(t6);
Texture2D<float4> noiseTex : register(t7);
Texture2D<float4> rainTex : register(t8);
Texture2D<float4> causticsTex : register(t9);

SamplerState pointClamp : register(s0);
SamplerState trilinearWrap : register(s1);
SamplerState levelSampler : register(s2);

struct VSInput
{
    float3 position : POSITION0;
    float4 normal : NORMAL0;
    float4 tangent : TANGENT0;
    float4 binormal : BINORMAL0;
    float4 color : COLOR0;
    int2 texcoord : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 tbase : TEXCOORD0;
    float4 tnorm : TEXCOORD1;
    float3 m1 : TEXCOORD2;
    float3 m2 : TEXCOORD3;
    float3 m3 : TEXCOORD4;
    float3 v2point : TEXCOORD5;
    float3 viewPos : TEXCOORD6;
    float3 lighting : TEXCOORD7;
    float fog : TEXCOORD8;
};

float3 safeNormalize(float3 v)
{
    return v * rsqrt(max(dot(v, v), 1.0e-12f));
}

float2 waterMoveTc(float2 base, float2 p, float amp, float angle0)
{
    float angle = angle0 + dot(p, float2(0.2111f, 0.2333f) * amp);
    float s;
    float c;
    sincos(angle, s, c);
    return base + amp * float2(s, c);
}

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    float t = eyeTime.w;

    // Wave displacement; fog and lighting keep the original position.
    float3 p = input.position;
    float wave = sin(t + dot(p, float3(0.11f, 0.13f, 0.07f) * 25.0f));
    float3 pw = float3(p.x, p.y + wave * (1.0f / 60.0f), p.z);
    float4 world = float4(pw, 1.0f);
    output.position = mul(world, viewProjection);
    output.viewPos = mul(world, view).xyz;
    output.v2point = pw - eyeTime.xyz;

    output.tbase = (float2(input.texcoord) +
        float2(input.tangent.w, input.binormal.w)) / 1024.0f;
    float tz = t * 0.1f;
    output.tnorm.xy = waterMoveTc(output.tbase * 1.0f, pw.xz, 0.15f, tz);
    output.tnorm.zw = waterMoveTc(output.tbase * 1.1f, pw.xz, 0.55f, tz);

    // D3DCOLOR order: the water vertex swizzles N/T/B (bgr) as well.
    float3 N = 2.0f * input.normal.zyx - 1.0f;
    float3 T = 2.0f * input.tangent.zyx - 1.0f;
    float3 B = 2.0f * input.binormal.zyx - 1.0f;
    output.m1 = float3(T.x, B.x, N.x);
    output.m2 = float3(T.y, B.y, N.y);
    output.m3 = float3(T.z, B.z, N.z);

    output.lighting = input.color.zyx
        + hemi.xyz * (0.5f + 0.5f * N.y) * input.normal.w
        + sunColor.xyz * dot(N, -sunDirection.xyz) * input.color.w
        + ambient.xyz;

    float4 original = float4(input.position, 1.0f);
    // Height fog is applied per pixel (camera-relative y), like R4.
    output.fog = saturate(dot(original, fogPlane));
    return output;
}
)" R"(
struct Ray
{
    float2 start;
    float2 pos;
    float2 step;
    float length;
    float zStart;
    float zEnd;
};

// Signed perspective divide, as in R4; ok = false only for a degenerate
// or non-finite result.
float2 viewToUv(float3 p, inout bool ok)
{
    float4 clip = mul(float4(p, 1.0f), projection);
    float2 ndc = clip.xy / clip.w;
    ok = ok && clip.w != 0.0f && all(isfinite(ndc));
    return ndc * float2(0.5f, -0.5f) + 0.5f;
}

// View-space position of the pixel at uv for a given view depth.
float3 viewFromDepth(float z, float2 uv)
{
    float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float px = projection[0][0];
    float py = projection[1][1];
    px = (abs(px) > 1.0e-6f) ? px : 1.0e-6f;
    py = (abs(py) > 1.0e-6f) ? py : 1.0e-6f;
    float x = z * (ndc.x * projection[2][3] - projection[2][0]) / px;
    float y = z * (ndc.y * projection[2][3] - projection[2][1]) / py;
    return float3(x, y, z);
}

float3 rayIntersect(Ray r, inout bool ok)
{
    float len = length(r.pos - r.start);
    float alpha = len / r.length;
    float den = lerp(r.zEnd, r.zStart, alpha);
    float depthRay = (r.zStart * r.zEnd) / den;
    ok = ok && den != 0.0f && isfinite(depthRay);
    float depthScene = positionTex.SampleLevel(pointClamp, r.pos, 0).z;
    return float3(depthRay - depthScene, depthScene, len);
}

// Quality 1: 16 march steps, 2 refinement steps, thickness 3.
// Returns (uv, scene depth) or zero.
float3 traceRay(float3 startVs, float3 dirVs, float noise)
{
    float3 endVs = startVs + dirVs * 150.0f;

    Ray r;
    r.zStart = startVs.z;
    r.zEnd = endVs.z;
    bool ok = true;
    r.start = viewToUv(startVs, ok);
    float2 diff = viewToUv(endVs, ok) - r.start;
    r.step = diff / 16.0f;
    r.length = length(diff);
    if (!ok || !(r.length > 0.0f) || !isfinite(r.length))
        return float3(0.0f, 0.0f, 0.0f);
    r.pos = r.start + r.step * noise;
    float oriX = r.step.x;
    float startDepth = positionTex.SampleLevel(pointClamp, r.start, 0).z;
    float3 behind = float3(0.0f, 0.0f, 0.0f);

    [loop]
    for (int st = 1; st <= 16; ++st)
    {
        if (!(r.pos.y >= 0.0f && r.pos.y <= 1.0f))
            return float3(0.0f, 0.0f, 0.0f);

        float2 hor = r.pos.x > 0.5f ? float2(1.0f, -0.1f)
                                    : float2(-0.1f, 1.0f);
        r.step.x = oriX * lerp(hor.x, hor.y, saturate(r.pos.x * 2.0f));

        float3 chk = rayIntersect(r, ok);
        if (!ok)
            return float3(0.0f, 0.0f, 0.0f);
        bool noWpnSky = chk.y > 1.3f;
        chk.x *= noWpnSky ? 1.0f : 0.0f;

        if (chk.x > 0.0f)
        {
            if (chk.x <= 3.0f || (startDepth + 40.0f < chk.y))
                return float3(r.pos, chk.y);

            float2 prevPos = r.pos;
            float2 prevStep = r.step;
            int prevSign = -1;
            [loop]
            for (int x = 0; x < 2; ++x)
            {
                int sg = (chk.x > 0.0f ? 1 : 0) - (chk.x < 0.0f ? 1 : 0);
                if (sg != prevSign)
                {
                    r.step *= -0.5f;
                    prevSign = sg;
                }
                r.pos += r.step;
                chk = rayIntersect(r, ok);
                if (!ok)
                    return float3(0.0f, 0.0f, 0.0f);
                if (abs(chk.x) <= 3.0f)
                    return float3(r.pos, chk.y);
            }
            r.pos = prevPos;
            r.step = prevStep;
        }
        else
        {
            behind = float3(r.pos, chk.y);
            behind *= ((startDepth - 2.0f < chk.y) && noWpnSky)
                ? 1.0f : 0.0f;
        }

        bool passThrough = !noWpnSky && chk.y > 0.01f && st > 6.4f;
        r.pos += r.step * (1.0f + (passThrough ? 2.5f : 0.0f));
    }
    return behind;
}

float3 skyReflection(float3 dir)
{
    float s;
    float c;
    sincos(-sky.w, s, c);
    float3 d = float3(c * dir.x + s * dir.z, dir.y, -s * dir.x + c * dir.z);
    d.y = (d.y - max(cos(d.x) * 0.65f, cos(d.z) * 0.65f)) * 2.1f + 0.35f;
    d = dot(d, d) > 1.0e-12f ? d : float3(0.0f, 1.0f, 0.0f);
    float3 sky0 = skyCube0.SampleLevel(levelSampler, d, 0).xyz;
    float3 sky1 = skyCube1.SampleLevel(levelSampler, d, 0).xyz;
    return saturate(sky.bgr * 3.0f) * lerp(sky0, sky1, flags.z);
}

#ifdef R5_WATER_RAIN
// One ripple layer: sample = (fade, normal xy, time offset).
float2 rippleLayer(float4 ripple, float speed, float frequency, float intensity)
{
    float2 n = ripple.yz * 2.0f - 1.0f;
    float phase = frac(ripple.w + eyeTime.w * speed);
    float f = clamp((phase - 1.0f + ripple.x) * frequency, 0.0f, 4.0f);
    float amount = saturate(0.7f - phase) * ripple.x * sin(f * 3.141592f);
    amount *= smoothstep(4.0f, 0.0f, f);
    n *= amount * intensity;
    return n;
}

// Three layers, faded out at 15 m view depth.
float2 rainRipples(float2 uvs, float rain, float depth)
{
    float speed = clamp(rain * 1.6f, 0.65f, 1.0f);
    float4 l0 = rainTex.Sample(trilinearWrap, uvs);
    float4 l1 = rainTex.Sample(trilinearWrap, uvs * 0.61f + float2(0.5f, 0.25f));
    float4 l2 = rainTex.Sample(trilinearWrap, uvs * 0.87f + float2(0.31f, 0.5f));
    float2 result = rippleLayer(l0, 1.05f * speed, 15.0f, 1.25f) +
        rippleLayer(l1, 1.31f * speed, 15.0f, 1.25f) +
        rippleLayer(l2, 1.58f * speed, 15.0f, 1.25f);
    result *= max(15.0f - depth, 0.0f) * 0.0666f;
    return clamp(result, -1.0f, 1.0f);
}
#endif

float4 PSMain(VSOutput I) : SV_Target0
{
    float2 uv = I.position.xy * screen.zw;
    float3 Pv = I.viewPos;

    float3 n0 = normalTex.Sample(levelSampler, I.tnorm.xy).xyz;
    float3 n1 = normalTex.Sample(levelSampler, I.tnorm.zw).xyz;
    float3 bn = ((n0 + n1) * 0.5f) * 2.0f - 1.0f;
    bn += float3(0.1f, 0.1f, 0.1f);
#ifdef R5_WATER_RAIN
    float2 surfaceXZ = mul((float3x3)view, Pv).xz + eyeTime.xz;
    bn.xy += rainRipples(surfaceXZ * 0.13f, flags.w,
        positionTex.SampleLevel(pointClamp, uv, 0).z);
#endif

    float3 Navg = safeNormalize(float3(bn.xy * 1.0f, bn.z));
    float2 nScr = safeNormalize(float3(bn.xy * 0.05f, bn.z)).xy;
    float2 nTex = safeNormalize(float3(bn.xy * 0.2f, bn.z)).xy;
    float3 NN = safeNormalize(float3(bn.xy * 0.15f, bn.z));

    // Refraction from things above the water (weapons) is discarded.
    float refrDepth = positionTex.SampleLevel(pointClamp, uv + nScr, 0).z;
    float2 refrUv = nScr * ((Pv.z < refrDepth) ? 1.0f : 0.0f);
    float shadows = saturate(
        accumTex.SampleLevel(pointClamp, uv + refrUv, 0).r * 2000.0f);

    float3 Nw = safeNormalize(float3(dot(I.m1, Navg), dot(I.m2, Navg),
        dot(I.m3, Navg)));
    float3 v2point = safeNormalize(I.v2point);
    float3 vreflect = reflect(v2point, Nw);
    float3 eyedir = safeNormalize(Pv);
    float3 Nv = safeNormalize(mul(Nw, (float3x3)view));

    float blue = noiseTex.Sample(trilinearWrap,
        I.tbase * 0.05f + NN.xy).b * 1.5f;

    // Water surface and bottom in eye-relative world space.
    float3 wsRel = mul((float3x3)view, Pv);
    float bottomZ = positionTex.SampleLevel(pointClamp, uv + refrUv, 0).z;
    float3 wbRel = mul((float3x3)view, viewFromDepth(bottomZ, uv));
    float3 wbAbs = wbRel + eyeTime.xyz;

    float ct = eyeTime.w;
    float3 ca0 = saturate(causticsTex.Sample(levelSampler,
        wbAbs.xz * 0.19f + float2(ct * 0.1f, 0.0f) + nScr).rgb - 0.1f);
    float3 ca1 = saturate(causticsTex.Sample(levelSampler,
        wbAbs.xz * 0.11f + float2(-ct * 0.07f, 0.2f) + nScr).rgb - 0.1f);
    float3 caustics = min(ca0, ca1) * shadows * 0.25f;

    float waterDepth = wsRel.y - wbRel.y;
    float waterFog = exp(min(waterDepth, 40.0f)) - 1.0f;

    float3 scene = sceneTex.SampleLevel(pointClamp, uv + refrUv, 0).rgb;
    float3 baseCol = baseTex.Sample(levelSampler,
        (wsRel.xz + eyeTime.xz) * 0.1f + nTex).rgb * I.lighting;

    // Reflection: projection-based SSR with sky fallback.
    float3 wreflect = reflect(eyedir, Nv);
    float edgeFade = (dot(-eyedir, wreflect) <= 0.0f) ? 1.0f : 0.0f;
    float3 hit = float3(0.0f, 0.0f, 0.0f);
    if (edgeFade > 0.02f)
        hit = traceRay(Pv, wreflect, blue);
    float skyMask = (flags.y != 0.0f) ? 0.0f : 1.0f;
    float3 skyCol = skyReflection(vreflect) * skyMask;
    float3 reflection = skyCol;
    if (hit.x != 0.0f && hit.y != 0.0f)
    {
        float3 rayCol = sceneTex.SampleLevel(pointClamp, hit.xy, 0).rgb;
        float rayFade = hit.y * 5.0f;
        float fog = 1.0f - saturate((length(float3(Pv.x, Pv.y, hit.z))
            * fogParams.w + fogParams.x) * 1.4f);
        float power = saturate(rayFade * edgeFade * fog);
        reflection = lerp(skyCol, rayCol, power);
    }

    // Cheap fresnel.
    float fresnel = saturate(dot(vreflect, v2point));
    float fresnelAmount = fresnel * fresnel * fresnel;

    float3 turbidity = lerp(baseCol, scene,
        smoothstep(2.0f, -3.0f, waterFog));
    float3 acc = lerp(turbidity, reflection, fresnelAmount * 0.5f);
    acc += caustics * smoothstep(2.5f, 0.0f, waterFog)
        * saturate(waterFog * 3.0f);

    float3 Nf = safeNormalize(float3(Nw.x, Nw.y * 0.2f, Nw.z));
    float3 spec = sunColor.rgb
        * pow(abs(dot(safeNormalize(v2point + sunDirection.xyz), Nf)),
            512.0f) * 6.0f;
    acc += spec * shadows;

    // Height fog (flags.x) from the camera-relative displaced y.
    float visibility = I.fog;
    if (flags.x != 0.0f)
    {
        float v = 1.0f - visibility;
        float h = saturate((8.0f - wsRel.y) / 16.0f);
        visibility = 1.0f - saturate(
            v + h * h * (3.0f - 2.0f * h) * (v * 1.3f));
    }
    acc = lerp(fogColor.rgb, acc, visibility);
    float border = smoothstep(0.0f, 0.1f, waterDepth);
    return float4(acc, visibility * visibility * border);
}
)";

} // namespace level_water_shader
