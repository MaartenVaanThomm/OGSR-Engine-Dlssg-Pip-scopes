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
