// Author: Claude Sonnet 5.6.
#include "mini_test.h"

#include "../ogsr_engine/Include/level_storm.h"

TEST(LevelStorm, QuadFollowsR4VertexAndIndexOrder)
{
    level_storm::Frame frame;
    frame.vertices.resize(3);
    const float center[3] = {10.f, 20.f, 30.f}, axisX[3] = {2.f, 0.f, 0.f}, axisY[3] = {0.f, -3.f, 0.f};
    level_storm::appendQuad(frame, {}, center, axisX, axisY, 7u);
    CHECK_EQ(frame.draws.size(), size_t{1});
    if (frame.draws.size() != 1u)
        return;
    CHECK_EQ(frame.draws[0].baseVertex, 3u);
    CHECK_EQ(frame.draws[0].indexCount, 6u);
    CHECK_EQ(frame.indices[3], 3);
    CHECK_EQ(frame.indices[5], 1);
    CHECK_NEAR(frame.vertices[3].position[0], 12.f, 1e-6f);
    CHECK_NEAR(frame.vertices[3].position[1], 23.f, 1e-6f);
    CHECK_NEAR(frame.vertices[6].position[0], 8.f, 1e-6f);
    CHECK_NEAR(frame.vertices[6].position[1], 17.f, 1e-6f);
    CHECK_EQ(frame.vertices[6].uv[0], 1.f);
    CHECK_EQ(frame.vertices[6].uv[1], 1.f);
}

TEST(LevelStorm, GradientColorIsR4FlooredByte)
{
    CHECK_EQ(level_storm::grey(1.f, 1.f), 0xffffffffu);
    CHECK_EQ(level_storm::grey(.5f, 1.f), 0x7f7f7f7fu);
    CHECK_EQ(level_storm::grey(0.f, 1.f), 0u);
}

TEST(LevelStorm, StreakSetupIsR4SharedBufferCarryOver)
{
    level_storm::RainSetup setup;
    const float rain2[4] = {.7f, .1f, 1.f, .5f}, rain3[4] = {.15f, 1.f, 0.f, 0.f};
    CHECK_EQ(setup.value[0], 0.f);
    setup.after(true, rain2, true, rain3);
    CHECK_EQ(setup.value[0], .15f);
    setup.after(true, rain2, false, rain3);
    CHECK_EQ(setup.value[0], .7f);
    setup.after(false, rain2, false, rain3);
    CHECK_EQ(setup.value[0], .7f);
}

TEST(LevelStorm, TrimDropsSplashBatchesFirstAndKeepsTheBolt)
{
    using level_storm::Kind;
    level_storm::Frame frame;
    const auto add = [&](Kind kind, int count) {
        for (int i = 0; i < count; ++i)
        {
            level_storm::Draw draw;
            draw.kind = kind;
            frame.draws.push_back(draw);
        }
    };
    add(Kind::Splash, 14);
    add(Kind::Streak, 1);
    add(Kind::Additive, 3);
    CHECK_EQ(level_storm::trim(frame), size_t{2});
    CHECK_EQ(frame.draws.size(), level_storm::kMaxDraws);
    CHECK(frame.draws.back().kind == Kind::Additive);
    CHECK(frame.draws[12].kind == Kind::Streak);
    CHECK_EQ(level_storm::trim(frame), size_t{0});

    frame.draws.clear();
    add(Kind::Additive, 20);
    CHECK_EQ(level_storm::trim(frame), size_t{4});
    CHECK_EQ(frame.draws.size(), level_storm::kMaxDraws);
}

TEST(LevelStormRain, FractionalQualityPicksR4sShader)
{
    CHECK_EQ(level_storm::rainQuality(0.f), 0.f);
    CHECK_EQ(level_storm::rainQuality(-1.f), 0.f);
    CHECK_EQ(level_storm::rainQuality(0.4f), 0.f);
    CHECK_EQ(level_storm::rainQuality(0.6f), 1.f);
    CHECK_EQ(level_storm::rainQuality(1.4f), 1.f);
    CHECK_EQ(level_storm::rainQuality(1.6f), 2.f);
    CHECK_EQ(level_storm::rainQuality(2.f), 2.f);
}
