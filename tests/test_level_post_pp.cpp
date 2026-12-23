#include "mini_test.h"

#include "../ogsr_engine/Include/level_post_pp.h"

#include <cmath>
#include <string_view>

namespace
{
using namespace level_post_pp;

TEST(LevelPostPp, PreservesPackedFadeAndQuantizesBlendAlpha)
{
    CHECK(packedColor(0x00343434u, 0.335474759f) == 0xa9343434u);
    CHECK(packedColor(0x00000000u, 0.205303907f) == 0xca000000u);
    CHECK(packedColor(0x00555555u, 0.f) == 0xff555555u);
    CHECK(packedColor(0xfe123456u, .5f) == 0x7f123456u);
    CHECK(packedColor(0x12345678u, 2.f) == 0x00345678u);
    CHECK(packedColor(0x12345678u, -1.f) == 0xff345678u);
}

TEST(LevelPostPp, SceneUvEndpointsKeepR4HalfTexelBlurAndDuality)
{
    const auto trace = sceneUvs(2560.f, 1440.f, 0.f, 0.f, 0.f);
    CHECK(trace.right == trace.left);
    CHECK(std::abs(trace.right[0] - 0.000195312503f) < 1e-8f);
    CHECK(std::abs(trace.right[1] - 0.000347222231f) < 1e-8f);
    // At 2560, correctly rounded division and multiplication by a rounded
    // reciprocal (permitted by /fp:fast) differ by one float ULP. At 1440
    // both calculations round to the same float.
    CHECK(trace.right[2] == 1.0001952648162842f || trace.right[2] == 1.0001953840255737f);
    CHECK(trace.right[3] == 1.0003472566604614f);

    const auto offset = sceneUvs(8.f, 4.f, 1.f, .25f, .5f);
    CHECK((offset.right == UvRect{.125f, .25f, 1.f, 1.f}));
    CHECK((offset.left == UvRect{.25f, .5f, 1.125f, 1.25f}));
}

TEST(LevelPostPp, NoiseUvUsesWholeTileCountsAndTheSeededTexelCenter)
{
    const auto uv = noiseUvs(2560, 1440, 256, 256, 91, 84);
    CHECK((uv == UvRect{.357421875f, .330078125f, 11.357421875f, 6.330078125f}));
}

TEST(LevelPostPp, ReportsUnsupportedCmapAndMissingAsset)
{
    Settings settings{};
    CHECK(std::string_view(skipReason(settings)) == "missing_fx_noise2");
    settings.cmap = true;
    CHECK(std::string_view(skipReason(settings)) == "unsupported_cmap");
}
} // namespace
