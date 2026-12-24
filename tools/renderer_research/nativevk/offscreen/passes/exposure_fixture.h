#pragma once
// Exposure and tone mapping pass: synthetic fixture and CPU expected values,
// written from the R4 sources (not from the HLSL port). Tolerances:
// exposure_tolerance.txt, committed before the first scored run.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.
//
//   scene 640x360 RGBA16F (the render extent); its level changes every frame.
//     Frame 0 is one flat colour whose bloom codes are 15.40, 12.33 and 9.24:
//     all round down, so the 8-bit store is visible in the luminance.
//   bloom_build.ps: 256x256, four linear taps at .5/render + i/256 + {0,1/512},
//     pow(pow(c,2.2)*scale, 1/2.2)/9, sum of four / 2, stored in 8 bits.
//     scale is the image written two frames ago (first two frames: 127/255).
//   bloom_luminance_1.ps: 64x64, four 2x2 box means of dot(c, LUMINANCE*9).
//   _2.ps: 8x8, sixteen 2x2 box means in four groups of four.
//   _3.ps: 1x1, mean of all sixteen over 8x8, pow 2.2, x / (y*m + z), then
//     lerp(previous, target, factor). No clamp.
//   combine_tonemap.ps: tonemap(colour, scale of this frame), alpha kept.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace exposure_fixture
{
constexpr uint32_t kWidth = 640, kHeight = 360, kFrames = 6;
constexpr float kLevels[kFrames]{0.3731f, 2.0f, 0.03f, 0.6f, 0.03f, 1.2f};
constexpr float kMiddleGray[4]{1.f, 0.7f, 0.30007f, 0.5f}; // lerp((1,0,1), (1,1,.0001), .7), factor .5
constexpr float kExposure = 1.1f, kSaturation = 0.9f, kGrading[3]{0.55f, 0.5f, 0.45f};
constexpr float kClear = 127.f / 255.f;

using Color = std::array<float, 3>;

inline uint16_t toHalf(float value) // zero or positive normal range, to nearest
{
    if (value == 0.f)
        return 0;
    int exponent = 0;
    const float fraction = std::frexp(value, &exponent); // [.5, 1)
    int mantissa = static_cast<int>(std::lround(fraction * 2048.f)) - 1024;
    if (mantissa == 1024)
        mantissa = 0, ++exponent;
    return static_cast<uint16_t>(((exponent + 14) << 10) | mantissa);
}
inline float fromHalf(uint16_t h)
{
    const int exponent = (h >> 10) & 31, mantissa = h & 1023;
    return exponent ? std::ldexp(static_cast<float>(1024 + mantissa), exponent - 25)
                    : std::ldexp(static_cast<float>(mantissa), -24);
}

// The texels as uploaded (RGBA16F).
inline std::vector<uint16_t> scene(uint32_t frame)
{
    std::vector<uint16_t> out(size_t(kWidth) * kHeight * 4);
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            const float v = kLevels[frame] *
                (frame ? 0.25f + float(x) / kWidth + 0.5f * ((x / 32 + y / 32) & 1) : 1.f);
            uint16_t* t = &out[(size_t(y) * kWidth + x) * 4];
            t[0] = toHalf(v), t[1] = toHalf(v * 0.8f), t[2] = toHalf(v * 0.6f), t[3] = toHalf(0.75f);
        }
    return out;
}

inline float power(float x, float e) { return x > 0.f ? std::pow(x, e) : 0.f; }
inline float toLinear(float x) { return power(x, 2.2f); }
inline float toSrgb(float x) { return power(x, 0.45454545f); }

