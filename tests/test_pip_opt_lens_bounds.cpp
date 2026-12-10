#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

#include <cmath>

using namespace pipdlssg;

namespace
{
PipLensTightInput TightInput()
{
    PipLensTightInput in;
    in.centerU = 0.5f;
    in.centerV = 0.5f;
    // PSO-like glass at the test settings: ~19% wide, ~34% tall (projected perimeter bounds).
    in.projU0 = 0.5f - 0.095f;
    in.projU1 = 0.5f + 0.095f;
    in.projV0 = 0.5f - 0.17f;
    in.projV1 = 0.5f + 0.17f;
    in.clipW = 0.3f;
    in.resScale = 1.f;
    in.pipTanHalfY = 0.15f; // ~17 deg PiP FOV
    // fASPECT is height/width (0.5625 at 16:9), so tanX = tanY / fASPECT.
    in.pipTanHalfX = 0.15f / 0.5625f;
    in.maxCullTanY = 1.f; // wide-open formula bounds for geometry tests
    in.maxCullTanX = 1.f;
    in.steady = true;
    return in;
}

// One simulated engine frame: steady is judged against the last observation, then the
// current observation is recorded unconditionally (fallback frames included).
bool SimFrame(PipLensPrevState& hist, unsigned discFrame, unsigned frame, float cu, float cv, float scopeTan, float rs)
{
    const bool steady = PipLensSteady(discFrame, frame, hist, cu, cv, scopeTan, rs);
    PipLensRecord(hist, frame, cu, cv, scopeTan, rs);
    return steady;
}
} // namespace

TEST(PipLensBounds, RectFromDiscPadsAndScales)
{
    PipLensTightResult out;
    CHECK(PipLensTight(TightInput(), out));
    // (0.095 + 0.04) * 2 = 0.27 wide, (0.17 + 0.04) * 2 = 0.42 tall, centered.
    CHECK_NEAR(out.rectUv.u0, 0.5f - 0.135f, 1e-6);
    CHECK_NEAR(out.rectUv.u1, 0.5f + 0.135f, 1e-6);
    CHECK_NEAR(out.rectUv.v0, 0.5f - 0.21f, 1e-6);
    CHECK_NEAR(out.rectUv.v1, 0.5f + 0.21f, 1e-6);
    CHECK_NEAR(out.scHx, 0.135f, 1e-6); // resScale 1: half-width as-is
    CHECK_NEAR(out.scHy, 0.21f, 1e-6);
    // Cull tangents: farthest RT NDC edge * the actual PiP projection tangent.
    CHECK_NEAR(out.cullTanY, 0.42f * 0.15f, 1e-6);
    CHECK_NEAR(out.cullTanX, 0.27f * (0.15f / 0.5625f), 1e-6);
    CHECK_NEAR(out.centerU, 0.5f, 1e-6);
    CHECK_NEAR(out.centerV, 0.5f, 1e-6);
}

TEST(PipLensBounds, CullContainsEveryScissorPixel)
{
    PipLensTightInput in = TightInput();
    in.centerU = 0.56f;
    in.projU0 = 0.56f - 0.095f;
    in.projU1 = 0.56f + 0.095f;
    in.resScale = 0.8f;
    PipLensTightResult out;
    CHECK(PipLensTight(in, out));
    // Both RT edges on both axes must be inside the cull tangents.
    const float su0 = (out.rectUv.u0 - 0.5f) * in.resScale + 0.5f, su1 = (out.rectUv.u1 - 0.5f) * in.resScale + 0.5f;
    const float sv0 = (out.rectUv.v0 - 0.5f) * in.resScale + 0.5f, sv1 = (out.rectUv.v1 - 0.5f) * in.resScale + 0.5f;
    CHECK(out.cullTanX >= std::fabs(2.f * su0 - 1.f) * in.pipTanHalfX - 1e-6f);
    CHECK(out.cullTanX >= std::fabs(2.f * su1 - 1.f) * in.pipTanHalfX - 1e-6f);
    CHECK(out.cullTanY >= std::fabs(2.f * sv0 - 1.f) * in.pipTanHalfY - 1e-6f);
    CHECK(out.cullTanY >= std::fabs(2.f * sv1 - 1.f) * in.pipTanHalfY - 1e-6f);
}

