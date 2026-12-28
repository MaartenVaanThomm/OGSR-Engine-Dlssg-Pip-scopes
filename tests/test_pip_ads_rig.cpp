#include "mini_test.h"
#include "../ogsr_engine/Include/pip_ads_rig.h"
#include "../ogsr_engine/Include/pip_ads_pupil.h"
#include "../ogsr_engine/Include/pip_ads_mount.h"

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
TEST(PipAdsLegacy, StopAndRebound)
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

TEST(PipAdsLegacy, FlickReverseAndMass)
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
    // The old extra seating spring would superimpose a second mount.
    in.mount = .8f;
    const auto seated = longTurn.Update(in,.08f);
    CHECK_NEAR(seated.z,0.f,.00001f);
    CHECK_NEAR(seated.pitch,0.f,.00001f);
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

namespace
{
// Synthetic unanimated lens, 100 mm in front of the neutral eye. Use the
// fallback grip pivot from player_hud and the order in GripDelta. No claim
// about the actual attachment distance of a particular asset.
pipads::Projection LensPixels(const pipads::Pose& p, float depth = .100f)
{
    auto rotate = [](float& a, float& b, float angle)
    {
        const float c = std::cos(angle), s = std::sin(angle);
        const float old = a;
        a = c*old-s*b;
        b = s*old+c*b;
    };
    float x = -.055f, y = .075f, z = depth-.245f;
    rotate(x,y,p.roll);
    rotate(y,z,p.pitch);
    rotate(z,x,p.yaw);
    x += .055f+p.x-p.eyeX;
    y += -.075f+p.y-p.eyeY;
    z += .245f+p.z;
    rotate(z,x,-p.eyeYaw);
    rotate(y,z,-p.eyePitch);
    const float sy = 1.f/std::tan(.5f*54.4f*.01745329252f);
    const auto uv = pipads::Project(x,y,z,sy*9.f/16.f,sy);
    return {3840.f*uv.x,2160.f*uv.y};
}

pipads::Pose Hold(pipads::Rig& rig, const pipads::Input& input, int fps, float seconds)
{
    const float dt = 1.f/float(fps);
    const int frames = int(seconds*float(fps));
    pipads::Pose result{};
    for (int i=0;i<frames;++i) result = rig.Update(input,dt);
    const float remaining = seconds-float(frames)*dt;
    if (remaining > .000001f) result = rig.Update(input,remaining);
    return result;
}
}

TEST(PipAdsLegacy, ProjectedEyeAfterMouseStop)
{
    for (int fps : {30,60,90,120,144,240})
    {
        pipads::Rig moving{}, baseline{};
        pipads::Input input{};
        input.mount = 1.f;
        input.horizontal = .25f;
        auto off = input;
        off.inertia = 0.f;
        const auto start = Hold(moving,input,fps,1.f);
        const auto oldStart = Hold(baseline,off,fps,1.f);
        CHECK_NEAR(start.carryX,0.f,.000001f);
        input.horizontal = off.horizontal = 0.f;
        input.mouseDriven = off.mouseDriven = false;
        const auto p = Hold(moving,input,fps,.1f);
        const auto q = Hold(baseline,off,fps,.1f);
        CHECK_EQ(p.eyeX,q.eyeX);
        CHECK_EQ(p.eyeYaw,q.eyeYaw);
        CHECK_EQ(p.eyePitch,q.eyePitch);
        CHECK_EQ(p.yaw,q.yaw);
        CHECK_EQ(p.roll,q.roll);
        CHECK_EQ(q.carryX,0.f);
        CHECK(p.x > q.x && p.shoulderX > q.shoulderX);
        CHECK_NEAR(p.x-q.x,p.carryX,.000001f);
        CHECK(p.carryX > 0.f && p.carryY == 0.f);
        for (float depth : {.075f,.10f,.16f})
        {
            const auto glass = LensPixels(p,depth);
            const auto old = LensPixels(q,depth);
            CHECK(glass.x > old.x);
            CHECK(glass.x > LensPixels(start,depth).x);
        }
        const float travel = LensPixels(p).x-LensPixels(start).x;
        const float before = LensPixels(q).x-LensPixels(oldStart).x;
        std::printf("[PipStop] fps=%d rate=.25 100ms delta_px=%.3f old_px=%.3f added_mm=%.4f\n",
            fps,travel,before,1000.f*p.carryX);
        const auto settled = Hold(moving,input,fps,2.f);
        CHECK_NEAR(settled.carryX,0.f,.000001f);
        CHECK_NEAR(LensPixels(settled).x,0.f,.005f);
    }
}

TEST(PipAdsLegacy, BrakeDirectionAndTiming)
{
    for (int fps : {30,60,90,120,144,240})
    {
        pipads::Input in{};
        in.mount = 1.f;
        in.horizontal = -.40f;
        in.vertical = .30f;
        pipads::Rig rig{}, reference{};
        Hold(rig,in,fps,1.f);
        Hold(reference,in,240,1.f);
        in.horizontal = in.vertical = 0.f;
        in.mouseDriven = false;
        const auto down = rig.Update(in,1.f/float(fps));
        CHECK(down.carryX < 0.f && down.carryY < 0.f);
        const auto p = Hold(rig,in,fps,.1f-1.f/float(fps));
        const auto q = Hold(reference,in,240,.10f);
        CHECK(p.carryX < down.carryX && p.carryY < down.carryY);
        CHECK_NEAR(p.carryX,q.carryX,.00001f);
        CHECK_NEAR(p.carryY,q.carryY,.00001f);
        const auto tail = Hold(rig,in,fps,.15f);
        CHECK(std::abs(tail.carryX) < std::abs(p.carryX));
        CHECK(std::abs(tail.carryY) < std::abs(p.carryY));
    }
}

