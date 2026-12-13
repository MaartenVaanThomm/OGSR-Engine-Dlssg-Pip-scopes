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
    // 10% further than the aim-pose distance: radius 1 / (1 + 8 * 0.1)
    CHECK_NEAR(TubeFieldRadius(0.2f, 0.22f, 1.f), 1.f / (1.f + 8.f * 0.1f), 1e-4f);
    CHECK(TubeFieldRadius(0.1f, 0.12f, 1.f) < TubeFieldRadius(0.1f, 0.11f, 1.f));
}

// integrate x'' = -2 zeta w x' - w^2 x from rest with v0; returns the first maximum, its time and the first
// minimum after it (negative = the spring swings past rest)
static void SpringPeak(float w, float zeta, float v0, float& best, float& best_t, float& undershoot)
{
    float x = 0.f, v = v0;
    best = best_t = undershoot = 0.f;
    const float h = 1e-5f;
    bool past = false;
    for (int i = 1; i <= 100000; ++i)
    {
        v += (-2.f * zeta * w * v - w * w * x) * h;
        x += v * h;
        if (!past && x > best)
        {
            best = x;
            best_t = float(i) * h;
        }
        else
            past = true;
        if (past)
            undershoot = (std::min)(undershoot, x);
    }
}

TEST(Kick, SpringImpulsePeaksAtRequestedValue)
{
    float best, best_t, under;
    // critical (the old PiP kick): peak at 1/w, no swing past rest
    SpringPeak(25.f, 1.f, SpringImpulseForPeak(0.02f, 25.f, 1.f), best, best_t, under);
    CHECK_NEAR(best, 0.02f, 0.02f * 0.01f);
    CHECK_NEAR(best_t, 1.f / 25.f, 0.002f);
    CHECK(under > -1e-6f);
    // the springy kick: same peak, then it swings past rest (visible bounce)
    SpringPeak(34.f, 0.32f, SpringImpulseForPeak(0.02f, 34.f, 0.32f), best, best_t, under);
    CHECK_NEAR(best, 0.02f, 0.02f * 0.01f);
    CHECK(best_t > 0.03f && best_t < 0.05f);
    CHECK(under < -0.02f * 0.2f);
    CHECK_NEAR(SpringImpulseForPeak(1.f, 0.f, 0.5f), 0.f, 1e-9f);
}

TEST(Kick, HashUnitRangeAndRepeatable)
{
    float lo = 1.f, hi = -1.f, sum = 0.f;
    for (uint32_t i = 0; i < 2000; ++i)
    {
        const float u = HashUnit(i, 3u);
        CHECK(u >= -1.f && u <= 1.f);
        lo = (std::min)(lo, u);
        hi = (std::max)(hi, u);
        sum += u;
    }
    CHECK(lo < -0.95f && hi > 0.95f);
    CHECK(std::fabs(sum / 2000.f) < 0.06f);
    CHECK_NEAR(HashUnit(7u, 1u), HashUnit(7u, 1u), 0.f);
    CHECK(HashUnit(7u, 1u) != HashUnit(8u, 1u));
}

TEST(Kick, ShotsDifferAndScaleWithStance)
{
    const float r0[6] = {0, 0, 0, 0, 0, 0}, r1[6] = {1, -1, 1, -1, 1, -1};
    const ShotKick base = ShotKickPeaks(1.f, 0.f, false, r0);
    CHECK_NEAR(base.pitch, 1.5f * kDegToRad, 1e-6f);
    CHECK_NEAR(base.z, 0.020f, 1e-6f);
    CHECK_NEAR(base.yaw, 0.f, 1e-9f);
    const ShotKick a = ShotKickPeaks(1.f, 0.f, false, r1), b = ShotKickPeaks(1.f, 1.f, false, r1), c = ShotKickPeaks(1.f, 0.f, true, r1);
    CHECK(a.yaw < 0.f && a.roll > 0.f);
    CHECK(std::fabs(b.roll) > std::fabs(a.roll)); // moving: wider spread
    CHECK(std::fabs(c.roll) < std::fabs(a.roll)); // crouched: narrower
    CHECK(c.z < a.z);
}