TEST(PipLensBounds, ResScaleMapsScissorAndCull)
{
    PipLensTightInput in = TightInput();
    in.resScale = 0.8f;
    PipLensTightResult out;
    CHECK(PipLensTight(in, out));
    CHECK_NEAR(out.scHx, 0.135f * 0.8f, 1e-6);
    CHECK_NEAR(out.scHy, 0.21f * 0.8f, 1e-6);
    // Cull is derived from the rect in RT UV: edges shrink by 0.8, tangents do not change.
    CHECK_NEAR(out.cullTanY, 0.42f * 0.8f * 0.15f, 1e-6);
    CHECK_NEAR(out.cullTanX, 0.27f * 0.8f * (0.15f / 0.5625f), 1e-6);
    CHECK_NEAR(out.rectUv.u0, 0.5f - 0.135f, 1e-6); // the glass rect itself does not move
}

TEST(PipLensBounds, ProjectedBoundsUsedVerbatim)
{
    // A rolled camera makes the projected disc wider than the old diagonal radii: the
    // perimeter bounds the engine passes in must be used as-is, not shrunk to a radius.
    PipLensTightInput in = TightInput();
    in.projU0 = 0.5f - 0.15f;
    in.projU1 = 0.5f + 0.15f;
    PipLensTightResult out;
    CHECK(PipLensTight(in, out));
    CHECK_NEAR(out.rectUv.u1 - out.rectUv.u0, 0.38f, 1e-6);
}

TEST(PipLensBounds, ClampKeepsRectOnScreen)
{
    PipLensTightInput in = TightInput();
    in.centerU = 0.05f;
    in.centerV = 0.9f;
    in.projU0 = 0.05f - 0.095f;
    in.projU1 = 0.05f + 0.095f;
    in.projV0 = 0.9f - 0.17f;
    in.projV1 = 0.9f + 0.17f;
    PipLensTightResult out;
    CHECK(PipLensTight(in, out));
    CHECK(out.rectUv.u0 >= 0.f);
    CHECK(out.rectUv.v1 <= 1.f);
    CHECK(out.rectUv.u1 > out.rectUv.u0);
    CHECK(out.rectUv.v1 > out.rectUv.v0);
}

TEST(PipLensBounds, FullyOffScreenFallsBack)
{
    PipLensTightInput in = TightInput();
    in.centerU = 2.f; // behind the edge: padded rect clamps to empty
    in.projU0 = 2.f - 0.095f;
    in.projU1 = 2.f + 0.095f;
    PipLensTightResult out;
    CHECK(!PipLensTight(in, out));
}

TEST(PipLensBounds, DegenerateDiscFallsBack)
{
    PipLensTightResult out;
    PipLensTightInput in = TightInput();
    in.projU1 = in.projU0; // zero width
    CHECK(!PipLensTight(in, out));
    in = TightInput();
    in.projV1 = in.projV0 - 0.01f; // inverted
    CHECK(!PipLensTight(in, out));
    in = TightInput();
    in.projU1 = in.projU0 + 1.6f; // implausibly large
    CHECK(!PipLensTight(in, out));
    in = TightInput();
    in.clipW = -0.1f; // lens center behind the camera
    CHECK(!PipLensTight(in, out));
    in = TightInput();
    in.steady = false;
    CHECK(!PipLensTight(in, out));
}

TEST(PipLensBounds, CullNeverWiderThanFormula)
{
    PipLensTightResult out;
    PipLensTightInput in = TightInput();
    in.maxCullTanY = 0.42f * 0.15f * 0.99f; // just under the tight value
    in.maxCullTanX = 1.f;
    CHECK(!PipLensTight(in, out));
    in = TightInput();
    in.maxCullTanX = 0.27f * (0.15f / 0.5625f) * 0.99f;
    in.maxCullTanY = 1.f;
    CHECK(!PipLensTight(in, out));
}