TEST(PipAdsLegacy, MomentumIsolationAndPause)
{
    pipads::Input in{};
    in.mount = 1.f;
    in.horizontal = .35f;
    pipads::Rig rig{};
    const auto a = rig.Update(in,.06f);
    CHECK(a.carryX < 0.f);
    in.horizontal = -.35f;
    const auto pause = rig.Update(in,0.f);
    CHECK_EQ(a.carryX,pause.carryX);
    CHECK_EQ(a.x,pause.x);
    CHECK(rig.Update(in,.005f).carryX < 0.f);
    CHECK(rig.Update(in,.1f).carryX > 0.f);
    in.mount = 0.f;
    CHECK_EQ(rig.Update(in,.01f).carryX,0.f);
    in.mount = 1.f;
    in.reference = false;
    CHECK_EQ(rig.Update(in,.08f).carryX,0.f);
    in.reference = true;
    in.mouseDriven = false;
    in.impulse = 1.f;
    const auto recoil = rig.Update(in,.08f);
    CHECK_EQ(recoil.carryX,0.f);
    CHECK(recoil.z < 0.f);
}

TEST(PipAdsLegacy, MomentumEnvelopeAndMass)
{
    pipads::Rig heavy{}, light{}, small{}, fast{};
    pipads::Input in{};
    in.mount = 1.f;
    in.horizontal = .3f;
    in.kg = 5.f;
    const auto h = heavy.Update(in,.08f);
    in.kg = 2.f;
    const auto l = light.Update(in,.08f);
    CHECK(h.carryX < l.carryX && l.carryX < 0.f);
    in.kg = 3.5f;
    in.horizontal = .001f;
    CHECK(std::abs(small.Update(in,.08f).carryX) < .00001f);
    for (int i=0;i<200;++i)
    {
        in.horizontal = (i/8)%2 ? 10.f : -10.f;
        in.vertical = .75f*in.horizontal;
        const auto p = fast.Update(in,.01f);
        CHECK(std::isfinite(p.carryX) && std::isfinite(p.carryY));
        CHECK(std::hypot(p.carryX,p.carryY) <= .005501f);
    }
}

TEST(PipAdsLegacy, AbruptAndGradualBraking)
{
    pipads::Rig abrupt{}, smooth{}, packets{};
    pipads::Input in{};
    in.mount = 1.f;
    in.horizontal = .30f;
    Hold(abrupt,in,120,1.f);
    Hold(smooth,in,120,1.f);
    for (int i=0;i<120;++i)
    {
        in.horizontal = i%2 ? 0.f : .60f;
        in.mouseDriven = i%2 == 0;
        packets.Update(in,1.f/120.f);
    }
    in.mouseDriven = true;
    for (int i=1;i<=60;++i)
    {
        in.horizontal = .30f*(1.f-float(i)/60.f);
        smooth.Update(in,1.f/120.f);
    }
    in.horizontal = 0.f;
    in.mouseDriven = false;
    const auto hard = Hold(abrupt,in,120,.1f);
    const auto soft = Hold(smooth,in,120,.1f);
    const auto uneven = Hold(packets,in,120,.1f);
    CHECK(hard.carryX > soft.carryX && soft.carryX > 0.f);
    CHECK(uneven.carryX > 0.f);
    CHECK_NEAR(uneven.carryX,hard.carryX,.00020f);
}

namespace
{
using pipdlssg::StockPoint;
// A short two-handed mount in metres. These are synthetic contacts, not an
// inferred skeleton from a video. The renderer consumes this same transform.
constexpr StockPoint shoulder{.135f,-.125f,-.080f};
constexpr StockPoint trigger{.055f,-.088f,.21f};
constexpr StockPoint support{-.025f,-.075f,.44f};
constexpr StockPoint muzzle{0.f,-.04f,.78f};
constexpr StockPoint ocular{0.f,0.f,.10f};

pipads::Pose StockStop(int fps, float kg, float x, float y, float duration, bool low=false)
{
    pipads::Rig rig{};
    pipads::Input in{};
    in.kg = kg;
    in.guided = true;
    in.mount = 1.f;
    in.crouch = low;
    in.horizontal = x;
    in.vertical = y;
    Hold(rig,in,fps,1.5f);
    in.mouseDriven = false;
    in.horizontal = in.vertical = 0.f;
    return Hold(rig,in,fps,duration);
}
}

TEST(PipAdsLegacy, RigidRifleAfterMouseStop)
{
    const auto reference = StockStop(240,3.5f,.25f,.12f,.1f);
    for (int fps : {30,60,90,120,144,240})
    {
        const auto p = StockStop(fps,3.5f,.25f,.12f,.1f);
        const auto seat = pipads::RifleMotion(p,{shoulder,trigger,support},1.f,1.f);
        const auto& frame = seat.rifle;
        CHECK_NEAR((frame.Move(shoulder)-shoulder).Length(),0.f,.000001f);
        CHECK_NEAR(p.stockYaw,reference.stockYaw,.00001f);
        CHECK_NEAR(p.stockPitch,reference.stockPitch,.00001f);
        CHECK_NEAR(p.stockRoll,reference.stockRoll,.00001f);
        CHECK(p.stockYaw > 0.f && p.stockPitch > 0.f && p.stockRoll < 0.f);
        const auto rear = frame.Move(trigger)-trigger;
        const auto front = frame.Move(support)-support;
        const auto end = frame.Move(muzzle)-muzzle;
        const auto lens = frame.Move(ocular)-ocular;
        CHECK(end.x > front.x && front.x > rear.x && rear.x > 0.f);
        CHECK(end.y < front.y && front.y < 0.f && lens.x > 0.f);
        CHECK(std::abs(end.z) > .00001f);
        CHECK_NEAR((frame.Move(trigger)-frame.Move(support)).Length(),(trigger-support).Length(),.000001f);
        CHECK_NEAR((frame.Move(ocular)-frame.Move(muzzle)).Length(),(ocular-muzzle).Length(),.000001f);
        CHECK_NEAR(frame.i.Dot(frame.j),0.f,.000001f);
        CHECK_NEAR(frame.i.Dot(frame.k),0.f,.000001f);
        CHECK_NEAR(frame.j.Dot(frame.k),0.f,.000001f);
        CHECK_NEAR(frame.k.Length(),1.f,.000001f);
        std::printf("[PipStock] fps=%d 100ms right/left/ocular/muzzle X mm %.3f %.3f %.3f %.3f yaw/pitch/roll mrad %.3f %.3f %.3f\n",
            fps,1000.f*rear.x,1000.f*front.x,1000.f*lens.x,1000.f*end.x,
            1000.f*p.stockYaw,1000.f*p.stockPitch,1000.f*p.stockRoll);
    }
}

