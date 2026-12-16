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
        float phase = 0.f;
        const float dt = 1.f / static_cast<float>(fps);
        for (int i = 0; i < fps / 2; ++i)
        {
            state.Step(true, dt, 1.f, 1.f);
            phase += RomeoPhaseStep(true, dt, 1.f);
        }
        CHECK_NEAR(state.pose.z, ref.pose.z, 1e-5f);
        CHECK_NEAR(RomeoHudWeights(true, phase).size, RomeoHudWeights(true, ref.u).size, 1e-5f);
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

TEST(Romeo, EntryAndMovingViewUseDifferentFieldResponse)
{
    RomeoTransition state;
    state.Step(true, .2f, 1.f, 1.f);
    const float k = RomeoEntryBlend(state, 1.f);
    CHECK_NEAR(RomeoEntryBlend(state, 0.f), 0.f, 1e-6f);
    CHECK_NEAR(RomeoEntryGain(.01f, .01f, .08f, 2.5f, k), 1.f, 1e-6f);
    const float offset = .36f;
    const float gain = RomeoEntryGain(offset, 0.f, .08f, 2.5f, k);
    const float m = offset / .08f;
    const auto centre = [](float x) {
        return PupilVisibility(0.f, 0.f, x, 0.f, .4f, 2.5f, .15f * x, 0.f, .08f, .3f);
    };
    CHECK_NEAR(centre(m), 0.f, 1e-6f);
    CHECK(centre(m * gain) > 0.f);
    state.Step(true, .55f, 1.f, 1.f);
    CHECK_NEAR(RomeoEntryGain(offset, 0.f, .08f, 2.5f, RomeoEntryBlend(state, 1.f)), 1.f, 1e-6f);
    state.Step(false, .01f, 1.f, 1.f);
    CHECK_NEAR(RomeoEntryBlend(state, 1.f), 0.f, 1e-6f);
}

TEST(Romeo, MainTravelAndSizeHaveDistinctPhases)
{
    const auto early = RomeoHudWeights(true, .05f / .72f);
    CHECK(early.lateral > 0.f && early.lateral < .5f);
    const auto opening = RomeoHudWeights(true, .18f / .72f);
    CHECK_NEAR(opening.lateral, 1.f, 1e-6f);
    CHECK(opening.vertical > .5f && opening.vertical < 1.f);
    CHECK(opening.size > .5f && opening.size < .8f);
    CHECK(RomeoHudWeights(true, .85f).size > RomeoHudWeights(true, .45f).size);
    CHECK_NEAR(RomeoHudWeights(true, 1.f).size, 1.f, 1e-6f);
    const auto leaving = RomeoHudWeights(false, .12f / .52f);
    CHECK(leaving.lateral > leaving.vertical && leaving.lateral < .7f);
    CHECK(RomeoPath(false, .58f).y < RomeoPath(false, .92f).y);
}

TEST(Romeo, EntryKeepsMoreThanTheCentreVisible)
{
    const float mx = .36f * RomeoEntryGain(.36f, 0.f, .08f, 2.5f, 1.f) / .08f;
    const float depth = RomeoFieldDepth(.8f, 1.f);
    CHECK(PupilVisibility(.65f, 0.f, mx, 0.f, depth, 2.5f, .15f * mx, 0.f, .08f, .3f) > .9f);
    CHECK_NEAR(RomeoFieldDepth(.8f, 0.f), .8f, 1e-6f);
}
