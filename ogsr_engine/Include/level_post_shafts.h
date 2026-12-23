#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace level_post_shafts
{
struct Extent
{
    std::uint32_t width = 0, height = 0;
};

enum class Decision { unavailable, heatvision, disabled, otherMode, ogse };

constexpr Decision r4Decision(bool heatvision, bool enabled, bool ogseMode)
{
    if (heatvision)
        return Decision::heatvision;
    if (!enabled)
        return Decision::disabled;
    return ogseMode ? Decision::ogse : Decision::otherMode;
}

constexpr const char* decisionName(Decision decision)
{
    switch (decision)
    {
    case Decision::heatvision: return "heatvision";
    case Decision::disabled: return "disabled";
    case Decision::otherMode: return "other_mode";
    case Decision::ogse: return "ogse";
    default: return "unavailable";
    }
}

struct BlurInputs
{
    // Shader rows of m_VP, as uploaded by R4's Fmatrix constant setter.
    std::array<float, 16> viewProjection{};
    std::array<float, 4> eyePosition{}, eyeDirection{}, sunDirection{};
    float intensity = 0.f, length = 0.f, radius = 0.f;
};

enum class JitterHq { unavailable, nullSrv, bound };

constexpr const char* jitterHqName(JitterHq jitter)
{
    switch (jitter)
    {
    case JitterHq::nullSrv: return "null";
    case JitterHq::bound: return "bound";
    default: return "unavailable";
    }
}

struct FinalInputs
{
    std::array<float, 4> sunColor{};
    JitterHq jitterHq = JitterHq::unavailable;
};

struct Inputs
{
    Extent display{};
    Decision decision = Decision::unavailable;
    BlurInputs blur{};
    FinalInputs final{};
};

constexpr std::array<float, 4> renderRes(Extent render)
{
    const auto width = static_cast<float>(render.width);
    const auto height = static_cast<float>(render.height);
    return {width, height, 1.f / width, 1.f / height};
}

// CPU reference for the display-space triangle UV and render-space Load taps.
constexpr std::array<std::array<int, 2>, 3> taps(
    std::uint32_t x, std::uint32_t y, Extent display, Extent render)
{
    const auto [width, height, invWidth, invHeight] = renderRes(render);
    const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(display.width);
    const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(display.height);
    return {{
        {static_cast<int>(u * width), static_cast<int>((v + invHeight) * height)},
        {static_cast<int>((u + invWidth) * width), static_cast<int>((v + 0.65f * invHeight) * height)},
        {static_cast<int>((u - invWidth) * width), static_cast<int>((v + 0.65f * invHeight) * height)},
    }};
}

struct Mask
{
    float rgb, alpha;
};

// The input is view-space Z from Position.z. Texture.Load returns zero for
// out-of-range taps, matching the cleared sky value.
constexpr Mask mask(float first, float second, float third)
{
    const auto normalized = [](float depth) {
        return depth >= 0.001f ? std::clamp(depth / 180.f, 0.f, 1.f) : 0.f;
    };
    const float alpha = (normalized(first) + normalized(second) + normalized(third)) * 0.333f;
    return {std::clamp(1.f - alpha * 1000.f, 0.f, 1.f), alpha};
}

inline constexpr std::array blurSteps{1.f, 0.7f, 0.3f};
inline constexpr float blurLength = 0.2f;
inline constexpr int blurSamples = 11; // 55 * blurLength

constexpr std::array<float, 4> blurParams(const BlurInputs& inputs, std::size_t pass)
{
    return {inputs.intensity, inputs.length, blurSteps[pass], inputs.radius};
}

struct ProjectedSun
{
    float u, v, angleCos;
};

// CPU reference for the shader projection, also used in the trace receipt.
inline ProjectedSun projectSun(const BlurInputs& inputs)
{
    const auto& d = inputs.sunDirection;
    const auto& m = inputs.viewProjection;
    const auto& eye = inputs.eyePosition;
    const auto& forward = inputs.eyeDirection;
    const float distance = 180.f / std::sqrt(1.f - d[1] * d[1]);
    const float x = distance * d[0] + eye[0];
    const float y = distance * d[1] + eye[1];
    const float z = distance * d[2] + eye[2];
    const float clipX = x * m[0] + y * m[1] + z * m[2] + m[3];
    const float clipY = x * m[4] + y * m[5] + z * m[6] + m[7];
    const float clipW = x * m[12] + y * m[13] + z * m[14] + m[15];
    const float invLength = 1.f / std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    const float angle = -forward[0] * (d[0] * invLength) -
        forward[1] * (d[1] * invLength) - forward[2] * (d[2] * invLength);
    return {(clipX + clipW) * 0.5f / clipW, (clipW - clipY) * 0.5f / clipW, angle};
}

// CPU reference for the two off-center E4 taps. The swizzle is R4's yx.
inline std::array<float, 2> finalTapOffset(float u, float v, ProjectedSun sun, Extent display)
{
    const float du = sun.u - u;
    const float dv = sun.v - v;
    const float length = std::sqrt(du * du + dv * dv);
    if (length == 0.f)
        return {};
    return {dv / length / static_cast<float>(display.width),
        du / length / static_cast<float>(display.height)};
}

// CPU reference for the measured null-HQ case. Samples are already linearly filtered.
constexpr std::array<float, 4> finalPixel(const std::array<float, 3>& scene,
    const std::array<float, 3>& center, const std::array<float, 3>& plus,
    const std::array<float, 3>& minus, const std::array<float, 4>& sunColor, float intensity)
{
    std::array<float, 4> result{0.f, 0.f, 0.f, 1.f};
    for (std::size_t c = 0; c < scene.size(); ++c)
    {
        const float shafts = center[c] * 0.5f + plus[c] * 0.25f + minus[c] * 0.25f;
        result[c] = scene[c] + shafts * sunColor[c] * (1.f - scene[c]) * intensity;
    }
    return result;
}

inline float unorm8(float value)
{
    // D3D UNORM saturates (including NaN to zero) and rounds ties to even.
    const float scaled = (std::max)(0.f, (std::min)(value, 1.f)) * 255.f;
    const int lower = static_cast<int>(scaled);
    const float fraction = scaled - static_cast<float>(lower);
    return static_cast<float>(lower + (fraction > 0.5f || (fraction == 0.5f && lower % 2))) / 255.f;
}

// CPU reference for one pass. read returns normalized RGBA8 values for in-bounds pixels.
template <typename Read>
std::array<float, 4> blurPixel(std::uint32_t x, std::uint32_t y, Extent screen,
    ProjectedSun sun, const std::array<float, 4>& params, Read read)
{
    const auto [width, height, invWidth, invHeight] = renderRes(screen);
    float u = (static_cast<float>(x) + 0.5f) * invWidth;
    float v = (static_cast<float>(y) + 0.5f) * invHeight;
    const float du = sun.u - u;
    const float dv = sun.v - v;
    const float aspectV = dv * (1.333f * height / width);
    const auto saturate = [](float value) { return (std::max)(0.f, (std::min)(value, 1.f)); };
    const float fade = saturate(saturate(sun.angleCos) *
        saturate(1.f - saturate(std::sqrt(du * du + aspectV * aspectV) / params[3])));
    const float step = sun.angleCos * params[2] * params[1] * blurLength;
    const auto load = [&](float tu, float tv) -> std::array<float, 4> {
        const float px = std::trunc(tu * width);
        const float py = std::trunc(tv * height);
        if (!(px >= 0.f && px < width && py >= 0.f && py < height))
            return {};
        return read(static_cast<int>(px), static_cast<int>(py));
    };

    auto accum = load(u, v);
    for (int i = 1; i < blurSamples; ++i)
    {
        u += du * step;
        v += dv * step;
        const auto sample = load(u, v);
        const float weight = 1.f - static_cast<float>(i) / blurSamples;
        for (std::size_t c = 0; c < 3; ++c)
            accum[c] += sample[c] * weight;
    }
    for (std::size_t c = 0; c < 3; ++c)
        accum[c] = unorm8(accum[c] / blurSamples * 2.f * fade);
    accum[3] = unorm8(accum[3] / blurSamples * 2.f +
        (saturate(sun.angleCos * 0.1f + 0.9f) - 0.99999f));
    return accum;
}
}
