#include "mini_test.h"
#include "../ogsr_engine/Include/pip_ads_follow.h"
#include <limits>

namespace
{
pipads::FollowView DiagonalLook()
{
    pipads::FollowView view;
    for (int step = 0; step <= 12; ++step)
        view.Update(-.02f * float(step), .01f * float(step), .01f);
    return view;
}
}

TEST(PipFollow, SeedPauseAndDiscontinuity)
{
    pipads::FollowView view;
    view.Update(.73f, -.26f, .01f);
    CHECK_EQ(view.heading, .73f);
    CHECK_EQ(view.pitch, -.26f);
    CHECK_EQ(view.roll, 0.f);
    CHECK_EQ(view.speed, 4.f);
    CHECK_EQ(view.x, 0.f);
    CHECK_EQ(view.y, 0.f);

    view = DiagonalLook();
    auto uninterrupted = view;
    view.Update(.9f, -.3f, 0.f);
    CHECK_EQ(view.heading, uninterrupted.heading);
    CHECK_EQ(view.pitch, uninterrupted.pitch);
    CHECK_EQ(view.roll, uninterrupted.roll);
    CHECK_EQ(view.speed, uninterrupted.speed);
    CHECK_EQ(view.x, uninterrupted.x);
    CHECK_EQ(view.y, uninterrupted.y);
    view.Update(-.25f, .13f, .01f);
    uninterrupted.Update(-.25f, .13f, .01f);
    CHECK_EQ(view.heading, uninterrupted.heading);
    CHECK_EQ(view.pitch, uninterrupted.pitch);
    CHECK_EQ(view.roll, uninterrupted.roll);
    CHECK_EQ(view.speed, uninterrupted.speed);
    CHECK_EQ(view.x, uninterrupted.x);
    CHECK_EQ(view.y, uninterrupted.y);

    for (float gap : {-.01f, .41f, std::numeric_limits<float>::infinity()})
    {
        view = DiagonalLook();
        view.Update(-2.f, .2f, gap);
        CHECK_EQ(view.heading, -2.f);
        CHECK_EQ(view.pitch, .2f);
        CHECK_EQ(view.roll, 0.f);
        CHECK_EQ(view.speed, 4.f);
        CHECK_EQ(view.x, 0.f);
        CHECK_EQ(view.y, 0.f);
    }
    view.Update(std::numeric_limits<float>::quiet_NaN(), .1f, .01f);
    view.Update(.1f, .2f, .01f);
    CHECK_EQ(view.heading, .1f);
    CHECK_EQ(view.pitch, .2f);
    view.Reset();
    view.Update(-.8f, -.5f, .01f);
    CHECK_EQ(view.heading, -.8f);
    CHECK_EQ(view.pitch, -.5f);
}

TEST(PipFollow, DiagonalThenHold)
{
    // Independent scalar replay of a synthetic 100 Hz turn. The eye and
    // head use distinct lower rates and must retain different histories.
    auto view = DiagonalLook();
    CHECK_NEAR(view.speed, 6.068924, .00002);
    CHECK_NEAR(view.heading, -.04825346, .000002);
    CHECK_NEAR(view.pitch, .02385673, .000002);
    CHECK_NEAR(view.roll, -.00177681, .000002);
    CHECK_NEAR(view.x, .00426765, .0000002);
    CHECK_NEAR(view.y, .00229473, .0000002);
    for (int step = 0; step < 12; ++step)
        view.Update(-.24f, .12f, .01f);
    CHECK_NEAR(view.speed, 5.117964, .00002);
    CHECK_NEAR(view.heading, -.13713926, .000002);
    CHECK_NEAR(view.pitch, .06708294, .000002);
    CHECK_NEAR(view.roll, -.01040248, .000002);
    CHECK_NEAR(view.x, .00228935, .0000002);
    CHECK_NEAR(view.y, .00126301, .0000002);
}

