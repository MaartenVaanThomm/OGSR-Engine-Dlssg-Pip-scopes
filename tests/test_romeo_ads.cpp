#include "mini_test.h"
#include <cstdio>
#include "../ogsr_engine/Include/romeo_pan.h"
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
    CHECK_NEAR(c.frame.pose.y,0.f,1e-7f);
    CHECK_NEAR(c.frame.camera.pitch,0.f,1e-7f);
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
    // Przechyl wokol Z wprowadza teraz niewielka skladowa poprzeczna.
    CHECK(std::fabs(p.Place(rear).y) < .00001f);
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

namespace
{
// Pomiar ruchu modelu w ukladzie oka. Obejmuje lokalny ruch Monolith,
// wyprzedzenie i nowy ruch chwytu. Bez kroku, animacji spoczynku i zdarzen.
struct PanTrace
{
    Rig rig{};
    Guidance guide{};
    float mass{3.008f};
    bool enabled{true};
    Vec Step(float dt, float yaw, float pitch)
    {
        Drive drive{};
        drive.yawRate = yaw;
        drive.pitchRate = pitch;
        drive.mass = mass;
        drive.momentum = enabled;
        rig.Step(dt,straight,drive);
        guide.Step(dt,yaw,pitch,0);
        const Vec point{0.f,0.f,.10f};
        const Vec slide{guide.X(),guide.Y(),0.f};
        return rig.Result(straight,1.f).Place(point)-point+slide;
    }
};
}

TEST(Romeo, StopMovesPastNeutralAndSettles)
{
    for (int fps : {30,60,120,144})
    {
        PanTrace before{}, after{};
        before.enabled = false;
        const float dt = 1.f/static_cast<float>(fps);
        for (int i=0; i<fps/2; ++i)
        {
            before.Step(dt,1.f,0.f);
            after.Step(dt,1.f,0.f);
        }
        float low = 0.f, rebound = 0.f;
        Vec point{};
        for (int i=1; i<=fps; ++i)
        {
            const Vec prior = before.Step(dt,0.f,0.f);
            point = after.Step(dt,0.f,0.f);
            CHECK(prior.x >= -.000001f);
            CHECK_NEAR(before.rig.angular.value.y,after.rig.angular.value.y,1e-7f);
            CHECK_NEAR(before.rig.carry.Shift().Size(),0.f,1e-7f);
            low = (std::min)(low,point.x);
            if (i > fps/5)
                rebound = (std::max)(rebound,point.x);
            if (fps == 60 && (i == 1 || i == 3 || i == 5 || i == 9 || i == 15 || i == 30))
                std::printf("ADS_STOP ms=%.1f old_mm=%.3f new_mm=%.3f roll_rad=%.5f\n",
                    1000.f*dt*static_cast<float>(i),prior.x*1000.f,point.x*1000.f,after.rig.carry.Roll().z);
        }
        CHECK(low < -.002f);
        CHECK(rebound > 0.f && rebound < -.5f*low);
        CHECK(point.Size() < .00001f);
    }
}

TEST(Romeo, FlickHasMomentumInBothDirections)
{
    for (float sign : {-1.f,1.f})
    {
        PanTrace trace{};
        const float h = 1.f/120.f;
        for (int n=0; n<12; ++n)
            trace.Step(h,sign,0.f);
        const Vec first = trace.Step(h,0.f,0.f);
        CHECK(first.x*sign > 0.f);
        Vec next{};
        for (int n=1; n<12; ++n)
            next = trace.Step(h,0.f,0.f);
        CHECK(next.x*sign < -.002f);
        CHECK(trace.rig.carry.Roll().z*sign > .005f);
        CHECK(trace.rig.carry.Shift().z*sign < 0.f);
    }
}

TEST(Romeo, VerticalBrakingHasDepthAndNoSideDrift)
{
    PanTrace trace{};
    for (int n=0; n<30; ++n)
        trace.Step(1.f/60.f,0.f,1.f);
    Vec point{};
    for (int n=0; n<6; ++n)
        point = trace.Step(1.f/60.f,0.f,0.f);
    CHECK(point.y > .001f);
    CHECK(point.z > .001f);
    CHECK_NEAR(point.x,0.f,1e-7f);
    CHECK_NEAR(trace.rig.carry.Roll().Size(),0.f,1e-7f);
}

TEST(Romeo, MomentumTracksLoadAndPreservesGrip)
{
    Drive drive{};
    drive.yawRate = .55f;
    drive.pitchRate = -.45f;
    drive.mass = 2.f;
    Rig light = follow(120,drive,60,testGrip);
    drive.mass = 6.f;
    Rig heavy = follow(120,drive,60,testGrip);
    drive.yawRate = drive.pitchRate = 0.f;
    for (int n=0; n<14; ++n)
    {
        heavy.Step(1.f/120.f,testGrip,drive);
        drive.mass = 2.f;
        light.Step(1.f/120.f,testGrip,drive);
        drive.mass = 6.f;
        const Pose p = heavy.Result(testGrip,1.f);
        CHECK_NEAR((p.Place(testGrip.left)-p.Place(testGrip.right)).Size(),
                   (testGrip.left-testGrip.right).Size(),1e-6f);
    }
    CHECK(heavy.carry.Shift().Size() > light.carry.Shift().Size());
    const Vec held = heavy.carry.Shift();
    heavy.Step(0.f,testGrip,drive);
    CHECK_NEAR((heavy.carry.Shift()-held).Size(),0.f,1e-7f);
    drive.momentum = false;
    heavy.Step(.01f,testGrip,drive);
    CHECK_NEAR(heavy.carry.Shift().Size(),0.f,1e-7f);
    CHECK_NEAR(heavy.carry.travel.velocity.Size(),0.f,1e-7f);
}

