// CPU checks of the equipment pass: its upload plan, the offscreen fixture's
// frame data, and an expected image that every planted fault changes by more
// than the tolerance. No device.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "test_env.h"

#include "../tools/renderer_research/nativevk/game/equipment_plan.h"
#include "../tools/renderer_research/nativevk/offscreen/passes/equipment_fixture.h"

#include <cstdio>

namespace
{
using namespace equipment_fixture;

Tolerance tolerance()
{
    Tolerance t;
    CHECK(load(g_repoRoot + "/tools/renderer_research/nativevk/offscreen/passes/equipment_tolerance.txt", t));
    return t;
}
}

TEST(VkEquipment, FrameDataIsLegal)
{
    Scene scene;
    build(scene);
    vk_frame::Frame frame{};
    frame.sceneGeneration = kGeneration;
    frame.images = scene.images;
    frame.imageCount = kImages;
    const vk_frame::Resident resident{1, kGeneration, kWidth, kHeight, nullptr};
    vk_frame::Result result{};
    vk_frame::detail::Checker checker{frame, resident, result};
    CHECK(checker.equipment(scene.equipment));
    if (result.token[0])
        std::printf("    token %s\n", result.token);
}

TEST(VkEquipment, UploadPlanKeepsDrawsApart)
{
    Scene scene;
    build(scene);
    const auto plan = gamevk::equipment_plan::plan(scene.draws, kDraws, 256);
    CHECK(plan.rows.size() == kDraws);
    for (uint32_t i = 1; i < kDraws; ++i)
    {
        CHECK(plan.rows[i].vb >= plan.rows[i - 1].vb + 4 * sizeof(level_skin::Vertex));
        CHECK(plan.rows[i].ib >= plan.rows[i - 1].ib + 6 * sizeof(uint16_t));
        CHECK(plan.rows[i].palette == i * 12288ull);
    }
    CHECK(plan.vbBytes % 16 == 0 && plan.ibBytes % 4 == 0);
    CHECK(plan.paletteBytes == kDraws * 12288ull);
    CHECK(gamevk::equipment_plan::plan(scene.draws, 2, 8192).rows[1].palette == 16384);
}

TEST(VkEquipment, PaletteHoldsCurrentThenPreviousBones)
{
    Scene scene;
    build(scene);
    float previous[2][12]{};
    previous[1][3] = 42.f;
    scene.draws[1].previousPalette = previous[0];
    std::vector<uint8_t> block(gamevk::equipment_plan::kPaletteBytes, 0xcd);
    gamevk::equipment_plan::fillPalette(block.data(), scene.draws[1]);
    const auto at = [&](size_t byte) {
        float value;
        std::memcpy(&value, &block[byte], 4);
        return value;
    };
    CHECK(at(48 + 12) == 2.f * kShift);  // bone 1, row 0, w
    CHECK(at(6144 + 48 + 12) == 42.f);
    CHECK(at(96) == 0.f && at(6144 + 96) == 0.f && at(12284) == 0.f);
}

TEST(VkEquipment, ExpectationCoversEveryDrawButTheBackFace)
{
    Scene scene;
    build(scene);
    const Image want = expected(scene, tolerance());
    size_t perDraw[kDraws]{};
    for (const Pixel& p : want.pixels)
        if (p.id != kClearId)
        {
            CHECK((p.id & 0xf0000000u) == kIdBase);
            ++perDraw[p.id & 0xf];
        }
    for (uint32_t i = 0; i < 4; ++i)
        CHECK(perDraw[i] > 500);
    CHECK(perDraw[4] == 0);
    CHECK(want.unscored <= want.covered * tolerance().maxUnscored);
    std::printf("    covered=%zu unscored=%zu draws=%zu,%zu,%zu,%zu\n", want.covered, want.unscored, perDraw[0],
        perDraw[1], perDraw[2], perDraw[3]);
}

TEST(VkEquipment, EveryFaultChangesTheImage)
{
    Scene scene;
    build(scene);
    const Tolerance t = tolerance();
    const Image want = expected(scene, t);
    for (uint32_t c = 1; c < static_cast<uint32_t>(Control::Count); ++c)
    {
        const uint32_t wrong = differing(want, expected(scene, t, static_cast<Control>(c)).pixels, t);
        std::printf("    %s wrong=%u\n", name(static_cast<Control>(c)), wrong);
        CHECK(wrong >= t.minControlPixels);
    }
}

TEST(VkEquipment, HudFrameRefusesThreeAndFourBones)
{
    for (const uint32_t bones : {2u, 3u, 4u})
    {
        Scene scene;
        build(scene, Set::Hud);
        scene.draws[0].words[11] = bones; // the Hud draw
        vk_frame::Frame frame{};
        frame.sceneGeneration = kGeneration;
        frame.images = scene.images;
        frame.imageCount = kImages;
        const vk_frame::Resident resident{1, kGeneration, kWidth, kHeight, nullptr};
        vk_frame::Result result{};
        vk_frame::detail::Checker checker{frame, resident, result};
        CHECK(checker.equipment(scene.equipment) == (bones == 2u));
    }
}