// Linear clamp sample with 8 bits of subtexel precision.
inline Color sample(const std::vector<uint16_t>& image, float u, float v)
{
    const float px = u * kWidth - 0.5f, py = v * kHeight - 0.5f;
    const float x0 = std::floor(px), y0 = std::floor(py);
    const float fx = std::floor((px - x0) * 256.f + 0.5f) / 256.f, fy = std::floor((py - y0) * 256.f + 0.5f) / 256.f;
    Color out{};
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i)
        {
            const uint32_t x = static_cast<uint32_t>(std::clamp(int(x0) + i, 0, int(kWidth) - 1));
            const uint32_t y = static_cast<uint32_t>(std::clamp(int(y0) + j, 0, int(kHeight) - 1));
            const float weight = (i ? fx : 1.f - fx) * (j ? fy : 1.f - fy);
            for (int c = 0; c < 3; ++c)
                out[c] += weight * fromHalf(image[(size_t(y) * kWidth + x) * 4 + c]);
        }
    return out;
}

struct Frame
{
    std::vector<uint8_t> bloom;              // 256x256, rgb of each texel
    std::vector<std::array<float, 4>> lum64; // 64x64
    std::vector<std::array<float, 4>> lum8;  // 8x8
    float scale = 0.f;                       // this frame's
};

inline void adapt(Frame& f, float previous);

inline Frame luminance(const std::vector<uint16_t>& image, float bloomScale, float previous)
{
    Frame f;
    f.bloom.resize(256 * 256 * 3);
    for (uint32_t j = 0; j < 256; ++j)
        for (uint32_t i = 0; i < 256; ++i)
        {
            const float u = 0.5f / kWidth + i / 256.f, v = 0.5f / kHeight + j / 256.f, one = 1.f / 512.f;
            Color sum{};
            for (int tap = 0; tap < 4; ++tap)
            {
                const Color s = sample(image, u + (tap & 1) * one, v + (tap >> 1) * one);
                for (int c = 0; c < 3; ++c)
                    sum[c] += toSrgb(toLinear(s[c]) * bloomScale) / 9.f;
            }
            for (int c = 0; c < 3; ++c)
                f.bloom[(size_t(j) * 256 + i) * 3 + c] =
                    static_cast<uint8_t>(std::floor(std::clamp(sum[c] / 2.f, 0.f, 1.f) * 255.f + 0.5f));
        }
    adapt(f, previous);
    return f;
}

// The luminance steps over f.bloom (bloom_luminance_1 to 3): lum64, lum8, scale.
inline void adapt(Frame& f, float previous)
{
    const auto value = [&](uint32_t x, uint32_t y) {
        const uint8_t* t = &f.bloom[(size_t(y) * 256 + x) * 3];
        return (t[0] * 0.2125f + t[1] * 0.7154f + t[2] * 0.0721f) * 9.f / 255.f;
    };
    f.lum64.resize(64 * 64);
    for (uint32_t j = 0; j < 64; ++j)
        for (uint32_t i = 0; i < 64; ++i)
            for (uint32_t k = 0; k < 4; ++k)
            {
                const uint32_t x = 4 * i + 2 * (k & 1), y = 4 * j + 2 * (k >> 1);
                f.lum64[j * 64 + i][k] =
                    (value(x, y) + value(x + 1, y) + value(x, y + 1) + value(x + 1, y + 1)) / 4.f;
            }
    // The sixteen taps of one output texel; (cx, cy) is its offset in the source.
    const auto taps = [](const std::vector<std::array<float, 4>>& source, uint32_t edge, uint32_t cx, uint32_t cy) {
        std::array<float, 4> out{};
        for (int k = 0; k < 16; ++k)
        {
            const uint32_t x = (k * 2 + 1) % 8 + cx, y = (k / 4) * 2 + 1 + cy;
            float tap = 0.f;
            for (uint32_t dy = 0; dy < 2; ++dy)
                for (uint32_t dx = 0; dx < 2; ++dx)
                    for (float channel : source[size_t(y - 1 + dy) * edge + x - 1 + dx])
                        tap += channel / 16.f;
            out[k / 4] += tap / 4.f;
        }
        return out;
    };
    f.lum8.resize(8 * 8);
    for (uint32_t j = 0; j < 8; ++j)
        for (uint32_t i = 0; i < 8; ++i)
            f.lum8[j * 8 + i] = taps(f.lum64, 64, i * 8, j * 8);
    const auto last = taps(f.lum8, 8, 0, 0);
    const float result = toLinear((last[0] + last[1] + last[2] + last[3]) / 4.f);
    const float target = kMiddleGray[0] / (result * kMiddleGray[1] + kMiddleGray[2]);
    f.scale = previous + (target - previous) * kMiddleGray[3];
}

