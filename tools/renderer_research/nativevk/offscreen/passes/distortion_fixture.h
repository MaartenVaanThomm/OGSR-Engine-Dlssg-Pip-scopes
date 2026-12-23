#pragma once
// Distortion combine pass: synthetic fixture, CPU expected values and
// tolerance. Stated before the first scored run.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
//
// Formula (combine_distort.ps; level_distortion_shader.h is its port):
//   offset = (mask.xy - 127/255) * 0.05 (def_distort); center = uv + offset;
//   if position.z at center < position.z at uv: center = uv;
//   out = scene at center. All three sampled point, clamped (smp_nofilter).
// State: one full-screen triangle, no blending, no depth, back faces culled with
//   front clockwise (CULL_CCW, r4_rendertarget_phase_combine.cpp:214; the
//   triangle is clockwise on screen).
// Tolerance: exact. A point sample copies an RGBA16F texel unchanged, and no
//   sample position of the fixture lies within 0.05 pixel of a texel edge.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace distortion_fixture
{
constexpr uint32_t kSize = 64, kTile = 8, kGrid = 8;
constexpr float kOutputClear[4]{0.f, 0.f, 0.f, 0.f};

// Inputs are constant over 8x8 tiles.
inline std::array<float, 4> sceneTexel(uint32_t x, uint32_t y)
{
    const uint32_t tx = x / kTile, ty = y / kTile;
    return {tx / 8.f, ty / 8.f, ((tx + ty) % 2) ? 1.5f : .5f, 1.f};
}
// Mask bytes: red and green pick the offset.
inline std::array<uint8_t, 4> maskTexel(uint32_t x, uint32_t y)
{
    constexpr uint8_t values[4]{127, 255, 0, 127};
    return {values[(x / kTile) % 4], values[(y / kTile) % 4], 0, 127};
}
inline float depthTexel(uint32_t x, uint32_t y)
{
    // Every third tile diagonal is nearer than its neighbours; sky (0) on one.
    const uint32_t d = (x / kTile + y / kTile) % 5;
    return d == 0 ? 2.f : d == 3 ? 0.f : 10.f;
}

enum class Fault
{
    None,
    NoDepthTest, // position buffer uniform
    CullFront    // cull front instead of back (front stays clockwise): the triangle is culled
};

// Pixel coordinate of the sample, in texels, before truncation.
inline std::array<double, 2> samplePoint(uint32_t x, uint32_t y)
{
    const auto m = maskTexel(x, y);
    return {x + 0.5 + (m[0] - 127) / 255.0 * 0.05 * kSize, y + 0.5 + (m[1] - 127) / 255.0 * 0.05 * kSize};
}

inline std::array<float, 4> expected(uint32_t x, uint32_t y, Fault fault = Fault::None)
{
    if (fault == Fault::CullFront)
        return {kOutputClear[0], kOutputClear[1], kOutputClear[2], kOutputClear[3]};
    const auto p = samplePoint(x, y);
    const auto texel = [](double v) { return static_cast<uint32_t>(std::clamp(std::floor(v), 0.0, kSize - 1.0)); };
    uint32_t cx = texel(p[0]), cy = texel(p[1]);
    if (fault != Fault::NoDepthTest && depthTexel(cx, cy) < depthTexel(x, y))
        cx = x, cy = y;
    return sceneTexel(cx, cy);
}

inline uint32_t differingPixels(Fault fault)
{
    uint32_t count = 0;
    for (uint32_t y = 0; y < kSize; ++y)
        for (uint32_t x = 0; x < kSize; ++x)
            count += expected(x, y) != expected(x, y, fault);
    return count;
}
}