TEST(PipFollow, ReverseBothAxes)
{
    auto view = DiagonalLook();
    for (int step = 1; step <= 16; ++step)
        view.Update(-.24f + .035f * float(step), .12f - .01f * float(step), .01f);
    CHECK_NEAR(view.speed, 11.629069, .00003);
    CHECK_NEAR(view.heading, .03985818, .000002);
    CHECK_NEAR(view.pitch, .03093976, .000002);
    CHECK_NEAR(view.roll, -.01541812, .000002);
    CHECK_NEAR(view.x, -.00360881, .0000002);
    CHECK_NEAR(view.y, -.00154812, .0000002);
    for (int step = 0; step < 24; ++step)
        view.Update(.32f, -.04f, .01f);
    CHECK_NEAR(view.heading, .27823783, .000002);
    CHECK_NEAR(view.roll, .00641018, .000002);
}

TEST(PipFollow, ShortArcAcrossHeadingSeam)
{
    for (float sign : {-1.f, 1.f})
    {
        pipads::FollowView view;
        view.Update(sign * 3.13f, .2f, .01f);
        view.Update(-sign * 3.13f, .2f, .01f);
        CHECK_NEAR(sign * view.heading, 3.13023415, .000002);
        CHECK_NEAR(view.speed, 4.03764, .00004);
        CHECK_NEAR(sign * view.x, -.00027866, .0000002);
        for (int step = 0; step < 500; ++step)
            view.Update(-sign * 3.13f, .2f, .01f);
        CHECK_NEAR(sign * view.heading, -3.13, .000002);
        CHECK_NEAR(view.pitch, .2, .000002);
    }
}

TEST(PipFollow, PupilTravelOnlyBeyondTheOriginalRange)
{
    for (int fps : {30,60,120,240})
    {
        const float dt = 1.f / float(fps);
        pipads::FollowView view;
        for (int i=0; i<=fps; ++i)
        {
            view.Update(-.14f*float(i)*dt,.09f*float(i)*dt,dt);
            CHECK_EQ(view.extra.x,0.f);
            CHECK_EQ(view.extra.y,0.f);
        }
        view.Reset();
        view.Update(0,0,dt);
        view.Update(-.08f,.05f,dt);
        CHECK_EQ(view.extra.x,0.f);
        CHECK_EQ(view.extra.y,0.f);
        view.Reset();
        view.Update(0,0,dt);
        const int steps = 3*fps/10;
        for (int i=1; i<=steps; ++i)
        {
            const float t = float(i)/float(steps);
            view.Update(-1.25f*t,1.1f*t,dt);
            CHECK(std::abs(view.x)<=.006f && std::abs(view.y)<=.0033f);
        }
        CHECK(view.extra.x>0.f && view.extra.y>0.f);
        const auto held = view.extra;
        view.Update(0,0,0);
        CHECK_EQ(view.extra.x,held.x);
        CHECK_EQ(view.extra.y,held.y);
        for (int i=1; i<=steps; ++i)
        {
            const float t = 1.f-float(i)/float(steps);
            view.Update(-1.25f*t,1.1f*t,dt);
        }
        CHECK(view.extra.x<0.f && view.extra.y<0.f);
        for (int i=0; i<4*fps; ++i) view.Update(0,0,dt);
        CHECK_EQ(view.extra.x,0.f);
        CHECK_EQ(view.extra.y,0.f);
        view = DiagonalLook();
        view.Update(0,0,.5f);
        CHECK_EQ(view.extra.x,0.f);
        CHECK_EQ(view.extra.y,0.f);
    }
}

TEST(PipFollow, RearAndMarkUseTheirOwnMeasuredLeverArms)
{
    for (float d : {.046f,.08426f,.105f,.18f,.26f,.35f})
        for (float eye : {-.006f,-.0033f,0.f,.0033f,.006f})
        {
            const auto fix = pipads::RegisterSight(d);
            const float rear = eye*(fix.housing-1.f);
            const float front = rear+eye*fix.objective;
            CHECK_NEAR(rear/d,-eye/.08426f,.000001f);
            CHECK_NEAR(front/(d+.18f),-eye/.26426f,.000001f);
        }
    for (float bad : {0.f,-.1f,1.f,std::numeric_limits<float>::quiet_NaN()})
    {
        const auto fix = pipads::RegisterSight(bad);
        CHECK_EQ(fix.housing,0.f);
        CHECK_EQ(fix.objective,0.f);
    }
}

