#include "mini_test.h"
#include "../ogsr_engine/Include/pip_ads_stride.h"

namespace
{
pipads::Stride WalkRight(int fps, bool crouch = false)
{
    pipads::Stride s{};
    for (int i = 1; i <= fps; ++i)
    {
        const int contact = i == fps/5 ? -1 : (i == 7*fps/10 ? 1 : 0);
        s.Update(1.15f,0.f,true,crouch,contact,1.f/float(fps));
    }
    return s;
}
}

TEST(PipAdsStride, AtRestAndInAirContactsDoNotAnimate)
{
    pipads::Stride s{};
    for (int i = 0; i < 180; ++i)
    {
        s.Update(0.f,0.f,true,false,-1,1.f/60.f);
        s.Update(1.f,1.f,false,false,1,1.f/60.f);
    }
    CHECK(s.x == 0.f && s.y == 0.f && s.z == 0.f);
    CHECK(s.eyeX == 0.f && s.eyeY == 0.f && s.eyeZ == 0.f);
    CHECK(s.yaw == 0.f && s.pitch == 0.f && s.roll == 0.f);
}

TEST(PipAdsStride, SharedStepDoesNotBecomeLensTravel)
{
    pipads::Stride s{};
    float low = 0.f, high = 0.f, separation = 0.f;
    for (int i = 0; i < 240; ++i)
    {
        s.Update(1.15f,0.f,true,false,0,1.f/120.f);
        low = (std::min)(low,s.eyeY);
        high = (std::max)(high,s.y - s.eyeY);
        separation = (std::max)(separation,s.x - s.eyeX);
        CHECK(std::abs(s.y - s.eyeY) < .0025f);
        CHECK(std::abs(s.z - s.eyeZ) < .0025f);
        CHECK(s.x == s.sharedX && s.eyeY == s.sharedY && s.eyeZ == s.sharedZ);
        CHECK(std::abs(s.yaw) < .0008f && std::abs(s.pitch) < .0006f && std::abs(s.roll) < .0007f);
        CHECK(s.eyeYaw == 0.f && s.eyePitch == 0.f && s.eyeRoll == 0.f);
    }
    CHECK(low < -.090f && low > -.105f);
    CHECK(high > .0018f);
    CHECK(separation > .0065f && separation < .0075f);
}

TEST(PipAdsStride, DirectionAndReversal)
{
    auto s = WalkRight(120);
    const float prior = s.x - s.eyeX;
    s.Update(-1.15f,0.f,true,false,0,1.f/120.f);
    CHECK(s.x - s.eyeX > 0.f && s.x - s.eyeX < prior);
    for (int i = 0; i < 120; ++i)
        s.Update(-1.15f,0.f,true,false,0,1.f/120.f);
    CHECK(s.x - s.eyeX < -.0065f);
    pipads::Stride f{}, b{};
    float ahead = 0.f, back = 0.f;
    for (int i = 0; i < 120; ++i)
    {
        f.Update(0.f,1.15f,true,false,0,1.f/120.f);
        b.Update(0.f,-.702f,true,false,0,1.f/120.f);
        ahead = (std::max)(ahead,f.z - f.eyeZ);
        back = (std::min)(back,b.z - b.eyeZ);
    }
    CHECK(ahead > .004f && ahead < .0049f);
    CHECK(back < -.006f && back > -.007f);
}

TEST(PipAdsStride, CrouchAndDiagonalStayBounded)
{
    const auto full = WalkRight(120);
    const auto low = WalkRight(120,true);
    CHECK(low.x - low.eyeX > 0.f && low.x - low.eyeX < .75f*(full.x - full.eyeX));
    pipads::Stride d{};
    for (int i = 0; i < 300; ++i)
    {
        d.Update(6.f,6.f,true,false,0,1.f/60.f);
        CHECK(std::abs(d.y) < .105f && std::abs(d.eyeY) < .105f);
        CHECK(std::hypot(d.x-d.eyeX,d.z-d.eyeZ) < .009f);
    }
}

TEST(PipAdsStride, TickRateAndContactPhase)
{
    const auto reference = WalkRight(240);
    for (const int fps : {30,60,120})
    {
        const auto s = WalkRight(fps);
        CHECK_NEAR(s.x,reference.x,.00015f);
        CHECK_NEAR(s.y,reference.y,.00015f);
        CHECK_NEAR(s.z,reference.z,.00015f);
        CHECK_NEAR(s.eyeY,reference.eyeY,.00015f);
        CHECK_NEAR(s.roll,reference.roll,.00001f);
    }
    pipads::Stride left{}, right{};
    for (int i = 1; i <= 48; ++i)
    {
        left.Update(1.15f,0.f,true,false,i == 24 ? -1 : 0,1.f/120.f);
        right.Update(1.15f,0.f,true,false,i == 24 ? 1 : 0,1.f/120.f);
    }
    CHECK(std::abs(left.y - right.y) > .003f);
}

TEST(PipAdsStride, DisabledTickAndStop)
{
    auto s = WalkRight(120);
    const float prior = s.eyeY;
    s.Update(-1.f,3.f,true,false,1,0.f);
    CHECK(s.eyeY == prior);
    s.Update(0.f,0.f,true,false,0,1.f/120.f);
    CHECK(std::abs(s.eyeY) < std::abs(prior) && std::abs(s.eyeY) > .5f*std::abs(prior));
    for (int i = 0; i < 360; ++i)
        s.Update(0.f,0.f,true,false,0,1.f/120.f);
    CHECK(s.x == 0.f && s.y == 0.f && s.z == 0.f);
    CHECK(s.eyeX == 0.f && s.eyeY == 0.f && s.eyeZ == 0.f);
    CHECK(s.yaw == 0.f && s.pitch == 0.f && s.roll == 0.f);
}

TEST(PipAdsStride, LongitudinalThrowInGlassRadii)
{
    for (int hz : {30,60,120,240})
        for (int stance : {0,1,2})
            for (float direction : {-1.f,1.f})
            {
                pipads::Stride gait;
                const float dt = 1.f/float(hz);
                const float expected = stance==0 ? .75f : stance==1 ? .55f : .35f;
                const float speed = direction*(stance==0 ? 1.15f : stance==1 ? .55f : .27f);
                float peak = 0.f;
                for (int i=0;i<6*hz;++i)
                {
                    gait.Update(0.f,speed,true,stance!=0,0,dt,stance==2);
                    const float r = std::hypot(gait.fieldX,gait.fieldY);
                    CHECK(r <= expected+.00001f);
                    if (i>hz) peak = (std::max)(r,peak);
                }
                CHECK_NEAR(peak,expected,.01f);
                for (int i=0;i<2*hz;++i) gait.Update(direction,0.f,true,stance!=0,0,dt,stance==2);
                CHECK_NEAR(gait.fieldX,0.f,.00001f);
                CHECK_NEAR(gait.fieldY,0.f,.00001f);
                for (int i=0;i<hz;++i) gait.Update(0.f,speed,false,stance!=0,0,dt,stance==2);
                CHECK_NEAR(gait.fieldY,0.f,.00001f);
            }
}
