// CPU checks of the offscreen grass fixture: the frame data is legal, the
// expected image covers every path and every planted fault changes it by more
// than the tolerance. No device.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/grass_fixture.h"

#include <cstdio>

namespace
{
using namespace grass_fixture;

Tolerance tolerance()
{
    Tolerance t;
    CHECK(load(g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/grass_tolerance.txt", t));
    return t;
}
}

TEST(VkGrass, FrameDataIsLegal)
{
    Scene scene;
    build(scene);
    vk_frame::Frame frame{};
    frame.meshes = scene.meshes;
    frame.meshCount = kBatches;
    frame.imageCount = kBatches;
    const vk_frame::Resident resident{1, 1, kWidth, kHeight, nullptr};
    vk_frame::Result result{};
    vk_frame::detail::Checker checker{frame, resident, result};
    CHECK(checker.meadow(scene.meadow));
    CHECK(checker.wind(scene.wind));
    if (result.token[0])
        std::printf("    token %s\n", result.token);
}

TEST(VkGrass, ExpectedImage)
{
    const Tolerance t = tolerance();
    Scene scene;
    build(scene);
    const Image want = expected(scene, t, false);
    std::printf("    covered=%zu unscored=%zu\n", want.covered, want.unscored);
    CHECK(want.covered > 2000);
    CHECK(want.unscored <= want.covered * t.maxUnscored);
    CHECK_EQ(differing(want, planesOf(want), t), 0u);
    size_t wrongWound = 0, slope = 0;
    for (size_t at = 0; at < kPixels; ++at)
    {
        wrongWound += want.scored[at] && want.id[at] == 0x40000001u;
        slope += want.scored[at] && want.surface[at] == surfaceHalf(0.75f, 0.15f);
    }
    std::printf("    wrong_wound=%zu slope=%zu\n", wrongWound, slope);
    CHECK(wrongWound >= t.minControlPixels); // drawn with no culling
    CHECK(slope >= t.minControlPixels);
}

TEST(VkGrass, PlantedFaultsAreDetectable)
{
    const Tolerance t = tolerance();
    Scene scene;
    build(scene);
    const Image want = expected(scene, t, false);
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        Scene planted;
        build(planted, control);
        const uint32_t differ = differing(want, planesOf(expected(planted, t, control == Control::BackCull)), t);
        std::printf("    %s wrong=%u\n", name(control), differ);
        CHECK(differ >= t.minControlPixels);
    }
}
