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

TEST(Romeo, MonolithSideStepReversesAndSettles)
{
    Guidance g;
    g.Step(.035f,1);
    CHECK_NEAR(g.stepSide,.1f,1e-6f);
    g.Step(.035f,-1);
    CHECK_NEAR(g.stepSide,-.2f,1e-6f);
    g.Step(.035f,0);
    CHECK_NEAR(g.stepSide,-.15f,1e-6f);
    for (int i=0; i<30; ++i)
        g.Step(.035f,0);
    CHECK_NEAR(g.stepSide,0.f,1e-7f);
}

namespace
{
const ArmMount bodyPose{{.16f,-.15f,-.08f},{-.16f,-.15f,-.08f},1};

WorldArms followView(int fps, float mass=3.5f)
{
    WorldArms a{};
    const float dt = 1.f/static_cast<float>(fps);
    a.Reset({},bodyPose);
    for (int i=1; i<=fps/2; ++i)
        a.Step(dt,ArmAxes{}.Turn({0.f,.45f*static_cast<float>(i)*dt,0.f}),bodyPose,mass);
    return a;
}
}

TEST(Romeo, WorldArmsOwnOrientation)
{
    WorldArms a{};
    a.Reset({},bodyPose);
    const ArmAxes eye = ArmAxes{}.Turn({0.f,.015f,0.f});
    a.Step(1.f/60.f,eye,bodyPose,3.5f);
    CHECK(a.axes.z.x > 0.f && a.axes.z.x < .003f);
    CHECK_NEAR((a.Root(eye,1.f).axes.z-a.axes.z).Size(),0.f,1e-6f);
    CHECK_NEAR((a.Root(eye,0.f).axes.z-eye.z).Size(),0.f,1e-6f);
    CHECK_NEAR(a.Root(eye,0.f).origin.Size(),0.f,1e-7f);
    const Vec held = a.axes.z;
    a.Step(0.f,eye,bodyPose,3.5f);
    CHECK_NEAR((held-a.axes.z).Size(),0.f,1e-7f);
}

TEST(Romeo, WorldArmsSameEyeDifferentBody)
{
    WorldArms a{};
    a.Reset({},bodyPose);
    ArmMount shifted = bodyPose;
    shifted.right.x += .025f;
    shifted.left.x += .025f;
    for (int i=0; i<30; ++i)
        a.Step(1.f/60.f,{},shifted,3.5f);
    const auto root = a.Root({},1.f);
    CHECK_NEAR(root.origin.x,.005f,1e-6f);
    CHECK_NEAR(root.axes.z.z,1.f,1e-6f);
    CHECK_NEAR((root.Place(shifted.right-a.follow)-shifted.right).Size(),0.f,1e-6f);
    a.Step(.016f,{},ArmMount{},3.5f);
    CHECK(a.support.source==0 && a.follow.Size() < .005f);
}

TEST(Romeo, WorldArmsAnchorAndGrip)
{
    const WorldArms a = followView(60);
    const auto root = a.Root(a.lastEye,1.f);
    CHECK_NEAR((root.Place(bodyPose.right)-a.lastEye.World(bodyPose.right)).Size(),0.f,1e-6f);
    const Pose hands = wristRig(60,3.5f,.10f).Result(testGrip,1.f);
    const Vec left = root.Place(hands.Place(testGrip.left)), right = root.Place(hands.Place(testGrip.right));
    CHECK_NEAR((left-right).Size(),(testGrip.left-testGrip.right).Size(),1e-6f);
    CHECK_NEAR((root.axes.Local(left-root.origin)-hands.Place(testGrip.left)).Size(),0.f,1e-6f);
}

TEST(Romeo, WorldArmsMassAndTime)
{
    for (int fps : {30,60,120,144})
    {
        const auto light = followView(fps,2.f);
        const auto heavy = followView(fps,6.f);
        const auto normal = followView(fps);
        CHECK(light.axes.To(light.lastEye).y < heavy.axes.To(heavy.lastEye).y);
        CHECK_NEAR(normal.axes.To(normal.lastEye).y,.0294f,.0003f);
    }
}

TEST(Romeo, WorldArmsReverseAndStop)
{
    WorldArms a = followView(60);
    for (int i=1; i<=30; ++i)
    {
        a.Step(1.f/60.f,ArmAxes{}.Turn({0.f,.225f-.0075f*static_cast<float>(i),0.f}),bodyPose,3.5f);
        if (i==3)
            CHECK(a.axes.To(a.lastEye).y < 0.f);
    }
    for (int i=0; i<60; ++i)
    {
        const float before = a.axes.To({}).Size();
        a.Step(1.f/60.f,{},bodyPose,3.5f);
        CHECK(a.axes.To({}).Size() <= before+1e-6f);
    }
    CHECK(a.axes.To({}).Size() < 1e-6f);
}

TEST(Romeo, WorldArmsCutPauseAndInvalidSkeleton)
{
    WorldArms a = followView(60);
    const ArmAxes cut = ArmAxes{}.Turn({0.f,2.f,0.f});
    a.Step(.016f,cut,bodyPose,3.5f);
    CHECK_NEAR((a.axes.z-cut.z).Size()+a.angular.Size(),0.f,1e-6f);
    ArmMount invalid = bodyPose;
    invalid.left = invalid.right;
    a.Step(.2f,{},invalid,3.5f);
    CHECK(!a.support.source);
    CHECK_NEAR(a.Root({},1.f).origin.Size(),0.f,1e-6f);
}

TEST(Romeo, WorldArmsRollPitchAndWrap)
{
    WorldArms a{};
    a.Reset({},bodyPose);
    const auto eye = ArmAxes{}.Turn({.01f,0.f,-.01f});
    a.Step(.016f,eye,bodyPose,3.5f);
    CHECK(a.axes.To(eye).x > 0.f && a.axes.To(eye).z < 0.f);
    for (int i=1; i<=1000; ++i)
    {
        const auto target = ArmAxes{}.Turn({0.f,static_cast<float>(i)*.024f,0.f});
        a.Step(.016f,target,bodyPose,3.5f);
        CHECK(a.axes.To(target).Size() <= .04201f);
        CHECK_NEAR(a.axes.x.Cross(a.axes.y).Dot(a.axes.z),1.f,1e-5f);
    }
    CHECK(a.axes.To(a.lastEye).y > .04f);
}

TEST(Romeo, WorldArmsRigidUnderPartialBlend)
{
    const WorldArms a = followView(120);
    const auto root = a.Root(a.lastEye,.5f);
    CHECK_NEAR(root.axes.To(a.lastEye).Size(),.5f*a.axes.To(a.lastEye).Size(),1e-6f);
    CHECK_NEAR((root.Place(testGrip.left)-root.Place(testGrip.right)).Size(),(testGrip.left-testGrip.right).Size(),1e-6f);
}

TEST(Romeo, WorldArmsBothShouldersContribute)
{
    WorldArms a{};
    a.Reset({},bodyPose);
    ArmMount moved = bodyPose;
    moved.left.y += .02f;
    a.Step(.016f,{},moved,3.5f);
    CHECK(a.Root({},1.f).origin.y > 0.f);
    CHECK_NEAR(a.Root({},0.f).origin.y,0.f,1e-7f);
}

TEST(Romeo, WorldArmsFallbackStillTracks)
{
    WorldArms a{};
    a.Reset({},{});
    a.Step(.016f,ArmAxes{}.Turn({.02f,.01f,0.f}),{},3.5f);
    CHECK(a.axes.To(a.lastEye).Size() > .01f);
    CHECK(!a.support.source);
}
