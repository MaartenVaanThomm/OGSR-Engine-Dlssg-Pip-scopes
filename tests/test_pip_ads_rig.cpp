#include "mini_test.h"
#include "../ogsr_engine/Include/pip_ads_rig.h"
#include "../ogsr_engine/Include/pip_ads_pupil.h"

namespace
{
pipads::Pose SampleStop(int fps, bool reference)
{
    pipads::Rig rig{};
    pipads::Input in{};
    in.horizontal = 1.65f;
    in.vertical = -.8f;
    in.reference = reference;
    const float dt = 1.f/float(fps);
    pipads::Pose p{};
    for (int i=0;i<fps/2;++i) p = rig.Update(in,dt);
    CHECK(p.eyeX < 0.f && p.eyeY < 0.f && p.eyeYaw < 0.f);
    CHECK(p.yaw > 0.f && p.pitch < 0.f && p.roll < 0.f);
    CHECK(p.x < 0.f && p.y < 0.f && p.z > 0.f);
    in.horizontal = in.vertical = 0.f;
    const auto stopped = rig.Update(in,dt);
    CHECK(stopped.roll < 0.f && stopped.x < 0.f && stopped.z > 0.f);
    CHECK(rig.lateral.v > 0.f && rig.bank.v > 0.f);
    CHECK(stopped.eyeYaw > p.eyeYaw);
    for (int i=1;i<fps/10;++i) p = rig.Update(in,dt);
    if (fps%10 != 0) p = rig.Update(in,.1f-float(fps/10)*dt);
    const auto after = p;
    bool rebound = false;
    for (int i=0;i<fps*2;++i)
    {
        p = rig.Update(in,dt);
        if (p.roll > .0001f) rebound = true;
    }
    CHECK(rebound == reference);
    CHECK_NEAR(p.roll,0.f,.00001f);
    CHECK_NEAR(p.z,0.f,.00001f);
    CHECK_NEAR(p.eyeYaw,0.f,.00001f);
    return after;
}
}
TEST(PipAds, StopAndRebound)
{
    for (int fps : {30,60,90,120,144,240})
    {
        const auto r = SampleStop(fps,true);
        const auto c = SampleStop(fps,false);
        CHECK(std::isfinite(r.roll) && std::isfinite(c.roll));
        std::printf("[PipAds] fps=%d 100ms after stop (whole frames %d), roll=%.6f depth=%.6f classic=%.6f\n",
            fps,fps/10,r.roll,r.z,c.roll);
        {
            const auto ideal = SampleStop(240,true);
            CHECK_NEAR(r.roll,ideal.roll,.0002f);
            CHECK_NEAR(r.z,ideal.z,.0002f);
        }
    }
}

TEST(PipAds, FlickReverseAndMass)
{
    pipads::Rig heavy{}, light{};
    pipads::Input input{};
    input.horizontal = 2.4f;
    input.kg = 5.f;
    const auto initial = heavy.Update(input,.05f);
    input.kg = 2.f;
    light.Update(input,.05f);
    CHECK(light.lead.x > 0.f);
    CHECK(std::abs(heavy.bank.v) > 0.f);
    CHECK(std::abs(heavy.lead.x-light.lead.x) > .00001f);
    input.kg = 5.f;
    input.horizontal = 0.f;
    const auto tail = heavy.Update(input,.015f);
    CHECK(tail.roll < initial.roll);
    CHECK(tail.z > initial.z);
    input.horizontal = -2.4f;
    const auto turn = heavy.Update(input,.005f);
    CHECK(turn.roll < 0.f);
    CHECK(heavy.Update(input,.1f).yaw < 0.f);
    pipads::Rig rest{};
    input.horizontal = .001f;
    CHECK(std::abs(rest.Update(input,.1f).x) < .00001f);
}

TEST(PipAds, ShotAndWalkAreIndependent)
{
    pipads::Rig rig{};
    pipads::Input in{};
    in.impulse = 1.f;
    const auto a = rig.Update(in,.03f);
    CHECK(a.z < 0.f && a.pitch < 0.f);
    CHECK_EQ(a.eyeX,0.f);
    const auto b = rig.Update(in,.03f);
    CHECK(b.z < a.z);
    in = {};
    for (int i=0;i<240;++i) rig.Update(in,.01f);
    CHECK_NEAR(rig.kick.x,0.f,.00001f);
    in.forward = 2.f;
    in.accelZ = -5.f;
    const auto moving = rig.Update(in,.08f);
    CHECK(moving.z > 0.f);
    CHECK_EQ(moving.eyeYaw,0.f);
    for (int i=0;i<4;++i) rig.Update(in,.08f);
    CHECK(rig.step.x < 0.f);
}

