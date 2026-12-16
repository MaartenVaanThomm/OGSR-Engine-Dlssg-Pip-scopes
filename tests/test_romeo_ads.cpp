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

const Grip straight{{0.f,-.08f,.23f},{0.f,-.08f,.5017f},true};
const ArmMount bodyPose{{.16f,-.15f,-.08f},{-.16f,-.15f,-.08f},1};

Rig follow(int fps, Drive d, int frames, const Grip& grip = straight)
{
    Rig rig{};
    for (int n=0; n<frames; ++n)
        rig.Step(1.f/static_cast<float>(fps),grip,d);
    return rig;
}
}

TEST(Romeo, HandsKeepGripAndPivot)
{
    Drive d{};
    d.yawRate = .8f;
    const Rig rig = follow(120,d,24,testGrip);
    const Pose p = rig.Result(testGrip,1.f);
    const Vec r = p.Place(testGrip.right), l = p.Place(testGrip.left);
    CHECK_NEAR((r-l).Size(), (testGrip.right-testGrip.left).Size(), 1e-6f);
    CHECK((r-testGrip.right-(l-testGrip.left)).Size() > .0001f);
    CHECK_NEAR((p.Place(p.pivot)-p.pivot-p.travel).Size(),0.f,1e-6f);
    CHECK_NEAR((rig.Result(testGrip,0.f).Place(testGrip.left)-testGrip.left).Size(),0.f,1e-6f);
}

TEST(Romeo, IndependentWristMotionAtFixedEye)
{
    Drive d{};
    d.left.x = d.right.x = .004f;
    Pose both = follow(120,d,60).Result(straight,1.f);
    CHECK_NEAR(both.angle.Size(),0.f,1e-7f);
    CHECK(both.travel.x > .003f);
    d.right.x = -.004f;
    Pose split = follow(120,d,60).Result(straight,1.f);
    CHECK(split.angle.y > .02f);
    CHECK(split.Place(straight.right).x < 0.f);
    CHECK(split.Place(straight.left).x > 0.f);
}

TEST(Romeo, ShouldersDoNotLockAtEntryOffset)
{
    Shoulders arm{};
    arm.Step(.01f,bodyPose);
    CHECK_NEAR(arm.right.Size(),0.f,1e-7f);
    ArmMount moved = bodyPose;
    moved.right.y += .10f;
    arm.Step(.01f,moved);
    CHECK(arm.right.y > .01f);
    CHECK_NEAR(arm.left.Size(),0.f,1e-7f);
    for (int i=0; i<120; ++i)
        arm.Step(.01f,moved);
    CHECK(arm.right.Size() < .00001f);
    moved.left.y += .012f;
    arm.Step(.01f,moved);
    CHECK(arm.left.y > .001f);
    arm.Step(.01f,{});
    CHECK_NEAR(arm.left.Size(),0.f,1e-7f);
    arm.Step(.01f,bodyPose);
    CHECK_NEAR(arm.right.Size(),0.f,1e-7f);
    moved.source = 2;
    arm.Step(.01f,moved);
    CHECK_NEAR(arm.right.Size(),0.f,1e-7f);
}

TEST(Romeo, ViewMotionWithStationaryBonesMovesRearPoint)
{
    Drive d{};
    const Vec rear{0.f,0.f,.10f};
    CHECK_NEAR((follow(120,d,60).Result(straight,1.f).Place(rear)-rear).Size(),0.f,1e-6f);
    d.yawRate = .5f;
    Pose p = follow(120,d,60).Result(straight,1.f);
    CHECK(p.angle.y < 0.f);
    CHECK(p.Place(rear).x > .004f);
    CHECK_NEAR(p.Place(rear).y,0.f,1e-6f);
    d.yawRate = 0.f;
    d.pitchRate = .5f;
    p = follow(120,d,60).Result(straight,1.f);
    CHECK(p.angle.x < 0.f);
    CHECK(p.Place(rear).y < -.004f);
    CHECK_NEAR(p.Place(rear).x,0.f,1e-6f);
}

TEST(Romeo, HandsMassTimeAndPause)
{
    Drive d{};
    d.yawRate = -.65f;
    d.mass = 2.f;
    const Rig light = follow(120,d,60);
    d.mass = 6.f;
    const Rig heavy = follow(120,d,60);
    CHECK(heavy.angular.value.y > light.angular.value.y);
    d.pitchRate = .24f;
    d.right.y = .002f;
    const Rig ref = follow(120,d,60);
    for (int fps : {30,60,120,144})
    {
        Rig rig = follow(fps,d,fps/2);
        CHECK((rig.angular.value-ref.angular.value).Size() < .00001f);
        CHECK((rig.linear.value-ref.linear.value).Size() < .00001f);
        const Vec hold = rig.angular.value;
        rig.Step(0.f,testGrip,Drive{});
        CHECK_NEAR((rig.angular.value-hold).Size(),0.f,1e-7f);
    }
}

