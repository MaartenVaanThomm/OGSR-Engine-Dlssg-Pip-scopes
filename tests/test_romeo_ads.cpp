#include "mini_test.h"
#include "../ogsr_engine/Include/romeo_ads.h"

#include "../ogsr_engine/Include/romeo_hands.h"
#include "../ogsr_engine/Include/romeo_guidance.h"

using namespace romeoads;
using namespace romeohands;

TEST(Romeo, HipDoesNotActivateAnyLayer)
{
    Controller c;
    c.Step(false, .05f, .35f, 1.f);
    c.Pulse(1.f);
    CHECK(!c.active);
    CHECK_NEAR(c.frame.pose.x, 0.f, 1e-6f);
    CHECK_NEAR(c.frame.camera.pitch, 0.f, 1e-6f);
    CHECK_NEAR(c.coverage, 0.f, 1e-6f);
}

TEST(Romeo, OpeningComesBeforeVerticalRest)
{
    Controller c;
    c.Step(true, .11f, .35f, 1.f);
    CHECK(c.frame.pose.y < -.02f);
    CHECK_NEAR(c.frame.visible, 0.f, 1e-6f);
    c.Step(true, .14f, .35f, 1.f);
    CHECK_NEAR(c.frame.lateral, 1.f, 1e-6f);
    CHECK(c.frame.vertical < .9f);
    CHECK(c.frame.visible > 0.f && c.frame.visible < 1.f);
    c.Step(true, .085f, .35f, 1.f);
    CHECK_NEAR(c.frame.visible, 1.f, 1e-6f);
    CHECK(c.frame.pose.z > .03f);
    CHECK(c.frame.size < 1.f);
    c.Step(true, .27f, .35f, 1.f);
    CHECK(c.frame.pose.z < 0.f);
}

TEST(Romeo, CameraAndModelHaveDistinctClocks)
{
    Controller slow, fast;
    slow.Step(true, .20f, .5f, 1.f);
    fast.Step(true, .20f, .2f, 1.f);
    CHECK_NEAR(slow.frame.camera.pitch, fast.frame.camera.pitch, 1e-6f);
    CHECK(slow.frame.vertical < fast.frame.vertical);
    CHECK(fast.frame.camera.pitch > 0.f);
    fast.Step(true, .32f, .2f, 1.f);
    CHECK(fast.frame.camera.pitch < 0.f);
}

TEST(Romeo, ExitClosesProgressivelyThenReturns)
{
    Controller c;
    c.Step(true, 1.f, .35f, 1.f);
    c.Step(false, .015f, .35f, 1.f);
    CHECK(c.frame.visible > .85f && c.frame.visible < 1.f);
    CHECK(c.frame.size > .95f);
    c.Step(false, .05f, .35f, 1.f);
    CHECK(c.frame.visible > 0.f && c.frame.visible < .5f);
    c.Step(false, .21f, .35f, 1.f);
    CHECK_NEAR(c.frame.visible, 0.f, 1e-6f);
    CHECK(c.frame.pose.y < -.035f);
    c.Step(false, .30f, .35f, 1.f);
    CHECK(!c.ModelActive());
    CHECK_NEAR(c.frame.pose.y, 0.f, 1e-6f);
    CHECK_NEAR(c.frame.camera.roll, 0.f, 1e-6f);
}

TEST(Romeo, ReversalTakesOverCurrentPose)
{
    Controller c;
    c.Step(true, .14f, .35f, 1.f);
    const Frame prev = c.frame;
    c.Step(false, 0.f, .35f, 1.f);
    CHECK_NEAR(c.frame.lateral, prev.lateral, 1e-6f);
    CHECK_NEAR(c.frame.pose.z, prev.pose.z, 1e-6f);
    c.Step(false, .035f, .35f, 1.f);
    const float y = c.frame.pose.y;
    c.Step(true, 0.f, .35f, 1.f);
    CHECK_NEAR(c.frame.pose.y, y, 1e-6f);
    CHECK(c.weight < 1.f);
}

