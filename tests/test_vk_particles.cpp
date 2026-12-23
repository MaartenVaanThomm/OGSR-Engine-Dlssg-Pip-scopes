// Particle pass fixture: the stated expected values against hand arithmetic,
// and proof that each planted fault moves a pixel past the tolerance. CPU only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/particles_fixture.h"

#include <cmath>
#include <cstring>

namespace fx = particles_fixture;

namespace
{
bool scene(uint32_t tile, float r, float g, float b)
{
    const fx::Pixel p = fx::expected(tile);
    return std::abs(p.scene[0] - r) < 1e-5f && std::abs(p.scene[1] - g) < 1e-5f && std::abs(p.scene[2] - b) < 1e-5f &&
        p.scene[3] == 1.f;
}
bool mask(uint32_t tile, int r, int g, int b, int a)
{
    const fx::Pixel p = fx::expected(tile);
    return p.mask[0] == r && p.mask[1] == g && p.mask[2] == b && p.mask[3] == a;
}
uint32_t detected(fx::Fault fault)
{
    uint32_t tiles = 0;
    for (uint32_t t = 0; t < fx::kTiles; ++t)
    {
        const fx::Pixel want = fx::expected(t), bad = fx::expected(t, fault);
        for (int i = 0; i < 3; ++i)
            if (std::abs(want.scene[i] - bad.scene[i]) > 4 * fx::kColourTolerance)
            {
                tiles |= 1u << t;
                break;
            }
    }
    return tiles;
}
}

TEST(VkParticles, ExpectedColoursMatchHandArithmetic)
{
    CHECK(scene(0, 1.05f, 0.7007843f, 0.8001961f));       // add
    CHECK(scene(1, 0.466f, 0.5542118f, 0.7635529f));      // alpha-add, a = 0.48 * 0.5625
    CHECK(scene(2, 0.3985f, 0.4192118f, 0.5610529f));     // alpha
    CHECK(scene(3, 0.3985f, 0.4192118f, 0.5610529f));     // sky
    CHECK(scene(4, 0.2449375f, 0.4839721f, 0.7248993f));  // contrast 0.125
    CHECK(scene(7, 0.35f, 0.525098f, 0.7562745f));        // add, contrast 0.125
    CHECK(scene(12, 1.25f, 0.5f, 0.75f));                 // wrapped to the red texel
    for (const uint32_t t : {6u, 8u, 11u, 13u, 14u})
        CHECK(!fx::expected(t).sceneDrawn);
}

TEST(VkParticles, ExpectedMaskMatchesHandArithmetic)
{
    CHECK(mask(13, 141, 112, 20, 112));
    CHECK(mask(15, 141, 112, 20, 112));
    CHECK(mask(14, 127, 127, 0, 127));
    CHECK(mask(0, 127, 127, 0, 127));
}

TEST(VkParticles, EveryPlantedFaultIsDetectable)
{
    CHECK_EQ(detected(fx::Fault::None), 0u);
    CHECK(detected(fx::Fault::Linearised) & (1u << 2));
    CHECK_EQ(detected(fx::Fault::SortedReversed), 1u << 9);
    CHECK(detected(fx::Fault::NoFog) & (1u << 2));
    CHECK(detected(fx::Fault::NoSoft) & (1u << 4));
    CHECK_EQ(detected(fx::Fault::CullBack), 0x0007u); // tile 13 is mask only
    CHECK_EQ(fx::expected(13, fx::Fault::CullBack).maskDrawn, false);
}

TEST(VkParticles, ReversedSpritesAreBackFaces)
{
    const fx::Scene s;
    for (size_t i = 0; i < s.particles.size(); ++i)
    {
        const level_particles::Vertex* v = s.particles[i].vertices;
        // z of the screen-space cross product, y up: negative is clockwise.
        const float cross = (v[1].position[0] - v[0].position[0]) * (v[2].position[1] - v[0].position[1]) -
            (v[1].position[1] - v[0].position[1]) * (v[2].position[0] - v[0].position[0]);
        CHECK(fx::kSprites[i].reversed ? cross > 0 : cross < 0);
    }
}

TEST(VkParticles, FixtureObeysTheFrameRules)
{
    const fx::Scene s;
    CHECK_EQ(s.blended.particleCount, s.blended.additive.count + s.blended.sorted.count + s.blended.distort.count);
    for (const vk_frame::ParticleDraw& d : s.particles)
    {
        const bool additive = d.phase == static_cast<uint32_t>(level_particles::Phase::Additive);
        const bool alpha = d.blend == static_cast<uint32_t>(level_particles::Blend::Alpha);
        CHECK(additive != alpha);
        CHECK_EQ(d.vertexCount % 4u, 0u);
        CHECK(d.image < s.images.size());
    }
    CHECK_EQ(fx::positionImage().size(), size_t(fx::kSize) * fx::kSize * 4);
}

// A fault must move a tile well past the tolerance or not at all, or the
// predicted tile set would depend on GPU rounding.
TEST(VkParticles, NoPlantedFaultSitsOnTheTolerance)
{
    for (const fx::Fault fault : {fx::Fault::Linearised, fx::Fault::SortedReversed, fx::Fault::NoFog, fx::Fault::NoSoft,
             fx::Fault::CullBack})
        for (uint32_t t = 0; t < fx::kTiles; ++t)
        {
            const fx::Pixel want = fx::expected(t), bad = fx::expected(t, fault);
            float scene = 0;
            int mask = 0;
            for (int i = 0; i < 4; ++i)
            {
                scene = std::max(scene, std::abs(want.scene[i] - bad.scene[i]));
                mask = std::max(mask, std::abs(want.mask[i] - bad.mask[i]));
            }
            CHECK(mask > 2 * fx::kMaskTolerance || mask == 0 || scene > 1.5f * fx::kColourTolerance);
            CHECK(scene > 1.5f * fx::kColourTolerance || scene < 0.5f * fx::kColourTolerance);
        }
}
