#pragma once

#include <cstddef>

namespace level_r4_aces_shader
{
// Keep the HLSL in separate literals and join at compile time for MSVC C2026.
template <std::size_t... Sizes>
constexpr auto join(const char (&...parts)[Sizes])
{
    struct
    {
        char text[1 + ((Sizes - 1) + ...)]{};
    } result;
    std::size_t offset = 0;
    const auto append = [&](const auto& part) {
        for (std::size_t i = 0; i + 1 < sizeof(part); ++i)
            result.text[offset++] = part[i];
    };
    (append(parts), ...);
    return result;
}

inline constexpr char source[] = R"(
static const float contrastMid = 0.18f;
static const float contrastReduce = 0.7f;
static const float contrastBoost = 1.42857f;
static const float acesBlackOffset = 0.00001525878f;
static const float3x3 ap0ToAp1 = {
    1.4514393161, -0.2365107469, -0.2149285693,
    -0.0765537734, 1.1762296998, -0.0996759264,
    0.0083161484, -0.0060324498, 0.9977163014
};
static const float3x3 ap1ToAp0 = {
    0.6954522414, 0.1406786965, 0.1638690622,
    0.0447945634, 0.8596711185, 0.0955343182,
    -0.0055258826, 0.0040252103, 1.0015006723
};
static const float3x3 blueFix = {
    0.9404372683, -0.0183068787, 0.0778696104,
    0.0083786969, 0.8286599939, 0.1629613092,
    0.0005471261, -0.0008833746, 1.0003362486
};

float3 contrast(float3 value, float exponent)
{
    return pow(max(0.0f, value), exponent) * contrastMid / pow(contrastMid, exponent);
}

float toAcesCc(float x)
{
    // AP0 -> AP1 can move saturated inputs outside the log domain.
    const float logInput = x < 0.00003051757f ? acesBlackOffset + x * 0.5f : x;
    return (log2(logInput > 0.0f ? logInput : acesBlackOffset) + 9.72f) / 17.52f;
}

float fromAcesCc(float x)
{
    const float decoded = exp2(x * 17.52f - 9.72f);
    return x < -0.3013698630f ? 2.0f * (decoded - acesBlackOffset) : decoded;
}

float signedPower(float x, float exponent)
{
    const float polarity = x >= 0.0f ? 1.0f : -1.0f;
    return exponent == 0.0f ? polarity : polarity * pow(abs(x), exponent);
}

float3 applyCdl(float3 rgb, float3 cdlColor, float cdlExposure, float cdlSaturation)
{
    rgb = float3(toAcesCc(rgb.r), toAcesCc(rgb.g), toAcesCc(rgb.b)) * cdlExposure;
    const float3 exponent = 2.0f * (1.0f - cdlColor);
    rgb = float3(signedPower(rgb.r, exponent.r), signedPower(rgb.g, exponent.g), signedPower(rgb.b, exponent.b));
    const float luma = dot(rgb, float3(0.2125f, 0.7154f, 0.0721f));
    rgb = luma + cdlSaturation * (rgb - luma);
    return float3(fromAcesCc(rgb.r), fromAcesCc(rgb.g), fromAcesCc(rgb.b));
}

// R4 ACES.h and ACES_LMT.h (Stephen Hill, Unity Technologies and other contributors).
static const float halfMax = 65504.0f;
static const float3 ap1Luma = float3(0.272229f, 0.674082f, 0.0536895f);
static const float3x3 srgbToAp0 = {
    0.4397010, 0.3829780, 0.1773350,
    0.0897923, 0.8134230, 0.0967616,
    0.0175440, 0.1115440, 0.8707040
};
static const float3x3 ap1ToXyz = {
    0.6624541811, 0.1340042065, 0.1561876870,
    0.2722287168, 0.6740817658, 0.0536895174,
    -0.0055746495, 0.0040607335, 1.0103391003
};
static const float3x3 xyzToAp1 = {
    1.6410233797, -0.3248032942, -0.2364246952,
    -0.6636628587, 1.6153315917, 0.0167563477,
    0.0117218943, -0.0082844420, 0.9883948585
};
static const float3x3 ap1ToSrgb = {
    1.70505, -0.62179, -0.08326,
    -0.13026, 1.14080, -0.01055,
    -0.02400, -0.12897, 1.15297
};

// cdlExposure < 0 selects R4's USE_ACES-off branch (ssfx_use_aces off, tonemap_srgb.h):
// the CDL exposure is its magnitude, there are no AP0/AP1 conversions and no blue fix.
float3 r4AcesLmt(float3 rgb, float3 cdlColor, float cdlExposure, float cdlSaturation)
{
    const bool aces = cdlExposure >= 0.0f;
    float3 work = rgb;
    [flatten] if (aces)
        work = clamp(mul(ap0ToAp1, rgb), 0.0f, halfMax);
    float3 graded = applyCdl(work, cdlColor, abs(cdlExposure), cdlSaturation);
    [flatten] if (aces)
        graded = clamp(graded, 0.0f, halfMax);
    graded = contrast(graded, contrastReduce);
    // blueFix stores the transpose of R4's row-vector correction matrix.
    [flatten] if (aces)
        graded = mul(blueFix, mul(ap1ToAp0, graded));
    return graded;
}

float3 r4AcesRrt(float3 ap0)
{
    const float lo = min(min(ap0.r, ap0.g), ap0.b);
    const float hi = max(max(ap0.r, ap0.g), ap0.b);
    const float saturation = (max(hi, 1e-4f) - max(lo, 1e-4f)) / max(hi, 1e-2f);

    const float r = ap0.r;
    const float g = ap0.g;
    const float b = ap0.b;
    const float chroma = sqrt(max(0.0f, b * (b - g) + g * (g - r) + r * (r - b)));
    const float yc = (b + g + r + 1.75f * chroma) / 3.0f;
    const float knee = (saturation - 0.4f) / 0.2f;
    const float shoulder = max(1.0f - abs(knee / 2.0f), 0.0f);
    const float gain = 0.05f * (1.0f + sign(knee) * (1.0f - shoulder * shoulder)) / 2.0f;
    const float glowMid = 0.08f;
    const float glow = yc <= (2.0f / 3.0f) * glowMid ? gain :
        (yc >= 2.0f * glowMid ? 0.0f : gain * (glowMid / yc - 0.5f));
    ap0 *= 1.0f + glow;

    // atan2 gives a hue already centered at red (zero degrees).
    float hue = 0.0f;
    if (ap0.r != ap0.g || ap0.g != ap0.b)
        hue = (180.0f / 3.14159265f) * atan2(sqrt(3.0f) * (ap0.g - ap0.b), 2.0f * ap0.r - ap0.g - ap0.b);
    const float weight = smoothstep(0.0f, 1.0f, 1.0f - abs(2.0f * hue / 135.0f));
    ap0.r += weight * weight * saturation * (0.03f - ap0.r) * (1.0f - 0.82f);

    const float3 ap1 = clamp(mul(ap0ToAp1, clamp(ap0, 0.0f, halfMax)), 0.0f, halfMax);
    const float3 x = 1.4f * lerp(dot(ap1, ap1Luma).xxx, ap1, 0.96f);
    return x * (278.5085f * x + 10.7772f) / (x * (293.6045f * x + 88.7122f) + 80.6889f);
}

float3 r4DisplayEncode(float3 linearRgb)
{
    return pow(max(0.0f, linearRgb), 1.0f / 2.2f);
}

float3 r4AcesOdt(float3 ap1)
{
    float3 xyz = mul(ap1ToXyz, ap1);
    const float2 xy = xyz.xy / max(xyz.x + xyz.y + xyz.z, 1e-4f);
    const float y = pow(clamp(xyz.y, 0.0f, halfMax), 0.9811f);
    const float scale = y / max(xy.y, 1e-4f);
    xyz = float3(xy.x * scale, y, (1.0f - xy.x - xy.y) * scale);
    ap1 = mul(xyzToAp1, xyz);
    ap1 = lerp(dot(ap1, ap1Luma).xxx, ap1, 0.93f);
    return saturate(r4DisplayEncode(mul(ap1ToSrgb, ap1)));
}

float3 r4MainAcesDisplay(float3 sceneLinear, float3 cdlColor, float cdlExposure, float cdlSaturation)
{
    float3 display;
    [branch] if (cdlExposure < 0.0f)
    {
        // Reinhard with white at 11.2, on the linear sRGB primaries.
        const float3 x = contrast(r4AcesLmt(max(0.0f, sceneLinear), cdlColor, cdlExposure, cdlSaturation),
            contrastBoost);
        display = saturate(r4DisplayEncode(x / (x + 1.0f) / (11.2f / 12.2f)));
    }
    else
    {
        // The FP16 hub is already linear. Start R4's IDT at the primaries conversion.
        const float3 ap0 = mul(srgbToAp0, max(0.0f, sceneLinear));
        display = r4AcesOdt(r4AcesRrt(r4AcesLmt(ap0, cdlColor, cdlExposure, cdlSaturation)));
    }
    return display;
}

)";
} // namespace level_r4_aces_shader