TEST(Romeo, MatchedTimeForThirtyThroughOneFortyFour)
{
    Controller ref;
    ref.Step(true, .50f, .35f, 1.f);
    for (int fps : {30,60,120,144})
    {
        Controller c;
        for (int i=0; i<fps/2; ++i)
            c.Step(true, 1.f/static_cast<float>(fps), .35f, 1.f);
        CHECK_NEAR(c.frame.pose.z, ref.frame.pose.z, 1e-5f);
        CHECK_NEAR(c.frame.pose.x, ref.frame.pose.x, 1e-5f);
        CHECK_NEAR(c.frame.visible, ref.frame.visible, 1e-6f);
    }
}

TEST(Romeo, VisualEventDoesNotDriveTheTransition)
{
    Controller c;
    c.Step(true, 1.f, .35f, 1.f);
    c.Pulse(1.f);
    c.Step(true, .058f, .35f, 1.f);
    CHECK(c.reaction.y < 0.f && c.frame.pose.roll == 0.f);
    c.Step(true, .157f, .35f, 1.f);
    CHECK(c.reaction.y > 0.f);
    c.Step(true, .2f, .35f, 1.f);
    CHECK_NEAR(c.reaction.y, 0.f, 1e-6f);
}

TEST(Romeo, RepeatedReversalsStayBounded)
{
    Controller c;
    for (int i=0;i<200;++i)
    {
        c.Step(i%2==0,.04f,.35f,1.f);
        CHECK(c.frame.size >= 0.f && c.frame.size <= 1.f);
        CHECK(std::fabs(c.frame.pose.z) < .05f);
    }
    c.Step(false,1.f,.35f,1.f);
    CHECK(!c.active);
}

TEST(Romeo, OverlapDoesNotRestartThePreviousWave)
{
    Controller c;
    c.Step(true, 1.f, .35f, 1.f);
    c.Pulse(1.f);
    c.Step(true, .043f, .35f, 1.f);
    const float first = c.coverage;
    CHECK(first > .7f && first < 1.f);
    c.Step(true, .047f, .35f, 1.f);
    const float before = c.coverage;
    c.Pulse(1.f);
    c.Step(true, .001f, .35f, 1.f);
    CHECK_NEAR(c.coverage, before, .02f);
    c.Step(true, .042f, .35f, 1.f);
    CHECK_NEAR(c.coverage, 1.f, 1e-6f);
    c.Step(true, .13f, .35f, 1.f);
    CHECK(c.reaction.y > 0.f && c.reaction.y < .003f);
    c.Step(true, .20f, .35f, 1.f);
    CHECK_NEAR(c.coverage, 0.f, 1e-6f);
    CHECK_NEAR(c.reaction.y, 0.f, 1e-6f);
}

TEST(Romeo, FieldCanRespondWithoutModelKick)
{
    Controller c;
    c.Step(true, 1.f, .35f, 1.f);
    c.Pulse(.65f, 0.f);
    c.Step(true, .05f, .35f, 1.f);
    CHECK(c.coverage > .5f && c.coverage < .7f);
    CHECK_NEAR(c.reaction.y, 0.f, 1e-6f);
    CHECK_NEAR(c.frame.camera.pitch, 0.f, 1e-6f);
}

TEST(Romeo, VisibleAreaReversesFromCurrentState)
{
    Controller c;
    c.Step(true, .21f, .35f, 1.f);
    const float opening = c.frame.visible;
    CHECK(opening > 0.f && opening < 1.f);
    c.Step(false, .001f, .35f, 1.f);
    CHECK_NEAR(c.frame.visible, opening, .001f);
    c.Step(false, .04f, .35f, 1.f);
    const float closing = c.frame.visible;
    CHECK(closing < opening);
    c.Step(true, .001f, .35f, 1.f);
    CHECK_NEAR(c.frame.visible, closing, .001f);
}

