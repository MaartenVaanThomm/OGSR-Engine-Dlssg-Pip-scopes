#include "mini_test.h"

#include "../ogsr_engine/Include/pip_ads_grip.h"
#include "../ogsr_engine/Include/pip_ads_mount.h"

#include <cmath>

using namespace pipads;

namespace
{
struct Vec { float x, y, z; };
struct Mat { Vec i, j, k, c; };

GripPose Pose(float x, float y, float z, float roll = 0.f)
{
    return {0.f,0.f,std::sin(.5f*roll),std::cos(.5f*roll),x,y,z};
}

// Groza, in metres: the hands carry the gun 10 cm between the aimed and the hip grip.
const GripPose aimedGrip = Pose(0.f,-.0807f,.2706f), hipGrip = Pose(.0737f,-.0902f,.3419f);

// The clip lasts longer than the lowering and swings out on the way.
GripPose Clip(float t)
{
    const float u = (std::min)(1.f,t/.53f), s = 1.f-(1.f-u)*(1.f-u);
    auto p = GripMix(aimedGrip,hipGrip,s);
    const float swing = std::sin(3.14159f*u);
    return GripMul(p,Pose(0.f,-.012f*swing,.02f*swing,.19f*swing));
}

GripReturn::Input Frame(bool zoomed, GripReturn::Clip clip, const GripPose& live, float lowered, float dt)
{
    GripReturn::Input in;
    in.item = 1;
    in.aiming = zoomed;
    in.clip = clip;
    in.live = live;
    in.lowered = lowered;
    in.aimed = aimedGrip;
    in.rest = hipGrip;
    in.dt = dt;
    return in;
}

pipmount::Controller Seat(float dt)
{
    pipmount::Controller c;
    for (float t=0.f; t<2.f; t+=dt) c.Step(true,dt,.25f,1.f);
    return c;
}

void Aim(GripReturn& path, float dt)
{
    for (int i=0; i<5; ++i) path.Step(Frame(true,GripReturn::Clip::Rest,aimedGrip,0.f,dt));
    CHECK(!path.Active());
}

// Distance from the straight line between both grips.
float OffLine(const GripPose& p)
{
    const float dx = hipGrip.px-aimedGrip.px, dy = hipGrip.py-aimedGrip.py, dz = hipGrip.pz-aimedGrip.pz;
    const float n = dx*dx+dy*dy+dz*dz;
    const float t = ((p.px-aimedGrip.px)*dx+(p.py-aimedGrip.py)*dy+(p.pz-aimedGrip.pz)*dz)/n;
    return GripDistance(p,Pose(aimedGrip.px+t*dx,aimedGrip.py+t*dy,aimedGrip.pz+t*dz));
}
} // namespace

TEST(PipAdsGrip, PoseMathMatchesTheEngineMatrices)
{
    for (const float a : {.1f,1.2f,2.6f,3.1f})
    {
        const auto p = GripMul(Pose(.1f,-.2f,.3f,a),GripPose{std::sin(.3f),0.f,0.f,std::cos(.3f),.05f,.02f,-.4f});
        Mat m{};
        GripTo(p,m);
        const auto q = GripFrom(m);
        CHECK_NEAR(std::abs(p.x*q.x+p.y*q.y+p.z*q.z+p.w*q.w),1.f,1e-5f);
        CHECK_NEAR(GripDistance(p,q),0.f,1e-6f);
        // Rows i, j, k of an X-Ray matrix are the turned axes.
        float x,y,z;
        GripTurn(p,0.f,0.f,1.f,x,y,z);
        CHECK_NEAR(m.k.x,x,1e-6f);
        CHECK_NEAR(m.k.y,y,1e-6f);
        CHECK_NEAR(m.k.z,z,1e-6f);
        const auto one = GripMul(p,GripInverse(p));
        CHECK_NEAR(GripDistance(one,{}),0.f,1e-6f);
        CHECK_NEAR(std::abs(one.w),1.f,1e-5f);
    }
}

TEST(PipAdsGrip, GunFollowsTheRigNotTheClip)
{
    for (const float fps : {30.f,60.f,240.f})
    {
        const float dt = 1.f/fps;
        GripReturn path;
        Aim(path,dt);
        auto rig = Seat(dt);
        GripPose last = aimedGrip;
        float fastest = 0.f;
        for (int i=1; float(i)*dt<1.2f; ++i)
        {
            const float t = float(i)*dt;
            rig.Step(false,dt,.25f,1.f);
            const auto live = Clip(t);
            const auto shown = GripMul(path.Step(Frame(false,GripReturn::Clip::Rest,live,rig.Lowered(),dt)),live);
            CHECK(OffLine(shown) < .0021f); // the last 2 mm belong to the clip
            fastest = (std::max)(fastest,GripDistance(shown,last)/dt);
            // Same share of the way as the offset of the HUD, so the landing kick meets the gun at the hip.
            if (rig.active)
                CHECK_NEAR(GripDistance(shown,aimedGrip)/GripDistance(hipGrip,aimedGrip),rig.Lowered(),.01f);
            last = shown;
        }
        CHECK(!path.Active());
        CHECK_NEAR(GripDistance(last,hipGrip),0.f,.0005f);
        CHECK(fastest < .6f); // smoothstep over .33 s: 1.5 times the mean speed
    }
}

