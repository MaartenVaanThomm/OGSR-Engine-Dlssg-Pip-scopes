#include "mini_test.h"
#include "../ogsr_engine/Include/pip_ads_classic.h"
#include <string>
#include <vector>

TEST(PipClassic, DetentsAndInvalidCommands)
{
    CHECK_EQ(pipads::ProfileNumber(nullptr),-1);
    CHECK_EQ(pipads::ProfileNumber(""),-1);
    CHECK_EQ(pipads::ProfileNumber("5"),-1);
    CHECK_EQ(pipads::ProfileNumber("2.5"),-1);
    CHECK_EQ(pipads::ProfileNumber("01"),-1);
    CHECK_EQ(pipads::ProfileNumber("0"),0);
    CHECK_EQ(pipads::ProfileNumber("4"),4);
    CHECK_EQ(pipads::EffectiveProfile(2,0),2);
    CHECK_EQ(pipads::EffectiveProfile(2,4),4);
    CHECK_EQ(pipads::EffectiveProfile(3,-1),3);
    CHECK_EQ(pipads::EffectiveProfile(3,5),3);
    const float ratio = std::cbrt(6.f);
    CHECK_EQ(pipads::PupilPower(1),1.f);
    CHECK_EQ(pipads::PupilPower(4),6.f);
    for (int i=1;i<4;++i)
        CHECK_NEAR(pipads::PupilPower(i+1)/pipads::PupilPower(i),ratio,.00001f);
}

TEST(PipClassic, PreserveScopeSettings)
{
    using Lines = std::vector<std::string>;
    Lines lines{"; keep","[A]","body = 0.4","; ads_blackout = 2","[b]","ads_blackout = 4"};
    const auto original = lines;
    CHECK(pipads::EditScopeSection(lines,"a",pipads::ConfigGroup::Blackout,Lines{"ads_blackout = 3"}));
    CHECK(lines[2] == "ads_blackout = 3");
    CHECK(lines.back() == "ads_blackout = 4");
    CHECK(pipads::EditScopeSection(lines,"A",pipads::ConfigGroup::Blackout,Lines{}));
    CHECK(lines == original);
    CHECK(!pipads::EditScopeSection(lines,"c",pipads::ConfigGroup::Blackout,Lines{}));
    CHECK(lines == original);
    CHECK(pipads::EditScopeSection(lines,"c",pipads::ConfigGroup::Blackout,Lines{"ads_blackout = 1"}));
    CHECK(pipads::EditScopeSection(lines,"C",pipads::ConfigGroup::Geometry,Lines{"lens_scale = 1.4","body = 1","z_offset = 0"}));
    CHECK(lines.back() == "ads_blackout = 1");
    CHECK(pipads::EditScopeSection(lines,"b",pipads::ConfigGroup::Blackout,Lines{"ads_blackout = 2"}));
    CHECK(lines[5] == "ads_blackout = 2");
    CHECK(lines[6].empty() && lines[7] == "[c]");
    CHECK(lines.back() == "ads_blackout = 1");
}

TEST(PipClassic, WristDoesNotSteerOrTranslateTheBore)
{
    for (int hz : {60,120,240})
    {
        const float dt = 1.f/float(hz);
        pipads::ClassicRig r;
        pipads::Input in;
        in.mount = 1.f;
        in.guided = true;
        in.horizontal = 1.2f;
        in.vertical = -.35f;
        float h=0.f, p=0.f;
        r.Update(in,dt,h,p,1.f);
        for (int i=0;i<hz/3;++i)
        {
            h -= dt*in.horizontal;
            p -= dt*in.vertical;
            const auto pose = r.Update(in,dt,h,p,1.f);
            const auto m = pipads::ClassicFrame(pose,.75f,1.f,r.eye.roll);
            CHECK_EQ(m.k.z,1.f);
            CHECK_EQ(m.k.x,0.f);
            CHECK_EQ(m.k.y,0.f);
            CHECK_EQ(m.c.Length(),0.f);
            const pipdlssg::StockPoint rear{.05f,-.08f,.23f}, front{-.02f,-.07f,.45f};
            CHECK_NEAR((m.Move(front)-m.Move(rear)).Length(),(front-rear).Length(),1e-6f);
        }
        CHECK(r.wrist.x > .01f);
        CHECK(r.eye.x > .001f);
        CHECK(r.eye.heading > h && r.eye.pitch < p);
        in.mouseDriven = false;
        for (int i=0;i<hz*3;++i)
        {
            const auto pose = r.Update(in,dt,h,p,1.f);
            CHECK(pose.stockRoll >= -.000001f);
            CHECK_EQ(pose.yaw,0.f);
            CHECK_EQ(pose.pitch,0.f);
        }
        CHECK_NEAR(r.eye.heading,h,.0003f);
        CHECK_NEAR(r.eye.pitch,p,.0003f);
        CHECK_NEAR(r.eye.x,0.f,.00005f);
        CHECK_NEAR(r.wrist.x,0.f,.00001f);
    }
}