TEST(PipAdsLegacy, StockAxesAndBracing)
{
    const auto early = StockStop(120,3.5f,.25f,0.f,.02f);
    const auto peak = StockStop(120,3.5f,.25f,0.f,.13f);
    const auto low = StockStop(120,3.5f,.25f,0.f,.13f,true);
    const auto reverse = StockStop(120,3.5f,-.25f,0.f,.13f);
    const auto heavy = StockStop(120,6.f,.25f,0.f,.13f);
    const auto up = StockStop(120,3.5f,0.f,-.25f,.13f);
    CHECK(peak.stockYaw > early.stockYaw && early.stockYaw > 0.f);
    CHECK(heavy.stockYaw > peak.stockYaw && low.stockYaw < peak.stockYaw);
    CHECK_NEAR(peak.stockYaw,-reverse.stockYaw,.000001f);
    CHECK_NEAR(peak.stockRoll,-reverse.stockRoll,.000001f);
    CHECK_EQ(peak.stockPitch,0.f);
    CHECK(up.stockPitch < 0.f && up.stockYaw == 0.f);
    const auto returned = StockStop(120,3.5f,.25f,0.f,.46f);
    CHECK_EQ(returned.carryX,0.f);
    CHECK(returned.stockYaw < 0.f);
    CHECK(std::abs(returned.stockYaw) < peak.stockYaw*.05f);
    const auto rest = StockStop(120,3.5f,.25f,-.25f,2.f);
    CHECK_NEAR(rest.stockYaw,0.f,.000001f);
    CHECK_NEAR(rest.stockPitch,0.f,.000001f);
    CHECK_NEAR(rest.stockRoll,0.f,.000001f);
}

TEST(PipAdsLegacy, ShoulderContactAndClavicleReach)
{
    const auto bank = pipdlssg::StockArc(shoulder,support,{},0.f,0.f,.07f);
    CHECK_NEAR((bank.Move(shoulder)-shoulder).Length(),0.f,.000001f);
    CHECK_NEAR((bank.Move(support)-support).Length(),0.f,.000001f);
    CHECK((bank.Move(ocular)-ocular).Length() > .001f);
    const auto invalid = pipdlssg::StockArc(shoulder,shoulder,{},.7f,.5f,.3f);
    CHECK_EQ((invalid.Move(trigger)-trigger).Length(),0.f);
    const StockPoint root{.01f,-.12f,-.09f};
    const StockPoint travel{.012f,.02f,.03f};
    const auto tip = pipdlssg::ClavicleTip(root,shoulder,travel,.2f);
    CHECK_NEAR((tip-root).Length(),(shoulder-root).Length(),.000001f);
    CHECK(tip.z > shoulder.z && tip.y > shoulder.y);
    CHECK_EQ((pipdlssg::ClavicleTip(root,root,travel,.2f)-root).Length(),0.f);
    CHECK_NEAR((pipdlssg::ClavicleTip(root,shoulder,travel,0.f)-shoulder).Length(),0.f,.000001f);
}

TEST(PipAdsLegacy, StockIsolationAndPause)
{
    pipads::Rig rig{};
    pipads::Input in{};
    in.guided = true;
    in.horizontal = 1.6f;
    in.vertical = -1.f;
    const auto off = [](const pipads::Pose& p) {
        CHECK(p.stockYaw == 0.f && p.stockPitch == 0.f && p.stockRoll == 0.f);
    };
    off(rig.Update(in,.04f));
    in.mount = 1.f;
    in.reference = false;
    off(rig.Update(in,.04f));
    rig = {}; // runtime resets the rig on a mode switch
    in.reference = true;
    in.mouseDriven = false;
    in.impulse = .8f;
    off(rig.Update(in,.04f));
    in.impulse = 0.f;
    in.mouseDriven = true;
    auto compare = rig;
    const auto loaded = rig.Update(in,.08f);
    CHECK(loaded.stockYaw > 0.f && loaded.stockPitch < 0.f);
    CHECK_EQ(loaded.yaw,0.f); // no opposing rotation from the legacy wrist
    CHECK_EQ(loaded.stockYaw,rig.Update(in,0.f).stockYaw);
    in.inertia = 0.f;
    const auto baseline = compare.Update(in,.08f);
    off(baseline);
    // A supported mouse turn now moves the presented eye with the stock.
    // The old opposed eye and delayed look are still available when opted out.
    CHECK(baseline.eyeYaw < 0.f && baseline.eyePitch > 0.f);
    CHECK(baseline.eyeX < 0.f && baseline.eyeY < 0.f);
    CHECK_EQ(loaded.eyeYaw,0.f);
    CHECK_EQ(loaded.eyePitch,0.f);
    CHECK_EQ(loaded.eyeX,0.f);
    CHECK_EQ(loaded.eyeY,0.f);
    CHECK_EQ(pipads::EyeFromStock(baseline,{},1.f,1.f).Length(),0.f);
    off(rig.Update(in,.01f));
    in.inertia = 1.f;
    in.mouseDriven = false;
    off(rig.Update(in,.02f));
}

