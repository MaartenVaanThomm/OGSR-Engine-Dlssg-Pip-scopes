#pragma once

// level_temporal_shader.h — native main-view temporal resolve pass shader
// (N8 M1 1E-GPU). One constexpr HLSL source string only, no includes.
//
// Implements the portable contract in level_temporal.h on the GPU:
// fullscreen triangle (SV_VertexID, no input layout), PS loads current
// colour (t0), previous history (t1, FP16), per-pixel NDC velocity
// (t2, R16G16_FLOAT; velocity = current NDC - previous NDC), native object
// IDs (t3), previous frame's HUD mask (t4), current depth (t6, R32_FLOAT),
// and previous frame's motion magnitude (t7, R16_FLOAT). Reprojection
// matches level_temporal::reprojectContinuous (pixel y grows against NDC y).
// Uses R4-parity 3x3 closest-depth motion-vector selection, 4 explicit
// bilinear history taps with per-tap bounds/HUD-mask/finite rejection,
// SMAABicubicFilter sharpening, 3x3 current min/max clamp, and R4
// velocity-magnitude history weighting capped at historyWeight (0.925).
// Stage D/D2 jitter compensation follows the selected velocity writer.
// Resolve writes FP16 colour (preserving current.a), R8_UINT HUD mask,
// and R16_FLOAT motion magnitude. PSCopy reads resolved colour from t5.
// The PiP view never runs this pass.
// Author: Muse Wonder (muse-wonder-1.0, T3 Code); C1 R4-parity filter: Gemini Helium (High)

namespace level_temporal_shader
{

inline constexpr char source[] = R"(
cbuffer TemporalConstants : register(b0)
{
    float historyWeight;
    uint historyValid;
    uint width;
    uint height;
    float2 worldJitterDeltaNdc;
    uint depthValid;
    float casIntensity; // r_aa_cas; 0 leaves the resolved colour unchanged
#ifdef R5_TAA_DISPLAY
    float exposureScale;
    uint mainAces;
    float gradeExposure;
    float gradeSaturation;
    float3 gradeColor;
    float displayPad;
#endif
};

Texture2D<float4> t_current : register(t0);
Texture2D<float4> t_history : register(t1);
Texture2D<float2> t_velocity : register(t2);
Texture2D<uint> t_currentId : register(t3);
Texture2D<uint> t_historyHud : register(t4);
Texture2D<float4> t_resolved : register(t5);
Texture2D<float> t_depth : register(t6);
Texture2D<float> t_historyMotionMag : register(t7);

struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    VSOutput output;
    float x = vertexId == 1u ? 3.0f : -1.0f;
    float y = vertexId == 2u ? 3.0f : -1.0f;
    output.position = float4(x, y, 0.0f, 1.0f);
    return output;
}

// Must stay equal to level_temporal::kBicubicSharpness (0.468f) and
// level_temporal::kMaxVelocityNdcSq (8.0f).
static const float kBicubicSharpness = 0.468f;
static const float kMaxVelocityNdcSq = 8.0f;

float3 smaaBicubicFilter(float3 currentTop, float3 currentBottom,
                         float3 currentLeft, float3 currentRight,
                         float3 currentCenter, float3 previousCenter, float2 f)
{
    float2 w = kBicubicSharpness * (f * f - f);
    float4 color = float4(lerp(currentLeft, currentRight, f.x), 1.0f) * w.x
                 + float4(lerp(currentTop, currentBottom, f.y), 1.0f) * w.y;
    color += float4((1.0f + color.w) * previousCenter - color.w * currentCenter, 1.0f);
    return color.xyz / color.w;
}

bool isValidVelocity(float2 velocity)
{
    if (any(!isfinite(velocity)))
    {
        return false;
    }
    float lenSq = dot(velocity, velocity);
    return isfinite(lenSq) && lenSq <= kMaxVelocityNdcSq;
}