TEST(PipLensBounds, StartupFirstFrameFallsBackSecondGoesTight)
{
    PipLensPrevState hist;
    CHECK(!SimFrame(hist, 41, 42, 0.5f, 0.5f, 0.3f, 1.f)); // no observation yet: fallback
    CHECK(SimFrame(hist, 42, 43, 0.5f, 0.5f, 0.3f, 1.f)); // second steady frame: tight
    CHECK(SimFrame(hist, 43, 44, 0.5f, 0.5f, 0.3f, 1.f)); // consecutive frames stay tight
}

TEST(PipLensBounds, RecoveryAfterFallback)
{
    PipLensPrevState hist;
    CHECK(!SimFrame(hist, 41, 42, 0.5f, 0.5f, 0.3f, 1.f));
    CHECK(SimFrame(hist, 42, 43, 0.5f, 0.5f, 0.3f, 1.f));
    // Frame 44 falls back inside PipLensTight (e.g. degenerate bounds) but its observation
    // was still recorded by SimFrame, so frame 45 recovers without a restart frame.
    CHECK(SimFrame(hist, 43, 44, 0.5f, 0.5f, 0.3f, 1.f));
    CHECK(SimFrame(hist, 44, 45, 0.5f, 0.5f, 0.3f, 1.f));
}

TEST(PipLensBounds, ZoomChangeFallsBackOnceThenRecovers)
{
    PipLensPrevState hist;
    CHECK(!SimFrame(hist, 41, 42, 0.5f, 0.5f, 0.3f, 1.f));
    CHECK(SimFrame(hist, 42, 43, 0.5f, 0.5f, 0.3f, 1.f));
    CHECK(!SimFrame(hist, 43, 44, 0.5f, 0.5f, 0.31f, 1.f)); // zoom changed: fallback
    CHECK(SimFrame(hist, 44, 45, 0.5f, 0.5f, 0.31f, 1.f)); // new zoom recorded: tight again
    CHECK(!SimFrame(hist, 45, 46, 0.5f, 0.5f, 0.31f, 0.8f)); // res scale changed: fallback
    CHECK(SimFrame(hist, 46, 47, 0.5f, 0.5f, 0.31f, 0.8f));
}

TEST(PipLensBounds, SteadyGates)
{
    PipLensPrevState hist;
    PipLensRecord(hist, 41, 0.5f, 0.5f, 0.3f, 1.f);
    CHECK(PipLensSteady(41, 42, hist, 0.5f, 0.5f, 0.3f, 1.f));
    CHECK(PipLensSteady(41, 42, hist, 0.5f + kPipLensMaxShiftUv, 0.5f, 0.3f, 1.f)); // on the edge
    CHECK(!PipLensSteady(41, 42, hist, 0.5f + 2.f * kPipLensMaxShiftUv, 0.5f, 0.3f, 1.f)); // fast flick
    CHECK(!PipLensSteady(40, 42, hist, 0.5f, 0.5f, 0.3f, 1.f)); // stale disc
    CHECK(!PipLensSteady(41, 43, hist, 0.5f, 0.5f, 0.3f, 1.f)); // gap: no observation last frame
}

TEST(PipLensBounds, PredictCenterExtrapolatesOneShift)
{
    PipLensPrevState hist;
    PipLensRecord(hist, 41, 0.50f, 0.50f, 0.3f, 1.f);
    float pu = 0.f, pv = 0.f;
    PipLensPredictCenter(hist, 0.51f, 0.50f, pu, pv);
    CHECK_NEAR(pu, 0.52f, 1e-6);
    CHECK_NEAR(pv, 0.50f, 1e-6);
    PipLensPredictCenter(hist, 0.60f, 0.50f, pu, pv); // clamped to the max shift
    CHECK_NEAR(pu, 0.60f + kPipLensMaxShiftUv, 1e-6);
}