TEST(Romeo, MomentumCadenceAndReversal)
{
    Carry ref{};
    for (int i=0; i<6; ++i)
        ref.Step(1.f/60.f,1.f,.7f,-.2f);
    for (int i=0; i<6; ++i)
        ref.Step(1.f/60.f,1.f,0.f,0.f);
    for (int fps : {30,60,120,240})
    {
        Carry c{};
        const float dt = 1.f/static_cast<float>(fps);
        for (int i=0; i<fps/10; ++i)
            c.Step(dt,1.f,.7f,-.2f);
        for (int i=0; i<fps/10; ++i)
            c.Step(dt,1.f,0.f,0.f);
        CHECK((c.Shift()-ref.Shift()).Size() < .000001f);
        CHECK((c.Roll()-ref.Roll()).Size() < .000001f);
        for (int i=0; i<fps*3; ++i)
        {
            const float rate = (i/(fps/10))%2 ? 9.f : -9.f;
            c.Step(dt,1.3f,rate,rate);
            CHECK(c.Shift().Size() < .01401f);
            CHECK(c.Roll().Size() < .05201f);
        }
        for (int i=0; i<fps*2; ++i)
            c.Step(dt,1.3f,0.f,0.f);
        CHECK(c.Shift().Size() < .000001f);
    }
}

TEST(Romeo, PanCoastsInOrderAfterViewSlows)
{
    // Krotki syntetyczny obrot. Wyrazny szczyt predkosci, stop, bez nawrotu.
    constexpr float input[]{0.f,.30f,.56f,.90f,1.20f,1.33f,1.10f,.60f,.43f,.10f};
    constexpr float dt = 1.f/30.f;
    float filtered = 0.f;
    PanSettings p{};
    p.mass = .952f;
    PanMotion a{};
    int turn = 0, tilt = 0, push = 0;
    float y = 0.f, r = 0.f, z = 0.f;
    for (int i=0; i<45; ++i)
    {
        const float u = i < 10 ? input[i] : 0.f;
        filtered += (u-filtered)*(1.f-std::exp(-dt/.018f));
        a.Step(dt,filtered,0.f,p);
        if (a.heading > y) { turn=i; y=a.heading; }
        if (-a.roll > r) { tilt=i; r=-a.roll; }
        if (a.z > z) { push=i; z=a.z; }
        if (i==5 || i==8 || i==10 || i==13 || i==18)
            std::printf("ADS_PAN sample=%d rate=%.3f yaw_deg=%.3f roll_deg=%.3f depth_mm=%.3f\n",
                        i,u,57.29578f*a.heading,57.29578f*a.roll,1000.f*a.z);
        if (i==13)
        {
            CHECK(a.roll < -.008f);
            CHECK(a.z > .002f);
        }
    }
    std::printf("ADS_PEAK input=5 turn=%d tilt=%d depth=%d\n",turn,tilt,push);
    CHECK(5 < turn && turn < tilt && tilt < push);
    CHECK(std::fabs(a.heading) < 1e-5f);
    CHECK(std::fabs(a.roll) < 1e-5f);
    CHECK(std::fabs(a.z) < 1e-5f);
}

TEST(Romeo, PanHoldsBankAndDepthOnSteadyTurn)
{
    PanMotion a{}, b{};
    PanSettings p{};
    for (int j=0; j<120; ++j)
    {
        a.Step(1.f/120.f,1.f,0.f,p);
        b.Step(1.f/120.f,-1.f,0.f,p);
    }
    CHECK_NEAR(a.roll,-b.roll,1e-6f);
    CHECK_NEAR(a.heading,-b.heading,1e-6f);
    CHECK(a.roll < -.04f && a.heading > .01f);
    CHECK(a.z > 0.f && b.z < 0.f);
    CHECK_NEAR(a.z,-1.5f*b.z,1e-6f);
    const float prev = a.roll;
    a.Step(0.f,-1.f,0.f,p);
    CHECK_NEAR(a.roll,prev,1e-7f);
    a.Step(1.f/120.f,-1.f,0.f,p);
    CHECK(a.roll < 0.f);
    for (int j=0; j<45; ++j)
        a.Step(1.f/120.f,-1.f,0.f,p);
    CHECK(a.roll > 0.f);
}

TEST(Romeo, PanVerticalIsIndependentAndCadenceStable)
{
    PanSettings p{};
    PanMotion ref{};
    for (int n=0; n<60; ++n)
        ref.Step(1.f/120.f,0.f,1.f,p);
    for (int fps : {30,60,120,144})
    {
        PanMotion a{};
        for (int n=0; n<fps/2; ++n)
            a.Step(1.f/static_cast<float>(fps),0.f,1.f,p);
        CHECK_NEAR(a.elevation,ref.elevation,1e-6f);
        CHECK_NEAR(a.z,ref.z,.00005f);
        CHECK_NEAR(a.roll,0.f,1e-7f);
        CHECK_NEAR(a.heading,0.f,1e-7f);
        CHECK(a.elevation > .01f && a.z < 0.f);
    }
}

TEST(Romeo, PanLeadDoesNotReintroduceCarry)
{
    Drive d{};
    d.yawRate = -1.f;
    d.momentum = false;
    d.turnShare = PanLeadShare(0);
    const Rig old = follow(60,d,8);
    d.turnShare = PanLeadShare(1);
    const Rig fast = follow(60,d,8);
    d.turnShare = PanLeadShare(2);
    const Rig base = follow(60,d,8);
    CHECK(fast.angular.value.y > 0.f);
    CHECK_NEAR(fast.angular.value.y,.18f*old.angular.value.y,1e-6f);
    CHECK_NEAR(base.angular.value.Size(),0.f,1e-7f);
    CHECK_NEAR(fast.carry.Shift().Size(),0.f,1e-7f);
    CHECK_NEAR(fast.carry.Roll().Size(),0.f,1e-7f);
}

TEST(Romeo, ExitUsesOneSegmentIncludingReversal)
{
    for (int fps : {30,60,120,144})
    {
        for (float entered : {.11f,.29f,1.f})
        {
            Controller c;
            c.Step(true,entered,.35f,1.f);
            const Frame start = c.frame;
            float last = 1.f;
            for (int n=0; n<fps; ++n)
            {
                c.Step(false,1.f/static_cast<float>(fps),.35f,1.f);
                const Frame& f = c.frame;
                const float k = f.lateral/start.lateral;
                CHECK(k >= 0.f && k <= last+1e-6f);
                CHECK_NEAR(f.vertical,start.vertical*k,1e-6f);
                CHECK_NEAR(f.depth,start.depth*k,1e-6f);
                CHECK_NEAR(f.size,start.size*k,1e-6f);
                CHECK_NEAR(f.pose.y,start.pose.y*k,1e-6f);
                CHECK_NEAR(f.pose.pitch,start.pose.pitch*k,1e-6f);
                CHECK_NEAR(f.camera.pitch,start.camera.pitch*k,1e-6f);
                last = k;
            }
            CHECK_NEAR(last,0.f,1e-6f);
        }
    }
}

