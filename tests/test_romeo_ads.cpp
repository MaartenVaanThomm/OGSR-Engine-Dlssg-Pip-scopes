#include "mini_test.h"
#include "../ogsr_engine/Include/romeo_ads.h"

using namespace romeoads;

TEST(Romeo, HipDoesNotActivateAnyLayer)
{
    Controller c;
    c.Step(false, .05f, .35f, 1.f, {1.f,2.f,3.f,4.f});
    c.Pulse(1.f);
    CHECK(!c.active);
    CHECK_NEAR(c.frame.pose.x, 0.f, 1e-6f);
    CHECK_NEAR(c.frame.camera.pitch, 0.f, 1e-6f);
    CHECK_NEAR(c.pulseStrength, 0.f, 1e-6f);
}

TEST(Romeo, OpeningComesBeforeVerticalRest)
{
    Controller c;
    c.Step(true, .08f, .35f, 1.f, {});
    CHECK(c.frame.pose.y < -.02f);
    CHECK_NEAR(c.frame.visible, 0.f, 1e-6f);
    c.Step(true, .10f, .35f, 1.f, {});
    CHECK_NEAR(c.frame.lateral, 1.f, 1e-6f);
    CHECK(c.frame.vertical < .9f);
    CHECK(c.frame.visible > 0.f && c.frame.visible < 1.f);
    c.Step(true, .065f, .35f, 1.f, {});
    CHECK_NEAR(c.frame.visible, 1.f, 1e-6f);
    CHECK(c.frame.pose.z > .04f);
    CHECK(c.frame.size < 1.f);
    c.Step(true, .36f, .35f, 1.f, {});
    CHECK(c.frame.pose.z < 0.f);
}

TEST(Romeo, CameraAndModelHaveDistinctClocks)
{
    Controller slow, fast;
    slow.Step(true, .20f, .5f, 1.f, {});
    fast.Step(true, .20f, .2f, 1.f, {});
    CHECK_NEAR(slow.frame.camera.pitch, fast.frame.camera.pitch, 1e-6f);
    CHECK(slow.frame.vertical < fast.frame.vertical);
    CHECK(fast.frame.camera.pitch > 0.f);
    fast.Step(true, .32f, .2f, 1.f, {});
    CHECK(fast.frame.camera.pitch < 0.f);
}

TEST(Romeo, ExitClosesThenDropsAndReturns)
{
    Controller c;
    c.Step(true, 1.f, .35f, 1.f, {});
    c.Step(false, .015f, .35f, 1.f, {});
    CHECK_NEAR(c.frame.visible, 0.f, 1e-6f);
    CHECK(c.frame.size > .95f);
    c.Step(false, .26f, .35f, 1.f, {});
    CHECK(c.frame.pose.y < -.05f);
    c.Step(false, .30f, .35f, 1.f, {});
    CHECK(!c.ModelActive());
    CHECK_NEAR(c.frame.pose.y, 0.f, 1e-6f);
    CHECK_NEAR(c.frame.camera.roll, 0.f, 1e-6f);
}

TEST(Romeo, ReversalTakesOverCurrentPose)
{
    Controller c;
    c.Step(true, .14f, .35f, 1.f, {});
    const Frame prev = c.frame;
    c.Step(false, 0.f, .35f, 1.f, {});
    CHECK_NEAR(c.frame.lateral, prev.lateral, 1e-6f);
    CHECK_NEAR(c.frame.pose.z, prev.pose.z, 1e-6f);
    c.Step(false, .035f, .35f, 1.f, {});
    const float y = c.frame.pose.y;
    c.Step(true, 0.f, .35f, 1.f, {});
    CHECK_NEAR(c.frame.pose.y, y, 1e-6f);
    CHECK(c.weight < 1.f);
}

TEST(Romeo, MatchedTimeForThirtyThroughOneFortyFour)
{
    Controller ref;
    ref.Step(true, .50f, .35f, 1.f, {.23f,-.2f,0.f,0.f});
    for (int fps : {30,60,120,144})
    {
        Controller c;
        for (int i=0; i<fps/2; ++i)
            c.Step(true, 1.f/static_cast<float>(fps), .35f, 1.f, {.23f,-.2f,0.f,0.f});
        CHECK_NEAR(c.frame.pose.z, ref.frame.pose.z, 1e-5f);
        CHECK_NEAR(c.frame.pose.x, ref.frame.pose.x, 1e-5f);
        CHECK_NEAR(c.frame.visible, ref.frame.visible, 1e-6f);
    }
}

TEST(Romeo, ViewRespondsToSlowTurnThenRests)
{
    Controller c;
    c.Step(true, 1.f, .35f, 1.f, {});
    c.Step(true, .2f, .35f, 1.f, {.12f,0.f,0.f,0.f});
    CHECK(c.frame.pose.x < -.002f);
    c.Step(true, .2f, .35f, 1.f, {-.12f,0.f,0.f,0.f});
    CHECK(c.frame.pose.x > 0.f);
    c.Step(true, 1.f, .35f, 1.f, {});
    CHECK_NEAR(c.frame.pose.x, 0.f, 1e-5f);
    CHECK_NEAR(c.frame.pose.roll, 0.f, 1e-5f);
}

TEST(Romeo, StrafeAndPulseAreIndependent)
{
    Controller c;
    c.Step(true, 1.f, .35f, 1.f, {});
    c.Pulse(1.f);
    c.Step(true, .058f, .35f, 1.f, {0.f,0.f,1.f,0.f});
    CHECK(c.reaction.y < 0.f && c.frame.pose.roll > 0.f);
    c.Step(true, .157f, .35f, 1.f, {});
    CHECK(c.reaction.y > 0.f);
    c.Step(true, .2f, .35f, 1.f, {});
    CHECK_NEAR(c.reaction.y, 0.f, 1e-6f);
}

TEST(Romeo, RepeatedReversalsStayBounded)
{
    Controller c;
    for (int i=0;i<200;++i)
    {
        c.Step(i%2==0,.04f,.35f,1.f,{});
        CHECK(c.frame.size >= 0.f && c.frame.size <= 1.f);
        CHECK(std::fabs(c.frame.pose.z) < .05f);
    }
    c.Step(false,1.f,.35f,1.f,{});
    CHECK(!c.active);
}