TEST(PipAds, FocusSeparatesCorrectionsFromAxialTravel)
{
    const pipads::FocusSettings cfg{};
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::FocusState idle{}, yaw{}, pitch{}, strafe{}, lift{}, mild{}, strong{};
        auto fast = cfg;
        fast.sensitivity = 2.f;
        for (int i=0;i<fps;++i)
        {
            // No lateral key: reject even a side projection of forward movement.
            idle.Step(cfg,dt,.02f,-.02f,false,3,0,0);
            CHECK_EQ(idle.Radius(cfg),0.f);
            yaw.Step(cfg,dt,1,0,false,0,0,0);
            pitch.Step(cfg,dt,0,-1,false,0,0,0);
            strafe.Step(cfg,dt,0,0,true,-2,0,0);
            lift.Step(cfg,dt,0,0,false,0,2,0);
            mild.Step(cfg,dt,.3f,0,false,0,0,0);
            strong.Step(fast,dt,.3f,0,false,0,0,0);
        }
        const float peak = yaw.Radius(cfg);
        CHECK(peak > 2.f && peak <= cfg.strength);
        CHECK_NEAR(pitch.Radius(cfg),peak,.00001f);
        CHECK_NEAR(strafe.Radius(cfg),peak,.00001f);
        CHECK_NEAR(lift.Radius(cfg),peak,.00001f);
        CHECK(mild.Radius(cfg) < strong.Radius(fast) && strong.Radius(fast) < peak);
        auto quiet = cfg;
        quiet.strength = 0.f;
        CHECK_EQ(yaw.Radius(quiet),0.f);
        fast.speed = 25.f;
        for (int i=0;i<fps/3;++i)
        {
            yaw.Step(cfg,dt,0,0,false,0,0,0);
            pitch.Step(fast,dt,0,0,false,0,0,0);
        }
        CHECK(yaw.Radius(cfg) < .3f);
        CHECK(pitch.Radius(fast) < yaw.Radius(cfg));
        for (int i=0;i<fps;++i) yaw.Step(cfg,dt,0,0,false,0,0,0);
        CHECK_EQ(yaw.Radius(cfg),0.f);
    }
}

TEST(PipAds, ShotAndMotionHaveIndependentRecovery)
{
    pipads::FocusSettings cfg{};
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::FocusState state{};
        for (int i=0;i<8;++i)
        {
            state.OnShot();
            CHECK_EQ(state.Radius(cfg),cfg.shotStrength);
            state.Step(cfg,dt,0,0,false,0,0,0);
            CHECK_EQ(state.Radius(cfg),cfg.shotStrength);
        }
        auto fast = cfg;
        fast.shotSpeed *= 2.f;
        auto other = state;
        for (int i=0;i<fps/10;++i)
        {
            state.Step(cfg,dt,0,0,false,0,0,0);
            other.Step(fast,dt,0,0,false,0,0,0);
        }
        CHECK_NEAR(state.Radius(cfg),cfg.shotStrength*std::exp(-.1f*cfg.shotSpeed),.0001f);
        CHECK(other.Radius(fast) < state.Radius(cfg));
        CHECK_EQ(state.movement,0.f);
        fast.shotStrength = 0.f;
        CHECK_EQ(state.Radius(fast),0.f);
        state.Step(cfg,.2f,0,0,false,0,0,0);
        CHECK_EQ(state.Radius(cfg),0.f);
    }
}

TEST(PipAds, TunnelControlsOnlyOpening)
{
    for (int fps : {30,60,120,240})
    {
        pipmount::Controller old{}, tuned{}, slow{};
        const float dt = 1.f/float(fps);
        float previous = 0.f;
        for (int i=0;i<fps;++i)
        {
            old.Step(true,dt,.25f,1.f);
            tuned.Step(true,dt,.25f,1.f,1.4f);
            slow.Step(true,dt,.25f,1.f,2.7f);
            CHECK(tuned.frame.visible >= previous);
            CHECK(tuned.frame.visible <= old.frame.visible);
            CHECK(slow.frame.visible <= tuned.frame.visible);
            CHECK_EQ(tuned.frame.size,old.frame.size);
            CHECK_EQ(tuned.frame.camera.pitch,old.frame.camera.pitch);
            CHECK_EQ(tuned.Seated(),old.Seated());
            if (i==fps/3-1) CHECK(tuned.frame.visible < old.frame.visible);
            previous = tuned.frame.visible;
        }
        CHECK_EQ(slow.frame.visible,1.f);
        old.Step(false,dt,.25f,1.f);
        slow.Step(false,dt,.25f,1.f,2.7f);
        CHECK_EQ(old.frame.visible,slow.frame.visible);
        const float stopped = slow.frame.visible;
        slow.Step(true,.0001f,.25f,1.f,2.7f);
        CHECK_NEAR(slow.frame.visible,stopped,.00001f);
    }
}

