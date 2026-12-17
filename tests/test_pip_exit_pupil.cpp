#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

TEST(PipExitPupil, EyeOnAxisHasNoOffset)
{
    const float c[3]{0.f, 0.f, 0.1f}, u[3]{0.02f, 0.f, 0.f}, v[3]{0.f, -0.02f, 0.f};
    float x = 1.f, y = 1.f;
    CHECK(PipEyeOffsetMm(c, u, v, 68.f, x, y));
    CHECK_NEAR(x, 0.f, 1e-5f);
    CHECK_NEAR(y, 0.f, 1e-5f);
}

TEST(PipExitPupil, EyeOffsetScalesWithReliefAndSide)
{
    // Lens 2 mm to the left of the eye line at 100 mm: the eye sits 2 mm on the +u side.
    const float c[3]{-0.002f, 0.f, 0.1f}, u[3]{0.02f, 0.f, 0.f}, v[3]{0.f, -0.02f, 0.f};
    float x = 0.f, y = 0.f;
    CHECK(PipEyeOffsetMm(c, u, v, 68.f, x, y));
    CHECK_NEAR(x, 0.02f * 68.f, 1e-3f);
    CHECK_NEAR(y, 0.f, 1e-5f);
    // The axis direction (u x v sign) does not flip the result.
    const float vFlip[3]{0.f, 0.02f, 0.f};
    float y2 = 0.f, x2 = 0.f;
    CHECK(PipEyeOffsetMm(c, u, vFlip, 68.f, x2, y2));
    CHECK_NEAR(x2, x, 1e-4f);
}

TEST(PipExitPupil, EdgeOnLensIsRejected)
{
    const float c[3]{0.1f, 0.f, 0.f}, u[3]{0.02f, 0.f, 0.f}, v[3]{0.f, -0.02f, 0.f};
    float x = 0.f, y = 0.f;
    CHECK(!PipEyeOffsetMm(c, u, v, 68.f, x, y));
}

TEST(PipExitPupil, LimitOffset)
{
    float x = 6.f, y = 8.f;
    PipLimitOffset(x, y, 5.f);
    CHECK_NEAR(x, 3.f, 1e-5f);
    CHECK_NEAR(y, 4.f, 1e-5f);
    x = 1.f, y = 1.f;
    PipLimitOffset(x, y, 0.f);
    CHECK_NEAR(x, 0.f, 1e-6f);
}

TEST(PipExitPupil, TrackStartsSettledThenFollows)
{
    PipEyeTrack t;
    PipEyeTrackStep(t, 3.f, -1.f, 0.016f, 5.f, 80.f);
    CHECK_NEAR(t.x, 3.f, 1e-6f);
    CHECK_NEAR(t.y, -1.f, 1e-6f);
    for (int i = 0; i < 600; ++i)
        PipEyeTrackStep(t, 0.f, 0.f, 1.f / 120.f, 5.f, 80.f);
    CHECK_NEAR(t.x, 0.f, 1e-3f);
    CHECK_NEAR(t.y, 0.f, 1e-3f);
}

TEST(PipExitPupil, TrackAccelerationIsLimited)
{
    PipEyeTrack t;
    PipEyeTrackStep(t, 0.f, 0.f, 0.01f, 5.f, 80.f);
    PipEyeTrackStep(t, 7.f, 0.f, 0.01f, 5.f, 80.f);
    CHECK(t.vx <= 80.f * 0.01f + 1e-5f);
    CHECK(t.x > 0.f && t.x < 7.f);
}

TEST(PipExitPupil, TrackNeverOvershoots)
{
    PipEyeTrack t;
    PipEyeTrackStep(t, 0.f, 0.f, 0.01f, 30.f, 500.f);
    for (int i = 0; i < 200; ++i)
    {
        PipEyeTrackStep(t, 1.f, 0.f, 0.05f, 30.f, 500.f);
        CHECK(t.x <= 1.f + 1e-5f);
    }
    CHECK_NEAR(t.x, 1.f, 1e-4f);
}

TEST(PipExitPupil, ExitPupilSize)
{
    CHECK_NEAR(PipExitPupilMm(24.f, 4.f, 0.3f, 0.01f), 6.f, 1e-5f);
    CHECK_NEAR(PipExitPupilMm(0.f, 4.f, 0.3f, 0.01f), 6.f, 1e-4f);
    CHECK_NEAR(PipExitPupilMm(0.f, 0.f, 0.f, 0.01f), 10.f, 1e-4f);
}