TEST(Romeo, MouseStartsBrakesAndSettlesWithoutSteadyOffset)
{
    for (int fps : {30,60,120,144})
    {
        Brake b{};
        const float dt = 1.f/static_cast<float>(fps);
        for (int n=0; n<fps; ++n)
        {
            b.Step(dt,3.5f,.8f,0.f);
            if (n==0)
            {
                CHECK(b.Shift().x > 0.f);
                CHECK(b.Turn().z < 0.f);
                CHECK(b.Blur() > 0.f);
            }
        }
        CHECK(b.Shift().Size() < .00001f);
        CHECK(b.Blur() < .001f);
        b.Step(dt,3.5f,0.f,0.f);
        CHECK(b.Shift().x < 0.f);
        CHECK(b.Turn().z > 0.f);
        CHECK(b.Blur() > 0.f);
        bool crossed = false;
        for (int j=0; j<fps; ++j)
        {
            b.Step(dt,3.5f,0.f,0.f);
            crossed |= b.Shift().x > .00001f;
        }
        CHECK(crossed);
        CHECK(b.Shift().Size() < .00001f);
    }
}

TEST(Romeo, BrakeVerticalPauseAndLimits)
{
    Brake b{};
    b.Step(.02f,3.5f,0.f,.75f);
    CHECK_NEAR(b.Shift().x,0.f,1e-7f);
    CHECK(b.Shift().y < 0.f);
    CHECK(b.Turn().x < 0.f);
    const Vec held = b.Shift();
    b.Step(0.f,3.5f,0.f,0.f);
    CHECK_NEAR((b.Shift()-held).Size(),0.f,1e-7f);
    for (int j=0; j<250; ++j)
    {
        b.Step(.033f,6.f,j%2 ? 80.f : -80.f,45.f);
        CHECK(b.Shift().Size() <= .00601f);
        CHECK(b.Turn().Size() <= .03501f);
        CHECK(b.Blur() <= 1.f);
    }
}

TEST(Romeo, IndependentRecoveryInSeconds)
{
    for (int fps : {30,60,120,144})
    {
        Defocus fast{}, slow{};
        const float dt = 1.f/static_cast<float>(fps);
        fast.Step(dt,.5f,1.f);
        slow.Step(dt,1.f,1.f);
        for (int n=0;n<fps/2;++n)
        {
            fast.Step(dt,.5f,0.f);
            slow.Step(dt,1.f,0.f);
        }
        CHECK_NEAR(fast.value,.1f,1e-5f);
        CHECK_NEAR(slow.value,.31622777f,1e-5f);
        slow.Step(0.f,1.f,0.f);
        CHECK_NEAR(slow.value,.31622777f,1e-5f);
    }
}

TEST(Romeo, ShotFocusSurvivesZeroKickAndRestartsInBurst)
{
    Controller c;
    c.Step(true,1.f,.35f,1.f);
    c.Pulse(1.f,0.f);
    c.Step(true,.016f,.35f,1.f,.5f);
    CHECK_NEAR(c.shot.value,1.f,1e-6f);
    CHECK_NEAR(c.reaction.y,0.f,1e-6f);
    c.Step(true,.5f,.35f,1.f,.5f);
    CHECK_NEAR(c.shot.value,.1f,1e-5f);
    // Slabszy odrzut tez przywraca pelna nastawiona nieostrosc.
    c.Pulse(.8f,0.f);
    c.Step(true,.016f,.35f,1.f,.5f);
    CHECK_NEAR(c.shot.value,1.f,1e-6f);
    c.Step(false,1.f,.35f,1.f,.5f);
    CHECK_NEAR(c.shot.value,0.f,1e-6f);
    CHECK_NEAR(c.pendingShot,0.f,1e-6f);
}

// Izolowany wklad myszy w pelnym ADS scope-axis b7e95abe.
// Niezaleznie od toru PiP odtwarzamy cele i kolejnosc krokow UpdateWeapon.
TEST(Romeo, ScopeAxisMouseParity)
{
    for (int fps : {30,60,120,144})
    for (float scale : {.45f,1.f,1.9f})
    {
        const float dt = 1.f/static_cast<float>(fps);
        PanMotion pan{};
        PanSettings cfg{};
        cfg.amplitude = scale;
        cfg.mass = 1.18f;
        cfg.roll = 1.12f;
        cfg.scale = 1.1f;
        const float amp = scale*cfg.mass, rollAmp = amp*cfg.roll;
        const float inv = 1.f/std::sqrt(cfg.mass);
        constexpr float rad = .01745329252f;
        float x[4]{}, v[4]{};
        const auto soft = [](float val, float bound) { return bound*std::tanh(val/bound); };
        for (int i=0; i<fps*2; ++i)
        {
            const float dx = i<fps/3 ? .6f : (i<fps/2 ? -8.f : 0.f);
            const float dy = i<fps/4 ? -.4f : (i<fps ? 2.8f : 0.f);
            const float target[] = {soft(dx*.036f*amp,5.6f*rad*amp),
                soft(dy*.030f*amp,4.2f*rad*amp),-soft(dx*.088f*rollAmp,11.5f*rad*rollAmp),
                pipdlssg::AdsPushZ(x[0],x[1],1.f,1.f)};
            const float omega[] = {16.5f,16.5f,10.8f,15.f};
            const float ratio[] = {.62f,.62f,.58f,.68f};
            for (int j=0;j<4;++j)
            {
                float a,b;
                pipdlssg::AnalyticDampedSpringStep(x[j],v[j],target[j],omega[j]*1.2f*inv,
                    ratio[j]*(.85f/.62f),dt,a,b);
                x[j] = a;
                v[j] = b;
            }
            pan.Step(dt,dx,dy,cfg);
            CHECK_NEAR(pan.heading,(std::clamp)(x[0]*.60f*cfg.scale,-5.2f*rad,5.2f*rad),1e-5f);
            CHECK_NEAR(pan.elevation,(std::clamp)(x[1]*.60f*cfg.scale,-4.8f*rad,4.8f*rad),1e-5f);
            CHECK_NEAR(pan.roll,(std::clamp)(x[2]*.88f*cfg.scale,-13.6f*rad,13.6f*rad),1e-5f);
            CHECK_NEAR(pan.z,(std::clamp)(x[3]*.76f*cfg.scale,-.028f,.024f),1e-5f);
        }
    }
}

