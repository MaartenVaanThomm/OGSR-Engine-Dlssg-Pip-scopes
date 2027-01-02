#include "mini_test.h"
#include "../ogsr_engine/Include/pip_dlssg_math.h"
#include "../ogsr_engine/Include/classic_handling.h"
#include "../ogsr_engine/Include/pip_ads_classic.h"
#include "../ogsr_engine/Include/pip_ads_mount.h"

TEST(ClassicHandling, IndependentSwitchesAndNoOpticsOnIrons)
{
    for (int step=0; step<=100; ++step)
    {
        const float z = float(step)*.01f;
        const auto both = pipads::BlendHandling(true,true,false,z);
        CHECK_EQ(both.iron,pipads::Ease(z));
        CHECK_EQ(both.scope,0.f);
        CHECK_NEAR(both.Total(),1.f,1.e-6f);
        CHECK_EQ(pipads::BlendHandling(false,false,false,z).Total(),0.f);
        CHECK_EQ(pipads::BlendHandling(true,false,false,z).Total(),both.hip);
        CHECK_EQ(pipads::BlendHandling(false,true,false,z).Total(),both.iron);
        const auto pip = pipads::BlendHandling(true,true,true,z);
        CHECK_EQ(pip.iron,0.f);
        CHECK_EQ(pip.scope,both.iron);
        CHECK_EQ(pip.Ordinary(),both.hip);
        CHECK_EQ(pipads::BlendHandling(false,false,true,z).Total(),pip.scope);
    }
    CHECK_EQ(pipads::BlendHandling(true,true,false,-1.f).hip,1.f);
    CHECK_EQ(pipads::BlendHandling(true,true,false,2.f).iron,1.f);
}

TEST(ClassicHandling, EyeIsSharedOutsideAdsAndReturnsAfterTurn)
{
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::FollowView freeView;
        pipads::ClassicRig hip;
        pipads::Input input{};
        input.body = false;
        for (int frame=0; frame<=fps*4; ++frame)
        {
            const float s = (std::min)(1.f,float(frame)*dt*2.f);
            const float h = -1.6f*s;
            const float p = .65f*s;
            freeView.Update(h,p,dt,25.f,0.f);
            hip.Update(input,dt,h,p,1.f,false,25.f,0.f);
            CHECK_EQ(hip.eye.heading,freeView.heading);
            CHECK_EQ(hip.eye.pitch,freeView.pitch);
            CHECK_EQ(hip.eye.roll,freeView.roll);
            CHECK_EQ(hip.eye.hipX,freeView.hipX);
            CHECK_EQ(hip.eye.hipY,freeView.hipY);
            CHECK(std::abs(freeView.hipX) <= .025001f);
            CHECK(std::abs(freeView.hipY) <= .013751f);
            if (frame == fps/2)
            {
                CHECK(freeView.heading > h);
                CHECK(freeView.pitch < p);
                CHECK(std::abs(freeView.roll) > .001f);
                CHECK(std::abs(freeView.hipX) > .001f);
                CHECK(std::abs(freeView.hipY) > .0001f);
            }
        }
        CHECK_NEAR(freeView.heading,-1.6f,.001f);
        CHECK_NEAR(freeView.pitch,.65f,.001f);
        CHECK_NEAR(freeView.roll,0.f,.001f);
        CHECK_NEAR(freeView.hipX,0.f,.0001f);
        CHECK_NEAR(freeView.hipY,0.f,.0001f);
    }
}

TEST(ClassicHandling, PreserveScreenRayAcrossProjections)
{
    constexpr float halfRad = .00872664625997f;
    for (float world : {45.f,70.f,90.f})
        for (float hud : {.45f,.8f,1.f,38.f,75.f})
            for (float angle : {-.9f,-.2f,.1f,.85f})
            {
                const float ratio = pipads::HudRayRatio(world,hud);
                const float z = std::cos(angle);
                const float d = z+pipads::RayCorrection(ratio,z,0.f);
                const float hfov = hud <= 1.f ? hud*world : hud;
                const float screen = std::sin(angle)/(z*std::tan(world*halfRad));
                CHECK_NEAR(std::sin(angle)/(d*std::tan(hfov*halfRad)),screen,1.e-5f);
                CHECK_EQ(pipads::RayCorrection(ratio,z,1.f),0.f);
                CHECK_EQ(pipads::RayCorrection(ratio,-z,0.f),0.f);
            }
    CHECK_EQ(pipads::HudRayRatio(0.f,.6f),1.f);
}

TEST(ClassicHandling, ManualLoweringUsesItsOwnRate)
{
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::LowReady fast, normal;
        fast.Toggle(true);
        normal.Toggle(true);
        for (int i=0; i<fps/10; ++i)
        {
            fast.Step(true,dt,.2f);
            normal.Step(true,dt,.3f);
        }
        CHECK(fast.phase > normal.phase);
        CHECK_NEAR(normal.phase,1.f-std::pow(1.f-2.5f/(60.f*.3f),6.f),1.e-5f); // the 60 FPS curve at every rate
        for (int i=0; i<fps; ++i) normal.Step(false,dt,.3f);
        CHECK(!normal.Active());
    }
}