inline std::vector<Frame> frames()
{
    std::vector<Frame> out;
    for (uint32_t n = 0; n < kFrames; ++n)
        out.push_back(luminance(scene(n), n >= 2 ? out[n - 2].scale : kClear, n >= 1 ? out[n - 1].scale : kClear));
    return out;
}

// ---- combine_tonemap.ps: tonemap(), tonemap_srgb.h, ACES.H, ACES_LMT.h ----
using Matrix = std::array<float, 9>; // rows
inline Color mul(const Matrix& m, const Color& v)
{
    return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2],
        m[6] * v[0] + m[7] * v[1] + m[8] * v[2]};
}
constexpr Matrix kSrgbToAp0{0.4397010f, 0.3829780f, 0.1773350f, 0.0897923f, 0.8134230f, 0.0967616f, 0.0175440f,
    0.1115440f, 0.8707040f};
constexpr Matrix kAp0ToAp1{1.4514393161f, -0.2365107469f, -0.2149285693f, -0.0765537734f, 1.1762296998f,
    -0.0996759264f, 0.0083161484f, -0.0060324498f, 0.9977163014f};
constexpr Matrix kAp1ToAp0{0.6954522414f, 0.1406786965f, 0.1638690622f, 0.0447945634f, 0.8596711185f,
    0.0955343182f, -0.0055258826f, 0.0040252103f, 1.0015006723f};
constexpr Matrix kAp1ToSrgb{1.70505f, -0.62179f, -0.08326f, -0.13026f, 1.14080f, -0.01055f, -0.02400f, -0.12897f,
    1.15297f};
constexpr Matrix kAp1ToXyz{0.6624541811f, 0.1340042065f, 0.1561876870f, 0.2722287168f, 0.6740817658f,
    0.0536895174f, -0.0055746495f, 0.0040607335f, 1.0103391003f};
constexpr Matrix kXyzToAp1{1.6410233797f, -0.3248032942f, -0.2364246952f, -0.6636628587f, 1.6153315917f,
    0.0167563477f, 0.0117218943f, -0.0082844420f, 0.9883948585f};
// Blue_Fix is mul(aces, correctionMatrix): here its transpose as a column product.
constexpr Matrix kBlueFix{0.9404372683f, -0.0183068787f, 0.0778696104f, 0.0083786969f, 0.8286599939f,
    0.1629613092f, 0.0005471261f, -0.0008833746f, 1.0003362486f};

inline float half(float x) { return std::clamp(x, 0.f, 65504.f); }
inline float luma(const Color& c) { return c[0] * 0.2125f + c[1] * 0.7154f + c[2] * 0.0721f; }
inline float contrast(float x, float amount) { return power(x, amount) * 0.18f / std::pow(0.18f, amount); }

inline void colourGrade(Color& c) // Color_Grading with ACES_settings.h
{
    for (int i = 0; i < 3; ++i)
    {
        float x = half(c[i]);
        x = (x < 0.00003051757f ? std::log2(0.00001525878f + x * 0.5f) : std::log2(x)) + 9.72f;
        x = x / 17.52f * kExposure;
        const float exponent = 2.f * (1.f - kGrading[i]);
        c[i] = (x >= 0.f ? 1.f : -1.f) * std::pow(std::fabs(x), exponent);
    }
    const float grey = luma(c);
    for (int i = 0; i < 3; ++i)
    {
        const float x = grey + kSaturation * (c[i] - grey);
        const float linear = std::exp2(x * 17.52f - 9.72f);
        c[i] = half(x < -0.3013698630f ? (linear - 0.00001525878f) * 2.f : linear);
    }
}

