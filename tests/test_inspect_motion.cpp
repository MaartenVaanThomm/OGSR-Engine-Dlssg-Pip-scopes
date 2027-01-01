#include "mini_test.h"
#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

TEST(Inspect, DipTossAndHold)
{
    InspectMotion m;
    m.advance(true, .088f, 8.f);
    CHECK(m.pose.height < -.3f);
    CHECK_NEAR(m.pose.handHeight, m.pose.height, 1e-5);
    CHECK_EQ(m.pose.turn, 0.f);
    m.advance(true, .204f, 8.f);
    CHECK(m.pose.height > 1.2f);
    CHECK(m.pose.turn > .5f && m.pose.turn < 1.f);
    CHECK_EQ(m.pose.release, 1.f);
    m.advance(true, .12f, 8.f);
    CHECK_EQ(m.pose.height, 1.f);
    CHECK_EQ(m.pose.reach, 1.f);
    CHECK_EQ(m.pose.turn, 1.f);
    CHECK_EQ(m.pose.handHeight, 0.f);
}

TEST(Inspect, AccelerateCatchAndSettle)
{
    InspectMotion m;
    m.advance(true, 1.f, 8.f);
    m.advance(false, .09375f, 8.f);
    CHECK_NEAR(m.pose.height, .75f, 1e-5);
    m.advance(false, .09375f, 8.f);
    CHECK_EQ(m.pose.release, 0.f);
    CHECK_EQ(m.pose.turn, 0.f);
    CHECK_EQ(m.pose.reach, 0.f);
    CHECK_EQ(m.pose.height, 0.f);
    m.advance(false, .06f, 8.f);
    CHECK_NEAR(m.pose.height, -.32f, 1e-5);
    CHECK_EQ(m.pose.height, m.pose.handHeight);
    m.advance(false, .07875f, 8.f);
    CHECK_NEAR(m.pose.height, .05f, 1e-5);
    CHECK_EQ(m.pose.height, m.pose.handHeight);
    m.advance(false, .06f, 8.f);
    CHECK_EQ(m.pose.height, 0.f);
    CHECK_EQ(m.pose.handHeight, 0.f);
}

TEST(Inspect, ToggleAndFrameRate)
{
    InspectMotion m;
    for (int i = 0; i < 6; ++i)
        m.advance(true, 1.f / 30.f, 8.f);
    InspectMotion fast;
    for (int i = 0; i < 24; ++i)
        fast.advance(true, 1.f / 120.f, 8.f);
    CHECK_NEAR(m.pose.height, fast.pose.height, 1e-5);
    for (bool show : {false, true})
    {
        const auto before = m.pose;
        m.advance(show, 0.f, 8.f);
        CHECK_EQ(before.height, m.pose.height);
        CHECK_EQ(before.turn, m.pose.turn);
        CHECK_EQ(before.release, m.pose.release);
        CHECK_EQ(before.reach, m.pose.reach);
        CHECK_EQ(before.handHeight, m.pose.handHeight);
        m.advance(show, .05f, 8.f);
    }
}

TEST(Inspect, RepeatedEarlyReversalsStayBounded)
{
    InspectMotion m;
    for (int i = 0; i < 10; ++i)
    {
        m.advance(true, .088f, 8.f);
        CHECK(m.pose.height >= -.321f);
        m.advance(false, .02f, 8.f);
    }
}

TEST(Inspect, MenuFollowsOpeningPhase)
{
    for (float speed : {4.f, 8.f})
    {
        InspectMotion m;
        CHECK(!m.menuReady());
        m.advance(true, 2.55f / speed, speed);
        CHECK(!m.menuReady());
        m.advance(true, .02f / speed, speed);
        CHECK(m.menuReady());
        m.advance(true, 1.f, speed);
        CHECK(m.menuReady());
        m.advance(false, .05f, speed);
        CHECK(!m.menuReady());
        m.advance(true, .01f, speed);
        CHECK(!m.menuReady());
    }
}
