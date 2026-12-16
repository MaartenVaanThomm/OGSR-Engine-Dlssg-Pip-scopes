#include "mini_test.h"
#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

TEST(Romeo, EntryAndExitHaveDifferentOrder)
{
    CHECK(RomeoPath(true, .18f).x < RomeoPath(true, .43f).x);
    CHECK(RomeoPath(true, .43f).z > RomeoPath(true, .18f).z);
    CHECK(RomeoPath(true, .86f).z < 0.f);
    CHECK(RomeoPath(false, .26f).x > RomeoPath(false, .69f).x);
    CHECK(RomeoPath(false, .26f).y > RomeoPath(false, .69f).y);
}

TEST(Romeo, ReversalKeepsCurrentPose)
{
    RomeoTransition state;
    state.Step(true, .23f, 1.f, 1.f);
    const RomeoPose before = state.pose;
    state.Step(false, 0.f, 1.f, 1.f);
    CHECK_NEAR(state.pose.x, before.x, 1e-6f);
    CHECK_NEAR(state.pose.z, before.z, 1e-6f);
    state.Step(false, .03f, 1.f, 1.f);
    const float z = state.pose.z;
    state.Step(true, 0.f, 1.f, 1.f);
    CHECK_NEAR(state.pose.z, z, 1e-6f);
    CHECK(state.amplitude < 1.f);
}

TEST(Romeo, CommonTimeAcrossFrameRates)
{
    RomeoTransition ref;
    ref.Step(true, .5f, 1.f, 1.f);
    for (int fps : {30, 60, 120, 144})
    {
        RomeoTransition state;
        float offset = 1.f;
        const float dt = 1.f / static_cast<float>(fps);
        for (int i = 0; i < fps / 2; ++i)
        {
            state.Step(true, dt, 1.f, 1.f);
            offset *= 1.f - RomeoHudFactor(dt, .4f, true, false);
        }
        CHECK_NEAR(state.pose.z, ref.pose.z, 1e-5f);
        CHECK_NEAR(offset, std::exp(-5.f), 1e-5f);
    }
}

TEST(Romeo, RestAndRepeatedChanges)
{
    RomeoTransition state;
    for (int i = 0; i < 100; ++i)
    {
        state.Step((i % 2) == 0, .03f, 1.f, 1.f);
        CHECK(std::fabs(state.pose.z) <= .0421f);
    }
    for (bool aim : {true, false})
    {
        state.Step(aim, 1.f, 1.f, 1.f);
        CHECK_NEAR(state.pose.x, 0.f, 1e-6f);
        CHECK_NEAR(state.pose.y, 0.f, 1e-6f);
        CHECK_NEAR(state.pose.z, 0.f, 1e-6f);
        CHECK_NEAR(state.pose.roll, 0.f, 1e-6f);
    }
}