inline Color rrt(Color a) // ACES_RRT
{
    const float lo = std::min({a[0], a[1], a[2]}), hi = std::max({a[0], a[1], a[2]});
    const float saturation = (std::max(hi, 1e-4f) - std::max(lo, 1e-4f)) / std::max(hi, 1e-2f);
    const float r = a[0], g = a[1], b = a[2];
    const float chroma = std::sqrt(std::max(0.f, b * (b - g) + g * (g - r) + r * (r - b)));
    const float yc = (b + g + r + 1.75f * chroma) / 3.f;
    const float s = (saturation - 0.4f) / 0.2f;
    const float t = std::max(1.f - std::fabs(s / 2.f), 0.f);
    const float sigmoid = (1.f + (s > 0.f ? 1.f : s < 0.f ? -1.f : 0.f) * (1.f - t * t)) / 2.f;
    const float gain = 0.05f * sigmoid;
    const float glow = yc <= 2.f / 3.f * 0.08f ? gain : yc >= 2.f * 0.08f ? 0.f : gain * (0.08f / yc - 0.5f);
    for (float& channel : a)
        channel *= 1.f + glow;
    float hue = a[0] == a[1] && a[1] == a[2]
        ? 0.f
        : 180.f / 3.14159265f * std::atan2(std::sqrt(3.f) * (a[1] - a[2]), 2.f * a[0] - a[1] - a[2]);
    if (hue < 0.f)
        hue += 360.f;
    if (hue > 180.f)
        hue -= 360.f;
    const float edge = std::clamp(1.f - std::fabs(2.f * hue / 135.f), 0.f, 1.f);
    float weight = edge * edge * (3.f - 2.f * edge);
    weight *= weight;
    a[0] += weight * saturation * (0.03f - a[0]) * (1.f - 0.82f);
    for (float& channel : a)
        channel = half(channel);
    Color ap1 = mul(kAp0ToAp1, a);
    for (float& channel : ap1)
        channel = half(channel);
    const float y = ap1[0] * 0.272229f + ap1[1] * 0.674082f + ap1[2] * 0.0536895f;
    for (float& channel : ap1)
    {
        const float x = (y + (channel - y) * 0.96f) * 1.4f;
        channel = x * (278.5085f * x + 10.7772f) / (x * (293.6045f * x + 88.7122f) + 80.6889f);
    }
    return ap1;
}

inline Color odt(const Color& oces) // ACES_ODT
{
    Color xyz = mul(kAp1ToXyz, oces);
    const float divisor = std::max(xyz[0] + xyz[1] + xyz[2], 1e-4f);
    const float x = xyz[0] / divisor, y = xyz[1] / divisor;
    const float brightness = std::pow(half(xyz[1]), 0.9811f);
    const float m = brightness / std::max(y, 1e-4f);
    xyz = {x * m, brightness, (1.f - x - y) * m};
    Color ap1 = mul(kXyzToAp1, xyz);
    const float grey = ap1[0] * 0.272229f + ap1[1] * 0.674082f + ap1[2] * 0.0536895f;
    for (float& channel : ap1)
        channel = grey + (channel - grey) * 0.93f;
    Color out = mul(kAp1ToSrgb, ap1);
    for (float& channel : out)
        channel = std::clamp(toSrgb(channel), 0.f, 1.f);
    return out;
}

inline Color tonemap(const Color& colour, float scale, bool aces)
{
    Color x{};
    for (int i = 0; i < 3; ++i)
        x[i] = toLinear(toSrgb(toLinear(colour[i]) * scale));
    if (aces)
    {
        Color a = mul(kAp0ToAp1, mul(kSrgbToAp0, x));
        colourGrade(a);
        for (float& channel : a)
            channel = contrast(channel, 0.7f);
        return odt(rrt(mul(kBlueFix, mul(kAp1ToAp0, a))));
    }
    colourGrade(x);
    for (float& channel : x)
    {
        channel = contrast(contrast(channel, 0.7f), 1.42857f);
        channel = channel / (channel + 1.f);
        channel /= 11.2f / 12.2f;
        channel = std::clamp(toSrgb(channel), 0.f, 1.f);
    }
    return x;
}
}
