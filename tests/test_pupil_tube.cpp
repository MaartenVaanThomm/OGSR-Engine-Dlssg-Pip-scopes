#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

TEST(PupilTube, CentredFieldShowsWholeGlass)
{
    const TubeParams p{0.f, 0.f, 1.f};
    CHECK_NEAR(TubeCoverage(p, 0.08f, 24), 0.f, 1e-6f);
    CHECK_NEAR(TubeDarkness(p, 0.99f, 0.f, 0.08f), 0.f, 1e-6f);
}

TEST(PupilTube, ShiftUncoversTheOtherSide)
{
    // image shifted right by half the glass: the left edge of the glass is dark, the right edge is image
    const TubeParams p{0.5f, 0.f, 1.f};
    CHECK_NEAR(TubeDarkness(p, -0.9f, 0.f, 0.08f), 1.f, 1e-6f);
    CHECK_NEAR(TubeDarkness(p, 0.9f, 0.f, 0.08f), 0.f, 1e-6f);
    const float cov = TubeCoverage(p, 0.08f, 48);
    CHECK(cov > 0.25f && cov < 0.45f);
}

TEST(PupilTube, EdgeCurve)
{
    const TubeParams p{0.f, 0.f, 0.5f};
    CHECK_NEAR(TubeDarkness(p, 0.5f, 0.f, 0.1f), 0.f, 1e-6f);
    CHECK_NEAR(TubeDarkness(p, 0.55f, 0.f, 0.1f), 0.5f, 1e-5f);
    CHECK_NEAR(TubeDarkness(p, 0.6f, 0.f, 0.1f), 1.f, 1e-6f);
}

TEST(PupilTube, FullDarkShift)
{
    const float field = 0.8f, edge = 0.08f;
    const float full = TubeShiftFullDark(field, edge);
    CHECK_NEAR(full, 1.88f, 1e-6f);
    CHECK(TubeCoverage(TubeParams{full * 1.001f, 0.f, field}, edge, 48) > 0.999f);
    CHECK(TubeCoverage(TubeParams{full * 0.8f, 0.f, field}, edge, 48) < 0.999f);
}

TEST(PupilTube, FieldRadiusFromDistance)
{
    CHECK_NEAR(TubeFieldRadius(0.1f, 0.1f, 1.f), 1.f, 1e-6f);
    CHECK_NEAR(TubeFieldRadius(0.1f, 0.093f, 1.f), 1.f / (1.f + 8.f * 0.07f), 1e-4f); // shot kick, 7% closer
    CHECK_NEAR(TubeFieldRadius(0.1f, 0.12f, 0.f), 1.f, 1e-6f); // relief 0 ignores the distance
    CHECK_NEAR(TubeFieldRadius(0.f, 0.1f, 1.f), 1.f, 1e-6f); // unknown rest distance
    // first aim: the default rest distance gives the same tunnel as a learnt one of that value
    const float R = 0.02f;
    CHECK_NEAR(TubeFieldRadius(kTubeDefaultRestRadii * R, 1.1f * kTubeDefaultRestRadii * R, 1.f), 1.f / (1.f + 8.f * 0.1f), 1e-4f);
    static_assert(kTubeDefaultRestRadii > 5.f && kTubeDefaultRestRadii < 30.f);
    CHECK(TubeFieldRadius(0.1f, 0.12f, 1.f) < TubeFieldRadius(0.1f, 0.11f, 1.f));
}

TEST(PipKick, CriticalImpulsePeaksAtRequestedValue)
{
    // integrate x'' = -2w x' - w^2 x from rest with v0 and find the maximum
    const float w = 25.f, peak = 0.02f;
    float x = 0.f, v = CriticalImpulseForPeak(peak, w), best = 0.f, best_t = 0.f;
    const float h = 1e-5f;
    for (int i = 1; i <= 20000; ++i)
    {
        v += (-2.f * w * v - w * w * x) * h;
        x += v * h;
        if (x > best)
        {
            best = x;
            best_t = float(i) * h;
        }
    }
    CHECK_NEAR(best, peak, peak * 0.01f);
    CHECK_NEAR(best_t, 1.f / w, 0.002f);
}

TEST(PipKick, RecoilScale)
{
    CHECK_NEAR(PipKickRecoilScale(0.5f), 1.f, 1e-6f);
    CHECK_NEAR(PipKickRecoilScale(0.15f), 0.6f, 1e-6f); // AK-74 cam_dispersion: floor
    CHECK_NEAR(PipKickRecoilScale(2.0f), 1.6f, 1e-6f); // SVD: ceiling
    CHECK_NEAR(PipKickRecoilScale(-1.f), 0.6f, 1e-6f);
}

TEST(PipAimIn, LateralFasterThanDepth)
{
    float lat = 0.f, dep = 0.f;
    PipAimInFactors(0.1f, 3.f, lat, dep);
    CHECK_NEAR(dep, 0.1f, 1e-6f);
    CHECK_NEAR(lat, 0.3f, 1e-6f);
    PipAimInFactors(0.5f, 3.f, lat, dep);
    CHECK_NEAR(lat, 1.f, 1e-6f); // clamped
    PipAimInFactors(0.1f, 0.5f, lat, dep);
    CHECK_NEAR(lat, 0.1f, 1e-6f); // align below 1 counts as 1 (vanilla)
}