TEST(PipAds, ArmReachAndProjection)
{
    for (float distance : {.01f,.4f,.72f})
    {
        const auto r = pipads::SolveReach(.30f,.26f,distance);
        CHECK_NEAR(std::hypot(r.along,r.height),.30f,.00001f);
        CHECK_NEAR(std::hypot(r.distance-r.along,r.height),.26f,.00001f);
    }
    CHECK_EQ(pipads::SolveReach(0.f,.2f,.25f).distance,0.f);
    const auto mainRay = pipads::Project(.01f,-.02f,1.f,.8f,1.5f);
    const auto zoomRay = pipads::Project(.01f,-.02f,1.f,3.2f,6.f);
    CHECK_NEAR(zoomRay.x,mainRay.x*4.f,.000001f);
    CHECK_NEAR(zoomRay.y,mainRay.y*4.f,.000001f);
    CHECK_EQ(pipads::Ease(0.f),0.f);
    CHECK_EQ(pipads::Ease(1.f),1.f);
}

TEST(PipAds, MountTimingAndReversal)
{
    for (int fps : {30,60,90,120,144,240})
    {
        const float dt = 1.f/float(fps);
        float rate = 0.f, t = 0.f;
        int up = 0, down = 0;
        while (t < 1.f && up < fps)
        {
            const float old = t;
            t = pipads::StepMount(t,rate,true,.25f*1.35f,dt);
            CHECK(pipads::MountPose(t) >= pipads::MountPose(old));
            ++up;
        }
        CHECK_EQ(t,1.f);
        CHECK_EQ(rate,0.f);
        while (t > 0.f && down < fps)
        {
            const float old = t;
            t = pipads::StepMount(t,rate,false,.25f*1.10f,dt);
            CHECK(pipads::MountPose(t) <= pipads::MountPose(old));
            ++down;
        }
        CHECK_EQ(t,0.f);
        CHECK_EQ(rate,0.f);
        CHECK_NEAR(up*dt,.25f*1.35f*1.075f,dt+.0001f);
        CHECK_NEAR(down*dt,.25f*1.10f*1.075f,dt+.0001f);
        std::printf("[PipMount] fps=%d up=%d down=%d\n",fps,up,down);
    }
    float rate = 0.f;
    float t = pipads::StepMount(0.f,rate,true,.34f,.15f);
    const auto turn = pipads::StepMount(t,rate,false,.275f,.005f);
    CHECK(turn > t && turn < .5f);
    CHECK_EQ(pipads::StepMount(turn,rate,false,.275f,0.f),turn);
    CHECK(pipads::StepMount(turn,rate,false,.275f,.08f) < t);
}

TEST(PipAds, MeasuredReliefAndTracking)
{
    for (int fps : {30,60,90,120,144,240})
    {
        const float dt = 1.f/float(fps);
        pipads::PupilTracker tracker{};
        const pipads::LensSample neutral{.002f,-.003f,.114f};
        const auto first = tracker.Update(neutral,{},1.f,dt);
        CHECK(tracker.seated);
        CHECK_NEAR(first.u,0.f,.000001f);
        CHECK_NEAR(first.v,0.f,.000001f);
        CHECK_NEAR(first.depth,0.f,.000001f);
        // Same grip packet, different animated geometry: the lens must respond.
        auto moved = neutral;
        moved.u += .009f;
        moved.v -= .004f;
        moved.depth -= .019f;
        const auto kick = tracker.Update(moved,{},1.f,dt);
        CHECK(kick.u < -.007f && kick.v > .003f && kick.depth < -.017f);
        const pipads::LensSample motion{.009f,-.004f,-.019f};
        auto hold = kick;
        for (int j=0;j<fps;++j) hold = tracker.Update(moved,motion,1.f,dt);
        CHECK(hold.u > kick.u && hold.u < -.005f);
        CHECK(hold.v < kick.v && hold.v > .002f);
        auto rest = hold;
        for (int j=0;j<fps;++j) rest = tracker.Update(neutral,{},1.f,dt);
        CHECK_NEAR(rest.u,0.f,.0001f);
        CHECK_NEAR(rest.v,0.f,.0001f);
        CHECK_NEAR(rest.depth,0.f,.00025f);
        tracker = {};
        const auto active = tracker.Update(moved,motion,1.f,dt);
        CHECK(active.u < -.007f && active.v > .003f);
        CHECK_NEAR(active.depth,-.019f,.000001f);
        const auto retreat = tracker.Update(neutral,{},.55f,dt);
        CHECK(std::isfinite(retreat.depth));
    }
}

