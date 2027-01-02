#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

#include <cmath>

using namespace pipdlssg;

namespace
{
// A 4K screen with the glass at rest on the mark.
PipAdsCropInput Seated(float radius, unsigned owner = 7)
{
    PipAdsCropInput in;
    in.owner = owner;
    in.radius = in.needX = in.needY = radius;
    in.guess = .22f;
    in.seated = true;
    in.scale = 2160.f;
    in.limit = 2160;
    in.dt = 1.f/90;
    return in;
}

PipAdsCropSize Settle(PipAdsCrop& crop, const PipAdsCropInput& in, int frames = 120)
{
    PipAdsCropSize size;
    for (int i=0; i<frames; ++i) size = crop.Update(in);
    return size;
}

bool Same(const PipAdsCropSize& a, const PipAdsCropSize& b) { return a.outW == b.outW && a.outH == b.outH; }
} // namespace

TEST(PipAdsCrop, StillGlassDrawsItsSurroundingsOnly)
{
    for (const float radius : {.15f,.19f,.25f,.30f})
    {
        PipAdsCrop crop;
        const auto size = Settle(crop,Seated(radius));
        const float glass = 2.f*radius*2160.f;
        CHECK(size.drawW >= unsigned(glass*1.3f));
        CHECK(size.drawW <= unsigned(glass*1.3f)+32u);
        CHECK_EQ(size.drawH,size.drawW);
        CHECK(size.drawW <= size.outW && size.drawH <= size.outH);
    }
}

TEST(PipAdsCrop, TravelUsesTheWholePassWithoutANewSize)
{
    PipAdsCrop crop;
    auto in = Seated(.19f);
    const auto still = Settle(crop,in);
    // The first strong stride is already inside the larger raster.
    in.needY = .19f*1.2f;
    auto size = crop.Update(in);
    CHECK(Same(size,still));
    CHECK_EQ(size.drawW,size.outW);
    CHECK_EQ(size.drawH,size.outH);
    // Full throw plus the whole glass, where the pupil still lets light through.
    CHECK(float(size.outH) >= 2.f*.19f*2160.f*(.9f+.75f));
    // It stays large between two strides and shrinks after the last one.
    in = Seated(.19f);
    CHECK_EQ(crop.Update(in).drawH,size.outH);
    for (int i=0; i<45; ++i) CHECK_EQ(crop.Update(in).drawH,size.outH);
    size = Settle(crop,in,30);
    CHECK_EQ(size.drawH,still.drawH);
    CHECK(Same(size,still));
}

TEST(PipAdsCrop, TurningKeepsTheSmallRaster)
{
    // 6 mm is the limit of the sideways eye travel, a third of the radius.
    PipAdsCrop crop;
    auto in = Seated(.19f);
    const auto still = Settle(crop,in);
    for (int i=0; i<200; ++i)
    {
        in.needX = .19f*(1.f+.33f*std::abs(std::sin(.07f*float(i))));
        const auto size = crop.Update(in);
        CHECK_EQ(size.drawW,still.drawW);
        CHECK_EQ(size.drawH,still.drawH);
    }
}

TEST(PipAdsCrop, ApproachAndLostGlassDrawTheLargest)
{
    PipAdsCrop crop;
    auto in = Seated(.19f);
    const auto still = Settle(crop,in);
    in.seated = false;
    auto size = crop.Update(in);
    CHECK_EQ(size.drawH,size.outH);
    Settle(crop,Seated(.19f));
    in = Seated(0.f);
    size = crop.Update(in);
    CHECK_EQ(size.drawH,size.outH);
    CHECK(Same(size,still));
    in = Seated(.19f);
    in.needY = std::nanf("");
    Settle(crop,Seated(.19f));
    size = crop.Update(in);
    CHECK_EQ(size.drawH,size.outH);
}

TEST(PipAdsCrop, RecoilAndBreathingNeverResize)
{
    for (const float fps : {30.f,90.f,240.f})
    {
        PipAdsCrop crop;
        auto in = Seated(.19f);
        in.dt = 1.f/fps;
        const auto still = Settle(crop,in);
        for (int i=0; i<int(10*fps); ++i)
        {
            const float t = float(i)/fps, kick = std::fmod(t,.1f);
            const float r = .19f*(1.f+.25f*std::exp(-20.f*kick)+.02f*std::sin(2.f*t));
            in.radius = in.needX = r;
            in.needY = r*(1.f+.4f*std::exp(-14.f*kick));
            CHECK(Same(crop.Update(in),still));
        }
    }
}