TEST(AimApproach, StillComesFromBelowMovingFromTheSide)
{
    const float r0[5] = {0, 0, 0, 0, 0};
    const AimApproach still = AimApproachError(0.f, 0.f, 0.f, 0.f, false, 1.f, r0);
    CHECK(still.y < 0.f); // low: the image enters the eyepiece from the top
    CHECK_NEAR(still.x, 0.f, 1e-9f);
    CHECK(still.z > 0.f);
    CHECK_NEAR(still.level, 0.f, 1e-9f);
    CHECK_NEAR(still.omega, 10.f, 1e-6f);
    const AimApproach strafe = AimApproachError(2.5f, 0.f, 0.f, 0.f, false, 1.f, r0);
    CHECK(strafe.x < -0.005f); // carried against the strafe
    CHECK(strafe.y < still.y); // further off
    CHECK_NEAR(strafe.omega, 5.f, 1e-6f); // slower settle after motion
    const AimApproach turn = AimApproachError(0.f, 0.f, 2.5f, 0.f, false, 1.f, r0);
    CHECK(turn.yaw > 0.f); // front ahead of the turn (lead)
    const AimApproach turn_lag = AimApproachError(0.f, 0.f, 2.5f, 0.f, false, -1.f, r0);
    CHECK(turn_lag.yaw < 0.f);
    const AimApproach crouch = AimApproachError(2.5f, 0.f, 0.f, 0.f, true, 1.f, r0);
    CHECK(std::fabs(crouch.x) < std::fabs(strafe.x));
    CHECK_NEAR(MotionLevel(0.f, 1.25f, 0.f, 0.f), 0.5f, 1e-6f);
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

TEST(PupilTube, ClosingTunnelNearAndFar)
{
    // at the aim-pose distance the whole field
    CHECK_NEAR(TubeFieldRadiusClosing(0.1f, 0.1f, 1.f, 0.12f, 1.f), 1.f, 1e-6f);
    // eye nearer: (1 - dev / closeNear)^2, closed at closeNear and beyond
    CHECK_NEAR(TubeFieldRadiusClosing(0.1f, 0.094f, 1.f, 0.12f, 1.f), 0.25f, 1e-4f); // 6% nearer: half way
    CHECK_NEAR(TubeFieldRadiusClosing(0.1f, 0.088f, 1.f, 0.12f, 1.f), 0.f, 1e-6f);
    CHECK_NEAR(TubeFieldRadiusClosing(0.1f, 0.05f, 1.f, 0.12f, 1.f), 0.f, 1e-6f);
    // eye farther: the gentler side (weapon forward on the arms), a third farther -> under half the glass
    const float far3 = TubeFieldRadiusClosing(0.15f, 0.2f, 1.f, 0.12f, 1.f);
    CHECK(far3 > 0.4f && far3 < 0.5f);
    CHECK(TubeFieldRadiusClosing(0.1f, 0.106f, 1.f, 0.12f, 1.f) > TubeFieldRadiusClosing(0.1f, 0.094f, 1.f, 0.12f, 1.f));
    // relief scales the deviation; 0 = no tunnel; unusable distances = whole field
    CHECK_NEAR(TubeFieldRadiusClosing(0.1f, 0.094f, 2.f, 0.12f, 1.f), 0.f, 1e-6f);
    CHECK_NEAR(TubeFieldRadiusClosing(0.1f, 0.05f, 0.f, 0.12f, 1.f), 1.f, 1e-6f);
    CHECK_NEAR(TubeFieldRadiusClosing(0.f, 0.1f, 1.f, 0.12f, 1.f), 1.f, 1e-6f);
    // monotonic on both sides
    CHECK(TubeFieldRadiusClosing(0.1f, 0.095f, 1.f, 0.12f, 1.f) > TubeFieldRadiusClosing(0.1f, 0.093f, 1.f, 0.12f, 1.f));
    CHECK(TubeFieldRadiusClosing(0.1f, 0.12f, 1.f, 0.12f, 1.f) > TubeFieldRadiusClosing(0.1f, 0.13f, 1.f, 0.12f, 1.f));
}

TEST(PupilTube, ClosedFieldIsAFullyDarkGlass)
{
    const float edge = 0.08f;
    CHECK_NEAR(TubeFieldWithEdge(1.f, edge), 1.f, 1e-6f); // open: the glass as before
    CHECK_NEAR(TubeFieldWithEdge(0.f, edge), -edge, 1e-6f);
    CHECK_NEAR(TubeCoverage(TubeParams{0.f, 0.f, TubeFieldWithEdge(1.f, edge)}, edge, 32), 0.f, 1e-6f);
    CHECK_NEAR(TubeCoverage(TubeParams{0.f, 0.f, TubeFieldWithEdge(0.f, edge)}, edge, 32), 1.f, 1e-6f); // no lit dot left
    CHECK(TubeCoverage(TubeParams{0.f, 0.f, TubeFieldWithEdge(0.5f, edge)}, edge, 32) > 0.6f);
    CHECK(TubeShiftFullDark(TubeFieldWithEdge(0.f, edge), edge) >= 1.f);
}

TEST(AimMount, PushTimeAndKinetics)
{
    const float r0[3] = {0, 0, 0};
    const AimMount still = AimMountProfile(0.f, 0.f, 0.f, 0.f, false, 0.f, 1.f, r0);
    CHECK_NEAR(still.push, kMountPush, 1e-6f); // forward, away from the eye
    CHECK_NEAR(still.side, 0.f, 1e-9f);
    CHECK_NEAR(still.time, kMountTime, 1e-6f);
    const AimMount walk = AimMountProfile(0.f, 1.5f, 0.f, 0.f, false, 0.f, 1.f, r0);
    CHECK(walk.push > still.push && walk.time > still.time); // further and longer
    const AimMount turn = AimMountProfile(0.f, 0.f, 2.f, 0.f, false, 0.f, 1.f, r0);
    CHECK(turn.side < 0.f); // from the side of the turn, as AimApproachError
    CHECK(turn.time > still.time);
    const AimMount crouch = AimMountProfile(0.f, 0.f, 0.f, 0.f, true, 0.f, 1.f, r0);
    CHECK(crouch.push < still.push && crouch.time < still.time);
    const AimMount reaim = AimMountProfile(0.f, 0.f, 0.f, 0.f, false, 0.9f, 1.f, r0);
    CHECK(reaim.push < still.push * 0.02f); // stock still at the shoulder: almost no push
    const AimMount heavy = AimMountProfile(0.f, 0.f, 0.f, 0.f, false, 0.f, 2.f, r0);
    CHECK_NEAR(heavy.push, still.push, 1e-6f); // the weight hook: as far, but longer
    CHECK(heavy.time > still.time);
    const float r1[3] = {1.f, 1.f, 1.f};
    const AimMount varied = AimMountProfile(0.f, 0.f, 0.f, 0.f, false, 0.f, 1.f, r1);
    CHECK(varied.push > still.push && varied.time > still.time); // every aim differs
}

TEST(AimMount, OneSmoothMoveBackToTheEye)
{
    // full push at the click, then only ever coming back -- no hold, no second forward move -- and bedded at the end
    CHECK_NEAR(AimMountDecay(0.f), 1.f, 1e-6f);
    CHECK_NEAR(AimMountDecay(0.5f), 0.5f, 1e-6f);
    CHECK_NEAR(AimMountDecay(1.f), 0.f, 1e-6f);
    CHECK_NEAR(AimMountDecay(2.f), 0.f, 1e-6f);
    float prev = 1.f;
    for (int i = 1; i <= 100; ++i)
    {
        const float d = AimMountDecay(float(i) / 100.f);
        CHECK(d <= prev);
        prev = d;
    }
    CHECK(1.f - AimMountDecay(0.02f) < 0.001f); // no jump at the click
    CHECK(AimMountDecay(0.98f) < 0.001f);       // no bump when the stock beds
}

TEST(PupilModel, SidesGoFirstCentreStays)
{
    const float lose = 1.2f, ring = 0.3f, edge = 0.08f, soft = 0.5f;
    auto V = [&](float qx, float qy, float mx, float my, float k) { return PupilVisibility(qx, qy, mx, my, k, lose, ring * mx, ring * my, edge, soft); };
    // eye in the aim pose: the whole glass clear
    CHECK_NEAR(PupilCoverage(0.f, 0.f, 0.f, lose, 0.f, 0.f, edge, soft, 32), 0.f, 1e-6f);
    // a small sideways correction: centre clear, soft gradient on the eye's side, sharp crescent on the other, top clear
    CHECK_NEAR(V(0.f, 0.f, 0.6f, 0.f, 0.f), 1.f, 0.01f);
    CHECK(V(0.95f, 0.f, 0.6f, 0.f, 0.f) < 0.8f && V(0.95f, 0.f, 0.6f, 0.f, 0.f) > 0.2f); // gradient, not black
    CHECK(V(-0.97f, 0.f, 0.6f, 0.f, 0.f) < 0.05f);                                      // crescent
    CHECK(V(-0.7f, 0.f, 0.6f, 0.f, 0.f) > 0.95f);                                       // sharp: clear just inside it
    CHECK(V(0.f, 0.95f, 0.6f, 0.f, 0.f) > 0.8f);
    // a vertical correction: top and bottom, the sides clear
    CHECK(V(0.f, 0.95f, 0.f, 0.6f, 0.f) < 0.8f && V(0.f, -0.97f, 0.f, 0.6f, 0.f) < 0.05f);
    CHECK(V(0.95f, 0.f, 0.f, 0.6f, 0.f) > 0.8f);
    // the eye out of the exit pupil (a kick): the whole glass dark
    CHECK(PupilCoverage(1.5f, 0.f, 0.f, lose, ring * 1.5f, 0.f, edge, soft, 32) > 0.99f);
    // a wrong eye distance: a soft tunnel, the centre stays clear
    CHECK_NEAR(V(0.f, 0.f, 0.f, 0.f, 1.f), 1.f, 1e-5f);
    CHECK(V(0.9f, 0.f, 0.f, 0.f, 1.f) < 0.3f);
    CHECK(PupilCoverage(0.f, 0.f, 0.5f, lose, 0.f, 0.f, edge, soft, 32) < PupilCoverage(0.f, 0.f, 1.f, lose, 0.f, 0.f, edge, soft, 32));
    // no tube-end shift: no crescent
    CHECK(PupilVisibility(-0.97f, 0.f, 0.6f, 0.f, 0.f, lose, 0.f, 0.f, edge, soft) > 0.9f);
    // a pure tilt (no eye offset): only the sharp crescent, the rest and the centre clear
    CHECK_NEAR(PupilVisibility(0.f, 0.f, 0.f, 0.f, 0.f, lose, 0.2f, 0.f, edge, soft), 1.f, 1e-5f);
    CHECK(PupilVisibility(-0.95f, 0.f, 0.f, 0.f, 0.f, lose, 0.2f, 0.f, edge, soft) < 0.05f);
    CHECK(PupilVisibility(0.95f, 0.f, 0.f, 0.f, 0.f, lose, 0.2f, 0.f, edge, soft) > 0.99f);
    // a pure translation (offset, no tube-end shift): only the soft gradient on the eye's side
    CHECK(PupilVisibility(-0.95f, 0.f, 0.6f, 0.f, 0.f, lose, 0.f, 0.f, edge, soft) > 0.99f);
    CHECK(PupilVisibility(0.95f, 0.f, 0.6f, 0.f, 0.f, lose, 0.f, 0.f, edge, soft) < 0.8f);
}

TEST(AdsKinetics, PushAndBreathing)
{
    // a swing to the right pushes the front forward, to the left pulls it back, less; none at rest
    CHECK_NEAR(AdsPushZ(0.f, 0.f, 1.f, 1.f), 0.f, 1e-9f);
    const float r = AdsPushZ(0.01f, 0.f, 1.f, 1.f), l = AdsPushZ(-0.01f, 0.f, 1.f, 1.f);
    CHECK(r > 0.f && l < 0.f && r > -l);
    CHECK(AdsPushZ(0.f, 0.01f, 1.f, 1.f) < 0.f && AdsPushZ(0.f, 0.01f, 1.f, -1.f) > 0.f); // pitch part, sign adjustable
    CHECK_NEAR(AdsPushZ(0.01f, 0.01f, 0.f, 1.f), 0.f, 1e-9f);
    // breathing: a few mm along the line of sight, larger after moving, off at 0
    float zmax = 0.f;
    for (int i = 0; i < 100; ++i)
        zmax = (std::max)(zmax, std::fabs(AdsBreathing(float(i) / 100.f, 0.f, 1.f).z));
    CHECK(zmax > 0.001f && zmax < 0.0015f);
    CHECK(std::fabs(AdsBreathing(0.25f, 1.f, 1.f).z) > std::fabs(AdsBreathing(0.25f, 0.f, 1.f).z));
    CHECK_NEAR(AdsBreathing(0.25f, 1.f, 0.f).z, 0.f, 1e-9f);
}

TEST(ImmersionSprings, HipAndAimApart)
{
    CHECK_NEAR(BlendHipAds(0.75f, 1.f, 0.f), 0.75f, 1e-6f); // hip: the hip setting only
    CHECK_NEAR(BlendHipAds(0.75f, 1.f, 1.f), 1.f, 1e-6f); // full aim: the aim setting only
    CHECK_NEAR(BlendHipAds(0.75f, 1.f, 0.5f), 0.875f, 1e-6f);
    CHECK_NEAR(BlendHipAds(0.75f, 1.f, 2.f), 1.f, 1e-6f);
}