int2 selectClosestDepthOffset(int2 pixel)
{
    int2 bestOffset = int2(0, 0);
    if (depthValid == 0u)
    {
        return bestOffset;
    }
    float closestDepth = 1.0f;
    [unroll] for (int oy = -1; oy <= 1; ++oy)
    {
        int ny = clamp(pixel.y + oy, 0, (int)height - 1);
        [unroll] for (int ox = -1; ox <= 1; ++ox)
        {
            int nx = clamp(pixel.x + ox, 0, (int)width - 1);
            float d = t_depth.Load(int3(nx, ny, 0));
            if (d < closestDepth)
            {
                closestDepth = d;
                bestOffset = int2(ox, oy);
            }
        }
    }
    return bestOffset;
}

float computeMotionMag(float2 velocity)
{
    return sqrt(5.0f * length(velocity));
}

float computeHistoryWeight(float maxWeight, float currentMag, float previousMag)
{
    if (!isfinite(maxWeight) || !isfinite(currentMag) || !isfinite(previousMag) ||
        currentMag < 0.0f || previousMag < 0.0f)
    {
        return 0.0f;
    }
    float delta = abs(currentMag * currentMag - previousMag * previousMag) * 0.2f;
    return maxWeight * saturate(1.0f - sqrt(delta) * 8.0f);
}

struct ResolveOutput
{
    float4 colour : SV_Target0;
    uint hud : SV_Target1;
    float motionMag : SV_Target2;
};

void resolveColour(int2 pixel, float4 current, uint id, uint hud,
                   out float4 outColour, out float outMotionMag)
{
    outColour = current;
    outMotionMag = 0.0f;
    if (historyValid == 0u || any(!isfinite(current.rgb)))
    {
        return;
    }
    int2 depthOffset = selectClosestDepthOffset(pixel);
    int2 mvPixel = int2(clamp(pixel.x + depthOffset.x, 0, (int)width - 1),
                        clamp(pixel.y + depthOffset.y, 0, (int)height - 1));
    float2 velocity = t_velocity.Load(int3(mvPixel, 0));
    if (!isValidVelocity(velocity))
    {
        return;
    }
    uint mvId = (depthOffset.x == 0 && depthOffset.y == 0)
        ? id : t_currentId.Load(int3(mvPixel, 0));
    uint mvHud = (mvId >> 28) >= 0xeu ? 1u : 0u;
    if (mvId != 0u && mvHud == 0u && any(velocity != 0.0f))
    {
        velocity -= worldJitterDeltaNdc;
        if (!isValidVelocity(velocity))
        {
            return;
        }
    }
    float prevXf = (float)pixel.x - velocity.x * 0.5f * (float)width;
    float prevYf = (float)pixel.y + velocity.y * 0.5f * (float)height;
    if (!isfinite(prevXf) || !isfinite(prevYf) ||
        prevXf < 0.0f || prevYf < 0.0f ||
        prevXf > (float)((int)width - 1) || prevYf > (float)((int)height - 1))
    {
        return;
    }
    int x0 = (int)floor(prevXf);
    int y0 = (int)floor(prevYf);
    float fx = prevXf - (float)x0;
    float fy = prevYf - (float)y0;
    int sx1 = fx > 0.0f ? x0 + 1 : x0;
    int sy1 = fy > 0.0f ? y0 + 1 : y0;
    int2 p00 = int2(x0, y0);
    int2 p10 = int2(sx1, y0);
    int2 p01 = int2(x0, sy1);
    int2 p11 = int2(sx1, sy1);
    if (hud != t_historyHud.Load(int3(p00, 0)) ||
        hud != t_historyHud.Load(int3(p10, 0)) ||
        hud != t_historyHud.Load(int3(p01, 0)) ||
        hud != t_historyHud.Load(int3(p11, 0)))
    {
        return;
    }
    float3 h00 = t_history.Load(int3(p00, 0)).rgb;
    float3 h10 = t_history.Load(int3(p10, 0)).rgb;
    float3 h01 = t_history.Load(int3(p01, 0)).rgb;
    float3 h11 = t_history.Load(int3(p11, 0)).rgb;
    if (any(!isfinite(h00)) || any(!isfinite(h10)) ||
        any(!isfinite(h01)) || any(!isfinite(h11)))
    {
        return;
    }
    int2 nearestPrev = int2(clamp((int)floor(prevXf + 0.5f), 0, (int)width - 1),
                            clamp((int)floor(prevYf + 0.5f), 0, (int)height - 1));
    float prevMag = t_historyMotionMag.Load(int3(nearestPrev, 0));
    if (!isfinite(prevMag) || prevMag < 0.0f)
    {
        return;
    }
    float3 histRgb = lerp(lerp(h00, h10, fx), lerp(h01, h11, fx), fy);

    float3 lo = current.rgb;
    float3 hi = current.rgb;
    float3 cTop = current.rgb;
    float3 cBottom = current.rgb;
    float3 cLeft = current.rgb;
    float3 cRight = current.rgb;
    bool nbrFinite = true;
    [unroll] for (int oy = -1; oy <= 1; ++oy)
    {
        int ny = clamp(pixel.y + oy, 0, (int)height - 1);
        [unroll] for (int ox = -1; ox <= 1; ++ox)
        {
            int nx = clamp(pixel.x + ox, 0, (int)width - 1);
            float3 v = (ox == 0 && oy == 0)
                ? current.rgb : t_current.Load(int3(nx, ny, 0)).rgb;
            if (any(!isfinite(v)))
            {
                nbrFinite = false;
            }
            lo = min(lo, v);
            hi = max(hi, v);
            if (ox == 0 && oy == -1) cTop = v;
            else if (ox == 0 && oy == 1) cBottom = v;
            else if (ox == -1 && oy == 0) cLeft = v;
            else if (ox == 1 && oy == 0) cRight = v;
        }
    }
    if (!nbrFinite)
    {
        return;
    }
    histRgb = smaaBicubicFilter(cTop, cBottom, cLeft, cRight, current.rgb, histRgb, float2(fx, fy));
    float3 clamped = clamp(histRgb, lo, hi);

    float curMag = computeMotionMag(velocity);
    float w = computeHistoryWeight(historyWeight, curMag, prevMag);

    float3 resolved = current.rgb * (1.0f - w) + clamped * w;
    outColour = float4(resolved, current.a);
    outMotionMag = curMag;
}