TEST(ClassicHandling, LoweringIsReversibleAndConsumesRaisePress)
{
    pipads::LowReady pose;
    pose.Toggle(false);
    CHECK(!pose.Active());
    CHECK(!pose.RaiseForFire());
    pose.Toggle(true);
    CHECK(pose.Active());
    const float a = pose.Step(true,.05f,.25f);
    CHECK(a > 0.f && a < 1.f);
    CHECK_EQ(pose.Step(true,0.f,.25f),a);
    pose.Toggle(true);
    CHECK_NEAR(pose.Step(true,.05f,.25f),a*(1.f-a),1.e-6f);
    for (int i=0; i<10; ++i) pose.Step(true,.05f,.25f);
    CHECK(!pose.Active());
    pose.Toggle(true);
    for (int i=0; i<12; ++i) pose.Step(true,.05f,0.f);
    CHECK_EQ(pose.phase,1.f);
    // The first press raises the weapon. The next one fires, long before the pose has settled.
    CHECK(pose.RaiseForFire());
    CHECK(!pose.requested && pose.Active());
    CHECK(!pose.RaiseForFire());
    for (int i=0; i<12; ++i) pose.Step(true,.05f,0.f);
    CHECK(!pose.Active() && !pose.RaiseForFire());
    pose.Toggle(true);
    pose.Step(true,.05f,.25f);
    for (int i=0; i<10; ++i) pose.Step(false,.05f,.25f);
    CHECK(!pose.Active());
}

TEST(ClassicHandling, AimingFromSafeDoesNotEatTheShot)
{
    // ActorInput clears the request on the aim press. The pose is still down when fire follows.
    pipads::LowReady low;
    low.Draw(true);
    low.requested = false;
    low.Step(true,1.f/60.f,.3f);
    CHECK(low.phase > .8f);
    CHECK(!low.RaiseForFire());
}

TEST(ClassicHandling, LoweringTakesTheSameTimeAtEveryFrameRate)
{
    for (float duration : {.2f,.3f,.5f})
    {
        // The approved feel, as it was at 60 FPS.
        const float reference = std::pow(1.f-2.5f/(60.f*duration),18.f);
        for (int fps : {20,30,60,120,240})
        {
            pipads::LowReady low;
            low.Draw(true);
            low.requested = false;
            for (int i=0; i<fps*3/10; ++i) low.Step(true,1.f/float(fps),duration);
            CHECK(reference < .01f ? low.phase == 0.f : std::abs(low.phase-reference) < 1.e-4f);
        }
    }
    CHECK_EQ(pipads::LowReadyResponse(0.f,.3f),0.f);
    CHECK_NEAR(pipads::LowReadyResponse(1.f/60.f,.0011f),.95f,1.e-5f); // a tiny weapon_lower_speed stays stable
}

TEST(ClassicHandling, AttachmentMenuRaisesTheWeaponAndKeepsTheChoice)
{
    constexpr float dt = 1.f/60.f;
    pipads::LowReady low;
    low.Draw(true);
    for (int i=0; i<60; ++i)
    {
        low.Menu(true,false,1.f,true);
        low.Step(true,dt,.3f);
        low.carry.Step(low.Wanted(),0.f,0.f,0.f,dt);
    }
    CHECK_EQ(low.phase,0.f);
    CHECK(!low.carry.lowered);
    // Safe is still the player's stance: NPCs accept it and the HUD keeps stepping the pose.
    CHECK(low.requested && low.Active() && low.LoweredForMeet(false,false));
    // Without the inspect pose there is no closing motion to follow.
    for (int i=0; i<60; ++i)
    {
        low.Menu(false,false,1.f,true);
        low.Step(true,dt,.3f);
    }
    CHECK_EQ(low.phase,1.f);
    // A weapon that was up before the menu stays up after it.
    low = {};
    low.Menu(true,false,1.f,true);
    low.Step(true,dt,.3f);
    low.Menu(false,true,.5f,true);
    low.Step(true,dt,.3f);
    CHECK(!low.returning && !low.Active());
}

TEST(ClassicHandling, ReturnFromTheMenuFollowsItsClosingMotion)
{
    for (int fps : {30,60,240})
    {
        const float dt = 1.f/float(fps);
        pipdlssg::InspectMotion motion;
        pipads::LowReady low;
        low.Draw(true);
        const auto frame = [&](bool open)
        {
            motion.advance(open,dt,4.f);
            low.Menu(open,motion.closing(),motion.lowering(),motion.caught());
            low.Step(true,dt,.3f);
            low.carry.Step(low.Wanted(),0.f,0.f,0.f,dt);
        };
        for (int i=0; i<fps; ++i) frame(true);
        CHECK_EQ(low.phase,0.f);
        float previous = 0.f;
        for (int i=0; i<fps; ++i)
        {
            frame(false);
            CHECK(low.phase >= previous);
            previous = low.phase;
            // The weapon swings back first and goes down at the end, with the kick at the catch.
            if (motion.closing() && motion.phase < .3f) CHECK_EQ(low.phase,0.f);
            if (motion.closing() && motion.phase < motion.contact) CHECK(!low.carry.lowered);
        }
        CHECK_EQ(low.phase,1.f);
        CHECK(!low.returning && low.carry.lowered);
    }
}

