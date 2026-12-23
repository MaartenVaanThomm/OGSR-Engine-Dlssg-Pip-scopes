#pragma once
// Transparent draws and particles in one list, through Particles::record with
// Transparent::draw as its callback. Stated before the first scored run.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
//
// Two tiles of glass_fixture's scene are kept, each with a particle before and
// after its transparent draw, both covering the tile:
//   sorted  (tile 3):  particle A, diffuse model, particle B
//   distort (tile 7):  particle A, glass, particle B
// Particles: particles_fixture.h formulas; fog .75 (world z 5), soft factor 1
// (position z 10), alpha blend SRCALPHA/INVSRCALPHA, scene write mask RGB.
// Tolerances: glass_fixture's (colour .002, mask 1/255, untouched exact).

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "glass_fixture.h"
#include "particles_fixture.h"

namespace interleave_fixture
{
namespace glass = glass_fixture;
namespace sprite = particles_fixture;
constexpr uint32_t kSceneTile = 3, kMaskTile = 7;
// Indices of those tiles' draws in glass::Scene::draws.
constexpr uint32_t kSceneSource = 3, kMaskSource = 7;
// The glass images, then an opaque red and an opaque green for the distortion
// particles, so that their order shows in the mask.
constexpr uint32_t kImageCount = glass::ImageCount + 2;
inline glass::Texel image(uint32_t id)
{
    if (id < glass::ImageCount)
        return glass::kImages[id];
    return id == glass::ImageCount ? glass::Texel{255, 0, 0, 255} : glass::Texel{0, 255, 0, 255};
}
// Particle i: scene A, scene B, distortion A, distortion B.
constexpr uint32_t kImage[4]{glass::BaseHalf, glass::BaseHalf, glass::ImageCount, glass::ImageCount + 1};
constexpr uint32_t kParticleColour[4]{sprite::kColourA, sprite::kColourB, sprite::kWhite, sprite::kWhite};

struct Scene
{
    glass::Scene base;
    std::array<std::array<level_particles::Vertex, 4>, 4> vertices{}; // scene A, B, mask A, B
    std::array<vk_frame::ParticleDraw, 4> particles{};
    std::array<vk_frame::TransparentDraw, 2> draws{}; // scene, mask
    std::vector<vk_frame::PassItem> sorted, distort;

    // reversed: both lists walked backwards, the planted fault.
    explicit Scene(bool reversed = false)
    {
        for (uint32_t i = 0; i < 4; ++i)
        {
            const bool mask = i >= 2;
            const auto at = glass::corners(mask ? kMaskTile : kSceneTile, false);
            for (int v = 0; v < 4; ++v)
                vertices[i][v] = {{at[v][0], at[v][1], at[v][2]}, kParticleColour[i], {.5f, .5f}};
            particles[i] = {vertices[i].data(), 4, kImage[i],
                static_cast<uint32_t>(mask ? level_particles::Phase::Distortion : level_particles::Phase::Sorted),
                static_cast<uint32_t>(level_particles::Blend::Alpha), i % 2 * 2, 0};
        }
        const auto particle = static_cast<uint32_t>(vk_frame::ItemKind::Particle),
                   transparent = static_cast<uint32_t>(vk_frame::ItemKind::Transparent);
        draws = {base.draws[kSceneSource], base.draws[kMaskSource]};
        sorted = {{0, particle, 0}, {1, transparent, 0}, {2, particle, 1}};
        distort = {{0, particle, 2}, {1, transparent, 1}, {2, particle, 3}};
        if (reversed)
        {
            std::reverse(sorted.begin(), sorted.end());
            std::reverse(distort.begin(), distort.end());
        }
        base.blended.transparent = draws.data();
        base.blended.transparentCount = 2;
        base.blended.particles = particles.data();
        base.blended.particleCount = 4;
        base.blended.sorted = {sorted.data(), 3, 0};
        base.blended.distort = {distort.data(), 3, 0};
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

// kSize * kSize pixels, row 0 at the top.
inline std::vector<glass::Pixel> expected(bool reversed = false)
{
    constexpr uint32_t size = glass::kSize, edge = glass::kTile;
    const double fog = glass::kFogPlane[2] * glass::kDepth + glass::kFogPlane[3];
    std::vector<glass::Pixel> image(size_t(size) * size);
    for (uint32_t y = 0; y < size; ++y)
        for (uint32_t x = 0; x < size; ++x)
        {
            const uint32_t tile = y / edge * 4 + x / edge;
            if (tile != kSceneTile && tile != kMaskTile)
                continue;
            const bool mask = tile == kMaskTile;
            const double s = (x % edge + 0.5) / edge, t = 1 - (y % edge + 0.5) / edge;
            glass::Pixel& out = image[size_t(y) * size + x];
            std::array<double, 4> value{};
            for (int i = 0; i < 4; ++i)
                value[i] = glass::kMaskClear[i] / 255.0;
            const auto particle = [&](uint32_t which) {
                const uint32_t c = kParticleColour[which];
                const auto texel = glass::detail::texel(interleave_fixture::image(kImage[which]));
                const double colour[4]{((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, (c & 255) / 255.0,
                    (c >> 24) / 255.0};
                if (mask)
                {
                    const double a = texel[3] * (colour[0] + colour[1] + colour[2]) * 0.33 * fog * fog;
                    for (int i = 0; i < 4; ++i)
                        value[i] = (i < 3 ? texel[i] : a) * a + value[i] * (1 - a);
                    out.maskDrawn = true;
                    return;
                }
                const double a = texel[3] * colour[3] * fog * fog;
                for (int i = 0; i < 3; ++i)
                    out.scene[i] = static_cast<float>(texel[i] * colour[i] * a + out.scene[i] * (1 - a));
                out.sceneDrawn = true;
            };
            const auto model = [&] {
                const glass::Tile& c = glass::kTileCases[tile];
                const auto at = glass::corners(tile, false);
                std::array<glass::detail::Varying, 4> v;
                for (int i = 0; i < 4; ++i)
                    v[i] = glass::detail::vertex(c, at[i], false);
                glass::detail::shade(c, glass::detail::interpolate(v, s, t), out, value);
            };
            const uint32_t first = mask ? 2 : 0;
            particle(first + (reversed ? 1 : 0));
            model();
            particle(first + (reversed ? 0 : 1));
            if (out.maskDrawn)
                for (int i = 0; i < 4; ++i)
                    out.mask[i] = static_cast<int>(std::lround(value[i] * 255));
        }
    return image;
}
}
