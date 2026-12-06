#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

TEST(DlssgPacing, AutoFpsIs97PercentTruncated)
{
    CHECK_EQ(AutoOutputFps(60), 58.f); // 58.2
    CHECK_EQ(AutoOutputFps(120), 116.f); // 116.4
    CHECK_EQ(AutoOutputFps(144), 139.f); // 139.68, truncated not rounded
    CHECK_EQ(AutoOutputFps(240), 232.f); // 232.8
}

TEST(DlssgPacing, AutoFpsFallsBackWhenRefreshUnknown)
{
    CHECK_EQ(AutoOutputFps(0), kFallbackAutoFps);
    CHECK_EQ(AutoOutputFps(29), kFallbackAutoFps);
}

TEST(DlssgPacing, ExplicitFpsWinsOverAuto)
{
    CHECK_EQ(ResolveOutputFps(90.f, 120), 90.f);
}

TEST(DlssgPacing, ZeroOrNegativeMeansAuto)
{
    CHECK_EQ(ResolveOutputFps(0.f, 120), 116.f);
    CHECK_EQ(ResolveOutputFps(-5.f, 120), 116.f);
}

TEST(DlssgPacing, OutputFpsIsClamped)
{
    CHECK_EQ(ResolveOutputFps(1000.f, 120), kMaxOutputFps);
    CHECK_EQ(ResolveOutputFps(10.f, 120), kMinOutputFps);
    CHECK_EQ(ResolveOutputFps(0.f, 30), kMinOutputFps); // auto at 30 Hz gives 29, clamped up
    CHECK_EQ(ResolveOutputFps(0.f, 1000), kMaxOutputFps); // auto at 1000 Hz gives 970, clamped down
}

TEST(DlssgPacing, RenderedPeriodIsTwiceTheOutputPeriod)
{
    const int64_t freq = 10'000'000; // typical QPC frequency
    CHECK_NEAR(RenderedFramePeriodQpc(freq, 100.f), 200'000, 1); // 2 / 100 s
    CHECK_NEAR(RenderedFramePeriodQpc(freq, 60.f), 333'333, 1);
    CHECK(RenderedFramePeriodQpc(freq, 120.f) < RenderedFramePeriodQpc(freq, 60.f));
}

TEST(DlssgPacing, PeriodScalesWithQpcFrequency)
{
    CHECK_NEAR(RenderedFramePeriodQpc(1'000'000'000, 100.f), 20'000'000, 1);
}

TEST(DlssgPacing, TwoPeriodsPerRenderedFrameFillTheDisplayInterval)
{
    // One rendered frame is shown as a generated + a real frame: 2 output slots of 1/fps each.
    const int64_t freq = 10'000'000;
    for (unsigned hz : {60u, 75u, 120u, 144u, 165u, 240u})
    {
        const float fps = ResolveOutputFps(0.f, hz);
        const double slotSec = 1.0 / fps;
        const double renderedSec = static_cast<double>(RenderedFramePeriodQpc(freq, fps)) / static_cast<double>(freq);
        CHECK_NEAR(renderedSec, 2.0 * slotSec, 2e-7);
        CHECK(fps < static_cast<float>(hz)); // target stays under refresh
    }
}