TEST(ClassicHandling, ReturnFromTheMenuCanBeInterrupted)
{
    constexpr float dt = 1.f/60.f;
    pipads::LowReady low;
    low.Draw(true);
    // Closed while the weapon was still on its way up: go on from there, without a jump.
    for (int i=0; i<6; ++i)
    {
        low.Menu(true,false,1.f,true);
        low.Step(true,dt,.3f);
    }
    const float from = low.phase;
    CHECK(from > .2f && from < .8f);
    low.Menu(false,true,0.f,false);
    CHECK_NEAR(low.Step(true,dt,.3f),from,1.e-6f);
    low.Menu(false,true,.5f,true);
    CHECK_NEAR(low.Step(true,dt,.3f),from+(1.f-from)*.5f,1.e-6f);
    // Fire raises the weapon from the displayed pose. Lowering again does not pick the motion up.
    const float shown = low.phase;
    CHECK(low.RaiseForFire());
    low.Menu(false,true,.6f,true);
    CHECK(low.Step(true,dt,.3f) < shown);
    const float raised = low.phase;
    low.Toggle(true);
    low.Menu(false,true,.9f,true);
    CHECK(low.Step(true,dt,.3f) < raised+.2f);
}

TEST(ClassicHandling, LowReadyIsPerItemAndOptional)
{
    pipads::LowReady first, second;
    first.Toggle(true);
    first.Step(true,.05f,.3f);
    first.Holster(true);
    first.Holster(true);
    CHECK(first.requested);
    CHECK(!second.requested);
    CHECK_EQ(first.phase,0.f);
    CHECK(first.Step(true,.01f,.3f) > 0.f);
    first.Holster(false);
    CHECK(!first.Active());
    CHECK(!first.RaiseForFire());
}

TEST(ClassicHandling, AlternateAtRestOnlyPreselectsNextAim)
{
    pipads::Cant rifle, other;
    pipads::LowReady safe;
    safe.requested = true;
    CHECK(rifle.Preselect(false));
    rifle.Release(true,false);
    CHECK(rifle.preferred && !rifle.active && !other.preferred);
    CHECK(safe.requested && rifle.phase == 0.f && rifle.settle.Sample().roll == 0.f);
    CHECK(!rifle.Preselect(true));
    rifle.Begin();
    CHECK(!rifle.Preselect(false));
    rifle.Holster();
    CHECK(rifle.Preselect(false));
    CHECK(!rifle.active && !rifle.preferred);
}

TEST(ClassicHandling, AimSettleFollowsTheActualHandPose)
{
    using Hit = pipads::AimSettle;
    using M = Hit::Mode;
    for (int fps : {30,60,120,240})
    for (float duration : {.18f,.25f,.48f})
    for (float rate : {.5f,1.f,1.8f})
    for (auto from : {M::Rest,M::Scope,M::Iron,M::Cant})
    for (auto to : {M::Rest,M::Scope,M::Iron,M::Cant})
    {
        const float dt = 1.f/float(fps);
        const auto normal = [](M m) { return m == M::Scope || m == M::Iron; };
        pipads::Cant grip;
        pipmount::Controller path;
        for (int n=0;n<2*fps;++n)
            path.Step(normal(from),dt,duration,rate);
        Hit hit;
        hit.mode = from;
        grip.phase = from == M::Cant ? 1.f : 0.f;
        hit.Step(from,dt,grip.Blend(),normal(from) ? 1.f : 0.f);
        grip.active = to == M::Cant;
        const bool keep = normal(from) && to == M::Cant;
        const bool changes = from != to && (from == M::Cant || to == M::Cant ||
            (from == M::Scope && to == M::Rest) || (from == M::Rest && to == M::Scope));
        float high = 0.f, low = 0.f, start = -1.f, previous = -1.f;
        for (int i=1;i<=2*fps;++i)
        {
            grip.Step(dt,duration);
            path.Step(normal(to),dt,duration,rate);
            const float mount = (std::min)(path.frame.lateral,path.frame.vertical);
            const float weight = Hit::Weight(to,grip.Blend(),mount);
            hit.Step(to,dt,grip.Blend(),mount);
            const auto value = hit.Sample();
            if (hit.impulse.roll != 0.f && start < 0.f)
            {
                start = float(i)*dt-hit.age;
                if (keep)
                {
                    CHECK_NEAR(start,.315f,.00001f);
                    CHECK_EQ(hit.impulse.wristLag,.05f);
                }
                else
                {
                    CHECK(previous < .92f && weight >= .92f);
                    CHECK_EQ(hit.impulse.wristLag,0.f);
                    if (duration == .25f && fps >= 60 && (from == M::Rest || to == M::Rest) &&
                        (from == M::Cant || to == M::Cant))
                        CHECK(start > .195f && start < .216f);
                }
            }
            if (keep && float(i)*dt < .365f) CHECK_EQ(value.roll,0.f);
            previous = weight;
            high = (std::max)(high,value.roll);
            low = (std::min)(low,value.roll);
            hit.Step(to,0.f,0.f,0.f);
            CHECK_EQ(hit.Sample().roll,value.roll);
        }
        CHECK_EQ(hit.Sample().roll,0.f);
        CHECK_EQ(hit.Sample().y,0.f);
        if (!changes) CHECK_EQ(high-low,0.f);
        else
        {
            CHECK(start > 0.f && high > .003f && low < -.003f);
            CHECK(high-low < .05f);
            if (from != M::Rest && to != M::Rest)
                CHECK(high-low < .025f);
            else
                CHECK(high-low > .025f);
        }
    }
}

