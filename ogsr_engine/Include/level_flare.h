// R4's sun gradient and sun disc quads (dxLensFlareRender::Render, bGradient and
// bSun) as plain data.
// Author: Claude Sonnet 5.6. std only; the engine and tests/ share it.
#pragma once

#include "level_post_pp.h"

#include <cstdint>
#include <memory>

namespace level_flare
{
// The D3D12 path has no engine includes, so the bridge lends it the engine
// log for the rows that prove a draw was recorded.
using Sink = void (*)(const char* line);
inline Sink sink = nullptr;

// Root-constant image of the draw: corners (w=1) in R4's vertex order,
// drawn as a strip with UVs (0,0) (0,1) (1,0) (1,1).
struct Quad
{
    float corners[4][4]{};
    float color[4]{};
    std::shared_ptr<const level_post_pp::NoiseImage> texture;
};

// Fcolor::get() floors each channel to a byte and clamps it.
inline float quantize(float value) noexcept
{
    const float scaled = value * 255.f;
    const int byte = !(scaled > 0.f) ? 0 : scaled >= 255.f ? 255 : static_cast<int>(scaled);
    return static_cast<float>(byte) / 255.f;
}

// light, axisX, axisY are CLensFlare::vecLight, vecX, vecY; distance is
// far_plane * 0.75; lightColor is RGBA.
inline void build(Quad& quad, const float light[3], const float axisX[3], const float axisY[3],
    float radius, float gradient, float distance, const float lightColor[4], float stateBlend) noexcept
{
    const float scale = radius * gradient * distance;
    constexpr float signs[4][2] = {{1.f, -1.f}, {1.f, 1.f}, {-1.f, -1.f}, {-1.f, 1.f}};
    for (int v = 0; v < 4; ++v)
    {
        for (int i = 0; i < 3; ++i)
            quad.corners[v][i] = light[i] + scale * (signs[v][0] * axisX[i] + signs[v][1] * axisY[i]);
        quad.corners[v][3] = 1.f;
    }
    for (int c = 0; c < 4; ++c)
        quad.color[c] = quantize(lightColor[c] * gradient * stateBlend);
}

// The disc (effects_sun): radius is m_Source.fRadius, without the gradient value
// or fBlend; only alpha carries m_StateBlend.
inline void buildSource(Quad& quad, const float light[3], const float axisX[3], const float axisY[3],
    float radius, float distance, const float lightColor[4], bool ignoreColor, float stateBlend) noexcept
{
    build(quad, light, axisX, axisY, radius, 1.f, distance, lightColor, stateBlend);
    for (int c = 0; c < 4; ++c)
        quad.color[c] = quantize((ignoreColor ? 1.f : lightColor[c]) * (c == 3 ? stateBlend : 1.f));
}
} // namespace level_flare
