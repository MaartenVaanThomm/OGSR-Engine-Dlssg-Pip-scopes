// CPU checks of the offscreen emissive fixture: the frame data is legal, the
// expected image covers every path and every planted fault changes it by more
// than the tolerance. No device.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/emissive_fixture.h"

#include <cstdio>

using namespace emissive_fixture;

TEST(VkEmissive, FrameDataIsLegal)
{
    Scene scene;
    build(scene);
    vk_frame::Frame frame{};
    frame.meshes = scene.meshes;
    frame.meshCount = 2;
    frame.imageCount = kImages;
    const vk_frame::Resident resident{1, 0, kWidth, kHeight, nullptr};
    vk_frame::Result result{};
    vk_frame::detail::Checker checker{frame, resident, result};
    CHECK(checker.emissive(scene.emissive));
    if (result.token[0])
        std::printf("    token %s\n", result.token);
}

TEST(VkEmissive, ExpectedAndPlantedFaults)
{
    Tolerance t;
    CHECK(load(g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/emissive_tolerance.txt", t));
    Scene scene;
    build(scene);
    const Image want = expected(scene, t);
    std::printf("    covered=%zu unscored=%zu\n", want.covered, want.unscored);
    CHECK(want.covered > 2000);
    CHECK(want.unscored <= want.covered * t.maxUnscored);
    CHECK_EQ(differing(want, want.accum, t), 0u);
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        Scene planted;
        build(planted, control);
        const uint32_t differ = differing(want, expected(planted, t, control).accum, t);
        std::printf("    %s wrong=%u\n", name(control), differ);
        CHECK(differ >= t.minControlPixels);
    }
}