TEST(ClassicHandling, SettleDoesNotReplayOnReversalOrHolster)
{
    using M = pipads::AimSettle::Mode;
    pipads::Cant rifle;
    auto& hit = rifle.settle;
    const float dt = 1.f/120.f;
    hit.Step(M::Cant,dt,.03f,0.f);
    hit.Step(M::Rest,dt,0.f,0.f);
    for (int i=0;i<120;++i)
    {
        hit.Step(M::Rest,dt,0.f,0.f);
        CHECK_EQ(hit.Sample().roll,0.f);
    }
    // A long wait in a partial pose cannot start the second animation.
    for (int i=0;i<120;++i)
    {
        hit.Step(M::Cant,dt,.8f,0.f);
        CHECK_EQ(hit.Sample().y,0.f);
    }
    hit.Step(M::Rest,dt,.25f,0.f);
    CHECK_EQ(hit.Sample().roll,0.f);
    hit.Step(M::Rest,dt,.05f,0.f);
    for (int i=0;i<6;++i) hit.Step(M::Rest,dt,0.f,0.f);
    CHECK(hit.Sample().roll < -.01f);
    rifle.Holster();
    CHECK_EQ(hit.Sample().roll,0.f);
    hit.Step(M::Scope,dt,0.f,1.f);
    hit.Step(M::Cant,dt,.2f,.9f);
    hit.Step(M::Cant,.5f,1.f,0.f);
    for (int i=0;i<120;++i)
    {
        hit.Step(M::Cant,dt,1.f,0.f);
        CHECK_EQ(hit.Sample().roll,0.f);
    }
}

TEST(ClassicHandling, CantKeepsOnlyThePreferredModeBetweenUses)
{
    pipads::Cant rifle, other;
    CHECK(!rifle.CanSwitch(false));
    CHECK(rifle.CanSwitch(true));
    rifle.Begin();
    rifle.Step(.125f,.25f);
    CHECK_NEAR(rifle.Blend(),.5f,.0001f);
    rifle.Release(true,false);
    CHECK(rifle.active && rifle.CanSwitch(false));
    rifle.Step(.5f,.25f);
    CHECK_EQ(rifle.Blend(),1.f);
    rifle.Release(false,false);
    CHECK(!rifle.active && rifle.preferred && !rifle.CanSwitch(false));
    rifle.Begin();
    rifle.Release(false,true);
    CHECK(rifle.active);
    rifle.Holster();
    CHECK_EQ(rifle.Blend(),0.f);
    CHECK(rifle.preferred && !rifle.active && !rifle.CanSwitch(false));
    CHECK(!other.preferred);
    rifle.Begin();
    rifle.Normal();
    CHECK(!rifle.active && !rifle.preferred);
}

TEST(ClassicHandling, CantUsesSixtyPercentIncludingTheSharedBase)
{
    CHECK_NEAR(pipads::CantDispersion(10.f,1.f),4.6f,1.e-6f);
    for (float base : {0.f,.3f,1.f})
    {
        const float total = base + pipads::CantDispersion(10.f-base,1.f-base);
        CHECK_NEAR(total,4.6f,1.e-6f);
        CHECK_EQ(pipads::CantDispersion(base,base),base);
    }
}

TEST(ClassicHandling, HipFilterAttenuatesSpikesWithoutPermanentDrift)
{
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::HipFilter x, y;
        const float impulse = 2.f*dt;
        const float held = x.Step(impulse,dt);
        CHECK(held > .1f*impulse && held < .65f*impulse);
        CHECK_NEAR(y.Step(-impulse,dt),-held,1.e-6f);
        for (int i=0; i<fps; ++i) x.Step(impulse,dt);
        CHECK(x.held < .4f*held);
        for (int i=0; i<fps; ++i) x.Step(0.f,dt);
        CHECK_NEAR(x.held,0.f,1.e-6f);
        CHECK(x.Step(.8f,dt) <= .025f);
        CHECK_EQ(x.Step(.8f,.2f),0.f);
        CHECK_EQ(x.previous,0.f);
    }
}

TEST(ClassicHandling, CantTransfersHipWeightToAdsWithoutOpticalZoom)
{
    const auto full = pipads::BlendHandling(true,false,true,0.f,1.f);
    CHECK_EQ(full.hip,0.f);
    CHECK_EQ(full.scope,0.f);
    CHECK_EQ(full.canted,1.f);
    CHECK_EQ(full.Ordinary(),1.f);
    CHECK_EQ(pipads::BlendHandling(false,false,false,0.f,1.f).canted,1.f);
    for (int i=0; i<=100; ++i)
    {
        const float u = float(i)*.01f;
        const auto blend = pipads::BlendHandling(true,true,false,u,1.f-u);
        CHECK_NEAR(blend.Total(),1.f,1.e-6f);
        CHECK_NEAR(blend.iron+blend.canted,1.f-blend.hip,1.e-6f);
        CHECK_EQ(blend.scope,0.f);
    }
}