TEST(PipAdsCrop, WeaponsOfSimilarSizeShareOnePass)
{
    PipAdsCrop crop;
    const auto first = Settle(crop,Seated(.20f,1));
    CHECK(Same(Settle(crop,Seated(.19f,2)),first));
    CHECK(Same(Settle(crop,Seated(.20f,1)),first));
    // A clearly larger glass needs its own, and the second visit knows it from the first frame.
    const auto large = Settle(crop,Seated(.30f,3));
    CHECK(large.outH > first.outH);
    const auto back = Settle(crop,Seated(.20f,1));
    CHECK(back.outH < large.outH);
    auto in = Seated(.30f,3);
    in.seated = false;
    in.radius = .1f;
    CHECK(Same(crop.Update(in),large));
}

TEST(PipAdsCrop, LargeUnknownGlassIsNeverCut)
{
    PipAdsCrop crop;
    auto in = Seated(.34f);
    in.guess = .12f;
    in.seated = false; // approach, before any steady measurement
    const auto size = crop.Update(in);
    CHECK(float(size.drawH) >= 2.f*.34f*2160.f);
    CHECK(float(size.drawW) >= 2.f*.34f*2160.f);
}

TEST(PipAdsCrop, GlassWithoutAMeasurementKeepsTheFullSquare)
{
    PipAdsCrop crop;
    auto in = Seated(0.f);
    auto size = Settle(crop,in);
    CHECK_EQ(size.outW,2160u);
    CHECK_EQ(size.drawW,2160u);
    CHECK_EQ(size.drawH,2160u);
    // A few lost frames are not a reason to change the size.
    in = Seated(.19f);
    const auto still = Settle(crop,in);
    CHECK(still.outW < 2160u);
    for (int i=0; i<5; ++i) CHECK(Same(crop.Update(Seated(0.f)),still));
    CHECK(Same(crop.Update(in),still));
}

TEST(PipAdsCrop, LimitsScaleAndSettings)
{
    PipAdsCrop crop;
    auto in = Seated(.45f);
    auto size = Settle(crop,in);
    CHECK_EQ(size.outW,2160u);
    CHECK_EQ(size.outH,2160u);
    CHECK_EQ(size.drawH,2160u);
    // r_3dss_pip_res_scale reduces the drawn pixels again.
    in = Seated(.19f);
    const auto full = Settle(crop,in);
    in.scale *= .8f;
    const auto less = Settle(crop,in);
    CHECK_NEAR(float(less.drawW)/float(full.drawW),.8f,.03f);
    // A new reserve applies at once.
    in = Seated(.19f);
    Settle(crop,in);
    in.margin = 1.f;
    size = crop.Update(in);
    CHECK(size.outW > full.outW);
    // Small raster of the main upscaler, and missing data.
    in = Seated(.19f);
    in.limit = 720;
    size = Settle(crop,in);
    CHECK(size.outH <= 720u && size.outW <= 720u);
    in.limit = 0;
    size = crop.Update(in);
    CHECK_EQ(size.drawW,0u);
}

TEST(PipAdsCrop, TemporalPassKeepsTheCentreOfARectangle)
{
    // The lens reads the capture around its centre. A rectangle must not move it or change the pitch.
    for (const unsigned out : {1056u,1472u})
        for (const unsigned in : {out,out*2u/3u})
            for (const unsigned raster : {3840u,2160u})
            {
                const auto axis = PipTemporalCrop(raster,in,out);
                CHECK_NEAR(axis.centre*axis.ratio+float(axis.origin),.5f*float(raster),.01f);
                CHECK(std::abs(axis.centre-.5f*float(out)) <= 1.f);
            }
    float tanY = .2f, aspect = .5625f;
    PipTemporalProjection(tanY,aspect,.5f,1.f);
    CHECK_NEAR(tanY,.2f,1e-6f);
    CHECK_NEAR(aspect,.28125f,1e-6f);
}