TEST(PipAds, WristAndShouldersRespondAtDifferentRates)
{
    pipads::Rig shortTurn{}, longTurn{};
    pipads::Input in{};
    in.horizontal = 1.8f;
    const auto flick = shortTurn.Update(in,.04f);
    pipads::Pose held{};
    for (int i=0;i<60;++i) held = longTurn.Update(in,.01f);
    CHECK(flick.twist > 0.f && flick.twist < held.twist*.25f);
    CHECK(flick.yaw > held.yaw*.25f);
    CHECK(held.brace > 0.f && held.cant < 0.f);
    in.horizontal = -1.8f;
    const auto turn = longTurn.Update(in,.075f);
    CHECK(turn.yaw < 0.f && turn.twist > 0.f);
    in = {};
    for (int i=0;i<200;++i) held = longTurn.Update(in,.01f);
    CHECK_NEAR(held.twist,0.f,.00001f);
    CHECK_NEAR(held.brace,0.f,.00001f);
    CHECK_NEAR(held.cant,0.f,.00001f);
    in.mount = .8f;
    in.mountSpeed = 3.f;
    const auto seated = longTurn.Update(in,.08f);
    CHECK(seated.z < -.002f && seated.pitch < 0.f);
    CHECK_NEAR(seated.eyeYaw,0.f,.00001f);
}

TEST(PipAds, MotionComesToRest)
{
    for (int fps : {30,60,90,120,144,240})
    {
        const float dt = 1.f/float(fps);
        pipads::Rig rig{};
        pipads::Input in{};
        in.horizontal = 1.8f;
        in.forward = 1.8f;
        pipads::Pose p{};
        for (int i=0;i<fps;++i) p = rig.Update(in,dt);
        CHECK_EQ(rig.body.beats,2);
        CHECK(p.eyeYaw < 0.f && p.roll < 0.f && p.x < 0.f);
        in = {};
        const auto stop = rig.Update(in,dt);
        CHECK(stop.roll < 0.f && stop.eyeYaw < 0.f);
        for (int i=0;i<fps*4;++i) p = rig.Update(in,dt);
        CHECK_EQ(rig.body.beats,2);
        for (float v : {p.x,p.y,p.z,p.yaw,p.pitch,p.roll,p.eyeYaw,p.eyePitch,p.eyeX,p.eyeY,p.cant})
            CHECK_NEAR(v,0.f,.00001f);
    }
}

TEST(PipAds, LegContactAndTravelDirection)
{
    for (int fps : {30,60,90,120,144,240})
    {
        const float dt = 1.f/float(fps);
        pipads::Rig walk{}, back{}, crouched{}, legacy{};
        pipads::Input in{};
        in.forward = 1.6f;
        in.footfall = 1;
        const auto f = walk.Update(in,dt);
        in.forward = -1.6f;
        const auto b = back.Update(in,dt);
        CHECK(f.z < 0.f && b.z > 0.f);
        CHECK(f.x > 0.f && f.y < 0.f && f.eyeX > 0.f);
        in.forward = 1.6f;
        in.crouch = true;
        const auto c = crouched.Update(in,dt);
        CHECK(c.y < 0.f && c.y > f.y);
        in.body = false;
        CHECK_EQ(legacy.Update(in,dt).y,0.f);
        in.crouch = false;
        in.body = true;
        // A late duplicate and the distance fallback must not add another kick.
        for (int i=1;i<fps;++i)
        {
            in.footfall = i == 1 ? 1 : (i == fps/2 ? -1 : 0);
            walk.Update(in,dt);
        }
        CHECK_EQ(walk.body.beats,2);
    }
}