TEST(ClassicHandling, IronReturnOnlyAcceleratesTheClosingEyeOffset)
{
    for (int fps : {60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::FollowView normal, quick;
        float peak = 0.f;
        bool faster = false;
        for (int i=0; i<fps*3; ++i)
        {
            const float t = (std::min)(.4f,dt*float(i));
            normal.Update(-t,.3f*t,dt,25.f,1.f,1.f);
            quick.Update(-t,.3f*t,dt,25.f,1.f,1.5f);
            CHECK_EQ(normal.x,normal.ironX);
            CHECK_EQ(normal.y,normal.ironY);
            CHECK_EQ(quick.x,normal.x);
            CHECK_EQ(quick.y,normal.y);
            CHECK_EQ(quick.roll,normal.roll);
            CHECK_EQ(quick.heading,normal.heading);
            CHECK_EQ(quick.pitch,normal.pitch);
            CHECK_EQ(quick.extra.x,normal.extra.x);
            CHECK_EQ(quick.hipX,normal.hipX);
            CHECK(std::abs(quick.ironX) <= .006001f && std::abs(quick.ironY) <= .003301f);
            peak = (std::max)(peak,std::abs(quick.ironX));
            if (t >= .4f && std::abs(normal.x) > .0005f && std::abs(quick.ironX) < .75f*std::abs(normal.x))
                faster = true;
        }
        CHECK(peak > .005f);
        CHECK(faster);
        CHECK(std::abs(quick.ironX) < .00001f);
        CHECK(std::abs(quick.ironY) < .00001f);
    }
}

TEST(ClassicHandling, HipFlickReversesLeadAndRollAfterMouseStops)
{
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::HipTurn turn;
        for (int i=0; i<fps/10; ++i)
            turn.Step(5.f*dt,0.f,dt,1.f,.65f,1.3f);
        CHECK(turn.yaw.x > .02f && turn.yaw.x < .05f);
        CHECK(turn.roll.x < -.06f && turn.roll.x > -.095f);
        float recoilYaw = 0.f, recoilRoll = 0.f;
        for (int i=0; i<fps*2; ++i)
        {
            turn.Step(0.f,0.f,dt,1.f,.65f,1.3f);
            recoilYaw = (std::min)(recoilYaw,turn.yaw.x);
            recoilRoll = (std::max)(recoilRoll,turn.roll.x);
            if (i >= fps/2)
            {
                CHECK(std::abs(turn.yaw.x) < .001f);
                CHECK(std::abs(turn.roll.x) < .001f);
            }
        }
        CHECK(recoilYaw < -.001f && recoilYaw > -.003f);
        CHECK(recoilRoll > .004f && recoilRoll < .008f);
        CHECK_NEAR(turn.yaw.x,0.f,.00001f);
        CHECK_NEAR(turn.roll.x,0.f,.00001f);
        CHECK_EQ(turn.pitch.x,0.f);
        turn.Step(.04f,0.f,dt,1.f,1.f,1.f);
        turn.Step(.04f,0.f,.5f,1.f,1.f,1.f);
        CHECK_EQ(turn.yaw.x,0.f);
        CHECK_EQ(turn.roll.v,0.f);
    }
}

TEST(ClassicHandling, SafeLagsEyesKeepsSprintAndReboundsBothWays)
{
    pipads::LowReady low;
    auto& carry = low.carry;
    const float dt = 1.f/120.f;
    low.Toggle(true);
    low.Step(true,dt,.3f);
    carry.Step(low.requested,0.f,3.13f,0.f,dt);
    CHECK(carry.roll.v < 0.f && carry.yaw.v > 0.f);
    const auto first = carry.seed;
    carry.Step(true,0.f,-3.13f,1.3f,dt);
    CHECK(carry.heading < -3.13f && carry.heading > -3.16f);
    CHECK(carry.pitch > 0.f && carry.pitch < .1f);
    for (int i=0; i<180; ++i)
    {
        low.Step(true,dt,.3f);
        carry.Step(low.requested,1.f,-2.f,1.3f,dt);
    }
    CHECK_EQ(carry.sprint,1.f);
    CHECK(low.requested && low.phase == 1.f);
    CHECK(carry.pitch < .3f);
    CHECK_EQ(carry.seed,first);
    for (int i=0; i<30; ++i) carry.Step(true,0.f,-2.f,1.3f,dt);
    CHECK_EQ(carry.sprint,0.f);
    CHECK(low.requested);
    low.Toggle(true);
    carry.Step(false,0.f,-2.f,0.f,dt);
    CHECK(carry.roll.v > 0.f && carry.yaw.v < 0.f);
    CHECK(carry.seed != first);
    for (int i=0; i<80; ++i)
    {
        low.Step(true,dt,.3f);
        carry.Step(false,0.f,-2.f,0.f,dt);
    }
    CHECK(carry.remaining > 0.f);
    CHECK(!low.RaiseForFire());
    low.Holster(true);
    CHECK(!carry.following && carry.remaining == 0.f && carry.roll.v == 0.f);
}

TEST(ClassicHandling, SafeTurnCushionSoftensEvenASingleFrameTurn)
{
    using pipads::Carry;
    for (float sign : {-1.f,1.f})
    {
        constexpr float dt = 1.f/60.f;
        float previous = .42f;
        for (int strength=0; strength<=100; ++strength)
        {
            Carry body;
            body.Follow(0.f,0.f,dt,strength);
            body.Follow(sign*.03f,0.f,dt,strength);
            CHECK_EQ(body.safeHeading,body.heading);
            body.Follow(sign,0.f,dt,strength);
            const float lag = sign*(sign-body.safeHeading);
            CHECK(lag > 0.f && lag <= previous+1.e-6f);
            CHECK_NEAR(sign*(sign-body.heading),.42f,1.e-6f);
            if (strength == 0) CHECK_EQ(body.safeHeading,body.heading);
            if (strength == Carry::defaultTurnCushion) CHECK(lag < .2f);
            previous = lag;
            body.Follow(-sign,0.f,dt,0);
            CHECK_EQ(body.safeHeading,body.heading);
            CHECK_EQ(body.dampedYaw,0.f);
        }
    }
}