#ifdef R5_TAA_DISPLAY
// Native-only (lead item 74 C): the resolve of postprocess_taa.ps, in R4's place.
// R4 resolves the tonemapped display colour; here that value is the grade's own
// display map of the linear scene. History holds display values. Soft window,
// Lottes weighting, bicubic step and history weight as R4; no HUD rejection,
// as R4 has none. PSCopy maps the result back to scene linear, so the passes
// between here and the grade are unchanged. Added by Claude Sonnet 5.6.
float srgbEncode1(float v)
{
    if (!(v > 0.0f))
        return 0.0f;
    v = min(v, 1.0f);
    return v <= 0.0031308f ? 12.92f * v : 1.055f * pow(v, 1.0f / 2.4f) - 0.055f;
}

float3 displayOfExposed(float3 x)
{
    [branch] if (mainAces != 0u)
        return r4MainAcesDisplay(x, gradeColor, gradeExposure, gradeSaturation);
    return float3(srgbEncode1(x.r / (1.0f + x.r)), srgbEncode1(x.g / (1.0f + x.g)), srgbEncode1(x.b / (1.0f + x.b)));
}

float3 displayTap(int2 p)
{
    p = clamp(p, int2(0, 0), int2(width, height) - 1);
    float3 rgb = t_current.Load(int3(p, 0)).rgb;
    rgb = all(isfinite(rgb)) ? max(rgb * exposureScale, 0.0f) : 0.0f;
    return displayOfExposed(rgb);
}