TEST(Romeo, ScopeAxisPupilSurvivesAimAndFallsBackSafely)
{
    using namespace pipdlssg;
    Controller c;
    CHECK(!UsePupilGeometry(true,0.f,true));
    for (int i=0; i<90; ++i)
        c.Step(true,1.f/60.f,.35f,1.f);
    const auto route = [&]() { return AdsPupilRoute(true,c.frame.size,c.frame.visible,c.coverage); };
    CHECK_NEAR(route(),2.f,1e-6f);
    CHECK(UsePupilGeometry(true,route(),true));
    CHECK(!UsePupilGeometry(true,route(),false));
    CHECK(!UsePupilGeometry(true,AdsPupilRoute(false,1.f,1.f,0.f),true));
    CHECK(UsePupilGeometry(false,0.f,false));
    CHECK_NEAR(AdsPupilRoute(true,.98f,1.f,0.f),1.5f,1e-5f);
    CHECK_NEAR(AdsPupilRoute(true,1.f,0.f,0.f),1.f,1e-6f);
    c.Pulse(1.f);
    c.Step(true,.045f,.35f,1.f);
    CHECK_NEAR(route(),1.f,1e-6f);
    for (int i=0; i<30; ++i)
        c.Step(true,1.f/60.f,.35f,1.f);
    CHECK_NEAR(route(),2.f,1e-6f);
    c.Step(false,.05f,.35f,1.f);
    CHECK(route()<2.f);
    for (int i=0; i<90; ++i)
        c.Step(false,1.f/60.f,.35f,1.f);
    CHECK(!UsePupilGeometry(true,route(),true));
}

TEST(Romeo, ScopeAxisCrescentAndOppositeGradient)
{
    using namespace pipdlssg;
    for (float sign : {-1.f,1.f})
    {
        const auto axis = ResolvePupilAxis(.08f*sign,-.020f*sign,.08f,.15f,15.f,1.f);
        CHECK_NEAR(axis.eye,sign,1e-6f);
        CHECK_NEAR(axis.farEnd,.45f*sign,1e-6f);
        auto visible = [&](float x) {
            return PupilVisibility(x*sign,0.f,axis.eye,0.f,0.f,2.5f,axis.farEnd,0.f,.08f,.30f);
        };
        CHECK_NEAR(visible(0.f),1.f,1e-6f);
        CHECK_NEAR(visible(-.65f),0.f,1e-6f);
        CHECK_NEAR(visible(.65f),.5f,1e-5f);
        const auto half = ResolvePupilAxis(.08f*sign,-.020f*sign,.08f,.15f,15.f,.5f);
        CHECK_NEAR(half.eye,.5f*axis.eye,1e-6f);
        CHECK_NEAR(half.farEnd,.5f*axis.farEnd,1e-6f);
    }
}

TEST(Romeo, ScopeAxisPupilTracksPanAfterMouseStops)
{
    using namespace pipdlssg;
    for (int rate : {30,60,120})
    {
        PanMotion pan;
        PanSettings cfg;
        // Izolowany obrot bez przesuniecia oka. Na wprost widac cale szklo.
        const auto coverage = [&]() {
            const auto p = ResolvePupilAxis(0.f,pan.heading,.08f,.15f,15.f,1.f);
            return PupilCoverage(p.eye,0.f,0.f,2.5f,p.farEnd,0.f,.08f,.30f,64);
        };
        CHECK_NEAR(coverage(),0.f,1e-6f);
        for (int i=0; i<rate/5; ++i)
            pan.Step(1.f/rate,2.f,0.f,cfg);
        CHECK(coverage()>.1f);
        pan.Step(1.f/rate,0.f,0.f,cfg);
        CHECK(coverage()>.1f);
        for (int i=0; i<rate; ++i)
            pan.Step(1.f/rate,0.f,0.f,cfg);
        CHECK_NEAR(coverage(),0.f,1e-5f);
    }
}

// Przekroj pionowy okularu SIG550. Translacja Y sama wystarczala do
// odtworzenia mrugniecia #391 przy nieruchomej myszy.
namespace
{
struct PupilTranslation
{
    float y{}, z{};
    void mulA_43(const PupilTranslation& g) { y += g.y; z += g.z; }
};
}

TEST(Romeo, EntryGestureDoesNotCloseOpenPupil)
{
    using namespace pipdlssg;
    for (int rate : {30,60,120,144})
    {
        Controller c;
        bool reproduced = false;
        for (int step=0; step<rate; ++step)
        {
            c.Step(true,1.f/rate,.35f,1.f);
            const auto& f = c.frame;
            if (AdsPupilRoute(true,f.size,f.visible,c.coverage) <= 1.f)
                continue;
            const PupilTranslation gesture{f.pose.y,f.pose.z};
            PupilTranslation visible{}, rest{};
            c.ApplyHudGesture(visible,gesture,&rest,true);
            CHECK_NEAR(visible.y,f.pose.y,1e-7f);
            CHECK_NEAR(visible.z,f.pose.z,1e-7f);
            const float radius = .013456f;
            const auto pupil = ResolvePupilAxis((visible.y-rest.y)/radius,0.f,.08f,.15f,15.f,1.f);
            const float axial = (visible.z-rest.z)/(.175f*.25f);
            CHECK_NEAR(PupilVisibility(0.f,0.f,0.f,pupil.eye,axial,2.5f,0.f,pupil.farEnd,.08f,.30f),1.f,1e-6f);
            CHECK_NEAR(pupil.eye,0.f,1e-6f);
            CHECK_NEAR(axial,0.f,1e-6f);
            // Kontrola ujemna: nieruchomy wzorzec z #391 przekraczal prog zamkniecia.
            if (std::fabs(visible.y)/(radius*.08f)>2.5f)
                reproduced = true;
        }
        CHECK(reproduced);
    }
}