TEST(PipAds, StanceLeanAndPause)
{
    pipads::Rig rig{};
    pipads::Input in{};
    in.heightRate = -1.4f;
    in.leanRate = 2.4f;
    const auto a = rig.Update(in,.09f);
    CHECK(a.y > a.eyeY && a.eyeY > 0.f && a.shoulderY > 0.f);
    CHECK(a.x < a.eyeX && a.eyeX < 0.f && a.roll < 0.f);
    CHECK_EQ(a.eyeYaw,0.f);
    in = {};
    const auto pause = rig.Update(in,0.f);
    CHECK_EQ(pause.x,a.x);
    CHECK_EQ(pause.y,a.y);
    CHECK_EQ(pause.roll,a.roll);
    in.crouch = true;
    pipads::Pose rest{};
    for (int i=0;i<180;++i) rest = rig.Update(in,.01f);
    CHECK_NEAR(rest.x,0.f,.00001f);
    CHECK_NEAR(rest.y,0.f,.00001f);
    CHECK_NEAR(rest.roll,0.f,.00001f);
}

TEST(PipAds, SingleLandingAndLadder)
{
    pipads::Rig fall{}, ladder{};
    pipads::Input in{};
    in.grounded = false;
    in.speedY = -5.f;
    for (int i=0;i<10;++i)
    {
        fall.Update(in,.01f);
        ladder.Update(in,.01f);
    }
    in.ladder = true;
    ladder.Update(in,.01f);
    in = {};
    in.contactSpeed = 7.f;
    fall.Update(in,0.f);
    CHECK_EQ(fall.body.landings,0);
    fall.Update(in,.02f);
    CHECK(fall.body.compression.x < 0.f);
    for (int i=0;i<120;++i)
    {
        fall.Update(in,.01f);
        ladder.Update(in,.01f);
    }
    CHECK_EQ(fall.body.landings,1);
    CHECK_EQ(ladder.body.landings,0);
    CHECK_NEAR(fall.body.compression.x,0.f,.00001f);
}

TEST(PipAds, ShortLossOfLensFit)
{
    pipads::FitHistory h{100u,1200u,42.f,7.f,{-.006f,.002f,-.010f}};
    CHECK(h.Recent(101u,1216u,42.f,7.f,false));
    CHECK(h.Recent(103u,1250u,42.f,7.f,false));
    CHECK(!h.Recent(104u,1266u,42.f,7.f,false));
    CHECK(h.Recent(104u,1266u,42.f,7.f,true));
    CHECK(!h.Recent(105u,1270u,42.f,7.f,true));
    CHECK(!h.Recent(101u,1350u,42.f,7.f,true));
    CHECK(!h.Recent(101u,1220u,43.f,7.f,false));
    CHECK(!h.Recent(101u,1220u,42.f,8.f,false));
    CHECK(!h.Recent(0u,1220u,42.f,7.f,true));
    CHECK(!h.Recent(101u,0u,42.f,7.f,true));
    const auto predicted = h.Predict({.003f,-.001f,-.007f});
    CHECK_NEAR(predicted.u,-.009f,.000001f);
    CHECK_NEAR(predicted.v,.003f,.000001f);
    CHECK_NEAR(predicted.depth,-.017f,.000001f);
    CHECK_EQ(h.frame,100u);
    CHECK_EQ(h.Predict({}).depth,h.offset.depth);
}

TEST(PipAds, PausedPupilAndReversal)
{
    pipads::PupilTracker t{};
    const pipads::LensSample neutral{.002f,-.003f,.114f};
    const pipads::LensSample shifted{.014f,-.009f,.092f};
    t.Update(shifted,{},1.f,0.f);
    CHECK(!t.seated);
    t.Update(neutral,{},1.f,.016f);
    CHECK(t.seated);
    const auto displaced = t.Update(shifted,{},.76f,.016f);
    const auto pause = t.Update(shifted,{},.76f,0.f);
    CHECK_EQ(displaced.u,pause.u);
    CHECK_EQ(displaced.v,pause.v);
    CHECK_EQ(displaced.depth,pause.depth);
    t.Update(shifted,{},.52f,.016f);
    const auto reacquired = t.Update(shifted,{},.90f,.016f);
    CHECK_EQ(t.zero.u,neutral.u);
    CHECK_EQ(t.zero.depth,neutral.depth);
    CHECK(reacquired.u < -.009f && reacquired.v > .003f && reacquired.depth < -.019f);
}