TEST(PipLensBounds, OffCenterRectWidensCenteredCull)
{
    PipLensTightInput in = TightInput();
    in.centerU = 0.56f; // lens slightly off-center (weapon still settling)
    in.projU0 = 0.56f - 0.095f;
    in.projU1 = 0.56f + 0.095f;
    PipLensTightResult out;
    CHECK(PipLensTight(in, out));
    // Rect follows the lens, cull extends to the farther edge so it covers the scissor.
    CHECK_NEAR(out.rectUv.u0, 0.56f - 0.135f, 1e-6);
    CHECK_NEAR(out.cullTanX, (0.56f + 0.135f - 0.5f) * 2.f * (0.15f / 0.5625f), 1e-6);
}

TEST(PipLensBounds, SpecterShiftWidensOnlyX)
{
    // Engine input: X pad carries the RT_SPECTER bound (0.20 screen UV) on top of the
    // base pad; Y keeps the base pad only.
    PipLensTightInput in = TightInput();
    in.padUvX = kPipLensPadUv + kPipLensSpecterShiftUv;
    PipLensTightResult out;
    CHECK(PipLensTight(in, out));
    CHECK_NEAR(out.rectUv.u1 - out.rectUv.u0, 0.19f + 2.f * 0.24f, 1e-6); // 0.67
    CHECK_NEAR(out.rectUv.v1 - out.rectUv.v0, 0.42f, 1e-6);
    CHECK_NEAR(out.scHx, 0.335f, 1e-6);
    CHECK_NEAR(out.scHy, 0.21f, 1e-6);
}

TEST(PipLensBounds, SpecterPadOnlyForSpecterReticle)
{
    CHECK_NEAR(PipLensSpecterPad(float(kPipLensReticleSpecter)), kPipLensSpecterShiftUv, 1e-9);
    CHECK_NEAR(PipLensSpecterPad(4.5f), kPipLensSpecterShiftUv, 1e-9); // the shader truncates to 4
    CHECK_NEAR(PipLensSpecterPad(0.f), 0.f, 1e-9);
    CHECK_NEAR(PipLensSpecterPad(3.f), 0.f, 1e-9);
    CHECK_NEAR(PipLensSpecterPad(5.f), 0.f, 1e-9);
    CHECK_NEAR(PipLensSpecterPad(std::nanf("")), kPipLensSpecterShiftUv, 1e-9); // unknown: pad
}

TEST(PipLensBounds, TestSettingsEstimate)
{
    // AK-74 + PSO at ls 1.85, rs 1.0: glass ~19% x ~34% (BOARD), with the engine pads
    // (base pad in Y, base + RT_SPECTER bound in X).
    PipLensTightInput in = TightInput();
    in.padUvX = kPipLensPadUv + kPipLensSpecterShiftUv;
    PipLensTightResult out;
    CHECK(PipLensTight(in, out));
    const float w = out.rectUv.u1 - out.rectUv.u0; // 0.67
    const float h = out.rectUv.v1 - out.rectUv.v0; // 0.42
    CHECK_NEAR(w, 0.67f, 1e-6);
    CHECK_NEAR(h, 0.42f, 1e-6);
    // ~28.1% of the screen vs the formula's ~64.5%: about 2.3x fewer pixels. Without the
    // Specter bound it would be 0.27 x 0.42 (~11.3%); the bound is kept because the engine
    // cannot prove a PSO/SUSAT lens never runs the RT_SPECTER shift.
    CHECK(std::fabs(w * h - 0.2814f) < 1e-4);
    CHECK(w * h < 0.30f);
}

TEST(PipHudMotion, ThresholdsAndNaN)
{
    CHECK(!PipHudMotionExceeds(0.f, 0.f)); // identical HUD transform: still settled
    CHECK(!PipHudMotionExceeds(kPipHudMaxDeltaPos, kPipHudMaxDeltaRot));
    CHECK(PipHudMotionExceeds(kPipHudMaxDeltaPos * 2.f, 0.f)); // bob / strafe offset
    CHECK(PipHudMotionExceeds(0.f, kPipHudMaxDeltaRot * 2.f)); // inertia / tilt
    CHECK(PipHudMotionExceeds(std::nanf(""), 0.f)); // garbage counts as motion
    CHECK(PipHudMotionExceeds(0.f, std::nanf("")));
}

