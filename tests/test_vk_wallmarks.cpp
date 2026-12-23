// CPU checks of the offscreen wallmark fixture: the frame data is legal, the
// expected image covers every path and every planted fault changes it by more
// than the tolerance. No device.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/wallmark_fixture.h"

#include <cstdio>

using namespace wallmark_fixture;

TEST(VkWallmarks, FrameDataIsLegal)
{
    Scene scene;
    build(scene);
    const vk_frame::Frame frame{};
    const vk_frame::Resident resident{1, kImages, kWidth, kHeight, &scene.level};
    vk_frame::Result result{};
    vk_frame::detail::Checker checker{frame, resident, result};
    CHECK(checker.wallmarks(scene.marks));
    if (result.token[0])
        std::printf("    token %s\n", result.token);
}

TEST(VkWallmarks, ExpectedAndPlantedFaults)
{
    Tolerance t;
    CHECK(load(g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/wallmarks_tolerance.txt", t));
    Scene scene;
    build(scene);
    const Image want = expected(scene, t);
    std::printf("    changed=%zu unscored=%zu\n", want.changed, want.unscored);
    CHECK(want.changed > 2000);
    CHECK(want.unscored <= want.changed * t.maxUnscored);
    CHECK_EQ(differing(want, want.albedo, t), 0u);
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const Control control = static_cast<Control>(c);
        Scene planted;
        build(planted, control);
        const uint32_t differ = differing(want, expected(planted, t, control).albedo, t);
        std::printf("    %s wrong=%u\n", name(control), differ);
        CHECK(differ >= t.minControlPixels);
    }
}