TEST(Romeo, BoundedWavesAndTimeConsistency)
{
    for (int fps : {30,60,120,144})
    {
        Controller c;
        c.Step(true, 1.f, .35f, 1.f);
        for (int j=0; j<fps; ++j)
        {
            c.Pulse(1.6f);
            c.Step(true, 1.f/static_cast<float>(fps), .35f, 1.f);
            CHECK(c.coverage >= 0.f && c.coverage <= 1.f);
            CHECK(std::fabs(c.reaction.y) < .014f);
        }
        c.Step(false, .61f, .35f, 1.f);
        CHECK(!c.active);
        CHECK_NEAR(c.coverage, 0.f, 1e-6f);
    }
}

namespace
{
const Grip testGrip{{.055f,-.09f,.23f},{-.055f,-.04f,.52f},true};

Rig wristRig(int fps, float mass, float seconds, const Grip& grip = testGrip)
{
    Drive d{};
    d.mass = mass;
    d.nativeWalk = true;
    const float dt = 1.f/static_cast<float>(fps);
    d.supportTurn = {.22f*dt,-.60f*dt,0.f};
    Rig rig{};
    const int count = static_cast<int>(seconds*static_cast<float>(fps)+.5f);
    for (int n=0; n<count; ++n)
        rig.Step(dt,grip,d);
    return rig;
}
}

TEST(Romeo, HandsKeepGripAndPivot)
{
    const Rig rig = wristRig(120,3.5f,.05f);
    const Pose p = rig.Result(testGrip,1.f);
    const Vec r = p.Place(testGrip.right), l = p.Place(testGrip.left);
    CHECK_NEAR((r-l).Size(), (testGrip.right-testGrip.left).Size(), 1e-6f);
    CHECK((r-testGrip.right-(l-testGrip.left)).Size() > .0001f);
    CHECK_NEAR((p.Place(p.pivot)-p.pivot-p.travel).Size(),0.f,1e-6f);
    CHECK_NEAR((rig.Result(testGrip,0.f).Place(testGrip.left)-testGrip.left).Size(),0.f,1e-6f);
}

TEST(Romeo, HandsRespondToMassAndSupport)
{
    const Rig light = wristRig(120,2.f,.05f);
    const Rig heavy = wristRig(120,6.f,.05f);
    CHECK(heavy.rotation.Size() > light.rotation.Size());
    const Rig normal = wristRig(120,3.5f,.05f);
    const Rig single = wristRig(120,3.5f,.05f,Grip{testGrip.right,{},false});
    CHECK((normal.rotation-single.rotation).Size() > .0001f);
    CHECK(single.pos.Size() < .0241f);
}

TEST(Romeo, HandsSettleAfterTurn)
{
    Rig rig = wristRig(120,3.5f,.1f);
    Drive stop{};
    stop.nativeWalk = true;
    for (int j=0; j<48; ++j)
        rig.Step(1.f/120.f,testGrip,stop);
    CHECK(rig.pos.Size() < .0001f);
    CHECK(rig.rotation.Size() < .0001f);
}

TEST(Romeo, HandsFrameRateAndPause)
{
    const Rig ref = wristRig(120,3.5f,.5f);
    for (int fps : {30,60,120,144})
    {
        Rig rig = wristRig(fps,3.5f,.5f);
        CHECK((rig.rotation-ref.rotation).Size() < .0001f);
        CHECK((rig.pos-ref.pos).Size() < .0001f);
        const Vec hold = rig.rotation;
        rig.Step(0.f,testGrip,Drive{});
        CHECK_NEAR((rig.rotation-hold).Size(),0.f,1e-7f);
    }
}

TEST(Romeo, HandsReactToAnimatedSupportWithoutViewMotion)
{
    Rig rig{};
    Drive d{};
    d.nativeWalk = true;
    d.supportDelta = {.008f,.002f,0.f};
    rig.Step(.016f,testGrip,d);
    CHECK(rig.pos.x < 0.f);
    CHECK(rig.pos.y < 0.f);
}

