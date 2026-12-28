#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

namespace
{
constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;
}

TEST(PipFov, UnitZoomKeepsBaseFov)
{
    CHECK_NEAR(FovFromOpticalZoom(90.f, 1.f), 90.0, 1e-3);
    CHECK_NEAR(FovFromOpticalZoom(67.5f, 1.f), 67.5, 1e-3);
}

TEST(PipFov, ZoomDividesTangentOfHalfAngle)
{
    // Reference value in double: full FOV = 2 * atan(tan(base/2) / zoom).
    CHECK_NEAR(FovFromOpticalZoom(90.f, 2.f), 2.0 * std::atan(0.5) * kRadToDeg, 1e-3); // 53.13
    CHECK_NEAR(FovFromOpticalZoom(90.f, 4.f), 2.0 * std::atan(0.25) * kRadToDeg, 1e-3); // 28.07
}

TEST(PipFov, IsNotALinearDivide)
{
    // A linear divide would give 45 / 22.5 deg; a true optical zoom does not.
    CHECK(std::fabs(FovFromOpticalZoom(90.f, 2.f) - 45.f) > 5.f);
    CHECK(std::fabs(FovFromOpticalZoom(90.f, 4.f) - 22.5f) > 5.f);
}

TEST(PipFov, MonotonicInZoom)
{
    float prev = 1000.f;
    for (float z = 1.f; z <= 30.f; z += 0.5f)
    {
        const float f = FovFromOpticalZoom(75.f, z);
        CHECK(f < prev);
        prev = f;
    }
}

TEST(PipFov, ClampKeepsBounds)
{
    CHECK_EQ(ClampScopeFov(1.f, 90.f), kMinScopeFovDeg);
    CHECK_EQ(ClampScopeFov(120.f, 90.f), 90.f);
    CHECK_EQ(ClampScopeFov(30.f, 90.f), 30.f);
}

TEST(PipFov, ExtremeZoomClampsToMinimum)
{
    CHECK_EQ(ClampScopeFov(FovFromOpticalZoom(90.f, 100.f), 90.f), kMinScopeFovDeg);
}

TEST(PipFov, ZoomBelowOneClampsToBaseFov)
{
    CHECK_EQ(ClampScopeFov(FovFromOpticalZoom(90.f, 0.5f), 90.f), 90.f);
}

TEST(PipFov, AdsMovesDigitalCropIntoProjection)
{
    CHECK_NEAR(PipAdsImageZoom(false,1, false,1,45,20,20),1.f,1e-6f);
    CHECK_NEAR(PipAdsImageZoom(true, 4, false,1,45,20,20),1.f,1e-6f);
    CHECK_NEAR(PipAdsImageZoom(false,4, false,1,45,20,20),1.6f,1e-6f);
    CHECK_NEAR(PipAdsImageZoom(false,4, true,1,45,20,32.5f),1.3f,1e-6f);
    CHECK_NEAR(PipAdsImageZoom(false,4, true,1,45,45,45),1.f,1e-6f);
}

TEST(PipFov, NativeSamplePitchSurvivesPrimaryUpscaling)
{
    for (const float h : {2160.f,1440.f,1080.f,1081.f})
        for (const float res : {1.f,.625f,.35f})
            for (const float extra : {1.f,1.6f})
                for (const float factor : {1.f,1.25f})
                {
                    const float w = std::round(h*16.f/9.f);
                    const float tw = factor*3840, th = factor*2160;
                    const float tanY = std::tan(11.25f*kHalfDegToRad);
                    const auto p = PipAdsWindow(tanY,extra,res,9.f/16,w,h,3840,2160,tw,th);
                    // Incoming scene texels covered by one output pixel.
                    CHECK_NEAR(p.stepU*tw/3840*res,res,1e-6f);
                    CHECK_NEAR(p.stepV*th/2160*res,res,1e-6f);
                    CHECK_NEAR(p.sourceU*tw,w*.5f,.001f);
                    CHECK_NEAR(p.sourceV*th,h*.5f,.001f);
                    // Angular pitch after the chosen resolution and zoom.
                    CHECK_NEAR(p.tanY*res/h,tanY/(2160*extra),1e-9f);
                    CHECK_NEAR(p.tanY*res/(p.aspect*w),tanY/(2160*extra),1e-9f);
                }
}

TEST(PipFov, OnlyTheCurrentAdsPassOverridesTheMaterial)
{
    for (auto slot : {PipLensSlot::Other, PipLensSlot::Projection, PipLensSlot::Surface, PipLensSlot::Tint})
    {
        float x=.25f, y=.5f, z=.75f;
        PipAdsMaterial(slot,false,x,y,z);
        CHECK_EQ(x,.25f);
        CHECK_EQ(y,.5f);
        CHECK_EQ(z,.75f);
        PipAdsMaterial(slot,true,x,y,z);
        CHECK_EQ(x, slot == PipLensSlot::Tint ? 1.f : .25f);
        CHECK_EQ(y, slot == PipLensSlot::Tint ? 1.f : slot == PipLensSlot::Projection ? 2.f : .5f);
        CHECK_EQ(z, slot == PipLensSlot::Tint ? 1.f : slot == PipLensSlot::Surface ? 0.f : .75f);
    }
}