float3 lottes(float3 c) { return c / (max(c.r, max(c.g, c.b)) + 1.0f); }
float3 lottesInverse(float3 c) { return c / max(1.0f - max(c.r, max(c.g, c.b)), 1e-5f); }

void resolveDisplay(int2 pixel, uint id, out float3 outDisplay, out float outMotionMag)
{
    const float3 centre = displayTap(pixel);
    outDisplay = centre;
    outMotionMag = 0.0f;
    if (historyValid == 0u)
        return;
    int2 depthOffset = selectClosestDepthOffset(pixel);
    int2 mvPixel = clamp(pixel + depthOffset, int2(0, 0), int2(width, height) - 1);
    float2 velocity = t_velocity.Load(int3(mvPixel, 0));
    if (!isValidVelocity(velocity))
        return;
    uint mvId = all(depthOffset == 0) ? id : t_currentId.Load(int3(mvPixel, 0));
    if (mvId != 0u && (mvId >> 28) < 0xeu && any(velocity != 0.0f))
    {
        velocity -= worldJitterDeltaNdc;
        if (!isValidVelocity(velocity))
            return;
    }
    const float2 prev = float2((float)pixel.x - velocity.x * 0.5f * (float)width,
        (float)pixel.y + velocity.y * 0.5f * (float)height);
    if (any(!isfinite(prev)) || any(prev < -0.5f) || any(prev > float2(width, height) - 0.5f))
        return;
    // 2: camera cut. No history, but the motion magnitude counts for the next frame.
    if (historyValid == 2u)
    {
        outMotionMag = computeMotionMag(velocity);
        return;
    }
    const int2 p0 = int2(floor(prev));
    const float2 f = prev - (float2)p0;
    const int2 limit = int2(width, height) - 1;
    const float3 h00 = t_history.Load(int3(clamp(p0, int2(0, 0), limit), 0)).rgb;
    const float3 h10 = t_history.Load(int3(clamp(p0 + int2(1, 0), int2(0, 0), limit), 0)).rgb;
    const float3 h01 = t_history.Load(int3(clamp(p0 + int2(0, 1), int2(0, 0), limit), 0)).rgb;
    const float3 h11 = t_history.Load(int3(clamp(p0 + int2(1, 1), int2(0, 0), limit), 0)).rgb;
    const float3 history = lerp(lerp(h00, h10, f.x), lerp(h01, h11, f.x), f.y);
    float prevMag = t_historyMotionMag.Load(int3(clamp(int2(floor(prev + 0.5f)), int2(0, 0), limit), 0));
    if (any(!isfinite(history)) || !isfinite(prevMag) || prevMag < 0.0f)
        return;

    float3 c[9];
    [unroll] for (int i = 0; i < 9; ++i)
        c[i] = lottes(i == 4 ? centre : displayTap(pixel + int2(i % 3 - 1, i / 3 - 1)));
    float3 lo = min(c[0], min(c[1], min(c[2], min(c[3], min(c[4], min(c[5], min(c[6], min(c[7], c[8]))))))));
    lo = 0.5f * (lo + min(c[1], min(c[3], min(c[4], min(c[5], c[7])))));
    float3 hi = max(c[0], max(c[1], max(c[2], max(c[3], max(c[4], max(c[5], max(c[6], max(c[7], c[8]))))))));
    hi = 0.5f * (hi + max(c[1], max(c[3], max(c[4], max(c[5], c[7])))));
    float3 past = smaaBicubicFilter(c[1], c[7], c[3], c[5], c[4], lottes(history), f);
    past = clamp(past, lo, hi);
    const float curMag = computeMotionMag(velocity);
    const float weight = computeHistoryWeight(historyWeight, curMag, prevMag);
    outDisplay = lottesInverse(max(lerp(c[4], past, weight), 0.0f));
    outMotionMag = curMag;
}