TEST(Romeo, EntryReferenceDoesNotCancelMouseOrAlterLegacyPose)
{
    Controller c;
    for (int i=0; i<37; ++i)
        c.Step(true,1.f/60.f,.35f,1.f);
    for (bool enter : {true,false,true})
    {
        c.Step(enter,1.f/120.f,.35f,1.f);
        const PupilTranslation gesture{c.frame.pose.y,c.frame.pose.z};
        PupilTranslation shown{}, ref{}, legacy{}, fixed{};
        c.ApplyHudGesture(shown,gesture,&ref,true);
        c.ApplyHudGesture(legacy,gesture,&fixed,false);
        CHECK_NEAR(shown.y,legacy.y,1e-7f);
        CHECK_NEAR(fixed.y,0.f,1e-7f);
        CHECK_NEAR(shown.y,ref.y,1e-7f);
        shown.y += .001f;
        CHECK_NEAR(shown.y-ref.y,.001f,1e-7f);
    }
}

TEST(Romeo, TriggerCanReproduce395WithoutRoll)
{
    for (int rate : {30,60,120,144})
    {
        PanSettings base{}, trigger{};
        trigger.triggerPivot = true;
        trigger.turnStiffness = 1.f;
        trigger.rollStiffness = 0.f;
        PanMotion old{}, now{};
        bool horizontal = false, vertical = false, coast = false;
        for (int i=0; i<rate; ++i)
        {
            const float dx = i < rate/4 ? 1.8f : (i < rate/2 ? -1.5f : 0.f);
            const float dy = i < rate/3 ? -.95f : (i < rate/2 ? 1.1f : 0.f);
            old.Step(1.f/rate,dx,dy,base);
            now.Step(1.f/rate,dx,dy,trigger);
            CHECK_NEAR(now.heading,old.heading,1e-7f);
            CHECK_NEAR(now.elevation,old.elevation,1e-7f);
            CHECK_NEAR(now.roll,0.f,1e-7f);
            CHECK_NEAR(now.z,0.f,1e-7f);
            horizontal |= std::fabs(now.heading)>.001f;
            vertical |= std::fabs(now.elevation)>.001f;
            coast |= i==rate/2 && std::fabs(now.heading)>.001f;
        }
        CHECK(horizontal && vertical && coast);
    }
}

TEST(Romeo, TriggerToggleClearsBankAndDepth)
{
    PanSettings p{};
    PanMotion a{};
    for (int i=0;i<20;++i)
        a.Step(1.f/60.f,1.8f,0.f,p);
    CHECK(std::fabs(a.roll)>1e-4f);
    CHECK(std::fabs(a.z)>1e-5f);
    const float heading = a.heading;
    p.triggerPivot = true;
    p.rollStiffness = 0.f;
    a.Step(0.f,0.f,0.f,p);
    CHECK(a.triggerPivot);
    CHECK_NEAR(a.heading,heading,1e-7f);
    CHECK_NEAR(a.roll,0.f,1e-7f);
    CHECK_NEAR(a.z,0.f,1e-7f);
    CHECK_NEAR(a.bank.v,0.f,1e-7f);
    CHECK_NEAR(a.depth.v,0.f,1e-7f);
    p.triggerPivot = false;
    a.Step(1.f/60.f,1.8f,0.f,p);
    CHECK(!a.triggerPivot);
    CHECK(std::fabs(a.roll)>1e-5f);
}

TEST(Romeo, TriggerStaysFixedThroughoutCombinedTurn)
{
    struct Point
    {
        float x{},y{},z{};
        Point& set(const Point& p) { *this=p; return *this; }
        void sub(const Point& p) { x-=p.x; y-=p.y; z-=p.z; }
    };
    struct Turn
    {
        Point c{};
        float yaw{}, pitch{};
        void transform_dir(Point& dst, const Point& p) const
        {
            const float z = p.y*std::sin(pitch)+p.z*std::cos(pitch);
            dst = {p.x*std::cos(yaw)+z*std::sin(yaw),p.y*std::cos(pitch)-p.z*std::sin(pitch),
                   z*std::cos(yaw)-p.x*std::sin(yaw)};
        }
    };
    for (float yaw : {-.08f,0.f,.08f})
        for (float pitch : {-.06f,0.f,.06f})
        {
            Turn m{{},yaw,pitch};
            Point pivot{.035f,-.09f,.18f}, r{};
            AnchorPan(m,pivot);
            m.transform_dir(r,pivot);
            CHECK_NEAR(r.x+m.c.x,pivot.x,1e-7f);
            CHECK_NEAR(r.y+m.c.y,pivot.y,1e-7f);
            CHECK_NEAR(r.z+m.c.z,pivot.z,1e-7f);
        }
}

TEST(Romeo, MotionFocusContinuousMicroCorrectionsAndWalk)
{
    for (int rate : {30,60,120,144})
    {
        Defocus focus{};
        const float dt = 1.f/rate;
        AimInput tiny{};
        tiny.Record(.00001f,0.f);
        tiny.Record(-.00001f,0.f);
        CHECK(tiny.horizontal && !tiny.vertical);
        for (int i=0; i<rate; ++i)
        {
            focus.Step(dt,.5f,tiny.FocusImpulse(false));
            CHECK_NEAR(focus.value,1.f,1e-6f);
        }
        AimInput still{};
        still.Record(0.f,0.f);
        for (int i=0; i<rate/2; ++i)
            focus.Step(dt,.5f,still.FocusImpulse(false));
        CHECK_NEAR(focus.value,.1f,1e-5f);
        focus.Step(dt,.5f,still.FocusImpulse(true));
        CHECK_NEAR(focus.value,1.f,1e-6f);
        AimInput vertical{};
        vertical.Record(0.f,-.00001f);
        CHECK(vertical.vertical && !vertical.horizontal);
        CHECK_NEAR(vertical.FocusImpulse(false),1.f,1e-6f);
    }
}

TEST(Romeo, FocusControlsStayIndependentInBurst)
{
    Controller c;
    Defocus move{};
    c.Step(true,1.f,.35f,1.f);
    move.Step(.01f,.1f,1.f);
    c.Pulse(.6f,0.f);
    c.Step(true,.01f,.35f,1.f,.4f);
    for (int i=0; i<10; ++i)
    {
        move.Step(.01f,.1f,0.f);
        c.Step(true,.01f,.35f,1.f,.4f);
    }
    CHECK_NEAR(move.value,.1f,1e-5f);
    CHECK_NEAR(c.shot.value,.5623413f,1e-5f);
    c.Pulse(.6f,0.f);
    c.Step(true,.01f,.35f,1.f,.4f);
    CHECK_NEAR(c.shot.value,1.f,1e-6f);
    CHECK_NEAR(c.reaction.y,0.f,1e-6f);
    CHECK_NEAR(move.value,.1f,1e-5f);
}