TEST(PipAds, RomeoVisualPath)
{
    for (int fps : {30,60,90,120,144,240})
    {
        const float dt = 1.f/float(fps);
        pipmount::Controller path{};
        path.Step(true,dt,.25f,1.f);
        CHECK_NEAR(path.duration,.69f,.00001f);
        CHECK_EQ(path.frame.visible,0.f);
        while (path.elapsed < .23f) path.Step(true,dt,.25f,1.f);
        CHECK(path.frame.pose.z > .040f);
        CHECK(path.frame.lateral > .99f && path.frame.vertical < .90f);
        CHECK(path.frame.visible > .4f && path.frame.visible < 1.f);
        const auto first = path.frame;
        path.Step(false,0.f,.25f,1.f);
        CHECK_EQ(path.frame.pose.z,first.pose.z);
        path.Step(false,.001f,.25f,1.f);
        CHECK_NEAR(path.frame.pose.z,first.pose.z,.00001f);
        CHECK_NEAR(path.frame.size,first.size,.0001f);
        CHECK_NEAR(path.duration,.48f,.00001f);
        path.Step(false,.055f,.25f,1.f);
        const auto midway = path.frame;
        path.Step(true,.001f,.25f,1.f);
        CHECK_NEAR(path.frame.pose.z,midway.pose.z,.0001f);
        CHECK_NEAR(path.frame.visible,midway.visible,.0001f);
        for (int i=0;i<fps;++i) path.Step(true,dt,.25f,1.f);
        CHECK(path.Seated());
        CHECK_EQ(path.frame.size,1.f);
        CHECK_EQ(path.frame.visible,1.f);
        CHECK_EQ(path.frame.pose.z,0.f);
        CHECK_EQ(path.frame.camera.pitch,0.f);
        path.Step(false,.1f,.25f,1.f);
        CHECK_EQ(path.frame.visible,0.f);
        CHECK(path.frame.size > .7f);
        CHECK_EQ(path.frame.pose.z,0.f);
        for (int i=0;i<fps;++i) path.Step(false,dt,.25f,1.f);
        CHECK(!path.active && !path.Seated());
        CHECK_EQ(path.frame.size,0.f);
    }
    pipads::PupilTracker tracker{};
    tracker.Update({.04f,0.f,.20f},{},1.f,.016f,false);
    CHECK(!tracker.seated);
    tracker.Update({0.f,0.f,.16f},{},1.f,.016f,true);
    CHECK_NEAR(tracker.zero.depth,.16f,.000001f);
}

namespace
{
// Representative HUD dimensions in metres. The contact locations and
// angular samples are rounded. No game assets or log files are needed.
constexpr StockPoint rightGrip{.022f,-.142f,.111f};
constexpr StockPoint leftGrip{-.044f,-.096f,.371f};
constexpr StockPoint barrel{0.f,-.062f,.682f};
constexpr StockPoint glass{0.f,0.f,.167f};
struct MotionSample { float ms, u, v; };
struct Displacement { StockPoint rear, front, tip, lens; };

Displacement Measure(const pipads::Pose& pose)
{
    const auto stock = pipads::RifleMotion(pose,{shoulder,rightGrip,leftGrip},1.f,1.f);
    const auto& frame = stock.rifle;
    CHECK_NEAR((frame.Move(shoulder)-stock.seat).Length(),0.f,.000001f);
    CHECK_NEAR((frame.Move(leftGrip)-frame.Move(rightGrip)).Length(),(leftGrip-rightGrip).Length(),.000001f);
    return {frame.Move(rightGrip)-rightGrip,frame.Move(leftGrip)-leftGrip,
            frame.Move(barrel)-barrel,frame.Move(glass)-glass};
}

pipads::Input Scoped()
{
    pipads::Input in{};
    in.kg = 3.f;
    in.mount = 1.f;
    in.guided = true;
    return in;
}
}

TEST(PipAdsLegacy, ShortCorrectionThroughBothWrists)
{
    constexpr MotionSample sweep[] = {
        {19.13f,0.01066f,0.f},
        {19.28f,0.07405f,-0.01587f},
        {19.37f,0.14741f,-0.03159f},
        {19.45f,0.16782f,-0.03933f},
        {20.19f,0.17171f,-0.03788f},
        {20.16f,0.15174f,-0.03035f},
        {19.5f,0.07321f,-0.02353f},
        {19.18f,0.01063f,0.f},
        {21.36f,0.00955f,0.f}
    };
    constexpr MotionSample fine[] = {
        {17.17f,0.f,-0.03563f},
        {17.f,0.f,-0.02699f},
        {17.05f,-0.01196f,-0.01794f},
        {17.22f,0.f,-0.00888f},
        {17.05f,0.f,-0.03588f},
        {17.04f,0.f,-0.02693f}
    };
    auto in = Scoped();
    pipads::Rig rig{};
    pipads::Pose p{};
    for (const auto& m : sweep)
    {
        in.horizontal = m.u;
        in.vertical = m.v;
        p = rig.Update(in,m.ms*.001f);
        CHECK(p.stockYaw > 0.f && std::abs(p.stockRoll) < .20f*p.stockYaw);
        const auto d = Measure(p);
        CHECK(d.tip.x > d.front.x && d.front.x > d.rear.x);
        CHECK(std::abs(p.shoulderX) < d.front.x);
    }
    const auto stopped = Measure(p);
    auto recatch = rig;
    in.horizontal = in.vertical = 0.f;
    in.mouseDriven = false;
    const auto peak = Measure(Hold(rig,in,120,.060f));
    CHECK(peak.rear.x > stopped.rear.x && peak.front.x > stopped.front.x);
    CHECK(peak.tip.x > stopped.tip.x && peak.lens.x > stopped.lens.x);
    CHECK(peak.tip.x > .007f && peak.lens.x > .002f);
    const auto rebound = Measure(Hold(rig,in,120,.34f));
    CHECK(rebound.rear.x < 0.f && -rebound.rear.x < .20f*peak.rear.x);
    CHECK_NEAR(Measure(Hold(rig,in,120,2.f)).tip.x,0.f,.00001f);
    in.mouseDriven = true;
    in.horizontal = -.15f;
    const auto reversed = Measure(Hold(recatch,in,120,.12f));
    CHECK(reversed.tip.x < 0.f && reversed.front.x < 0.f);
    pipads::Rig micro{};
    for (const auto& m : fine)
    {
        in.horizontal = m.u;
        in.vertical = m.v;
        p = micro.Update(in,m.ms*.001f);
    }
    const auto small = Measure(p);
    in.horizontal = in.vertical = 0.f;
    in.mouseDriven = false;
    const auto tail = Measure(Hold(micro,in,120,.060f));
    CHECK(tail.front.y > small.front.y && tail.rear.y > small.rear.y);
    CHECK(tail.tip.y > small.tip.y && tail.lens.y > small.lens.y);
    std::printf("[PipGuide] last -> +60ms mm rear %.3f/%.3f front %.3f/%.3f tip %.3f/%.3f lens %.3f/%.3f fineY %.3f/%.3f\n",
        1000.f*stopped.rear.x,1000.f*peak.rear.x,1000.f*stopped.front.x,1000.f*peak.front.x,
        1000.f*stopped.tip.x,1000.f*peak.tip.x,1000.f*stopped.lens.x,1000.f*peak.lens.x,
        1000.f*small.tip.y,1000.f*tail.tip.y);
}