TEST(PipAdsGrip, HandsStayOnTheGun)
{
    // The correction is one rigid transform for the hands and the gun.
    const float dt = 1.f/90;
    GripReturn path;
    Aim(path,dt);
    auto rig = Seat(dt);
    const auto hand = Pose(.01f,-.06f,-.05f,.4f);
    for (int i=1; i<90; ++i)
    {
        rig.Step(false,dt,.25f,1.f);
        const auto live = Clip(float(i)*dt);
        const auto fix = path.Step(Frame(false,GripReturn::Clip::Rest,live,rig.Lowered(),dt));
        const auto grip = GripMul(GripInverse(GripMul(fix,live)),GripMul(fix,GripMul(live,hand)));
        CHECK(GripDistance(grip,hand) < 1e-5f);
    }
}

TEST(PipAdsGrip, LeavingDuringAShot)
{
    // The shot keeps the aimed grip until its clip ends, then the idle fades in over a third of a second.
    const float dt = 1.f/120;
    GripReturn path;
    Aim(path,dt);
    auto rig = Seat(dt);
    GripPose last = aimedGrip;
    for (int i=1; float(i)*dt<1.5f; ++i)
    {
        const float t = float(i)*dt;
        rig.Step(false,dt,.25f,1.f);
        const bool shot = t < .35f;
        const auto kick = Pose(0.f,0.f,-.008f*std::exp(-12.f*t));
        const auto live = shot ? GripMul(aimedGrip,kick) : GripMix(aimedGrip,hipGrip,(std::min)(1.f,(t-.35f)*3.f));
        const auto shown = GripMul(path.Step(Frame(false,shot ? GripReturn::Clip::Shot : GripReturn::Clip::Rest,live,rig.Lowered(),dt)),live);
        if (i > 1) CHECK(GripDistance(shown,last) < .012f);
        if (t > .36f) CHECK(GripDistance(shown,hipGrip) < .002f);
        last = shown;
    }
    CHECK(!path.Active());
}

TEST(PipAdsGrip, LeavingDuringAutomaticFire)
{
    // The next round plays the hip shot, which takes over within a tenth of a second.
    const float dt = 1.f/120;
    GripReturn path;
    Aim(path,dt);
    auto rig = Seat(dt);
    for (int i=1; float(i)*dt<1.f; ++i)
    {
        const float t = float(i)*dt;
        rig.Step(false,dt,.25f,1.f);
        auto in = Frame(false,GripReturn::Clip::Shot,{},rig.Lowered(),dt);
        in.hip = std::clamp((t-.05f)*12.f,0.f,1.f);
        const auto kick = Pose(0.f,0.f,-.008f*std::exp(-12.f*std::fmod(t,.09f)));
        in.live = GripMul(GripMix(aimedGrip,hipGrip,in.hip),kick);
        const auto shown = GripMul(path.Step(in),in.live);
        const auto wanted = GripMul(GripMix(aimedGrip,hipGrip,rig.Lowered()),kick);
        CHECK(GripDistance(shown,wanted) < 1e-4f);
    }
    CHECK(!path.Active());
}

TEST(PipAdsGrip, InterruptionsNeverJump)
{
    const float dt = 1.f/120;
    for (const float when : {.05f,.15f,.28f,.45f})
        for (const bool again : {true,false}) // back to the sights, or a reload
        {
            GripReturn path;
            Aim(path,dt);
            auto rig = Seat(dt);
            GripPose last = aimedGrip, held{};
            for (int i=1; float(i)*dt<1.5f; ++i)
            {
                const float t = float(i)*dt;
                const bool out = t < when;
                rig.Step(!out && again,dt,.25f,1.f);
                if (out) held = Clip(t);
                const auto to = again ? aimedGrip : hipGrip;
                const auto live = out ? held : GripMix(held,to,(std::min)(1.f,(t-when)*7.5f));
                const auto clip = out || again ? GripReturn::Clip::Rest : GripReturn::Clip::Other;
                const auto shown = GripMul(path.Step(Frame(!out && again,clip,live,rig.Lowered(),dt)),live);
                CHECK(GripDistance(shown,last) < .012f);
                last = shown;
            }
            CHECK(!path.Active());
        }
}

TEST(PipAdsGrip, LeavesOtherGunsAlone)
{
    // One grip for both stances (TRs 301, Abakan), another weapon, or a reload straight from the sights.
    const float dt = 1.f/60;
    GripReturn path;
    auto in = Frame(true,GripReturn::Clip::Rest,aimedGrip,0.f,dt);
    in.rest = in.aimed;
    path.Step(in);
    in.aiming = false;
    in.lowered = .3f;
    path.Step(in);
    CHECK(!path.Active());

    Aim(path,dt);
    path.Step(Frame(false,GripReturn::Clip::Other,aimedGrip,.1f,dt));
    CHECK(!path.Active());
    path.Step(Frame(false,GripReturn::Clip::Rest,hipGrip,.5f,dt));
    CHECK(!path.Active());

    Aim(path,dt);
    path.Step(Frame(false,GripReturn::Clip::Rest,Clip(.1f),.2f,dt));
    CHECK(path.Active());
    in = Frame(false,GripReturn::Clip::Rest,hipGrip,1.f,dt);
    in.item = 2;
    CHECK_NEAR(GripDistance(path.Step(in),{}),0.f,1e-7f);
    CHECK(!path.Active());
}