TEST(Romeo, TriggerReturnOneSmallRebound)
{
    for (int rate : {30,60,120,144})
    {
        const float dt = 1.f/rate;
        PanMotion a{}, old{};
        PanSettings p{}, before{};
        p.triggerPivot = before.triggerPivot = true;
        p.mouseX = true;
        for (int i=0; i<rate; ++i)
        {
            a.Step(dt,1.f,0.f,p);
            old.Step(dt,1.f,0.f,before);
            CHECK_NEAR(a.heading,old.heading,1e-7f);
        }
        const float start = a.heading;
        CHECK(start>0.f);
        p.mouseX = false;
        float first = 0.f, second = 0.f;
        int cross = 0, oldCross = 0;
        for (int i=1; i<=rate; ++i)
        {
            a.Step(dt,0.f,0.f,p);
            old.Step(dt,0.f,0.f,before);
            if (!cross && a.heading<0.f) cross = i;
            if (!oldCross && old.heading<0.f) oldCross = i;
            if (cross)
            {
                first = (std::max)(first,-a.heading/start);
                second = (std::max)(second,a.heading/start);
            }
            // Odbicie dwoch osi spustu nie moze dokladac uderzenia do przechylu.
            CHECK_NEAR(a.roll,old.roll,1e-7f);
            CHECK_NEAR(a.z,0.f,1e-7f);
        }
        CHECK(cross>0 && oldCross>cross);
        CHECK(first>.10f && first<.121f);
        CHECK(second>.010f && second<.015f);
        CHECK_NEAR(a.heading,0.f,1e-6f);
    }
}

TEST(Romeo, TriggerReturnSpeedDampingAndResume)
{
    PanMotion slow{}, fast{}, quiet{}, legacy{}, control{};
    PanSettings p{};
    p.triggerPivot = true;
    p.mouseY = true;
    for (int i=0;i<120;++i)
        slow.Step(1.f/120.f,0.f,1.f,p);
    fast = quiet = legacy = control = slow;
    p.mouseY = false;
    int a = 0, b = 0;
    for (int i=1;i<=120;++i)
    {
        p.returnSpeed = .8f;
        p.rebound = .12f;
        slow.Step(1.f/120.f,0.f,0.f,p);
        p.returnSpeed = 1.6f;
        fast.Step(1.f/120.f,0.f,0.f,p);
        if (!a && slow.elevation<0.f) a = i;
        if (!b && fast.elevation<0.f) b = i;
        p.rebound = 0.f;
        quiet.Step(1.f/120.f,0.f,0.f,p);
        CHECK(quiet.elevation>=-1e-7f);
        p.returnSpeed = 0.f;
        legacy.Step(1.f/120.f,0.f,0.f,p);
        p.mouseY = true;
        control.Step(1.f/120.f,0.f,0.f,p);
        p.mouseY = false;
        CHECK_NEAR(legacy.elevation,control.elevation,1e-7f);
    }
    CHECK(b>0 && b<a);
    p.returnSpeed = 1.35f;
    p.mouseY = true;
    slow.Step(1.f/120.f,0.f,-1.f,p);
    CHECK(slow.elevation<0.f);
}

TEST(Romeo, DisableSpringsDropsMotionWithoutAStoredKick)
{
    for (bool trigger : {false,true})
    {
        PanSettings cfg{};
        cfg.triggerPivot = trigger;
        cfg.mouseX = cfg.mouseY = true;
        PanMotion pan{};
        for (int i=0; i<10; ++i)
            pan.Step(1.f/60.f,1.f,-.6f,cfg);
        CHECK(pan.heading>0.f && pan.elevation<0.f);
        pan.SetEnabled(false);
        for (int i=0; i<20; ++i)
        {
            pan.Step(1.f/60.f,2.f,-2.f,cfg);
            CHECK(!pan.enabled);
            CHECK_NEAR(pan.heading,0.f,1e-7f);
            CHECK_NEAR(pan.elevation,0.f,1e-7f);
            CHECK_NEAR(pan.roll,0.f,1e-7f);
            CHECK_NEAR(pan.z,0.f,1e-7f);
            CHECK_NEAR(pan.yaw.v,0.f,1e-7f);
            CHECK_NEAR(pan.pitch.v,0.f,1e-7f);
        }
        cfg.mouseX = cfg.mouseY = false;
        pan.SetEnabled(true);
        pan.Step(1.f/60.f,0.f,0.f,cfg);
        CHECK(!pan.yaw.armed && !pan.pitch.armed);
        CHECK_NEAR(pan.heading,0.f,1e-7f);
        CHECK_NEAR(pan.elevation,0.f,1e-7f);
        pan.Step(1.f/60.f,1.f,-.6f,cfg);
        CHECK(pan.heading>0.f && pan.elevation<0.f);
    }
}

namespace
{
float FocusSample(AimFocusGate& gate, float dt, float x, float y, float threshold = .5f)
{
    const float rad = .01745329252f;
    AimInput input{};
    input.Record(x*rad,y*rad);
    return gate.Step(dt,x*rad,y*rad,input,false,threshold);
}
}

TEST(Romeo, ThresholdRejectsJitterAtDifferentFrameRates)
{
    for (int rate : {30,60,120,144,240})
    {
        const float dt = 1.f/rate;
        AimFocusGate jitter{}, slow{}, turn{};
        int first = -1;
        for (int i=0; i<rate; ++i)
        {
            CHECK_NEAR(FocusSample(jitter,dt,i%2 ? -.04f : .04f,0.f),0.f,1e-6f);
            CHECK_NEAR(FocusSample(slow,dt,4.f*dt,0.f),0.f,1e-6f);
            if (FocusSample(turn,dt,4.f*dt,-4.f*dt)>0.f && first<0)
                first = i;
        }
        CHECK(first>=0 && first*dt<.1f);
        CHECK_NEAR(slow.degrees,.4f,1e-5f);
        CHECK_NEAR(turn.degrees,std::sqrt(.32f),1e-5f);
    }
}