TEST(PipAdsLegacy, AlternatingContactAtWalkingSpeed)
{
    for (int direction : {0,1,2,3})
    {
        auto in = Scoped();
        pipads::Rig rig{};
        in.right = direction == 0 ? 1.7f : (direction == 1 ? -1.7f : 0.f);
        in.forward = direction == 2 ? 1.7f : (direction == 3 ? -1.7f : 0.f);
        Hold(rig,in,100,.12f);
        for (int i=0;i<4;++i)
        {
            const int leg = (i%2 ? 1 : -1)*(direction == 1 ? -1 : 1);
            in.footfall = leg;
            rig.Update(in,.01f);
            in.footfall = 0;
            const auto peak = Measure(Hold(rig,in,100,.08f));
            CHECK_EQ(rig.body.beats,i+1);
            CHECK(peak.lens.x*float(leg) > .0015f);
            CHECK(peak.lens.y < -.001f);
            if (in.forward != 0.f) CHECK(peak.lens.z*in.forward < 0.f);
            std::printf("[PipGait] dir=%d leg=%d n=%d glass_mm=%.3f,%.3f,%.3f\n",
                direction,leg,i+1,1000.f*peak.lens.x,1000.f*peak.lens.y,1000.f*peak.lens.z);
            Hold(rig,in,100,i%2 ? .38f : .30f);
        }
        in.right = in.forward = 0.f;
        const auto rest = Measure(Hold(rig,in,100,2.f));
        CHECK_NEAR(rest.lens.Length(),0.f,.00001f);
        CHECK_EQ(rig.body.beats,4);
    }
}

TEST(PipAdsLegacy, ContinuousWalkProjection)
{
    // Rounded speed and timestep, alternating animation events from a walking sequence.
    constexpr int contacts[] = {2674,2701,2723,2750,2773,2800,2822,2850,2872,2900,2923};
    auto in = Scoped();
    in.forward = 1.7f;
    in.mouseDriven = false;
    pipads::Rig rig{};
    const auto project = [](const pipads::Pose& p,float gain=1.f,float power=6.85f,float blend=1.f) {
        return pipads::WalkImage(p,blend,1.f,.63f,1.12f,power,gain);
    };
    float minX{}, maxX{}, minY{}, maxY{}, maxDelta{};
    pipads::Projection prior{};
    for (int frame=2666;frame<=2940;++frame)
    {
        int leg = 1;
        in.footfall = 0;
        for (int contact : contacts)
        {
            if (frame == contact) in.footfall = leg;
            leg = -leg;
        }
        const auto p = rig.Update(in,.01755f);
        const auto img = project(p);
        CHECK_NEAR(p.eyeYaw,0.f,.000001f);
        CHECK_NEAR(p.eyePitch,0.f,.000001f);
        CHECK(std::hypot(3840.f*img.x,2160.f*img.y) < 64.81f);
        minX = std::min(minX,img.x);
        maxX = std::max(maxX,img.x);
        minY = std::min(minY,img.y);
        maxY = std::max(maxY,img.y);
        maxDelta = std::max(maxDelta,std::hypot(3840.f*(img.x-prior.x),2160.f*(img.y-prior.y)));
        prior = img;
        leg = 1;
        for (int contact : contacts)
        {
            if (frame == contact+5) CHECK(img.x*float(leg) < -.001f);
            // The image must already have crossed to the next side BEFORE that foot lands.
            if (contact != contacts[0] && frame == contact-1) CHECK(img.x*float(leg) < -.001f);
            leg = -leg;
        }
        for (const auto off : {project(p,0.f),project(p,1.f,1.f),project(p,1.f,6.85f,0.f)})
            CHECK(off.x == 0.f && off.y == 0.f);
    }
    CHECK_EQ(rig.body.beats,11);
    CHECK(minY < -.002f && maxY > .0005f);
    CHECK(maxDelta < .5f*(maxX-minX)*3840.f);
    std::printf("[PipWalk] 275 frames, %d beats, 3840x2160 px x=[%.2f,%.2f] y=[%.2f,%.2f] max_delta=%.2f\n",
        rig.body.beats,3840.f*minX,3840.f*maxX,2160.f*minY,2160.f*maxY,maxDelta);
    in.forward = 0.f;
    const auto rest = project(Hold(rig,in,120,2.f));
    CHECK_NEAR(std::hypot(rest.x,rest.y),0.f,.000001f);
    in.mouseDriven = true;
    in.horizontal = 1.f;
    in.impulse = .8f;
    const auto turn = project(rig.Update(in,.045f));
    CHECK_NEAR(std::hypot(turn.x,turn.y),0.f,.000001f);
    in.body = false;
    in.forward = 1.7f;
    const auto off = project(Hold(rig,in,60,.75f));
    CHECK_EQ(off.x,0.f);
    CHECK_EQ(off.y,0.f);
}

