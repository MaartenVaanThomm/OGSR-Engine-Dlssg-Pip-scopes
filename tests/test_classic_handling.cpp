#include "mini_test.h"
#include "../ogsr_engine/Include/classic_handling.h"
#include "../ogsr_engine/Include/pip_ads_classic.h"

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
        CHECK_NEAR(normal.phase,1.f-std::pow(1.f-2.5f*dt/.3f,float(fps/10)),1.e-5f);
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
    CHECK_NEAR(pose.Step(true,.05f,.25f),a*.5f,1.e-6f);
    for (int i=0; i<10; ++i) pose.Step(true,.05f,.25f);
    CHECK(!pose.Active());
    pose.Toggle(true);
    for (int i=0; i<10; ++i) pose.Step(true,.05f,0.f);
    CHECK_EQ(pose.phase,1.f);
    CHECK(pose.RaiseForFire());
    CHECK(!pose.requested);
    CHECK(pose.RaiseForFire());
    for (int i=0; i<10; ++i) pose.Step(true,.05f,0.f);
    CHECK(!pose.RaiseForFire());
    pose.Toggle(true);
    pose.Step(true,.05f,.25f);
    for (int i=0; i<10; ++i) pose.Step(false,.05f,.25f);
    CHECK(!pose.Active());
}