TEST(Romeo, HandsReverseAndSettle)
{
    Drive d{};
    d.yawRate = 1.f;
    Rig rig = follow(120,d,36);
    CHECK(rig.angular.value.y < 0.f);
    d.yawRate = -1.f;
    for (int n=0; n<12; ++n)
        rig.Step(1.f/120.f,straight,d);
    CHECK(rig.angular.value.y > 0.f);
    for (int n=0; n<60; ++n)
        rig.Step(1.f/120.f,straight,{});
    CHECK(rig.angular.value.Size() < 1e-6f);
}

TEST(Romeo, HandsSingleContactAndSmoothLimit)
{
    Drive d{};
    d.yawRate = 2.f;
    const Grip one{testGrip.right,{},false};
    const Pose p = follow(60,d,30,one).Result(one,1.f);
    CHECK_NEAR((p.pivot-one.right).Size(),0.f,1e-7f);
    CHECK(p.angle.Size() > .04f);
    d.yawRate = 12.f;
    const Pose q = follow(60,d,30,one).Result(one,1.f);
    CHECK(q.angle.Size() > p.angle.Size());
    CHECK(q.angle.Size() < .0801f);
}

TEST(Romeo, HandsEventWithSupportOff)
{
    Drive d{};
    d.pulse.z = -.01f;
    d.twist.x = .01f;
    Rig rig = follow(60,d,4);
    CHECK(rig.angular.value.x > 0.f);
    CHECK(rig.linear.value.z < 0.f);
}

TEST(Romeo, AimIdleContinuesDuringNativeWalk)
{
    Layers raw{}, overlay{};
    for (int n=0; n<60; ++n)
    {
        raw.Step(1.f/120.f,true,true);
        overlay.Step(1.f/120.f,true,false);
    }
    CHECK_NEAR(raw.travel.Size(),0.f,1e-7f);
    CHECK(raw.rotation.Size() > .0001f);
    CHECK(overlay.travel.Size() > .0001f);
    CHECK_NEAR(overlay.walk,1.f,1e-6f);
    CHECK_NEAR(overlay.phase,raw.phase,1e-6f);
    for (int i=0; i<50; ++i)
        overlay.Step(1.f/120.f,false,false);
    CHECK_NEAR(overlay.travel.Size(),0.f,1e-7f);
    CHECK(overlay.rotation.Size() > .0001f);
}

TEST(Romeo, MonolithGuidanceSignsReversalAndReturn)
{
    Guidance g{};
    g.Step(.01f,.5f,.5f,0);
    CHECK_NEAR(g.X(),.015f*.005f*.95f,1e-7f);
    CHECK_NEAR(g.Y(),-.010f*.005f*.95f,1e-7f);
    g.Step(.01f,-.5f,-.5f,0);
    CHECK(g.X() < 0.f && g.Y() > 0.f);
    CHECK_NEAR(g.Y(),.005f*.00525f*.95f,1e-7f);
    for (int i=0; i<30; ++i)
        g.Step(.01f,0.f,0.f,0);
    CHECK_NEAR(g.X(),0.f,1e-7f);
    CHECK_NEAR(g.Y(),0.f,1e-7f);
    g.Step(.01f,6.f,0.f,0);
    CHECK_NEAR(g.Bank(),0.f,1e-7f);
    g.Step(.01f,8.f,0.f,0);
    CHECK(g.Bank() < 0.f);
}

TEST(Romeo, MonolithSideStepReversesAndSettles)
{
    Guidance g;
    g.Step(.035f,0.f,0.f,1);
    CHECK_NEAR(g.stepSide,.1f,1e-6f);
    g.Step(.035f,0.f,0.f,-1);
    CHECK_NEAR(g.stepSide,-.2f,1e-6f);
    g.Step(.035f,0.f,0.f,0);
    CHECK_NEAR(g.stepSide,-.15f,1e-6f);
    for (int i=0; i<30; ++i)
        g.Step(.035f,0.f,0.f,0);
    CHECK_NEAR(g.stepSide,0.f,1e-7f);
}