TEST(PipAdsLegacy, SupportedTurnInView)
{
    const pipads::StockGeometry g{shoulder,rightGrip,leftGrip};
    for (int fps : {30,60,90,120,144,240})
        for (bool vertical : {false,true})
            for (float sign : {-1.f,1.f})
            {
                auto in = Scoped();
                if (vertical) in.vertical = .30f*sign;
                else in.horizontal = .30f*sign;
                pipads::Rig rig{};
                const auto p = Hold(rig,in,fps,1.f);
                const auto mount = pipads::RifleMotion(p,g,1.f,1.f);
                const auto& frame = mount.rifle;
                const auto eye = pipads::EyeFromStock(p,g,1.f,1.f);
                CHECK_EQ(p.x,0.f);
                CHECK_EQ(p.y,0.f);
                CHECK_EQ(p.z,0.f);
                CHECK_EQ(p.carryX,0.f);
                CHECK_EQ(p.carryY,0.f);
                CHECK_EQ(p.eyeYaw,0.f);
                CHECK_EQ(p.eyePitch,0.f);
                CHECK_NEAR((frame.Move(shoulder)-shoulder).Length(),0.f,.000001f);
                CHECK_NEAR((frame.Move(glass)-glass).Length(),(mount.swing.Move(glass)-glass).Length(),.000001f);
                CHECK(vertical ? frame.k.y*sign < 0.f : frame.k.x*sign > 0.f);
                CHECK(vertical ? eye.y*sign < 0.f : eye.x*sign > 0.f);
                const auto primary = [=](StockPoint v) { return sign*(vertical ? -v.y : v.x); };
                const auto arc = [&](StockPoint q) { return primary(frame.Move(q)-q); };
                CHECK(arc(barrel) > arc(leftGrip) && arc(leftGrip) > arc(rightGrip) && arc(rightGrip) > 0.f);
                // Perspective, not just metres. Synthetic focal length in pixels.
                const auto screen = [&](StockPoint q) {
                    const auto v = frame.Move(q)-eye;
                    return (v*(1.f/v.z)-q*(1.f/q.z))*2000.f;
                };
                const auto grip = screen(rightGrip);
                const float rear = primary(grip), front = primary(screen(leftGrip)), tip = primary(screen(barrel));
                CHECK(rear > 0.f && front > rear && tip > front);
                CHECK(std::abs(vertical ? grip.x : grip.y) < rear);
                CHECK(primary(screen(glass)) > rear && primary(screen(glass)) < tip);
                if (fps == 60)
                    std::printf("[PipSeat] %s sign=%.0f rear/front/tip mm=%.2f/%.2f/%.2f px=%.2f/%.2f/%.2f cross_px=%.2f\n",
                        vertical ? "pitch" : "yaw",sign,1000.f*arc(rightGrip),1000.f*arc(leftGrip),
                        1000.f*arc(barrel),rear,front,tip,vertical ? grip.x : grip.y);
                in.horizontal = in.vertical = 0.f;
                in.mouseDriven = false;
                const auto coast = Hold(rig,in,fps,.080f);
                const auto after = pipads::RifleMotion(coast,g,1.f,1.f);
                CHECK(primary(after.rifle.Move(barrel)-barrel) > arc(barrel));
                CHECK_NEAR((after.rifle.Move(shoulder)-shoulder).Length(),0.f,.000001f);
                const auto rest = Hold(rig,in,fps,2.f);
                CHECK_NEAR(pipads::EyeFromStock(rest,g,1.f,1.f).Length(),0.f,.000001f);
            }
}

TEST(PipAdsLegacy, ContactMovesOnlyWithBase)
{
    auto input = Scoped();
    input.forward = 1.7f;
    input.footfall = 1;
    pipads::Rig walking{}, turning{};
    float worst = 0.f;
    for (int i=0;i<180;++i)
    {
        input.impulse = i == 42 ? .8f : 0.f;
        input.footfall = i%27 == 0 ? (i%54 == 0 ? 1 : -1) : 0;
        const auto clean = walking.Update(input,1.f/60.f);
        auto mouse = input;
        mouse.horizontal = i < 50 ? .48f : (i < 110 ? -.4f : 0.f);
        mouse.vertical = i < 40 ? -.18f : (i < 90 ? .34f : 0.f);
        mouse.mouseDriven = i < 110;
        const auto p = turning.Update(mouse,1.f/60.f);
        CHECK_EQ(p.strideSide,clean.strideSide);
        CHECK_EQ(p.strideLift,clean.strideLift);
        for (const pipads::StockGeometry& g : {pipads::StockGeometry{},pipads::StockGeometry{shoulder,trigger,support}})
        {
            const auto body = pipads::RifleMotion(clean,g,1.f,1.f);
            const auto stock = pipads::RifleMotion(p,g,1.f,1.f);
            const float slip = (stock.rifle.Move(g.shoulder)-body.rifle.Move(g.shoulder)).Length();
            worst = std::max(worst,slip);
            CHECK_NEAR(slip,0.f,.000001f);
            CHECK_NEAR((stock.rifle.Move(barrel)-stock.rifle.Move(g.shoulder)).Length(),
                (barrel-g.shoulder).Length(),.000001f);
            CHECK_NEAR(pipads::EyeFromStock(p,g,0.f,1.f).Length(),0.f,.000001f);
            CHECK(pipads::EyeFromStock(p,g,3.f,2.5f).Length() <= .022001f);
        }
    }
    std::printf("[PipSeat] mixed turn, walk, recoil and reversal max_contact_error_mm=%.6f\n",1000.f*worst);
}

