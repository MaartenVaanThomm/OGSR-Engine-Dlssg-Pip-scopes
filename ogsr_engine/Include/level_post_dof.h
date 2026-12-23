#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace level_post_dof
{
enum class Reason { unavailable, pipView, heatvision, zeroParams, eligible };

constexpr bool isHeatvision(int pnvMode)
{
    return pnvMode == 2 || pnvMode == 3;
}

using ZeroChecks = std::array<bool, 4>; // R4 fis_zero results in x, y, z, w order.

constexpr bool allZero(const ZeroChecks& zero)
{
    return zero[0] && zero[1] && zero[2] && zero[3];
}

constexpr Reason r4Decision(bool pip, int pnvMode, const ZeroChecks& zero)
{
    if (pip)
        return Reason::pipView;
    if (isHeatvision(pnvMode))
        return Reason::heatvision;
    return allZero(zero) ? Reason::zeroParams : Reason::eligible;
}

constexpr const char* reasonName(Reason reason)
{
    switch (reason)
    {
    case Reason::pipView: return "pip_view";
    case Reason::heatvision: return "heatvision";
    case Reason::zeroParams: return "zero_params";
    case Reason::eligible: return "eligible";
    default: return "unavailable";
    }
}

struct Inputs
{
    std::array<float, 4> params{}; // ssfx_wpn_dof_1
    float peripheral = 0.f; // ssfx_wpn_dof_2.x; its .y is bound to zero.
    std::array<float, 4> projection{}; // dev_mProject, with HUD depth coefficients in z/w.
    std::uint32_t screenWidth = 0, screenHeight = 0; // R4 display-sized screen_res.xy.
    std::uint32_t depthWidth = 0, depthHeight = 0; // Render-sized R4 DOF depth footprint.
    int pnvMode = 0;
    ZeroChecks zero{};
    Reason reason = Reason::unavailable;
};

constexpr float skyEpsilon = 0.001f;
constexpr float hudDepthScale = 50.f;

inline bool validShaderInputs(const Inputs& inputs)
{
    return inputs.screenWidth && inputs.screenHeight && inputs.depthWidth && inputs.depthHeight &&
        std::all_of(inputs.params.begin(), inputs.params.end(), [](float v) { return std::isfinite(v); }) &&
        std::isfinite(inputs.peripheral) && std::isfinite(inputs.projection[2]) &&
        std::isfinite(inputs.projection[3]) && inputs.projection[2] != 0.f;
}

constexpr float chromaticOffset(std::uint32_t screenWidth)
{
    // R4 assigns float2(4 / width, 4 / height) to a scalar (takes X).
    return 4.f / static_cast<float>(screenWidth);
}

struct ShaderConstants
{
    std::array<float, 4> params;
    float projectionZ, projectionW, peripheral, chromaticOffset;
    float inverseRasterWidth, inverseRasterHeight, screenAspect, pad;
};
static_assert(sizeof(ShaderConstants) == 12 * sizeof(float));

constexpr ShaderConstants shaderConstants(const Inputs& inputs, std::uint32_t width, std::uint32_t height)
{
    return {inputs.params, inputs.projection[2], inputs.projection[3], inputs.peripheral,
        chromaticOffset(inputs.screenWidth), 1.f / static_cast<float>(width),
        1.f / static_cast<float>(height),
        static_cast<float>(inputs.screenHeight) / static_cast<float>(inputs.screenWidth), 0.f};
}

// CPU references for the depth and blend terms in ogsr_dof.ps / screenspace_dof.h.
constexpr float viewDepth(float deviceDepth, const Inputs& inputs)
{
    return inputs.projection[2] / (std::min(1.f, deviceDepth * hudDepthScale) - inputs.projection[3]);
}

inline float smoothStep(float start, float end, float value)
{
    const float t = std::fmin(1.f, std::fmax(0.f, (value - start) / (end - start)));
    return t * t * (3.f - 2.f * t);
}

struct Weights
{
    float nearBlur, peripheralBlend, farBlend;
};

inline Weights weights(float depth, float u, float v, const Inputs& inputs)
{
    const auto& p = inputs.params;
    float nearBlur = depth > skyEpsilon ? p[3] * (1.f - smoothStep(p[0], p[1], depth)) : 0.f;
    float edgeBlur = 0.f;
    if (inputs.peripheral > 0.f)
    {
        edgeBlur = std::pow(smoothStep(0.f, std::clamp(1.f - inputs.peripheral, 0.f, 1.f),
            std::hypot(u - 0.5f, v - 0.5f)), 1.5f) * 1.33f;
        nearBlur = std::clamp(nearBlur + edgeBlur, 0.f, 1.f) * p[3];
    }
    return {nearBlur, nearBlur > 0.f ? std::clamp(0.4f - (1.f - edgeBlur), 0.f, 1.f) : 0.f,
        p[2] > 0.f ? std::clamp(smoothStep(1.f, 2.4f, std::abs(depth)) +
            static_cast<float>(depth <= skyEpsilon), 0.f, 1.f) * p[2] : 0.f};
}

inline constexpr float fixtureNearDepth = 0.005f;
inline constexpr float fixtureFarDepth = 1.f;

constexpr Inputs fixtureInputs(std::uint32_t width, std::uint32_t height)
{
    // Near half spreads the HDR impulse; far half selects CA-shifted blur2.
    return {{0.2f, 0.8f, 1.f, 16.f}, 0.f, {-0.1f, 1.025f, -0.1f, 1.025f},
        width, height, width, height, 0, {}, Reason::eligible};
}
} // namespace level_post_dof
