#pragma once

#include "level_r4_aces_shader.h"

// Screen-space sun rays "ss_manowar": R4's ssss_mrmnwar_mask, _mask_blur, _generation and the
// shaft part of _display (r3/*.ps), for the native presentation path. R4 reads its tonemapped
// image; native maps the linear scene here the way the grade pass does, and the grade pass applies
// the composite (level_post_manowar::composite) from the term written by PSTerm.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6)
namespace level_post_manowar_shader
{
inline constexpr auto sourceStorage = level_r4_aces_shader::join(level_r4_aces_shader::source, R"hlsl(
// PSMask: t0 = Position, t1 = linear scene. The blurs, the generation and PSTerm: t0 = the previous target.
Texture2D<float4> source_texture : register(t0);
Texture2D<float4> scene_texture : register(t1);
SamplerState rt_linear : register(s0);
cbuffer Manowar : register(b0)
{
    float4 screen_res;   // the rays' targets
    float4 render_res;   // PSMask: the scene; PSTerm: the term (one half of its target)
    float4 eye_position;
    float4 eye_direction;
    float4 L_sun_dir_w;
    row_major float4x4 m_VP;
    float4 ssss_params;
    float4 L_sun_color;
    float4 sun_shafts_intensity;
    float3 gradeColor;
    float exposureScale;
    float gradeExposure;
    float gradeSaturation;
    uint useMainAces;
    float casIntensity;  // PSMask: R4 runs CAS before the mask; 0 = off
};

struct ScreenVertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

ScreenVertex VSMain(uint id : SV_VertexID)
{
    ScreenVertex result;
    result.uv = float2((id & 1) * 2, (id >> 1) * 2);
    result.position = float4(result.uv * float2(2, -2) + float2(-1, 1), 1, 1);
    return result;
}

// R4 stores these passes in RGBA8_UNORM; the native targets are FP16.
float4 store8(float4 value)
{
    return round(saturate(value) * 255.0f) / 255.0f;
}

float4 load8(float2 tc)
{
    return round(source_texture.Load(int3(tc * screen_res.xy, 0)) * 255.0f) / 255.0f;
}

float encodeSrgb(float v)
{
    if (!(v > 0.0f))
        return 0.0f;
    v = min(v, 1.0f);
    return v <= 0.0031308f ? 12.92f * v
        : 1.055f * pow(saturate(v), 1.0f / 2.4f) - 0.055f;
}

float displayMap(float value)
{
    if (!(value > 0.0f))
        return 0.0f;
    return value / (1.0f + value);
}

// The grade's casTap and casDelta (level_grade_shader.h), on the scene the mask reads.
float3 casTap(int2 p, int2 limit)
{
    const float3 rgb = max(scene_texture.Load(int3(clamp(p, int2(0, 0), limit), 0)).rgb * exposureScale, 0.0f);
    float3 display;
    [branch] if (useMainAces != 0u)
        display = r4MainAcesDisplay(rgb, gradeColor, gradeExposure, gradeSaturation);
    else
        display = float3(encodeSrgb(displayMap(rgb.r)), encodeSrgb(displayMap(rgb.g)),
            encodeSrgb(displayMap(rgb.b)));
    return display * rcp(1.0f + display);
}

float3 casDelta(int2 p)
{
    uint w, h;
    scene_texture.GetDimensions(w, h);
    const int2 limit = int2(w, h) - 1;
    const float3 a = casTap(p + int2(-1, -1), limit), b = casTap(p + int2(0, -1), limit),
        c = casTap(p + int2(1, -1), limit);
    const float3 d = casTap(p + int2(-1, 0), limit), e = casTap(p, limit), f = casTap(p + int2(1, 0), limit);
    const float3 g = casTap(p + int2(-1, 1), limit), hh = casTap(p + int2(0, 1), limit),
        i = casTap(p + int2(1, 1), limit);
    float3 mnRGB = min(min(min(d, e), min(f, b)), hh);
    mnRGB += min(mnRGB, min(min(a, c), min(g, i)));
    float3 mxRGB = max(max(max(d, e), max(f, b)), hh);
    mxRGB += max(mxRGB, max(max(a, c), max(g, i)));
    const float3 ampRGB = rsqrt(saturate(min(mnRGB, 2.0 - mxRGB) * rcp(max(mxRGB, 1e-6))));
    const float3 wRGB = -rcp(ampRGB * 5.0);
    const float3 window = (b + d) + (f + hh);
    float3 o = saturate((window * wRGB + e) * rcp(4.0 * wRGB + 1.0));
    o = lerp(e, o, max(casIntensity, 0.01f));
    return o * rcp(max(0.00001f, 1.0 - o)) - e * rcp(max(0.00001f, 1.0 - e));
}

// ssss_mrmnwar_mask.ps: only the sky keeps its colour.
float4 PSMask(ScreenVertex input) : SV_Target
{
    const int3 pixel = int3(input.uv * render_res.xy, 0);
    const float3 linearScene = scene_texture.Load(pixel).rgb * exposureScale;
    float3 scene;
    [branch] if (useMainAces != 0u)
        scene = r4MainAcesDisplay(linearScene, gradeColor, gradeExposure, gradeSaturation);
    else
        scene = float3(encodeSrgb(displayMap(linearScene.r)), encodeSrgb(displayMap(linearScene.g)),
            encodeSrgb(displayMap(linearScene.b)));
    [branch] if (casIntensity > 0.0f)
        scene = saturate(scene + casDelta(pixel.xy));
    const float depth = source_texture.Load(pixel).z;
    const float RESDepth = saturate(depth / 100.f) * 1000;
    return store8(float4(scene * (1 - RESDepth), RESDepth));
}

// Gauss.h, optimize == false, its offsets as written there.
float3 gauss(float2 texCoord, int factor)
{
    const float dx = factor * .5f / screen_res.x;
    const float dy = factor * .5f / screen_res.y;
    const float2 offsets[6] = {float2(0, 0), float2(dx, 0), float2(dy, 0), float2(-dx, 0),
        float2(-dx, -dy), float2(dx, -dy)};
    float3 sum = 0.f;
    [unroll] for (int i = 0; i < 6; ++i)
        sum += source_texture.SampleLevel(rt_linear, texCoord + offsets[i], 0).rgb;
    return sum / 6.f;
}

float4 PSBlurMask(ScreenVertex input) : SV_Target
{
    float3 sum = 0.f;
    [unroll] for (int i = 1; i < 12; i++)
        sum += gauss(input.uv, i);
    return store8(float4(sum / 12, 0));
}

float4 PSGenerate(ScreenVertex input) : SV_Target
{
    const int NUM_SAMPLES = 11;
    const float sunFar = 100.0f / sqrt(1 - L_sun_dir_w.y * L_sun_dir_w.y);
    const float4 sunProj = mul(m_VP, float4(sunFar * L_sun_dir_w.xyz + eye_position.xyz, 1));
    const float2 sunScreen = float2(sunProj.x + sunProj.w, sunProj.w - sunProj.y) * 0.5f / sunProj.w;

    const float fSign = dot(-eye_direction.xyz, normalize(L_sun_dir_w.xyz));
    const float2 sunVector = sunScreen - input.uv;
    const float fAspectRatio = 1.333f * screen_res.y / screen_res.x;

    const float sunDist = saturate(fSign) *
        saturate(1 - saturate(length(sunVector * float2(1, fAspectRatio)) * ssss_params.y));
    const float2 sunDir = sunVector * ssss_params.x * fSign;

    float4 accum = 0.f;
    [unroll] for (int i = 0; i < NUM_SAMPLES; ++i)
    {
        const float4 depth = load8(input.uv + sunDir * i);
        accum += depth * (1 - i / NUM_SAMPLES); // integer division as in R4: the weight is 1
    }
    accum /= NUM_SAMPLES;

    float4 outColor = accum * 2 * float4(sunDist.xxx, 1);
    outColor.w += 1 - saturate(saturate(fSign * 0.1f + 0.9f));
    return store8(outColor);
}

// ssss_mrmnwar_display.ps up to what needs the image: the upper half is the added light, the lower
// half the soft light colour. ssss_params = intensity, blend.
float4 PSTerm(ScreenVertex input) : SV_Target
{
    const float2 half2 = float2(input.position.x, input.position.y);
    const bool lower = half2.y >= render_res.y;
    const float2 uv = (half2 - float2(0, lower ? render_res.y : 0)) * render_res.zw;
    float4 shafts = load8(uv);

    const float mask = saturate(1.00001f - shafts.w) * ssss_params.y * 2;
    float3 sunColor;
    if (L_sun_color.r != 0 && L_sun_color.g != 0 && L_sun_color.b != 0)
        sunColor = normalize(L_sun_color.rgb);
    else
    {
        sunColor = pow(L_sun_color.rgb, 1.0 / 1.5) * 10.0;
        shafts.rgb *= saturate(sun_shafts_intensity.rgb / (sun_shafts_intensity.rgb + 1.0));
    }
    return lower ? float4(sunColor * mask * 0.5f + 0.5f, 1) : float4(shafts.rgb * ssss_params.x * sunColor, 1);
}
)hlsl");
inline constexpr auto& source = sourceStorage.text;
}