TEST(ClassicHandling, SafeTurnCushionTracksTheEyeAcrossWrapSprintAndRecovery)
{
    for (int fps : {30,60,120,240})
    for (float sign : {-1.f,1.f})
    for (int setting : {pipads::Carry::defaultTurnCushion,100})
    {
        pipads::Carry body, weapon, original;
        const float dt = 1.f/float(fps);
        const float limit = setting == 100 ? .23f : .306f;
        float last = 0.f;
        for (int i=0; i<=2*fps; ++i)
        {
            const float eye = std::remainder(sign*(3.f+8.f*float((std::min)(i,fps))*dt),6.2831853f);
            original.Follow(eye,.4f,dt);
            body.Follow(eye,.4f,dt,setting);
            weapon.Step(true,1.f,eye,.4f,dt,setting);
            CHECK_EQ(weapon.safeHeading,body.safeHeading);
            CHECK_EQ(body.heading,original.heading);
            CHECK_EQ(weapon.pitch,original.pitch);
            const float lag = sign*(eye-body.safeHeading);
            CHECK(lag >= -1.e-6f && lag <= limit+1.e-6f);
            if (i <= fps) CHECK(lag >= last-1.e-6f);
            else CHECK(lag <= last+1.e-6f);
            if (i == fps)
            {
                CHECK_EQ(weapon.sprint,1.f);
                CHECK_NEAR(sign*(eye-body.heading),.42f,1.e-6f);
                CHECK_NEAR(lag,limit,1.e-5f);
            }
            last = lag;
        }
        CHECK(last < .0001f);
        weapon.Rest();
        CHECK_EQ(weapon.safeHeading,0.f);
        CHECK_EQ(weapon.dampedYaw,0.f);
    }
}

TEST(ClassicHandling, SlowHipCorrectionsDoNotExciteSprings)
{
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::HipTurn turn;
        for (int i=0; i<fps; ++i)
        {
            const float dx = (i<fps/2 ? 1.f : -1.f)*dt;
            turn.Step(dx,.8f*dt,dt,1.f,.65f,1.3f);
            CHECK_EQ(turn.yaw.x,0.f);
            CHECK_EQ(turn.pitch.x,0.f);
            CHECK_EQ(turn.roll.x,0.f);
            CHECK_EQ(turn.yaw.v,0.f);
            CHECK_EQ(turn.pitch.v,0.f);
            CHECK_EQ(turn.roll.v,0.f);
        }
        for (int i=0; i<fps/5; ++i)
            turn.Step(0.f,-4.f*dt,dt,1.f,.65f,1.3f);
        CHECK(turn.pitch.x < -.01f);
    }
}

TEST(ClassicHandling, SafeDrawOverridesMemoryOnlyOnActivation)
{
    pipads::LowReady low;
    for (bool remember : {false,true})
    {
        low.Holster(false);
        low.Draw(false);
        CHECK(!low.Active());
        low.Draw(true);
        CHECK(low.requested && low.carry.lowered);
        CHECK_EQ(low.phase,1.f);
        CHECK(low.RaiseForFire());
        CHECK(!low.requested);
        low.Holster(remember);
        low.Draw(true);
        CHECK(low.requested);
        low.Holster(remember);
        low.Draw(false);
        CHECK_EQ(low.requested,remember);
    }
}

TEST(ClassicHandling, SafeTracksTheSprintClipInsteadOfTheSprintKey)
{
    using pipads::Carry;
    for (int fps : {30,60,120,240})
    {
        Carry carry;
        const int frames = 13*fps/30;
        const float dt = 1.f/float(fps);
        for (int i=0; i<=frames; ++i)
        {
            const float t = float(i)/float(frames);
            const float previous = carry.sprint;
            carry.Step(true,Carry::SprintWeight(t,true),0.f,0.f,dt);
            CHECK(carry.sprint >= previous);
            if (t <= .3f) CHECK(carry.sprint < .16f);
            CHECK_NEAR(carry.sprint,Carry::SprintWeight(1.f-t,false),1.e-5f);
        }
        CHECK_EQ(carry.sprint,1.f);
        for (int i=0; i<=frames; ++i)
        {
            const float previous = carry.sprint;
            carry.Step(true,Carry::SprintWeight(float(i)/float(frames),false),0.f,0.f,dt);
            CHECK(carry.sprint <= previous);
        }
        CHECK_EQ(carry.sprint,0.f);
        CHECK(carry.lowered);
    }
}

TEST(ClassicHandling, CantSavePreservesAddonsAndRestoresSelectionPerItem)
{
    pipads::Cant rifle, other;
    for (int bits=0; bits<128; ++bits)
    {
        const auto addons = static_cast<unsigned char>(bits);
        rifle.Begin();
        rifle.Step(.5f,.25f);
        const auto saved = rifle.PackAddons(addons);
        rifle.Normal();
        CHECK_EQ(rifle.PackAddons(addons),addons);
        CHECK_EQ(rifle.RestoreAddons(saved),addons);
        CHECK(rifle.preferred && !rifle.active && rifle.phase == 0.f);
        CHECK(!other.preferred);
        // A pre-change save has no preference bit, even after playing in cant.
        rifle.Begin();
        CHECK_EQ(rifle.RestoreAddons(addons),addons);
        CHECK(!rifle.preferred && !rifle.active && rifle.phase == 0.f);
    }
}

TEST(ClassicHandling, CantFramesSharedModelsIndependentlyOfScopeDepth)
{
    using pipads::FrameForCant;
    const auto g36 = FrameForCant("wpn_g36_hud.ogf",-.0968f);
    CHECK_NEAR(g36.x,-.0355f,.00001f);
    CHECK_NEAR(g36.y,-.0422f,.00001f);
    CHECK_NEAR(g36.z,-.0848f,.00001f);
    CHECK_EQ(FrameForCant("wpn_svd_hud.ogf",.156483f).z,FrameForCant("wpn_svd_hud.ogf",.255642f).z);
    CHECK_EQ(FrameForCant("wpn_sig550_hud",.108071f).z,FrameForCant("wpn_sig550_hud",.061382f).z);
    CHECK_EQ(FrameForCant("wpn_lr300_hud.ogf",0.f).z,FrameForCant("wpn_lr300_hud.ogf",.030622f).z);
    CHECK_EQ(FrameForCant("wpn_l85_hud.ogf",.0044f).z,.0044f);
    CHECK(FrameForCant("other",.1f).z < .1f);
}