TEST(PipHudMotion, HoldOffAfterMotion)
{
    int hold = kPipHudHoldFrames; // starts unsettled
    // quiet frames count down to settled, never below 0
    for (int i = 0; i < kPipHudHoldFrames; ++i)
    {
        CHECK(hold > 0);
        hold = PipHudHoldNext(hold, false);
    }
    CHECK(hold == 0);
    CHECK(PipHudHoldNext(hold, false) == 0);
    // motion on the first frame (e.g. strafe starts while aimed + eIdle) re-arms at once
    hold = PipHudHoldNext(hold, true);
    CHECK(hold == kPipHudHoldFrames);
    // one quiet frame is not enough
    hold = PipHudHoldNext(hold, false);
    CHECK(hold > 0);
    // motion during the countdown restarts it
    hold = PipHudHoldNext(hold, true);
    CHECK(hold == kPipHudHoldFrames);
}

namespace
{
// Fmatrix layout: rows i, j, k, c, 4 floats each (the 4th is padding).
struct Mat4
{
    float m[16] = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
};
} // namespace

TEST(PipHudMotion, TransformDeltaDetectsBoneAndAttachMotion)
{
    Mat4 a, b;
    float dPos = 0.f, dRot = 0.f;
    PipTransformDelta(a.m, b.m, dPos, dRot);
    CHECK_NEAR(dPos, 0.f, 1e-9);
    CHECK_NEAR(dRot, 0.f, 1e-9);
    CHECK(!PipHudMotionExceeds(dPos, dRot));

    // Translation only (e.g. the anchor bone of a hands animation slides): position delta.
    b.m[12] += 0.001f;
    b.m[13] += 0.001f;
    PipTransformDelta(a.m, b.m, dPos, dRot);
    CHECK_NEAR(dPos, std::sqrt(2.f) * 0.001f, 1e-7);
    CHECK_NEAR(dRot, 0.f, 1e-9);
    CHECK(PipHudMotionExceeds(dPos, dRot));

    // Rotation only: the largest basis-row difference counts, the padding column is ignored.
    Mat4 c;
    c.m[3] = 5.f; // padding of row i
    c.m[4] = 0.01f; // row j.x
    dPos = dRot = 0.f;
    PipTransformDelta(a.m, c.m, dPos, dRot);
    CHECK_NEAR(dPos, 0.f, 1e-9);
    CHECK_NEAR(dRot, 0.01f, 1e-7);
    CHECK(PipHudMotionExceeds(dPos, dRot));

    // Running maxima over many bones: a quiet bone after a moving one must not reset the result.
    Mat4 quiet;
    PipTransformDelta(a.m, quiet.m, dPos, dRot);
    CHECK_NEAR(dRot, 0.01f, 1e-7);
}

TEST(PipHudMotion, TransformDeltaSubThresholdAndNaN)
{
    Mat4 a, b;
    b.m[12] = kPipHudMaxDeltaPos * 0.5f;
    b.m[1] = kPipHudMaxDeltaRot * 0.5f;
    float dPos = 0.f, dRot = 0.f;
    PipTransformDelta(a.m, b.m, dPos, dRot);
    CHECK(!PipHudMotionExceeds(dPos, dRot)); // tiny drift stays settled

    // NaN is sticky: a later finite bone must not clear it.
    Mat4 bad;
    bad.m[13] = std::nanf("");
    PipTransformDelta(a.m, bad.m, dPos, dRot);
    Mat4 ok;
    PipTransformDelta(a.m, ok.m, dPos, dRot);
    CHECK(PipHudMotionExceeds(dPos, dRot));

    float dPos2 = 0.f, dRot2 = 0.f;
    Mat4 badRot;
    badRot.m[2] = std::nanf("");
    PipTransformDelta(a.m, badRot.m, dPos2, dRot2);
    PipTransformDelta(a.m, ok.m, dPos2, dRot2);
    CHECK(PipHudMotionExceeds(dPos2, dRot2));
}
