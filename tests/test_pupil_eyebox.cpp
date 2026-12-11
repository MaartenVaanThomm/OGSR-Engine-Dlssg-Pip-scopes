#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

TEST(PupilEyebox, DarknessCurveEnds)
{
    CHECK_NEAR(EyeboxDarkness(0.5f, 0.1f), 0.f, 1e-6f);
    CHECK_NEAR(EyeboxDarkness(1.f, 0.1f), 0.f, 1e-6f);
    CHECK_NEAR(EyeboxDarkness(1.05f, 0.1f), 0.5f, 1e-5f);
    CHECK_NEAR(EyeboxDarkness(1.1f, 0.1f), 1.f, 1e-6f);
    CHECK_NEAR(EyeboxDarkness(3.f, 0.1f), 1.f, 1e-6f);
}

TEST(PupilEyebox, EyeOnAxisAtRightDistanceSeesWholeGlass)
{
    const EyeboxParams p = EyeboxFromEye(0.f, 0.f, 1.f, 0.2f);
    CHECK_NEAR(EyeboxCoverage(p, 0.1f, 24), 0.f, 1e-6f);
}

TEST(PupilEyebox, SidewaysAtRightDistanceDimsUniformly)
{
    // k = 1: the ray crosses the pupil plane at the eye position for every point of the glass.
    const EyeboxParams p = EyeboxFromEye(0.21f, 0.f, 1.f, 0.2f);
    CHECK_NEAR(p.a, 0.f, 1e-6f);
    const float centre = EyeboxDarkness(EyeboxMetric(p, 0.f, 0.f), 0.1f);
    const float rim = EyeboxDarkness(EyeboxMetric(p, -0.9f, 0.3f), 0.1f);
    CHECK_NEAR(centre, rim, 1e-6f);
    CHECK(centre > 0.4f && centre < 0.6f);
}

TEST(PupilEyebox, FarEyeShowsCentredTunnel)
{
    // pupil 0.2, k = 0.75: a = 1.25, the seen circle has radius 0.8 of the glass.
    const EyeboxParams p = EyeboxFromEye(0.f, 0.f, 0.75f, 0.2f);
    CHECK_NEAR(p.a, 1.25f, 1e-5f);
    CHECK_NEAR(EyeboxDarkness(EyeboxMetric(p, 0.f, 0.7f), 0.1f), 0.f, 1e-6f);
    CHECK_NEAR(EyeboxDarkness(EyeboxMetric(p, 0.95f, 0.f), 0.1f), 1.f, 1e-6f);
    const float cov = EyeboxCoverage(p, 0.1f, 48);
    CHECK(cov > 0.25f && cov < 0.40f); // ring outside r = 0.8 .. 0.88 of the unit disk
}

TEST(PupilEyebox, TooCloseMirrorsTheOffset)
{
    // k > 1 (eye too close): a < 0, the dark side flips compared with k < 1.
    const EyeboxParams nearEye = EyeboxFromEye(0.05f, 0.f, 1.3f, 0.2f);
    const EyeboxParams farEye = EyeboxFromEye(0.05f, 0.f, 0.7f, 0.2f);
    CHECK(nearEye.a < 0.f);
    CHECK(farEye.a > 0.f);
    // far: the right edge (+x) is farther from the pupil than the left one; near: the left one is.
    CHECK(EyeboxMetric(farEye, 0.9f, 0.f) > EyeboxMetric(farEye, -0.9f, 0.f));
    CHECK(EyeboxMetric(nearEye, -0.9f, 0.f) > EyeboxMetric(nearEye, 0.9f, 0.f));
}

TEST(PupilEyebox, FirstAndFullDarkThresholds)
{
    const float k = 0.9f, pupil = 0.2f, edge = 0.1f;
    const float first = EyeboxOffsetFirstDark(k, pupil);
    const float full = EyeboxOffsetFullDark(k, pupil, edge);
    CHECK(first > 0.f && first < full);
    CHECK_NEAR(EyeboxCoverage(EyeboxFromEye(first * 0.98f, 0.f, k, pupil), edge, 48), 0.f, 1e-6f);
    CHECK(EyeboxCoverage(EyeboxFromEye(full * 1.01f, 0.f, k, pupil), edge, 48) > 0.999f);
    // a tunnel already exists on the axis when |1 - k| > pupil
    CHECK_NEAR(EyeboxOffsetFirstDark(0.6f, pupil), 0.f, 1e-6f);
}

TEST(PupilEyebox, ReliefRatio)
{
    CHECK_NEAR(EyeboxReliefRatio(0.08f, 0.08f, 1.f, 0.f), 1.f, 1e-6f);
    CHECK_NEAR(EyeboxReliefRatio(0.08f, 0.08f, 1.f, 0.1f), 1.f / 1.1f, 1e-6f);
    CHECK(EyeboxReliefRatio(0.08f, 0.10f, 1.f, 0.f) < 1.f); // weapon farther: eye too far
    CHECK(EyeboxReliefRatio(0.08f, 0.06f, 1.f, 0.f) > 1.f); // weapon kicked into the face: too close
    CHECK_NEAR(EyeboxReliefRatio(0.08f, 0.10f, 0.f, 0.f), 1.f, 1e-6f); // gain 0 ignores the distance
    CHECK_NEAR(EyeboxReliefRatio(0.f, 0.10f, 1.f, 0.1f), 1.f / 1.1f, 1e-6f); // unknown rest distance
    CHECK_NEAR(EyeboxReliefRatio(0.08f, 1.f, 1.f, 0.f), kEyeboxReliefMin, 1e-6f);
}