TEST(PipFollow, ClosureFollowsATurnAndClearsOnRest)
{
    for (int fps : {30,60,120,240})
    {
        pipads::FollowView view;
        const float dt = 1.f/float(fps);
        view.Update(0,0,dt);
        view.Update(-dt,0,dt);
        const float onset = view.extra.closing;
        for (int i=2;i<=fps/2;++i)
            view.Update(-float(i)*dt,0,dt);
        const float held = view.extra.closing;
        CHECK(held > onset && held > .5f && held <= 1.f);
        view.Update(-.5f,0,0);
        CHECK_EQ(view.extra.closing,held);
        for (int i=0;i<3*fps;++i) view.Update(-.5f,0,dt);
        CHECK(view.extra.closing < .001f);
        view.Reset();
        CHECK_EQ(view.extra.closing,0.f);
    }
}

TEST(PipFollow, VerticalLagStepLimit)
{
    pipads::FollowView view;
    view.Update(0.f, 0.f, .05f);
    view.Update(0.f, .02f, .05f);
    // The angular endpoint is capped at 33.333 ms. Translation still has 50 ms.
    CHECK_NEAR(view.pitch, .002666612, .0000002);
    CHECK_NEAR(view.y, .000702644, .0000002);
    CHECK_EQ(view.x, 0.f);
    CHECK_EQ(view.heading, 0.f);
    CHECK_EQ(view.roll, 0.f);
    CHECK_EQ(view.speed, 4.f);
}

TEST(PipFollow, ClosingErrorCancelsOutwardShift)
{
    for (int fps : {30, 60, 90, 120, 144, 240})
    {
        const float dt = 1.f / float(fps);
        pipads::FollowView view;
        for (int step = 0; step <= fps; ++step)
            view.Update(-.6f * float(step) / float(fps), 0.f, dt);
        CHECK(view.x > .0059f);
        CHECK(view.roll < 0.f);
        for (int step = 0; step < 7 * fps; ++step)
        {
            const float distance = std::abs(view.heading + .6f);
            const float shift = view.x;
            view.Update(-.6f, 0.f, dt);
            CHECK(std::abs(view.heading + .6f) <= distance + .000001f);
            CHECK(view.x <= shift + .0000001f);
            CHECK(std::abs(view.x) <= .006001f && std::abs(view.y) <= .003301f);
        }
        CHECK_NEAR(view.heading, -.6, .000002);
        CHECK_NEAR(view.pitch, 0., .000002);
        CHECK_NEAR(view.roll, 0., .000002);
        CHECK_NEAR(view.x, 0., .000001);
        CHECK_NEAR(view.y, 0., .000001);
    }
}

TEST(PipFollow, NativeCameraStepsPassThroughWithoutASecondResponse)
{
    for (float rate : {1.f,25.f,60.f})
    {
        pipads::FollowView view;
        view.Update(3.14f,0.f,.01f,rate);
        for (int i=0;i<90;++i)
        {
            const float p = i<20 ? .04f : 0.f;
            const float h = i<20 ? -3.13f : 3.14f;
            view.CarryCamera(h,p,0.f,0.f);
            view.Update(h,p,.01f,rate);
            CHECK_NEAR(view.heading,h,.00001f);
            CHECK_NEAR(view.pitch,p,.00001f);
            CHECK_NEAR(view.roll,0.f,.00001f);
            CHECK_NEAR(view.y,0.f,.00001f);
            CHECK_EQ(view.extra.x,0.f);
            CHECK_EQ(view.extra.y,0.f);
        }
    }
}

TEST(PipFollow, FollowRateAffectsOnlyTheVisualResponse)
{
    pipads::FollowView slow, stock, explicitDefault, quick;
    for (int i=0;i<=10;++i)
    {
        const float h = -.01f*i;
        const float delta = i ? -.01f : 0.f;
        for (auto* view : {&slow,&explicitDefault,&quick})
            view->CarryCamera(h,0.f,delta,0.f);
        stock.Update(h,0.f,.01f);
        slow.Update(h,0.f,.01f,5.f);
        explicitDefault.Update(h,0.f,.01f,25.f);
        quick.Update(h,0.f,.01f,60.f);
        CHECK_NEAR(stock.heading,explicitDefault.heading,.000001f);
    }
    CHECK(quick.heading < stock.heading);
    CHECK(stock.heading < slow.heading);
}
