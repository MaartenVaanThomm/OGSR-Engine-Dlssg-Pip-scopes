// R4's rain streaks, splashes and thunderbolt (CEnvironment::RenderLast) as plain data for
// the native view. Author: Claude Sonnet 5.6. std only; the engine and tests/ share it.
#pragma once

#include "level_post_pp.h"
#include "level_shadow.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

namespace level_storm
{
// Layout of CDetail::fvfVertexOut and FVF::LIT; color is D3DCOLOR (BGRA bytes).
struct Vertex
{
    float position[3];
    std::uint32_t color;
    float uv[2];
};
static_assert(sizeof(Vertex) == 24);

enum class Kind : std::uint32_t
{
    Splash,   // effects\rain_splash: refracts the scene, alpha blend
    Additive, // effects\lightning: srcalpha/one
    Flare,    // effects\flare gradient: additive, clipped near the camera
    Streak    // effects\rain: previous frame's blur and the light accumulator
};

struct Draw
{
    Kind kind = Kind::Additive;
    std::shared_ptr<const level_post_pp::NoiseImage> texture; // empty: fail closed
    std::uint32_t firstIndex = 0, indexCount = 0, baseVertex = 0;
    float setup[4]{};  // ssfx_rain_setup as R4's shader sees it (splash, streak)
    float hemi[4]{};   // streak: L_hemi_color rgb, w = SSFX_RAIN_QUALITY
};

// R4 quirk: effects\rain and effects\rain_splash share one $Globals buffer, and
// R4 writes rain_2 after the streak draw, then rain_3 before the splash draw.
// The streaks therefore see the last value written in the previous render.
struct RainSetup
{
    float value[4]{}; // a new constant buffer is zero

    void after(bool streaksDrawn, const float rain2[4], bool splashSet, const float rain3[4]) noexcept
    {
        const float* written = splashSet ? rain3 : streaksDrawn ? rain2 : nullptr;
        for (int i = 0; written && i < 4; ++i)
            value[i] = written[i];
    }
};

// R4 draw_rain (wet surfaces): the rain occlusion map's casters and the constants
// of the three rain passes. Matrices are row-major, row-vector (xray Fmatrix).
struct WetConstants
{
    float viewToMap[16]{};   // m_shadow
    float viewToWorld[16]{}; // m_sunmask = inverse view
    float view[16]{};        // m_V
    float projection[16]{};  // of this view, to rebuild view positions
    float rain[4]{};         // density, wetness, time, PCF step in map uv
    float ripples[4]{};      // ssfx_wetsurfaces_1
    float waterfall[4]{};    // ssfx_wetsurfaces_2
    float range[4]{};        // wet near, wet far (RainFallof), has ripple texture, 0
};

struct Wet
{
    std::uint32_t generation = 0, edge = 0;
    level_shadow::Cascade map{};
    level_shadow::Wind wind{};
    WetConstants constants{};
    std::shared_ptr<const level_post_pp::NoiseImage> ripples, waterfall;
};

struct PuddleConstants
{
    float viewProjection[16]{}; // filled by the pass
    float view[16]{};
    float projection[16]{};
    float eye[4]{};      // xyz, time
    float skyColor[4]{}; // rgb, sky rotation
    float hemiColor[4]{};// rgb, ambient weight
    float sunColor[4]{};
    float sunDir[4]{};
    float fogParams[4]{};
    float fogColor[4]{}; // rgb, rain density
};
struct Puddle
{
    float world[16]{};
    float height = 0.f; // already scaled by wetness
};
// R4 current_level_puddles after its range and frustum test.
struct Puddles
{
    std::vector<Puddle> items;
    PuddleConstants constants{};
    std::shared_ptr<const level_post_pp::NoiseImage> base, normal;
};

struct Frame
{
    std::shared_ptr<const Wet> wet;
    std::shared_ptr<const Puddles> puddles;
    std::vector<Vertex> vertices;
    std::vector<std::uint16_t> indices; // relative to Draw::baseVertex
    std::vector<Draw> draws;
};

// Draws the D3D12 pass has descriptors for: 1 streak, 3 splash batches and 3 bolt draws fit.
// R4 compiles effects_rain.ps with SSFX_RAIN_QUALITY set to the value printed
// with "%.0f", and only when it is positive (r4.cpp): 0.6 is quality 1, 1.6 is 2.
inline float rainQuality(float value) noexcept
{
    if (!(value > 0.f))
        return 0.f;
    char text[64];
    std::snprintf(text, sizeof(text), "%.0f", value);
    return static_cast<float>(std::atoi(text));
}

inline constexpr std::size_t kMaxDraws = 16;

// Lead item 202: above the limit, splash batches go first (last one first), then
// whatever is left at the end. Returns how many draws were removed.
inline std::size_t trim(Frame& frame)
{
    const std::size_t before = frame.draws.size();
    for (std::size_t i = frame.draws.size(); i-- > 0 && frame.draws.size() > kMaxDraws;)
        if (frame.draws[i].kind == Kind::Splash)
            frame.draws.erase(frame.draws.begin() + static_cast<std::ptrdiff_t>(i));
    if (frame.draws.size() > kMaxDraws)
        frame.draws.resize(kMaxDraws);
    return before - frame.draws.size();
}

// One thunderbolt gradient quad as R4 builds it: two triangles over four
// vertices with UVs (0,0) (0,1) (1,0) (1,1). axisX = camera right * radius.x,
// axisY = camera top * -radius.y (both already scaled by lightning_size).
inline void appendQuad(Frame& frame, Draw draw, const float center[3], const float axisX[3],
    const float axisY[3], std::uint32_t color)
{
    draw.baseVertex = static_cast<std::uint32_t>(frame.vertices.size());
    draw.firstIndex = static_cast<std::uint32_t>(frame.indices.size());
    draw.indexCount = 6;
    constexpr float signs[4][2] = {{1.f, -1.f}, {1.f, 1.f}, {-1.f, -1.f}, {-1.f, 1.f}};
    for (int v = 0; v < 4; ++v)
    {
        Vertex vertex{};
        for (int i = 0; i < 3; ++i)
            vertex.position[i] = center[i] + signs[v][0] * axisX[i] + signs[v][1] * axisY[i];
        vertex.color = color;
        vertex.uv[0] = static_cast<float>(v >> 1);
        vertex.uv[1] = static_cast<float>(v & 1);
        frame.vertices.push_back(vertex);
    }
    for (const int index : {0, 1, 2, 3, 2, 1}) // R4 QuadIB order
        frame.indices.push_back(static_cast<std::uint16_t>(index));
    frame.draws.push_back(std::move(draw));
}

// R4: iFloor(opacity * phase * 255) in all four channels of color_rgba.
inline std::uint32_t grey(float opacity, float phase) noexcept
{
    const float scaled = opacity * phase * 255.f;
    const std::uint32_t byte = static_cast<std::uint32_t>(static_cast<int>(scaled < 0.f ? scaled - 1.f : scaled)) & 0xffu;
    return byte * 0x01010101u;
}
} // namespace level_storm
