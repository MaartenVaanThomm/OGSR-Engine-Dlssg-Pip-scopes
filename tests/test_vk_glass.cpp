// Glass and distortion fixtures: stated expected values against hand
// arithmetic, and proof that each planted fault is detectable. CPU only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/distortion_fixture.h"
#include "../tools/renderer_research/nativevk/offscreen/passes/glass_fixture.h"
#include "../ogsr_engine/Include/vk_level.h"


namespace gx = glass_fixture;
namespace dx = distortion_fixture;

namespace
{
const gx::Pixel& centre(const std::vector<gx::Pixel>& image, uint32_t tile)
{
    return image[size_t(tile / 4 * gx::kTile + 8) * gx::kSize + tile % 4 * gx::kTile + 8];
}
}

TEST(VkGlass, ExpectedValuesMatchHandArithmetic)
{
    const auto image = gx::expected();
    // Planes at the tile centre: fade = z / |p| with p = corner-interpolated,
    // near 0.9..1; additive adds base.rgb * a to the clear colour.
    const gx::Pixel& planes = centre(image, 0);
    const float a = (planes.scene[0] - .25f) / .8f;
    CHECK(a > .5f && a < .6f); // base.a = 0.6 times a fade just below 1
    CHECK_NEAR(planes.scene[1], .5f + .4f * a, 1e-5);
    CHECK_NEAR(planes.scene[2], .75f + .2f * a, 1e-5);
    // Culled, occluded and empty tiles keep the clear colour.
    for (const uint32_t t : {6u, 11u, 13u, 15u})
        CHECK(!centre(image, t).sceneDrawn);
    CHECK(!centre(image, 9).maskDrawn);
    CHECK(centre(image, 7).maskDrawn && !centre(image, 7).sceneDrawn);
    // Environment with base alpha 0 is transparent: colour is unchanged.
    CHECK(centre(image, 14).sceneDrawn);
    CHECK_NEAR(centre(image, 14).scene[0], .25f, 1e-6);
}

TEST(VkGlass, ReflectionsStayClearOfCubeFaceEdges)
{
    for (const uint32_t tile : {2u, 5u, 14u})
        for (const auto& corner : gx::corners(tile, false))
        {
            const auto v = gx::detail::vertex(gx::kTileCases[tile], corner, false);
            double a[3]{std::abs(v.reflection[0]), std::abs(v.reflection[1]), std::abs(v.reflection[2])};
            std::sort(a, a + 3);
            CHECK(a[2] > 1.2 * a[1]);
        }
}

// A fault must move a tile well past the tolerance or not at all, or the
// predicted tile set would depend on GPU rounding.
TEST(VkGlass, NoPlantedFaultSitsOnTheTolerance)
{
    const auto want = gx::expected();
    for (const gx::Fault fault : {gx::Fault::CullNone, gx::Fault::SortedReversed, gx::Fault::NoFog, gx::Fault::WorldFog})
    {
        const auto bad = gx::expected(fault);
        float scene[gx::kTiles]{};
        int mask[gx::kTiles]{};
        for (size_t i = 0; i < want.size(); ++i)
        {
            const size_t t = i / gx::kSize / gx::kTile * 4 + i % gx::kSize / gx::kTile;
            for (int c = 0; c < 4; ++c)
            {
                scene[t] = std::max(scene[t], std::abs(want[i].scene[c] - bad[i].scene[c]));
                mask[t] = std::max(mask[t], std::abs(want[i].mask[c] - bad[i].mask[c]));
            }
        }
        for (uint32_t t = 0; t < gx::kTiles; ++t)
        {
            CHECK(scene[t] == 0 || scene[t] > 4 * gx::kColourTolerance);
            CHECK(mask[t] == 0 || mask[t] > 4 * gx::kMaskTolerance);
        }
    }
}

TEST(VkGlass, EveryPlantedFaultIsDetectable)
{
    const auto want = gx::expected();
    CHECK_EQ(gx::differingTiles(want, gx::expected(gx::Fault::None)), 0u);
    CHECK_EQ(gx::differingTiles(want, gx::expected(gx::Fault::CullNone)), (1u << 6) | (1u << 9) | (1u << 13));
    CHECK_EQ(gx::differingTiles(want, gx::expected(gx::Fault::SortedReversed)), 1u << 10);
    const uint32_t fog = gx::differingTiles(want, gx::expected(gx::Fault::NoFog));
    CHECK(fog & (1u << 7));
    CHECK(!(fog & 1u));
    CHECK_EQ(fog, 0x95acu);
    CHECK_EQ(gx::differingTiles(want, gx::expected(gx::Fault::WorldFog)), 1u << 15);
}

TEST(VkDistortion, ExpectedValuesMatchHandArithmetic)
{
    // Mask 127 is no offset; 255 is +128/255 * 3.2 = 1.606 pixels.
    CHECK(dx::expected(3, 3) == dx::sceneTexel(3, 3));
    const auto p = dx::samplePoint(8, 3);
    CHECK_NEAR(p[0], 8.5 + 1.6062745, 1e-6);
    CHECK_NEAR(p[1], 3.5, 1e-9);
    for (uint32_t y = 0; y < dx::kSize; ++y)
        for (uint32_t x = 0; x < dx::kSize; ++x)
            for (const double v : dx::samplePoint(x, y))
                CHECK(v - std::floor(v) > .05 && v - std::floor(v) < .95);
}

TEST(VkDistortion, EveryPlantedFaultIsDetectable)
{
    CHECK_EQ(dx::differingPixels(dx::Fault::None), 0u);
    CHECK(dx::differingPixels(dx::Fault::NoDepthTest) > 0u);
    CHECK_EQ(dx::differingPixels(dx::Fault::CullFront), dx::kSize * dx::kSize);
    CHECK_EQ(dx::differingPixels(dx::Fault::NoDepthTest), 356u);
}

// The harness uploads the fixture's level through vk_level::plan.
TEST(VkGlass, FixtureLevelIsAcceptedByTheUploadPlan)
{
    const gx::Scene scene;
    vk_level::Plan plan;
    CHECK(vk_level::plan(&scene.level, plan) == nullptr);
}