// Scene linear whose display map is d. Reinhard/sRGB inverts exactly; R4's
// ACES transform by 8 fixed-point steps (W5/taa/inv.py: mean under 0.1 codes).
float3 sceneOfDisplay(float3 d)
{
    float3 x;
    [branch] if (mainAces != 0u)
    {
        const float3 l = pow(clamp(d, 0.0f, 0.98f), 2.2f);
        x = max(l / (1.0f - l), 1e-4f);
        [unroll] for (int i = 0; i < 8; ++i)
        {
            const float3 y = r4MainAcesDisplay(x, gradeColor, gradeExposure, gradeSaturation);
            x *= clamp(pow((max(d, 0.0f) + 0.02f) / (y + 0.02f), 2.6f), 0.25f, 4.0f);
        }
    }
    else
    {
        const float3 e = clamp(d, 0.0f, 0.999f);
        const float3 l = float3(e.r <= 0.04045f ? e.r / 12.92f : pow((e.r + 0.055f) / 1.055f, 2.4f),
            e.g <= 0.04045f ? e.g / 12.92f : pow((e.g + 0.055f) / 1.055f, 2.4f),
            e.b <= 0.04045f ? e.b / 12.92f : pow((e.b + 0.055f) / 1.055f, 2.4f));
        x = l / (1.0f - min(l, 0.999f));
    }
    return x / max(exposureScale, 1e-6f);
}
#endif

ResolveOutput PSMain(VSOutput input)
{
    int2 pixel = int2(input.position.xy);
    ResolveOutput output;
    uint id = t_currentId.Load(int3(pixel, 0));
    output.hud = (id >> 28) >= 0xeu ? 1u : 0u;
#ifdef R5_TAA_DISPLAY
    float3 display;
    resolveDisplay(pixel, id, display, output.motionMag);
    output.colour = float4(display, t_current.Load(int3(pixel, 0)).a);
#else
    resolveColour(pixel, t_current.Load(int3(pixel, 0)), id, output.hud,
                  output.colour, output.motionMag);
#endif
    return output;
}

// R4 ProcessCAS (postprocess_cas.ps) on the scene copy; history keeps the
// unsharpened resolve. Added by Claude Sonnet 5.6 (N8 M2 2F).
float3 casTap(int2 p)
{
    float3 v = t_resolved.Load(int3(clamp(p, int2(0, 0), int2(width, height) - 1), 0)).xyz;
    return v * rcp(1.0f + v);
}

float4 PSCopy(VSOutput input) : SV_Target0
{
    int2 p = int2(input.position.xy);
    float4 source = t_resolved.Load(int3(p, 0));
#ifdef R5_TAA_DISPLAY
    return float4(sceneOfDisplay(source.rgb), source.a);
#endif
    if (casIntensity <= 0.0f)
        return source;

    float3 a = casTap(p + int2(-1, -1)), b = casTap(p + int2(0, -1)), c = casTap(p + int2(1, -1));
    float3 d = casTap(p + int2(-1, 0)), e = casTap(p), f = casTap(p + int2(1, 0));
    float3 g = casTap(p + int2(-1, 1)), h = casTap(p + int2(0, 1)), i = casTap(p + int2(1, 1));

    float3 mnRGB = min(min(min(d, e), min(f, b)), h);
    mnRGB += min(mnRGB, min(min(a, c), min(g, i)));
    float3 mxRGB = max(max(max(d, e), max(f, b)), h);
    mxRGB += max(mxRGB, max(max(a, c), max(g, i)));

    float3 ampRGB = rsqrt(saturate(min(mnRGB, 2.0 - mxRGB) * rcp(max(mxRGB, 1e-6))));
    float3 wRGB = -rcp(ampRGB * 5.0);
    float3 window = (b + d) + (f + h);
    float3 outColor = saturate((window * wRGB + e) * rcp(4.0 * wRGB + 1.0));
    outColor = lerp(e, outColor, max(casIntensity, 0.01f));
    return float4(outColor * rcp(max(0.00001f, 1.0 - outColor)), 1.0f);
}
)";

} // namespace level_temporal_shader