TEST(ClassicHandling, StowingKeepsPartialAndFullSafeUntilTheEndOfTheClip)
{
    for (bool remember : {false,true})
    {
        for (float initial : {.35f,1.f})
        {
            pipads::LowReady low;
            low.Toggle(true);
            low.phase = initial;
            low.carry.lowered = true;
            low.carry.sprint = .38f;
            low.BeginHide(remember);
            CHECK(low.stowing && low.carry.lowered);
            CHECK_EQ(low.phase,initial);
            CHECK_EQ(low.carry.sprint,.38f);
            CHECK_EQ(low.requested,remember);
            low.Holster(remember);
            CHECK(!low.stowing && !low.carry.lowered);
            CHECK_EQ(low.phase,0.f);
            CHECK_EQ(low.requested,remember);
        }
    }
    pipads::LowReady hip;
    hip.BeginHide(true);
    CHECK(!hip.stowing && !hip.Active());
}

TEST(ClassicHandling, MeetUsesSafeStanceWithoutWaitingForTheAnimation)
{
    pipads::LowReady low;
    CHECK(!low.LoweredForMeet(false,false));
    low.Toggle(true);
    CHECK(low.LoweredForMeet(false,false));
    CHECK(!low.LoweredForMeet(true,false));
    CHECK(!low.LoweredForMeet(false,true));
    low.Step(true,.05f,.3f);
    low.Toggle(true);
    CHECK(low.Active() && !low.LoweredForMeet(false,false));
    low.Draw(true);
    CHECK(low.LoweredForMeet(false,false));
    CHECK(low.RaiseForFire());
    CHECK(!low.LoweredForMeet(false,false));
    low.Draw(true);
    low.BeginHide(false);
    CHECK(low.LoweredForMeet(false,false));
    low.Holster(false);
    CHECK(!low.LoweredForMeet(false,false));
}

TEST(ClassicHandling, UnarmedMouseGainIsBoundedAndNeutralAtOne)
{
    CHECK_EQ(pipads::UnarmedSensitivity(1.f),1.f);
    CHECK_EQ(pipads::UnarmedSensitivity(.01f),.25f);
    CHECK_EQ(pipads::UnarmedSensitivity(1.25f),1.25f);
    CHECK_EQ(pipads::UnarmedSensitivity(5.f),3.f);
}

TEST(ClassicHandling, GrozaSleeveMovesOnlyInsideTheFrameOrOnTheCantedRight)
{
    CHECK(pipads::GrozaHud("weapons/groza/wpn_groza_hud.ogf"));
    CHECK(!pipads::GrozaHud("wpn_g36_hud.ogf"));
    constexpr float tangent = .514f;
    const pipdlssg::StockPoint idle{-.28f,-.037f,.063f}, turn{-.086f,-.037f,.274f};
    const auto rest = pipads::SleeveShift(idle,tangent,16.f/9.f,1.f,0.f);
    CHECK_EQ(rest.y,0.f);
    CHECK_EQ(rest.z,0.f);
    const auto away = pipads::SleeveShift(turn,tangent,16.f/9.f,1.f,0.f);
    CHECK_EQ(away.x,0.f);
    CHECK(away.y < 0.f && away.z < 0.f);
    CHECK_NEAR(turn.y+away.y+tangent*(turn.z+away.z),-.112f,.00001f);
    const auto half = pipads::SleeveShift(turn,tangent,16.f/9.f,.5f,0.f);
    CHECK_NEAR(half.y,.5f*away.y,.00001f);
    const auto ads = pipads::SleeveShift(turn,tangent,16.f/9.f,0.f,0.f);
    CHECK_EQ(ads.y,0.f);
    CHECK_EQ(ads.z,0.f);
    const auto right = pipads::SleeveShift(idle,tangent,16.f/9.f,0.f,1.f);
    CHECK_EQ(right.y,-.08f);
    CHECK_EQ(right.z,0.f);
}

TEST(ClassicHandling, HipSpringControlsSeparateDriveAndSettling)
{
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::HipSettings low{}, high{}, damp{}, stiff{};
        low.sensitivity = .5f;
        high.sensitivity = 2.f;
        damp.damping = 1.65f;
        stiff.stiffness = 2.f;
        pipads::HipTurn regular, quiet, eager, heavy, fast;
        for (int i=0; i<fps/3; ++i)
        {
            quiet.Step(2.f*dt,0.f,dt,1.f,1.f,1.f,low);
            eager.Step(1.f*dt,0.f,dt,1.f,1.f,1.f,high);
        }
        CHECK_EQ(quiet.roll.x,0.f);
        CHECK(eager.roll.x < -.005f);
        // Compare equal durations. At 240 Hz the first filtered sample of
        // this flick is only 1.24 rad/s, still inside the quiet zone.
        for (int i=0; i<fps/30; ++i)
        {
            regular.Step(6.f*dt,0.f,dt,1.f,1.f,1.f);
            heavy.Step(6.f*dt,0.f,dt,1.f,1.f,1.f,damp);
            fast.Step(6.f*dt,0.f,dt,1.f,1.f,1.f,stiff);
            if (fps == 240 && i == 0) CHECK_EQ(regular.yaw.x,0.f);
        }
        CHECK_NEAR(regular.horizontal,5.058322f,.00001f);
        CHECK(regular.yaw.x > 0.f);
        CHECK(heavy.yaw.x < regular.yaw.x);
        CHECK(fast.yaw.x > regular.yaw.x);
        CHECK_EQ(heavy.horizontal,regular.horizontal);
        CHECK_EQ(fast.horizontal,regular.horizontal);
        for (int i=0; i<fps*2; ++i)
            heavy.Step(0.f,0.f,dt,1.f,1.f,1.f,damp);
        CHECK_NEAR(heavy.yaw.x,0.f,.00001f);
        CHECK_NEAR(heavy.roll.x,0.f,.00001f);
    }
}