TEST(PipClassic, CommonWalkCancelsBeforePupil)
{
    pipads::Input in;
    pipads::ClassicRig r;
    in.right = 1.15f;
    in.mount = 1.f;
    float low = 0.f;
    for (int i=0;i<240;++i)
    {
        const auto p = r.Update(in,1.f/120.f,0.f,0.f,1.f);
        low = (std::min)(low,r.gait.sharedY);
        for (float scale : {.75f,1.f,1.35f})
        {
            const auto m = pipads::ClassicFrame(p,scale,1.f,r.eye.roll);
            const float handsY = r.gait.sharedY+m.c.y;
            CHECK(std::abs(handsY-r.gait.eyeY) < .0035f);
            CHECK_NEAR((r.gait.sharedX+m.c.x)-r.gait.eyeX,p.strideSide,.000001f);
        }
    }
    CHECK(low < -.085f);
    in.body = false;
    const auto stopped = r.Update(in,.01f,0.f,0.f,1.f);
    CHECK_EQ(r.gait.sharedY,0.f);
    CHECK_EQ(stopped.eyeX,0.f);
    CHECK_EQ(stopped.roll,0.f);
}

TEST(PipClassic, NoSecondKickOnTopOfTheNativeShot)
{
    pipads::ClassicRig normal, firing;
    pipads::Input in;
    in.mount = 1.f;
    in.mouseDriven = false;
    for (int i=0;i<120;++i)
    {
        in.impulse = 0.f;
        const auto a = normal.Update(in,.01f,.25f,.03f,1.f);
        in.impulse = (i%15)==0 ? 1.f : 0.f;
        const auto b = firing.Update(in,.01f,.25f,.03f,1.f);
        CHECK_EQ(a.y,b.y);
        CHECK_EQ(a.z,b.z);
        CHECK_EQ(a.pitch,b.pitch);
        CHECK_EQ(a.roll,b.roll);
        CHECK_EQ(a.shoulderZ,b.shoulderZ);
        CHECK_EQ(normal.eye.pitch,firing.eye.pitch);
    }
}

TEST(PipClassic, SafeHeightHasIndependentOverrideAndResetIncludingZero)
{
    using Lines = std::vector<std::string>;
    using Group = pipads::ConfigGroup;
    Lines lines{"[A]","body = 0.4","ads_blackout = 2","; safe_height_cm = 3","[b]","safe_height_cm = 4"};
    const auto original = lines;
    CHECK(pipads::EditScopeSection(lines,"a",Group::SafeHeight,Lines{"safe_height_cm = -2.500"}));
    CHECK(pipads::EditScopeSection(lines,"a",Group::SafeHeight,Lines{"safe_height_cm = 0.000"}));
    CHECK(lines.size() == original.size()+1);
    CHECK(lines[1] == "safe_height_cm = 0.000");
    CHECK(pipads::EditScopeSection(lines,"a",Group::SafeHeight,Lines{}));
    CHECK(lines == original);
    CHECK(!pipads::EditScopeSection(lines,"a",Group::SafeHeight,Lines{}));
    CHECK(pipads::EditScopeSection(lines,"b",Group::Geometry,Lines{"lens_scale = 1.5"}));
    CHECK(pipads::EditScopeSection(lines,"b",Group::Blackout,Lines{"ads_blackout = 1"}));
    CHECK(lines.back() == "safe_height_cm = 4");

    float cm = pipads::inheritSafeCm;
    for (const char* bad : {"","-16","10.01","-3cm","+","+-2","nan","inf","0,5"})
        CHECK(!pipads::ParseSafeCm(bad,cm));
    CHECK_EQ(pipads::SafeCm(-3.f,cm),-3.f);
    CHECK(pipads::ParseSafeCm("0",cm));
    CHECK_EQ(pipads::SafeCm(-3.f,cm),0.f);
    CHECK(pipads::ParseSafeCm("-2.5",cm));
    CHECK_EQ(pipads::SafeCm(-3.f,cm),-2.5f);
    CHECK(pipads::ParseSafeCm("-15",cm));
    CHECK_EQ(cm,-15.f);
    CHECK(pipads::ParseSafeCm("+10",cm));
    CHECK_EQ(cm,10.f);
}