TEST(Romeo, ThresholdHysteresisAndStopBeforeTinyCorrection)
{
    AimFocusGate g{};
    for (int i=0;i<6;++i)
        FocusSample(g,.02f,.11f,0.f);
    CHECK(g.open);
    for (int i=0;i<10;++i)
        CHECK_NEAR(FocusSample(g,.02f,.08f,0.f),1.f,1e-6f);
    for (int i=0;i<6;++i)
        FocusSample(g,.02f,.04f,0.f);
    CHECK(!g.open);
    CHECK_NEAR(FocusSample(g,.017f,1.f,0.f),1.f,1e-6f);
    CHECK_NEAR(FocusSample(g,.017f,0.f,0.f),0.f,1e-6f);
    CHECK_NEAR(FocusSample(g,.017f,0.f,-.008f),0.f,1e-6f);
    CHECK_NEAR(g.degrees,.008f,1e-5f);
    CHECK_NEAR(FocusSample(g,.017f,0.f,-.008f,0.f),1.f,1e-6f);
    CHECK_NEAR(FocusSample(g,.017f,0.f,0.f,0.f),0.f,1e-6f);
    CHECK_NEAR(FocusSample(g,.017f,.8f,0.f,1.f),0.f,1e-6f);
    CHECK_NEAR(FocusSample(g,.017f,.4f,0.f,1.f),1.f,1e-6f);
    CHECK_NEAR(FocusSample(g,.017f,.1f,0.f,.5f),0.f,1e-6f);
}

TEST(Romeo, FocusGateIndependentOfSpringsWalkAndShot)
{
    AimFocusGate gate{};
    AimInput reversed{};
    reversed.Record(.004f,0.f);
    reversed.Record(-.004f,0.f);
    CHECK_NEAR(gate.Step(.016f,0.f,0.f,reversed,false,0.f),1.f,1e-6f);
    CHECK_NEAR(gate.Step(.016f,0.f,0.f,reversed,false,.5f),0.f,1e-6f);
    CHECK_NEAR(gate.Step(.016f,0.f,0.f,{},true,5.f),1.f,1e-6f);
    PanMotion pan{};
    pan.SetEnabled(false);
    CHECK_NEAR(FocusSample(gate,.008f,.75f,0.f),1.f,1e-6f);
    CHECK_NEAR(FocusSample(gate,.008f,0.f,0.f),1.f,1e-6f);
    CHECK_NEAR(FocusSample(gate,.008f,0.f,0.f),0.f,1e-6f);
    CHECK(!pan.enabled);
    Controller c;
    c.Step(true,1.f,.35f,1.f);
    c.Pulse(.6f,0.f);
    c.Step(true,.016f,.35f,1.f);
    CHECK_NEAR(FocusSample(gate,.016f,0.f,0.f,5.f),0.f,1e-6f);
    CHECK_NEAR(c.shot.value,1.f,1e-6f);
}

TEST(Romeo, TriggerRollMatches392AtUnitStiffness)
{
    for (int rate : {30,60,120,144})
    {
        PanSettings base{}, p{};
        p.triggerPivot = true;
        p.rollStiffness = 1.f;
        PanMotion old{}, now{};
        for (int i=0; i<rate; ++i)
        {
            const float dx = i<rate/4 ? 1.7f : (i<rate/2 ? -2.1f : 0.f);
            p.mouseX = dx!=0.f;
            p.mouseY = i<rate/3;
            old.Step(1.f/rate,dx,0.f,base);
            now.Step(1.f/rate,dx,p.mouseY ? 1.f : 0.f,p);
            CHECK_NEAR(now.roll,old.roll,1e-7f);
            CHECK_NEAR(now.bank.v,old.bank.v,1e-7f);
            CHECK_NEAR(now.z,0.f,1e-7f);
            if (i==rate/6) CHECK(now.roll<0.f);
            if (i==rate/2) CHECK(now.roll>0.f);
        }
    }
}

TEST(Romeo, FirmerTriggerAndBoreKeepSteadyAngles)
{
    PanSettings p{}, ref{};
    p.triggerPivot = ref.triggerPivot = true;
    p.mouseX = p.mouseY = ref.mouseX = ref.mouseY = true;
    ref.turnStiffness = ref.rollStiffness = 1.f;
    PanMotion a{}, b{};
    for (int i=0; i<180; ++i)
    {
        a.Step(1.f/120.f,1.f,.7f,p);
        b.Step(1.f/120.f,1.f,.7f,ref);
        if (i==6)
        {
            CHECK(a.heading>b.heading && a.elevation>b.elevation);
            CHECK(a.roll<b.roll && b.roll<0.f);
            CHECK(std::fabs(a.roll/b.roll)>a.heading/b.heading);
        }
    }
    CHECK_NEAR(a.heading,b.heading,1e-6f);
    CHECK_NEAR(a.elevation,b.elevation,1e-6f);
    CHECK_NEAR(a.roll,b.roll,1e-6f);
    p.mouseX = p.mouseY = ref.mouseX = ref.mouseY = false;
    for (int i=0; i<6; ++i)
    {
        a.Step(1.f/120.f,0.f,0.f,p);
        b.Step(1.f/120.f,0.f,0.f,ref);
    }
    CHECK(std::fabs(a.roll)<std::fabs(b.roll));
    CHECK(std::fabs(a.heading)<std::fabs(b.heading));
    CHECK(std::fabs(a.elevation)<std::fabs(b.elevation));
}

TEST(Romeo, RollSwitchDoesNotDisturbTriggerTurn)
{
    PanMotion a{}, b{};
    PanSettings p{}, ref{};
    p.triggerPivot = ref.triggerPivot = true;
    p.mouseX = ref.mouseX = true;
    for (int i=0; i<60; ++i)
    {
        if (i==20) p.rollStiffness = 0.f;
        if (i==40) p.rollStiffness = 1.4f;
        a.Step(1.f/60.f,.9f,.4f,p);
        b.Step(1.f/60.f,.9f,.4f,ref);
        CHECK_NEAR(a.heading,b.heading,1e-7f);
        CHECK_NEAR(a.elevation,b.elevation,1e-7f);
        CHECK_NEAR(a.z,0.f,1e-7f);
        if (i>=20 && i<40)
        {
            CHECK_NEAR(a.roll,0.f,1e-7f);
            CHECK_NEAR(a.bank.v,0.f,1e-7f);
        }
        else CHECK(a.roll<0.f);
    }
    a.SetEnabled(false);
    CHECK_NEAR(a.roll,0.f,1e-7f);
    a.SetEnabled(true);
    a.Step(.016f,0.f,1.f,p);
    CHECK_NEAR(a.roll,0.f,1e-7f);
    CHECK(a.elevation>0.f);
}

