// Author: Claude Sonnet 5.6.
#include "mini_test.h"

#include "../ogsr_engine/Include/level_flare.h"

#include <limits>

TEST(LevelFlare, QuadFollowsR4VertexOrderAndScale)
{
    level_flare::Quad quad;
    const float light[3] = {10.f, 20.f, 30.f}, axisX[3] = {1.f, 0.f, 0.f}, axisY[3] = {0.f, 1.f, 0.f};
    const float color[4] = {1.f, .5f, 2.f, 1.f};
    level_flare::build(quad, light, axisX, axisY, .5f, .5f, 8.f, color, 1.f);
    CHECK_NEAR(quad.corners[0][0], 12.f, 1e-6f);
    CHECK_NEAR(quad.corners[0][1], 18.f, 1e-6f);
    CHECK_NEAR(quad.corners[3][0], 8.f, 1e-6f);
    CHECK_NEAR(quad.corners[3][1], 22.f, 1e-6f);
    CHECK_EQ(quad.corners[2][3], 1.f);
    // gradient * blend, then floored to a byte and clamped like Fcolor::get().
    CHECK_EQ(quad.color[0], 127.f / 255.f);
    CHECK_EQ(quad.color[1], 63.f / 255.f);
    CHECK_EQ(quad.color[2], 1.f);
}

TEST(LevelFlare, NegativeAndNanChannelsAreZero)
{
    CHECK_EQ(level_flare::quantize(-1.f), 0.f);
    CHECK_EQ(level_flare::quantize(std::numeric_limits<float>::quiet_NaN()), 0.f);
}

// The disc: radius alone scales it, and only alpha carries the state blend.
TEST(LevelFlare, SunDiscQuad)
{
    level_flare::Quad quad;
    const float light[3] = {10.f, 20.f, 30.f}, axisX[3] = {1.f, 0.f, 0.f}, axisY[3] = {0.f, 1.f, 0.f};
    const float color[4] = {.5f, .25f, 2.f, 1.f};
    level_flare::buildSource(quad, light, axisX, axisY, .5f, 8.f, color, false, .5f);
    CHECK_NEAR(quad.corners[0][0], 14.f, 1e-6f);
    CHECK_NEAR(quad.corners[0][1], 16.f, 1e-6f);
    CHECK_NEAR(quad.corners[3][0], 6.f, 1e-6f);
    CHECK_NEAR(quad.corners[3][1], 24.f, 1e-6f);
    CHECK_EQ(quad.color[0], 127.f / 255.f);
    CHECK_EQ(quad.color[1], 63.f / 255.f);
    CHECK_EQ(quad.color[2], 1.f);
    CHECK_EQ(quad.color[3], 127.f / 255.f);
    level_flare::buildSource(quad, light, axisX, axisY, .5f, 8.f, color, true, .5f);
    CHECK_EQ(quad.color[0], 1.f);
    CHECK_EQ(quad.color[2], 1.f);
    CHECK_EQ(quad.color[3], 127.f / 255.f);
}
