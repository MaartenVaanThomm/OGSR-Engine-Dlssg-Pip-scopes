// R4's sun gradient quad (dxLensFlareRender::Render, bGradient) as plain data.
// Author: Claude Sonnet 5.6. std only; the engine and tests/ share it.
#pragma once

#include "level_post_pp.h"

#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>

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
    // Sun disc only: effects\\moon writes without blending, effects\\sun adds.
    bool opaque = false;
};

// R4 combine_2_naa's generate_flare (effects_flare.h), "new_shader_flare".
struct Lens
{
    float sunUv[2]{-1.f, -1.f};
    float sunColor[3]{};
    float blend = 0.f; // m_flare_params.y
    std::shared_ptr<const level_post_pp::NoiseImage> noise; // fx\\blue_noise
};

// R4 get_sun_uv(). viewProjection is row-vector (clip = p * VP). Quirk kept:
// the projected point is opposite the sun (sunDirection is the light's travel),
// and it is used only while that point is behind the camera (w <= 0).
inline void sunUv(float out[2], const float eye[3], const float sunDirection[3],
    const float viewProjection[16]) noexcept
{
    const float y = sunDirection[1];
    const float distance = 100.f * std::sqrt(1.f - y * y > 0.f ? 1.f - y * y : 0.f);
    float point[4] = {0.f, 0.f, 0.f, 1.f};
    for (int i = 0; i < 3; ++i)
        point[i] = distance * sunDirection[i] + eye[i];
    float clip[4]{};
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i)
            clip[j] += point[i] * viewProjection[i * 4 + j];
    if (clip[3] <= 0.f && clip[3] != 0.f)
    {
        out[0] = (clip[0] + clip[3]) * .5f / clip[3];
        out[1] = (clip[3] - clip[1]) * .5f / clip[3];
    }
    else
        out[0] = out[1] = -1.f;
}

// Whether the term can change a pixel. A black sun or zero blend adds nothing
// in R4, so the native frame then keeps the pass without the flare code.
inline bool lensVisible(const Lens& lens) noexcept
{
    return lens.blend > 0.f && (lens.sunColor[0] > 0.f || lens.sunColor[1] > 0.f || lens.sunColor[2] > 0.f);
}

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
// One decode per texture name, failures included, so a missing or unusable file
// is not searched and decoded every frame. A level change forgets the failures.
template <class Image> struct LoadCache {
    std::map<std::string, std::shared_ptr<const Image>> entries;

    template <class Load> std::shared_ptr<const Image> get(const std::string& name, Load load) {
        if (const auto found = entries.find(name); found != entries.end())
            return found->second;
        return entries.emplace(name, load()).first->second;
    }
    void forgetFailures() {
        for (auto it = entries.begin(); it != entries.end();)
            it = it->second ? std::next(it) : entries.erase(it);
    }
};

// The one cache of an image type, shared by the bridge that fills it and the
// level load that forgets its failures.
template <class Image> inline LoadCache<Image>& sharedCache() {
    static LoadCache<Image> cache;
    return cache;
}

} // namespace level_flare
