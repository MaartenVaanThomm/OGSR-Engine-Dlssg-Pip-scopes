#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

namespace
{
constexpr float kDeg = kPi / 180.f;
}

TEST(PipFollow, FirstStepStartsOnTheAim)
{
    PipFollowState s;
    PipFollowStep(s, 0.3f, -0.1f, 1.f / 60.f);
    CHECK(s.valid);
    CHECK_NEAR(s.viewH, 0.3f, 1e-6f);
    CHECK_NEAR(s.viewP, -0.1f, 1e-6f);
}

TEST(PipFollow, ViewLagsASteadyTurnThenCatchesUp)
{
    PipFollowState s;
    float aim = 0.f;
    const float dt = 1.f / 60.f;
    PipFollowStep(s, aim, 0.f, dt);
    for (int i = 0; i < 60; ++i) // 30 deg/s for one second: slow look, view rate stays at 4/s
    {
        aim += 30.f * kDeg * dt;
        PipFollowStep(s, aim, 0.f, dt);
    }
    const float lag = aim - s.viewH;
    CHECK(lag > 5.f * kDeg && lag < 9.f * kDeg); // about 30/4 + the 25/s smoothing
    CHECK_NEAR(s.speed, 4.f, 1e-3f);
    for (int i = 0; i < 180; ++i)
        PipFollowStep(s, aim, 0.f, dt);
    CHECK(std::fabs(aim - s.viewH) < 0.01f * kDeg);
}

TEST(PipFollow, FastLookRaisesTheRate)
{
    PipFollowState s;
    float aim = 0.f;
    const float dt = 1.f / 60.f;
    PipFollowStep(s, aim, 0.f, dt);
    for (int i = 0; i < 60; ++i) // 300 deg/s: above 250, the rate eases to 16/s
    {
        aim += 300.f * kDeg * dt;
        PipFollowStep(s, aim, 0.f, dt);
    }
    CHECK(s.speed > 15.f);
}

TEST(PipFollow, WrapsAcrossPi)
{
    PipFollowState s;
    PipFollowStep(s, kPi - 0.01f, 0.f, 1.f / 60.f);
    PipFollowStep(s, -kPi + 0.01f, 0.f, 1.f / 60.f);
    // The view moved the short way (towards +pi), not 6 rad back.
    CHECK(std::fabs(PipWrapRad(s.viewH - (kPi - 0.01f))) < 0.02f);
}

TEST(PipFollow, LongFrameRestartsOnTheAim)
{
    PipFollowState s;
    PipFollowStep(s, 0.f, 0.f, 1.f / 60.f);
    PipFollowStep(s, 0.5f, 0.f, 1.f / 60.f);
    PipFollowStep(s, 1.f, 0.2f, 0.5f);
    CHECK_NEAR(s.viewH, 1.f, 1e-6f);
    CHECK_NEAR(s.viewP, 0.2f, 1e-6f);
}

TEST(PipLookAxis, GrowsTowardsTheLagShareAndStops)
{
    PipLookAxis a;
    float v = 0.f;
    for (int i = 0; i < 120; ++i)
        v = PipLookAxisStep(a, 1.5f, 3.f, 0.2f);
    CHECK_NEAR(v, 0.5f, 1e-3f);
    for (int i = 0; i < 120; ++i)
        v = PipLookAxisStep(a, 6.f, 3.f, 0.2f); // past the limit: full shift, no more
    CHECK_NEAR(v, 1.f, 1e-3f);
}

TEST(PipLookAxis, ShrinkingLagShrinksTheShiftInProportion)
{
    PipLookAxis a;
    for (int i = 0; i < 120; ++i)
        PipLookAxisStep(a, 2.f, 4.f, 0.2f);
    const float v = PipLookAxisStep(a, 1.9f, 4.f, 0.2f); // 5% less lag: 5% less shift (bounded by 1 - alpha)
    CHECK_NEAR(v, 0.5f * 1.9f / 2.f, 1e-4f);
    const float w = PipLookAxisStep(a, 0.5f, 4.f, 0.2f); // a big drop is bounded by 1 - alpha per step
    CHECK_NEAR(w, v * 0.8f, 1e-4f);
}

TEST(PipLookAxis, OtherSideAndZeroLimit)
{
    PipLookAxis a;
    for (int i = 0; i < 120; ++i)
        PipLookAxisStep(a, 2.f, 4.f, 0.2f);
    const float v = PipLookAxisStep(a, -1.f, 4.f, 0.2f); // reversal: heads for -0.25 at the rate
    CHECK_NEAR(v, 0.5f + (-0.25f - 0.5f) * 0.2f, 1e-4f);
    CHECK_NEAR(PipLookAxisStep(a, 1.f, 0.f, 0.2f), 0.f, 1e-6f);
    CHECK_NEAR(a.value, 0.f, 1e-6f);
}
