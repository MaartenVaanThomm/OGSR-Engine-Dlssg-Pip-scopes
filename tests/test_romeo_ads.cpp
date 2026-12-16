#include "mini_test.h"
#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

TEST(Romeo, SideBeforeDepthAndSmallReturn)
{
    const auto left = RomeoPath(true, 0.18f);
    const auto far = RomeoPath(true, 0.43f);
    const auto end = RomeoPath(true, 0.86f);
    CHECK(left.x < far.x && left.x < 0.f && left.roll < 0.f);
    CHECK(far.z > left.z && far.y > 0.f);
    CHECK(end.z < 0.f && -end.z < far.z);
    CHECK(RomeoPath(false, 0.26f).x > 0.f);
    CHECK(RomeoPath(false, 0.69f).y < 0.f);
}

TEST(Romeo, SameTimeAtDifferentFrameRates)
{
    for (const int hz : {30, 60, 120, 144})
    {
        RomeoTransition t{};
        const float dt = 1.f / float(hz);
        float residual = 1.f;
        for (int i = 0; i < hz / 2; ++i)
        {
            t.Step(true, dt, 1.f, 1.f);
            residual *= 1.f - RomeoHudFactor(dt, 0.4f, true, false);
        }
        const auto ref = RomeoPath(true, 0.5f / 0.72f);
        CHECK_NEAR(t.pose.z, ref.z, 1e-6f);
        CHECK_NEAR(t.pose.x, ref.x, 1e-6f);
        CHECK_NEAR(residual, std::exp(-5.f), 1e-6f);
        for (int i = 0; i < hz; ++i)
            t.Step(true, dt, 1.f, 1.f);
        CHECK_NEAR(t.pose.z, 0.f, 1e-6f);
        CHECK_NEAR(t.pose.roll, 0.f, 1e-6f);
    }
}

TEST(Romeo, InterruptionsCarryPoseWithoutStacking)
{
    RomeoTransition t{};
    t.Step(true, 0.27f, 1.f, 1.f);
    const auto before = t.pose;
    t.Step(false, 0.f, 1.f, 1.f);
    CHECK_NEAR(t.pose.z, before.z, 1e-7f);
    CHECK_NEAR(t.pose.x, before.x, 1e-7f);
    t.Step(false, 0.03f, 1.f, 1.f);
    t.Step(true, 0.f, 1.f, 1.f);
    CHECK(t.amplitude < 1.f);
    for (int i = 0; i < 120; ++i)
    {
        t.Step(i % 2 == 0, 0.016f, 1.f, 1.f);
        CHECK(std::fabs(t.pose.x) <= 0.0111f && std::fabs(t.pose.z) <= 0.0421f);
    }
    t.Step(false, 1.f, 1.f, 1.f);
    CHECK_NEAR(t.pose.x, 0.f, 1e-7f);
    CHECK_NEAR(t.pose.y, 0.f, 1e-7f);
    CHECK_NEAR(t.pose.z, 0.f, 1e-7f);
}

TEST(Romeo, IdleAndDisabledAreNeutral)
{
    RomeoTransition t{};
    t.Step(false, 0.15f, 1.f, 1.f);
    CHECK_NEAR(t.pose.x, 0.f, 1e-7f);
    t.Step(true, 0.3f, 0.f, 1.f);
    CHECK_NEAR(t.pose.z, 0.f, 1e-7f);
    CHECK_NEAR(t.pose.roll, 0.f, 1e-7f);
    CHECK(RomeoHudFactor(0.01f, 0.3f, true, true) > RomeoHudFactor(0.01f, 0.3f, true, false));
    CHECK(RomeoHudFactor(1.f, 0.f, false, false) <= 1.f);
}