TEST(PipAdsLegacy, TurnReleaseAndPupilRange)
{
    const pipads::StockGeometry g{};
    for (bool vertical : {false,true})
        for (int sign : {-1,1})
        {
            float previous = 0.f;
            for (float speed : {.05f,.15f,.30f,.70f,1.5f,3.f})
            {
                auto in = Scoped();
                if (vertical) in.vertical = speed*float(sign);
                else in.horizontal = speed*float(sign);
                pipads::Rig rig{};
                const auto held = Hold(rig,in,120,1.f);
                const auto angle = [=](const pipads::Pose& p) {
                    return float(sign)*(vertical ? p.stockPitch : p.stockYaw);
                };
                const auto projection = [&](const pipads::Pose& p) {
                    const auto swing = pipads::RifleMotion(p,g,1.f,1.f).swing;
                    const auto follow = pipads::EyeFromStock(p,g,1.f,1.f);
                    const auto turn = pipads::RegisterTurn(swing,follow*(-1.f),follow,.63f,1.12f);
                    const auto centre = swing.Move(glass)-follow+turn.correction;
                    const auto axis = vertical ? swing.j*(-1.f) : swing.i;
                    const float mark = vertical ? turn.image.y*2160.f : turn.image.x*3840.f;
                    return pipads::Projection{float(sign)*centre.Dot(axis),float(sign)*mark};
                };
                const auto field = projection(held);
                CHECK(field.x > previous);
                previous = field.x;
                if (speed <= .30f) CHECK_EQ(field.y,0.f);
                if (speed >= 1.5f) CHECK(field.y > 0.f);
                if (speed == 3.f) CHECK(field.x > .010f);
                in.horizontal = in.vertical = 0.f;
                in.mouseDriven = false;
                const auto coast = Hold(rig,in,120,.080f);
                const auto returning = Hold(rig,in,120,.160f);
                const auto rest = Hold(rig,in,120,.560f);
                CHECK(angle(coast) > angle(held));
                CHECK(std::abs(angle(returning)) < angle(held));
                CHECK_NEAR(angle(rest),0.f,.00005f);
                CHECK_NEAR(projection(rest).x,0.f,.00001f);
                CHECK_EQ(projection(rest).y,0.f);
                if (speed <= .30f) CHECK_EQ(projection(coast).y,0.f);
                if (sign > 0)
                    std::printf("[PipRelease] %s rate=%.2f mrad stop/80/240/800=%.3f/%.3f/%.3f/%.3f lateral_mm=%.3f mark_px=%.2f\n",
                        vertical ? "pitch" : "yaw",speed,1000.f*angle(held),1000.f*angle(coast),
                        1000.f*angle(returning),1000.f*angle(rest),1000.f*field.x,field.y);
            }
        }
}

TEST(PipAdsLegacy, RepeatedSmallCorrections)
{
    // Alternating small changes of direction must not pump the old saturated swing.
    const pipads::StockGeometry g{};
    for (int fps : {30,60,120,240})
        for (bool vertical : {false,true})
        {
            auto in = Scoped();
            pipads::Rig rig{};
            float peak = 0.f, mark = 0.f;
            for (int i=0;i<fps*2;++i)
            {
                const float speed = .28f*std::cos(2.f*3.14159265f*4.f*float(i)/float(fps));
                if (vertical) in.vertical = speed;
                else in.horizontal = speed;
                const auto p = rig.Update(in,1.f/float(fps));
                const auto swing = pipads::RifleMotion(p,g,1.f,1.f).swing;
                const auto follow = pipads::EyeFromStock(p,g,1.f,1.f);
                const auto turn = pipads::RegisterTurn(swing,follow*(-1.f),follow,.63f,1.12f);
                peak = std::max(peak,std::hypot(p.stockYaw,p.stockPitch));
                mark = std::max(mark,std::hypot(turn.image.x,turn.image.y));
            }
            CHECK(peak > .001f && peak < .018f);
            CHECK_EQ(mark,0.f);
            if (fps == 120)
                std::printf("[PipRepeated] %s peak_mrad=%.3f extra_mark=%.5f\n",vertical ? "pitch" : "yaw",1000.f*peak,mark);
        }
}

TEST(PipAdsLegacy, TurnDoesNotMirrorBase)
{
    const pipads::StockGeometry g{};
    auto in = Scoped();
    in.right = 1.7f;
    in.impulse = .6f;
    in.footfall = 1;
    pipads::Rig rig{};
    const auto p = rig.Update(in,.055f);
    const auto body = pipads::RifleMotion(p,g,1.f,1.f);
    const auto idle = pipads::RegisterTurn(body.swing,{},{},.63f,1.12f);
    CHECK_EQ(idle.correction.Length(),0.f);
    CHECK_EQ(idle.image.x,0.f);
    CHECK_EQ(idle.image.y,0.f);
    auto mixed = p;
    mixed.stockYaw = -.032f;
    mixed.stockPitch = .018f;
    const auto swing = pipads::RifleMotion(mixed,g,1.f,1.f).swing;
    const auto follow = pipads::EyeFromStock(mixed,g,1.f,1.f);
    const auto origin = (follow+StockPoint{p.eyeX,p.eyeY,0.f})*(-1.f);
    const auto turn = pipads::RegisterTurn(swing,origin,follow,.63f,1.12f);
    const auto moved = swing.Move(origin*(-1.f))+origin-swing.Rotate(follow);
    const auto combined = swing.Rotate(body.base.c)+moved+turn.correction;
    CHECK_NEAR(combined.Dot(swing.i)-body.base.c.x,.122f*swing.k.x,.000001f);
    CHECK_NEAR(combined.Dot(swing.j)-body.base.c.y,.122f*swing.k.y,.000001f);
    CHECK_NEAR(turn.correction.Dot(swing.k),0.f,.000001f);
}