TEST(ClassicHandling, SwitchingItemsKeepsOneContinuousEye)
{
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f/float(fps);
        pipads::FollowView shared, uninterrupted;
        pipads::Carry body;
        pipads::Input input{};
        input.body = false;
        for (int frame=0; frame<fps; ++frame)
        {
            const float h = -1.8f*float(frame)*dt;
            const float p = .5f*float(frame)*dt;
            uninterrupted.Update(h,p,dt,25.f,0.f);
            shared.Update(h,p,dt,25.f,0.f);
            body.Follow(shared.heading,shared.pitch,dt);
            if (frame % 3 == 0) continue; // detached HUD
            pipads::ClassicRig fresh;
            fresh.eye = shared;
            fresh.UpdatePose(input,dt,h,p,1.f,false);
            CHECK_EQ(fresh.eye.heading,uninterrupted.heading);
            CHECK_EQ(fresh.eye.pitch,uninterrupted.pitch);
            CHECK_EQ(fresh.eye.roll,uninterrupted.roll);
            CHECK_EQ(fresh.eye.hipX,uninterrupted.hipX);
            if (frame > fps/2)
            {
                CHECK(body.heading > shared.heading);
                CHECK(body.pitch < shared.pitch);
            }
        }
    }
}

TEST(ClassicHandling, SensitivityCanReverseWithoutResetting)
{
    pipads::LookMix mix;
    mix.Step(true,.016f);
    CHECK_EQ(mix.Weight(),1.f);
    mix.Step(false,.045f);
    CHECK_NEAR(mix.Weight(),.5f,.00001f);
    mix.Step(true,.015f);
    CHECK(mix.Weight() > .5f && mix.Weight() < 1.f);
    mix.Step(true,.05f);
    CHECK_EQ(mix.Weight(),1.f);
    mix.Step(false,.10f);
    CHECK_EQ(mix.Weight(),0.f);
}

TEST(ClassicHandling, GripUsesCantClockIncludingQuickReversals)
{
    for (int fps : {30,60,120,240})
    {
        pipads::Cant cant;
        cant.Begin();
        float rise{}, fall{1.f}, rate{3.f};
        const float dt = 1.f/float(fps);
        for (int frame=0; frame<fps; ++frame)
        {
            if (frame == fps/8 || frame == fps/2 || frame == fps*3/4)
            {
                if (cant.active) cant.End(); else cant.Begin();
                std::swap(rise,fall);
                rate = 3.f;
            }
            cant.Step(dt,.25f);
            cant.GripWeights(rise,fall,rate);
            CHECK_NEAR(rise+fall,1.f,1.e-6f);
            CHECK_NEAR(cant.active ? rise : fall,cant.Blend(),1.e-6f);
            CHECK(rise >= 0.f && fall >= 0.f);
            if (fall > .01f) CHECK(fall-rate*dt > 0.f);
        }
        CHECK_NEAR(cant.Blend(),0.f,1.e-5f);
    }
}

TEST(ClassicHandling, RightSleeveOnlyUsesTheCantedModelFamily)
{
    CHECK_EQ(pipads::CantArmWeight("wpn_groza_hud.ogf"),1.f);
    CHECK_EQ(pipads::CantArmWeight("wpn_l85_hud.ogf"),.90f);
    CHECK_EQ(pipads::CantArmWeight("weapons/svu/wpn_svu_hud"),.85f);
    CHECK_EQ(pipads::CantArmWeight("wpn_lr300_hud"),0.f);
    CHECK_EQ(pipads::CantArmWeight("wpn_sig550_hud"),0.f);
}

TEST(ClassicHandling, StaticGripDoesNotRestartOrCaptureActionAnimations)
{
    for (auto clip : {"gr_aim","oc_gloff_aim","owa_ak74u_aim","owa_sick_aim","owa_sick_gloff_aim"})
    {
        CHECK(pipads::StaticCantGrip("anm_idle_aim",clip,2));
        CHECK(pipads::StaticCantGrip("anm_idle_aim_empty_w_gl",clip,2));
        CHECK(!pipads::StaticCantGrip("anm_idle_aim",clip,12));
        CHECK(!pipads::StaticCantGrip("anm_idle_aim_start",clip,2));
        CHECK(!pipads::StaticCantGrip("anm_shoot_aim",clip,2));
        CHECK(!pipads::StaticCantGrip("anm_reload",clip,2));
    }
    CHECK(pipads::StaticCantGrip("anm_idle_aim","wpn_hand_pkm_siber_idle_aim",10));
    CHECK(!pipads::StaticCantGrip("anm_idle_aim","m4_idle_aim",2));
}