TEST(Romeo, HandsNativeWalkSuppressesExtraCycle)
{
    Rig raw{}, overlay{};
    Drive d{};
    d.forward = 1.8f;
    for (int n=0; n<30; ++n)
    {
        d.nativeWalk = true;
        raw.Step(1.f/120.f,testGrip,d);
        d.nativeWalk = false;
        overlay.Step(1.f/120.f,testGrip,d);
    }
    CHECK_NEAR(raw.pos.Size(),0.f,1e-7f);
    CHECK(overlay.pos.Size() > .0001f);
}

TEST(Romeo, HandsBoundedDuringReversals)
{
    Rig rig{};
    Drive d{};
    d.mass = 1.5f;
    for (int j=0; j<500; ++j)
    {
        d.supportTurn = {0.f, j%2 ? .18f : -.18f,0.f};
        d.strafe = j%2 ? -2.f : 2.f;
        rig.Step(.05f,testGrip,d);
        CHECK(rig.rotation.Size() <= .0721f);
        CHECK(rig.pos.Size() <= .0241f);
    }
}

TEST(Romeo, MonolithGuidanceSignedTravel)
{
    Guidance g;
    g.Step(.02f,1.f,1.f,0);
    CHECK_NEAR(g.X(),.00027f,1e-7f);
    CHECK_NEAR(g.Y(),-.00018f,1e-7f);
    CHECK_NEAR(g.Bank(),0.f,1e-7f);
    g.Step(.02f,-1.f,-1.f,0);
    CHECK_NEAR(g.X(),-.000297f,1e-7f);
    CHECK_NEAR(g.Y(),.000099f,1e-7f);
}

TEST(Romeo, MonolithGuidanceNonlinearNeutral)
{
    Guidance g;
    g.Step(.02f,1.f,0.f,0);
    g.Step(.02f,0.f,0.f,0);
    CHECK_NEAR(g.horizontal,.0162f-.3162f*.0075f,1e-6f);
    for (int n=0; n<50; ++n)
        g.Step(.02f,0.f,0.f,0);
    CHECK_NEAR(g.X(),0.f,1e-7f);
}

TEST(Romeo, MonolithStrafeSeparateFromPan)
{
    Guidance g;
    g.Step(.035f,0.f,0.f,1);
    CHECK_NEAR(g.Bank(),.1f,1e-6f);
    g.Step(.035f,0.f,0.f,-1);
    CHECK_NEAR(g.Bank(),-.2f,1e-6f);
    g.Step(.035f,0.f,0.f,0);
    CHECK_NEAR(g.Bank(),-.15f,1e-6f);
    g.Step(.035f,8.f,0.f,0);
    CHECK_NEAR(g.panSide,-.21f,1e-6f);
    g.Step(.035f,1.f,0.f,0);
    CHECK_NEAR(g.panSide,-.23625f,1e-6f);
    CHECK_NEAR(g.Y(),0.f,1e-7f);
}

TEST(Romeo, MonolithGuidanceNoPermanentOffset)
{
    for (int fps : {30,60,120,144})
    {
        Guidance g;
        const float dt = 1.f/static_cast<float>(fps);
        for (int n=0; n<fps; ++n)
        {
            g.Step(dt,11.f,6.f,-1);
            CHECK(std::fabs(g.X()) <= .015f);
            CHECK(std::fabs(g.Y()) <= .010f);
            CHECK(std::fabs(g.Bank()) <= 1.f);
        }
        for (int n=0; n<fps*2; ++n)
            g.Step(dt,0.f,0.f,0);
        CHECK_NEAR(g.X(),0.f,1e-7f);
        CHECK_NEAR(g.Y(),0.f,1e-7f);
        CHECK_NEAR(g.Bank(),0.f,1e-7f);
    }
}