TEST(Romeo, LocalBoreRollFixesBarrelLineBeforeTurn)
{
    struct Point
    {
        float x{},y{},z{};
        Point& set(const Point& p) { *this=p; return *this; }
        void sub(const Point& p) { x-=p.x; y-=p.y; z-=p.z; }
    };
    struct Matrix
    {
        Point c{};
        float cosine{1.f}, sine{};
        void rotateZ(float angle) { cosine=std::cos(angle); sine=std::sin(angle); }
        void transform_dir(Point& dst, const Point& p) const
        {
            dst = {cosine*p.x-sine*p.y,sine*p.x+cosine*p.y,p.z};
        }
        // Poczatkowa macierz to translacja. Zlozenie obraca lokalnie.
        void mulB_43(const Matrix& b)
        {
            cosine=b.cosine; sine=b.sine;
            c.x+=b.c.x; c.y+=b.c.y; c.z+=b.c.z;
        }
    };
    const Point bore{-.045f,-.037f,.32f};
    for (float angle : {-.16f,0.f,.16f})
    {
        Matrix m;
        m.c={.03f,-.02f,0.f};
        ApplyBoreRoll(m,bore,angle);
        for (float z : {-.10f,.32f,.74f})
        {
            Point r;
            m.transform_dir(r,Point{bore.x,bore.y,z});
            CHECK_NEAR(r.x+m.c.x,bore.x+.03f,1e-6f);
            CHECK_NEAR(r.y+m.c.y,bore.y-.02f,1e-6f);
            CHECK_NEAR(r.z+m.c.z,z,1e-6f);
        }
        CHECK_NEAR(m.sine,std::sin(angle),1e-6f);
    }
}

TEST(Romeo, BlackoutControlsTurnOnlyIncludingReturn)
{
    using namespace pipdlssg;
    const auto covered = [](float angle, float gain) {
        const auto p = MountedPupilAxis(angle,-.2f*angle,angle,-.2f*angle,gain,0.f,.08f,.15f,15.f);
        return PupilCoverage(p.eye,0.f,0.f,2.5f,p.farEnd,0.f,.08f,.30f,96);
    };
    for (float sign : {-1.f,1.f})
    {
        CHECK_NEAR(covered(.16f*sign,0.f),0.f,1e-6f);
        CHECK(covered(.16f*sign,.10f) < .10f);
        CHECK(covered(.16f*sign,1.f) > .6f);
        CHECK(covered(.006f*sign,12.f) > covered(.006f*sign,1.f)+.1f);
        CHECK(covered(.008f*sign,32.f) > .99f);
    }
    for (float gain : {0.f,.1f,1.f,12.f,32.f})
    {
        const auto a = MountedPupilAxis(.04f,.01f,0.f,0.f,gain,-.2f,.08f,.15f,15.f);
        CHECK_NEAR(a.eye,.30f,1e-6f);
        CHECK_NEAR(a.farEnd,-.105f,1e-6f);
        CHECK_NEAR(covered(0.f,gain),0.f,1e-6f);
    }
    const auto mixed = MountedPupilAxis(.05f,.015f,.01f,.005f,0.f,-.2f,.08f,.15f,15.f);
    CHECK_NEAR(mixed.eye,.30f,1e-6f);
    CHECK_NEAR(mixed.farEnd,-.105f,1e-6f);
}

TEST(Romeo, WalkProjectionFollowsGlassAndLeavesEyeBehind)
{
    struct V
    {
        float x,y,z;
        float dotproduct(const V& b) const { return x*b.x+y*b.y+z*b.z; }
    };
    const auto project = [](V p, V reference, float gain, bool axis) {
        return pipdlssg::ProjectWalkOptics(p,reference,V{0,0,-1},V{1,0,0},V{0,-1,0},1.f/.013456f,1.5f,.08f,gain,axis);
    };
    const V ref{.001f,.002f,.175f};
    const auto z = project({.002f,.004f,.350f},ref,1.f,false);
    CHECK_NEAR(z.imageX,0.f,1e-6f);
    CHECK_NEAR(z.eyeY,0.f,1e-6f);
    for (float step : {-.003f,-.00015f,.00015f,.003f})
    {
        const V p{ref.x+step,ref.y-2.f*step,ref.z};
        const auto w = project(p,ref,1.f,false);
        CHECK(w.imageX*step > 0.f && w.eyeX*step < 0.f);
        CHECK_NEAR(w.imageY,2.f*w.imageX,1e-6f);
        CHECK_NEAR(w.eyeY,2.f*w.eyeX,1e-5f);
        const auto axis = project(p,ref,1.f,true);
        CHECK_NEAR(axis.imageX,0.f,1e-6f);
        CHECK_NEAR(axis.eyeY,w.eyeY,1e-6f);
        const auto off = project(p,ref,0.f,false);
        CHECK_NEAR(off.imageY,0.f,1e-6f);
        CHECK_NEAR(off.eyeX,0.f,1e-6f);
    }
    const auto large = project({.08f,.08f,.17f},ref,2.f,false);
    CHECK(std::hypot(large.eyeX,large.eyeY) <= 1.1f);
    CHECK(std::hypot(large.imageX,large.imageY) <= .25f);
}

TEST(Romeo, WalkOpticsStopsWithLayerWithoutIdleOrDuplicateStride)
{
    for (int fps : {30,60,120})
    {
        Layers l{};
        for (int i=0; i<fps/2; ++i)
            l.Step(1.f/fps,true,false);
        CHECK(l.travel.Size() > .001f);
        CHECK((l.rotation-l.idleRotation).Size() > .001f);
        for (int i=0; i<fps/2; ++i)
            l.Step(1.f/fps,false,false);
        CHECK_NEAR(l.travel.Size(),0.f,1e-7f);
        CHECK_NEAR((l.rotation-l.idleRotation).Size(),0.f,1e-7f);
        CHECK(l.idleRotation.Size() > 0.f);
        l.Step(1.f/fps,true,true);
        CHECK_NEAR(l.travel.Size(),0.f,1e-7f);
        CHECK_NEAR((l.rotation-l.idleRotation).Size(),0.f,1e-7f);
    }
}
