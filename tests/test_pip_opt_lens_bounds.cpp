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
// current observation is recorded unconditionally (fallback frames included). Single disc
// centered at (cu, cv) with the TightInput glass size, identity visual, weapon key 7.
bool SimFrame(PipLensSetPrev& hist, unsigned discFrame, unsigned frame, float cu, float cv, float scopeTan, float rs)
{
    const float u0 = cu - 0.095f, u1 = cu + 0.095f, v0 = cv - 0.17f, v1 = cv + 0.17f;
    const std::uint64_t id = 0x1234ull;
    const std::uint64_t sig = PipLensSetSignature(1, &id, 7ull);
    const bool steady = PipLensSetSteady(discFrame, frame, hist, sig, 1, &id, &u0, &u1, &v0, &v1, scopeTan, rs);
    PipLensSetRecord(hist, frame, sig, 1, &id, &u0, &u1, &v0, &v1, cu, cv, scopeTan, rs);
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

TEST(PipLensBounds, ScreenEdgeResScaleKeepsBlurTap)
{
    // G2: at resScale 0.35 a visible lens fragment at u = 0.995 maps to RT u = 0.67325 and
    // its blur tap reaches 0.68225. Clamping the padded rect in screen UV would cut the
    // scissor at 0.675; clip-then-map-then-expand keeps 0.68725.
    PipLensTightInput in = TightInput();
    in.resScale = 0.35f;
    in.centerU = 0.9475f;
    in.projU0 = 0.995f - 0.095f;
    in.projU1 = 0.995f;
    PipLensTightResult out;
    CHECK(PipLensTight(in, out));
    const float rtEdge = (out.rectUv.u1 - 0.5f) * in.resScale + 0.5f;
    CHECK(rtEdge >= 0.68225f); // the blur tap stays inside the scissor
    CHECK(rtEdge > 0.675f); // the old screen-clamped edge
}

TEST(PipLensBounds, ChromaPadMatchesShaderFormula)
{
    // Re-check 5 reference point: at power 0.02 and 60 deg main FOV the shader's max
    // offset is 0.5 * 0.5^3.5 * (2*0.02 + 0.012) ~= 0.0023 RT UV.
    CHECK_NEAR(PipLensChromaPadRt(0.02f, 60.f), 0.5f * 0.0884f * (0.04f + 0.012f), 1e-6);
    // Power 1 at 60 deg: 0.5 * 0.0884 * (2 + 0.012).
    CHECK_NEAR(PipLensChromaPadRt(1.f, 60.f), 0.5f * 0.0884f * 2.012f, 1e-6);
    CHECK(PipLensChromaPadRt(1.f, 60.f) > PipLensChromaPadRt(0.5f, 60.f));
    CHECK(PipLensChromaPadRt(0.5f, 60.f) > 0.f);
    // Power 0 keeps the shader's FOV term (zoom multiplier), not zero.
    CHECK_NEAR(PipLensChromaPadRt(0.f, 60.f), 0.5f * 0.0884f * 0.012f, 1e-7);
    // H6: a negative power mirrors the shader offset instead of vanishing: the pad
    // bounds the absolute value (0.012 is the 60-deg FOV term).
    CHECK_NEAR(PipLensChromaPadRt(-0.1f, 60.f), 0.5f * 0.0884f * 0.188f, 1e-6);
    CHECK_NEAR(PipLensChromaPadRt(-1.f, 60.f), 0.5f * 0.0884f * 1.988f, 1e-6);
    // Bad inputs: NaN power pads 0 (the engine falls back to the formula instead);
    // bad FOV falls back to zoomMul 1.
    CHECK_NEAR(PipLensChromaPadRt(std::nanf(""), 60.f), 0.f, 1e-9);
    CHECK_NEAR(PipLensChromaPadRt(1.f, 0.f), 0.5f * 0.0884f * 3.f, 1e-6);
    CHECK_NEAR(PipLensChromaPadRt(1.f, std::nanf("")), 0.5f * 0.0884f * 3.f, 1e-6);
    // Narrow FOV shrinks zoomMul (same 0.004*(180/fov) as the shader): 0.004*36 = 0.144.
    CHECK_NEAR(PipLensChromaPadRt(0.f, 5.f), 0.5f * 0.0884f * 0.144f, 1e-6);
    // Tiny FOV clamps zoomMul at 1 (same min() as the shader): 0.004*360 = 1.44.
    CHECK_NEAR(PipLensChromaPadRt(0.f, 0.5f), 0.5f * 0.0884f * 1.f, 1e-6);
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
    PipLensSetPrev hist;
    CHECK(!SimFrame(hist, 41, 42, 0.5f, 0.5f, 0.3f, 1.f)); // no observation yet: fallback
    CHECK(SimFrame(hist, 42, 43, 0.5f, 0.5f, 0.3f, 1.f)); // second steady frame: tight
    CHECK(SimFrame(hist, 43, 44, 0.5f, 0.5f, 0.3f, 1.f)); // consecutive frames stay tight
}

TEST(PipLensBounds, RecoveryAfterFallback)
{
    PipLensSetPrev hist;
    CHECK(!SimFrame(hist, 41, 42, 0.5f, 0.5f, 0.3f, 1.f));
    CHECK(SimFrame(hist, 42, 43, 0.5f, 0.5f, 0.3f, 1.f));
    // Frame 44 falls back inside PipLensTight (e.g. degenerate bounds) but its observation
    // was still recorded by SimFrame, so frame 45 recovers without a restart frame.
    CHECK(SimFrame(hist, 43, 44, 0.5f, 0.5f, 0.3f, 1.f));
    CHECK(SimFrame(hist, 44, 45, 0.5f, 0.5f, 0.3f, 1.f));
}

TEST(PipLensBounds, ZoomChangeFallsBackOnceThenRecovers)
{
    PipLensSetPrev hist;
    CHECK(!SimFrame(hist, 41, 42, 0.5f, 0.5f, 0.3f, 1.f));
    CHECK(SimFrame(hist, 42, 43, 0.5f, 0.5f, 0.3f, 1.f));
    CHECK(!SimFrame(hist, 43, 44, 0.5f, 0.5f, 0.31f, 1.f)); // zoom changed: fallback
    CHECK(SimFrame(hist, 44, 45, 0.5f, 0.5f, 0.31f, 1.f)); // new zoom recorded: tight again
    CHECK(!SimFrame(hist, 45, 46, 0.5f, 0.5f, 0.31f, 0.8f)); // res scale changed: fallback
    CHECK(SimFrame(hist, 46, 47, 0.5f, 0.5f, 0.31f, 0.8f));
}

TEST(PipLensBounds, SteadyGates)
{
    PipLensSetPrev hist;
    const float su0 = 0.5f - 0.095f, su1 = 0.5f + 0.095f, sv0 = 0.5f - 0.17f, sv1 = 0.5f + 0.17f;
    const std::uint64_t sid = 0x1234ull;
    const std::uint64_t ssig = PipLensSetSignature(1, &sid, 7ull);
    PipLensSetRecord(hist, 41, ssig, 1, &sid, &su0, &su1, &sv0, &sv1, 0.5f, 0.5f, 0.3f, 1.f);
    CHECK(PipLensSetSteady(41, 42, hist, ssig, 1, &sid, &su0, &su1, &sv0, &sv1, 0.3f, 1.f));
    const float eu0 = su0 + kPipLensMaxShiftUv - 1e-5f, eu1 = su1 + kPipLensMaxShiftUv - 1e-5f; // just inside
    CHECK(PipLensSetSteady(41, 42, hist, ssig, 1, &sid, &eu0, &eu1, &sv0, &sv1, 0.3f, 1.f));
    const float ou0 = su0 + kPipLensMaxShiftUv + 1e-5f; // just outside
    CHECK(!PipLensSetSteady(41, 42, hist, ssig, 1, &sid, &ou0, &su1, &sv0, &sv1, 0.3f, 1.f));
    const float fu0 = su0 + 2.f * kPipLensMaxShiftUv; // fast flick
    CHECK(!PipLensSetSteady(41, 42, hist, ssig, 1, &sid, &fu0, &su1, &sv0, &sv1, 0.3f, 1.f));
    CHECK(!PipLensSetSteady(40, 42, hist, ssig, 1, &sid, &su0, &su1, &sv0, &sv1, 0.3f, 1.f)); // stale disc
    CHECK(!PipLensSetSteady(41, 43, hist, ssig, 1, &sid, &su0, &su1, &sv0, &sv1, 0.3f, 1.f)); // gap
    CHECK(!PipLensSetSteady(41, 42, hist, ssig, 1, &sid, &su0, &su1, &sv0, &sv1, 0.31f, 1.f)); // zoom changed
    CHECK(!PipLensSetSteady(41, 42, hist, ssig, 1, &sid, &su0, &su1, &sv0, &sv1, 0.3f, 0.8f)); // res scale changed
    const std::uint64_t osig = PipLensSetSignature(1, &sid, 8ull); // same lens, other weapon
    CHECK(!PipLensSetSteady(41, 42, hist, osig, 1, &sid, &su0, &su1, &sv0, &sv1, 0.3f, 1.f));
    const std::uint64_t other = 0x5678ull; // same geometry, other visual: identity mismatch
    CHECK(!PipLensSetSteady(41, 42, hist, ssig, 1, &other, &su0, &su1, &sv0, &sv1, 0.3f, 1.f));
}

TEST(PipLensBounds, SetSignatureDistinguishesLensSets)
{
    const std::uint64_t a = 0x1111ull, b = 0x2222ull;
    const std::uint64_t ab[2] = {a, b}, ba[2] = {b, a};
    CHECK(PipLensSetSignature(1, &a, 7ull) != PipLensSetSignature(1, &b, 7ull)); // other visual
    CHECK(PipLensSetSignature(1, &a, 7ull) != PipLensSetSignature(1, &a, 8ull)); // other weapon
    CHECK(PipLensSetSignature(1, &a, 7ull) != PipLensSetSignature(2, ab, 7ull)); // other count
    // A registration order swap is the same set: it must not restart the hold.
    CHECK(PipLensSetSignature(2, ab, 7ull) == PipLensSetSignature(2, ba, 7ull)); // order-free
    CHECK(PipLensSetSignature(2, ab, 7ull) == PipLensSetSignature(2, ab, 7ull)); // stable
}

TEST(PipLensBounds, OppositeDiscShiftsAreNotSteady)
{
    // Two discs shift in opposite directions so the union mean center does not move. The old
    // mean-center gate would go tight on a too-small rect; the per-disc gate must not.
    PipLensSetPrev hist;
    const std::uint64_t ids[2] = {0x1111ull, 0x2222ull};
    const std::uint64_t sig = PipLensSetSignature(2, ids, 7ull);
    const float u0[2] = {0.30f, 0.60f}, u1[2] = {0.40f, 0.70f}, v0[2] = {0.40f, 0.40f}, v1[2] = {0.60f, 0.60f};
    PipLensSetRecord(hist, 41, sig, 2, ids, u0, u1, v0, v1, 0.5f, 0.5f, 0.3f, 1.f);
    const float e = 1.5f * kPipLensMaxShiftUv;
    const float nu0[2] = {u0[0] + e, u0[1] - e}, nu1[2] = {u1[0] + e, u1[1] - e}; // mean fixed
    CHECK(!PipLensSetSteady(41, 42, hist, sig, 2, ids, nu0, nu1, v0, v1, 0.3f, 1.f));
    CHECK(PipLensSetExtentsSame(hist, 2, ids, u0, u1, v0, v1));
    CHECK(!PipLensSetExtentsSame(hist, 2, ids, nu0, nu1, v0, v1));
}

TEST(PipLensBounds, EyecupGenericUnionSteady)
{
    // Eyecup lens plus a second PiP-sampling mesh (G1): both discs must stay put, and a lost
    // disc (newly hidden lens) changes the set even when the old disc does not move.
    PipLensSetPrev hist;
    const std::uint64_t ids[2] = {0x1111ull, 0x2222ull};
    const std::uint64_t sig2 = PipLensSetSignature(2, ids, 7ull);
    const float u0[2] = {0.40f, 0.55f}, u1[2] = {0.60f, 0.65f}, v0[2] = {0.35f, 0.40f}, v1[2] = {0.65f, 0.60f};
    PipLensSetRecord(hist, 41, sig2, 2, ids, u0, u1, v0, v1, 0.5f, 0.5f, 0.3f, 1.f);
    CHECK(PipLensSetSteady(41, 42, hist, sig2, 2, ids, u0, u1, v0, v1, 0.3f, 1.f)); // both still
    const std::uint64_t sig1 = PipLensSetSignature(1, ids, 7ull); // second mesh hidden
    CHECK(!PipLensSetSteady(41, 42, hist, sig1, 1, ids, u0, u1, v0, v1, 0.3f, 1.f));
}

TEST(PipLensBounds, OrderSwapStaysSteady)
{
    // Registration order swap (R3): same visuals, same extents, swapped slots. The old
    // index-compared gate restarted the hold; the identity-matched gate stays steady.
    PipLensSetPrev hist;
    const std::uint64_t ids[2] = {0x1111ull, 0x2222ull};
    const std::uint64_t sig = PipLensSetSignature(2, ids, 7ull);
    const float u0[2] = {0.30f, 0.60f}, u1[2] = {0.40f, 0.70f}, v0[2] = {0.40f, 0.40f}, v1[2] = {0.60f, 0.60f};
    PipLensSetRecord(hist, 41, sig, 2, ids, u0, u1, v0, v1, 0.5f, 0.5f, 0.3f, 1.f);
    const std::uint64_t swapped[2] = {0x2222ull, 0x1111ull};
    const float su0[2] = {u0[1], u0[0]}, su1[2] = {u1[1], u1[0]}, sv0[2] = {v0[1], v0[0]}, sv1[2] = {v1[1], v1[0]};
    const std::uint64_t ssig = PipLensSetSignature(2, swapped, 7ull);
    CHECK(ssig == sig);
    CHECK(PipLensSetSteady(41, 42, hist, ssig, 2, swapped, su0, su1, sv0, sv1, 0.3f, 1.f));
    CHECK(PipLensSetExtentsSame(hist, 2, swapped, su0, su1, sv0, sv1));
}

TEST(PipLensBounds, OverflowCountIsNotSteady)
{
    // More than kPipMaxLensDiscs discs: the pure gate refuses, the engine falls back with
    // PipLensReason::Overflow before consulting history.
    PipLensSetPrev hist;
    const std::uint64_t ids[4] = {1ull, 2ull, 3ull, 4ull};
    const float u0[4] = {}, u1[4] = {}, v0[4] = {}, v1[4] = {};
    CHECK(!PipLensSetSteady(41, 42, hist, 0ull, 5, ids, u0, u1, v0, v1, 0.3f, 1.f));
    CHECK(!PipLensSetExtentsSame(hist, 5, ids, u0, u1, v0, v1));
}

TEST(PipLensBounds, FrameResolveCoversRegistrationPath)
{
    // Pure decision behind PipLensPrevDiscs: the whole generic set is validated first,
    // and a fresh eyecup calibration with no matching disc is EyecupMismatch (R2), never
    // silently dropped.
    using D = PipLensFrameDecision;
    CHECK(PipLensFrameResolve(false, false, false, false, false) == D::None);
    CHECK(PipLensFrameResolve(false, true, true, true, false) == D::None); // no frame wins
    CHECK(PipLensFrameResolve(true, true, false, false, false) == D::Overflow);
    CHECK(PipLensFrameResolve(true, true, true, true, true) == D::Overflow); // overflow first
    CHECK(PipLensFrameResolve(true, false, true, false, false) == D::Invalid);
    CHECK(PipLensFrameResolve(true, false, false, true, false) == D::EyecupMismatch);
    CHECK(PipLensFrameResolve(true, false, false, true, true) == D::Ready); // matched upgrade
    CHECK(PipLensFrameResolve(true, false, false, false, false) == D::Ready); // no eyecup
    CHECK(PipLensFrameResolve(true, false, false, false, true) == D::Ready); // stale match ignored
    CHECK(PipLensFrameResolve(true, false, true, true, false) == D::Invalid); // invalid first
}

TEST(PipLensBounds, ClampInsetKeepsHalfTexelInside)
{
    // Engine mapping: scissor pixels -> RT UV, inset by half a texel (1920x1080 target).
    const PipLensUvRect r = PipLensClampInset(100.f / 1920.f, 200.f / 1080.f, 1820.f / 1920.f, 880.f / 1080.f, 1920.f, 1080.f);
    CHECK_NEAR(r.u0, 100.5f / 1920.f, 1e-7);
    CHECK_NEAR(r.v0, 200.5f / 1080.f, 1e-7);
    CHECK_NEAR(r.u1, 1819.5f / 1920.f, 1e-7);
    CHECK_NEAR(r.v1, 879.5f / 1080.f, 1e-7);
    // At cvar 0 the input is the full (formula) PiP rect: the clamp is a no-op apart
    // from the half-texel edge inset.
    const PipLensUvRect full = PipLensClampInset(0.f, 0.f, 1.f, 1.f, 1920.f, 1080.f);
    CHECK_NEAR(full.u0, 0.5f / 1920.f, 1e-9);
    CHECK_NEAR(full.v0, 0.5f / 1080.f, 1e-9);
    CHECK_NEAR(full.u1, 1.f - 0.5f / 1920.f, 1e-9);
    CHECK_NEAR(full.v1, 1.f - 0.5f / 1080.f, 1e-9);
    // Degenerate input stays ordered (the shader does a plain clamp).
    const PipLensUvRect tiny = PipLensClampInset(0.5f, 0.5f, 0.5f, 0.5f, 1920.f, 1080.f);
    CHECK(tiny.u1 >= tiny.u0);
    CHECK(tiny.v1 >= tiny.v0);
    // Unknown target size: no inset, rect passes through.
    const PipLensUvRect raw = PipLensClampInset(0.1f, 0.2f, 0.9f, 0.8f, 0.f, 0.f);
    CHECK_NEAR(raw.u0, 0.1f, 1e-9);
    CHECK_NEAR(raw.v1, 0.8f, 1e-9);
}

TEST(PipLensBounds, PredictCenterExtrapolatesOneShift)
{
    PipLensSetPrev hist;
    const float pu0 = 0.5f - 0.095f, pu1 = 0.5f + 0.095f, pv0 = 0.5f - 0.17f, pv1 = 0.5f + 0.17f;
    const std::uint64_t pid = 0x1234ull;
    const std::uint64_t psig = PipLensSetSignature(1, &pid, 7ull);
    PipLensSetRecord(hist, 41, psig, 1, &pid, &pu0, &pu1, &pv0, &pv1, 0.50f, 0.50f, 0.3f, 1.f);
    float pu = 0.f, pv = 0.f;
    PipLensSetPredict(hist, 0.51f, 0.50f, pu, pv);
    CHECK_NEAR(pu, 0.52f, 1e-6);
    CHECK_NEAR(pv, 0.50f, 1e-6);
    PipLensSetPredict(hist, 0.60f, 0.50f, pu, pv); // clamped to the max shift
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
    CHECK_NEAR(PipLensSpecterPad(3.5f), kPipLensSpecterShiftUv, 1e-9); // (3,4): truncates to 3, pads anyway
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

TEST(PipLensGs, MeshScaleMatchesShaderBranches)
{
    // K <= 1.001 passes the GS through unscaled (gs:35-41); non-finite K is not a scale.
    CHECK_NEAR(PipGsMeshScale(1.f, false, -1.f), 1.f, 1e-9);
    CHECK_NEAR(PipGsMeshScale(1.001f, true, -1.f), 1.f, 1e-9);
    CHECK_NEAR(PipGsMeshScale(std::nanf(""), false, -1.f), 1.f, 1e-9);
    CHECK_NEAR(PipGsMeshScale(1e30f, false, -1.f), PipGsMeshScale(2.5f, false, -1.f), 1e-9); // clamped
    // Generic branch (gs:59-62): K * (1 + bezel_extra) * (0.5/0.48). K = 2.5 saturates
    // both ramps: bezel_extra = 0.09 + 0.04.
    CHECK_NEAR(PipGsMeshScale(2.5f, false, -1.f), 2.5f * 1.13f * (0.5f / 0.48f), 1e-5);
    // K = 1.2: rim_t saturates to 1, hard_t stays 0, bezel_extra = 0.09.
    CHECK_NEAR(PipGsMeshScale(1.2f, false, -1.f), 1.2f * 1.09f * (0.5f / 0.48f), 1e-5);
    // SUSAT branch (susat gs:62-64): K * (1 + 0.25 * rim_t / K) * (0.5/0.48).
    CHECK_NEAR(PipGsMeshScale(2.5f, true, -1.f), (2.5f + 0.25f) * (0.5f / 0.48f), 1e-5);
    CHECK_NEAR(PipGsMeshScale(1.f, true, -1.f), 1.f, 1e-9); // passthrough wins over susat
    // Eyecup branch (gs:66, susat gs:65): K * fit * (0.5/0.48), either shader.
    CHECK_NEAR(PipGsMeshScale(2.f, false, 1.f), 2.f * (0.5f / 0.48f), 1e-6);
    CHECK_NEAR(PipGsMeshScale(2.f, true, 1.f), 2.f * (0.5f / 0.48f), 1e-6);
    // The scale grows with K on every branch (the CPU takes the max over one K only).
    CHECK(PipGsMeshScale(2.5f, false, -1.f) > PipGsMeshScale(1.5f, false, -1.f));
    CHECK(PipGsMeshScale(2.5f, true, -1.f) > PipGsMeshScale(1.5f, true, -1.f));
}

TEST(PipLensGs, LensCenterReplicatesGsExtrapolation)
{
    // Right triangle holding the lens UV center (0.5, 0.5) on its hypotenuse, like a
    // lens fan triangle: the GS weights recover it exactly.
    const PipGsLensCenterResult c = PipGsLensCenter(0.f, 0.f, 1.f, 0.f, 0.f, 1.f);
    CHECK(c.ok);
    CHECK(c.expand);
    CHECK_NEAR(c.w0, 0.f, 1e-6);
    CHECK_NEAR(c.w1, 0.5f, 1e-6);
    CHECK_NEAR(c.w2, 0.5f, 1e-6);
    // A triangle containing the center keeps every weight in [0, 1].
    const PipGsLensCenterResult inside = PipGsLensCenter(0.f, 0.f, 1.f, 0.f, 0.5f, 1.f);
    CHECK(inside.ok);
    CHECK(inside.expand);
    CHECK(inside.w0 >= 0.f && inside.w0 <= 1.f && inside.w1 >= 0.f && inside.w1 <= 1.f && inside.w2 >= 0.f && inside.w2 <= 1.f);
    CHECK_NEAR(inside.w0 + inside.w1 + inside.w2, 1.f, 1e-6);
    // Degenerate UV triangle: the GS passes it through unscaled (bound plain positions).
    const PipGsLensCenterResult flat = PipGsLensCenter(0.f, 0.f, 1.f, 1.f, 2.f, 2.f);
    CHECK(flat.ok);
    CHECK(!flat.expand);
    // Just below the GS threshold: still passthrough, not invalid.
    const PipGsLensCenterResult tiny = PipGsLensCenter(0.f, 0.f, 1e-5f, 0.f, 0.f, 5e-4f);
    CHECK(tiny.ok); // det = 5e-9 < 1e-8
    CHECK(!tiny.expand);
    // Above the threshold with tiny edges: the center shoots far away, so the weight
    // cap rejects the mesh instead of trusting the threshold alone (2x above 1e-8, so
    // float rounding cannot flip the branch).
    const PipGsLensCenterResult sliver = PipGsLensCenter(0.f, 0.f, 1e-4f, 0.f, 5e-5f, 2e-4f);
    CHECK(!sliver.ok); // det = 2e-8, weights ~1e3
    // Non-finite input is unbounded, never a passthrough.
    const PipGsLensCenterResult bad = PipGsLensCenter(0.f, 0.f, std::nanf(""), 0.f, 0.f, 1.f);
    CHECK(!bad.ok);
}

// Fix round 8 (J1): the conservative 3D projection envelope and the in-plane ellipse radius.
TEST(PipLensSphere, EllipseMaxCircleAndSkew)
{
    // Circle of radius 2: every direction reaches 2.
    CHECK_NEAR(PipLensEllipseMax(4.f, 4.f, 0.f), 2.f, 1e-6);
    // Perpendicular axes of length 3 and 2: the longer wins.
    CHECK_NEAR(PipLensEllipseMax(9.f, 4.f, 0.f), 3.f, 1e-6);
    // Collinear axes of length 2 and 1: cos/sin peak 90 deg apart, so sqrt(4 + 1).
    CHECK_NEAR(PipLensEllipseMax(4.f, 1.f, 2.f), std::sqrt(5.f), 1e-6);
    // Degenerate and invalid input: the caller falls back.
    CHECK_EQ(PipLensEllipseMax(0.f, 0.f, 0.f), 0.f);
    CHECK_EQ(PipLensEllipseMax(-1.f, 4.f, 0.f), 0.f);
    CHECK_EQ(PipLensEllipseMax(std::nanf(""), 4.f, 0.f), 0.f);
}

TEST(PipLensSphere, CenteredSphereIsSymmetric)
{
    // u = 0.5 + 0.5 * x / z, v = 0.5 - 0.5 * y / z; sphere at (0,0,10) radius 1.
    // w in [9, 11], so u1 = 0.5 + 0.5 * 1 / 9 and u0 mirrors it.
    PipLensSphereUv out;
    CHECK(PipLensProjectSphere(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 1.f, out));
    CHECK_NEAR(out.u0, 0.5 - 0.5 / 9.0, 1e-6);
    CHECK_NEAR(out.u1, 0.5 + 0.5 / 9.0, 1e-6);
    CHECK_NEAR(out.v0, 0.5 - 0.5 / 9.0, 1e-6);
    CHECK_NEAR(out.v1, 0.5 + 0.5 / 9.0, 1e-6);
}

TEST(PipLensSphere, NearSideWidensPastFlatRing)
{
    // The J1 case: sphere radius 5 around (0,0,10) reaches u1 = 0.5 + 0.5*5/5 = 1,
    // while the flat in-plane ring point (5,0,10) only reaches 0.75.
    PipLensSphereUv out;
    CHECK(PipLensProjectSphere(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 5.f, out));
    CHECK_NEAR(out.u1, 1.0, 1e-6);
    CHECK(out.u1 > 0.75);
}

TEST(PipLensSphere, NearPlaneCrossingFails)
{
    PipLensSphereUv out;
    // Sphere around (0,0,1) radius 2 reaches w = -1: must fall back.
    CHECK(!PipLensProjectSphere(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 1.f, 2.f, out));
    // Grazing the threshold is still a fallback (rule: never shrink the rect to pass).
    CHECK(!PipLensProjectSphere(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 0.5f, 1.f, out));
    // Degenerate and non-finite input fails too.
    CHECK(!PipLensProjectSphere(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 0.f, out));
    CHECK(!PipLensProjectSphere(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        std::nanf(""), 0.f, 10.f, 1.f, out));
}

// Fix round 10 (L1): the slab envelope. Identity rows: u = 0.5 + 0.5 * x / z,
// v = 0.5 - 0.5 * y / z, w = z.
TEST(PipLensSlab, FaceOnPlanarDiscHasNoDepthInflation)
{
    // Flat face-on disc at (0,0,10), in-plane radius 1, zero thickness: the exact
    // flat projection 0.5 +/- 0.5 * 1 / 10, while the sphere of radius 1 around
    // the same center reaches 0.5 +/- 0.5 / 9 through its near side.
    PipLensSphereUv slab;
    CHECK(PipLensProjectSlab(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 1.f, 0.f,
        2.f, 0.f, 0.f, 0.f, 2.f, 0.f, slab));
    CHECK_NEAR(slab.u0, 0.45, 1e-6);
    CHECK_NEAR(slab.u1, 0.55, 1e-6);
    CHECK_NEAR(slab.v0, 0.45, 1e-6);
    CHECK_NEAR(slab.v1, 0.55, 1e-6);
    PipLensSphereUv sphere;
    CHECK(PipLensProjectSphere(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 1.f, sphere));
    CHECK(slab.u0 > sphere.u0);
    CHECK(slab.u1 < sphere.u1);
    CHECK(slab.v0 > sphere.v0);
    CHECK(slab.v1 < sphere.v1);
}

namespace
{
// CPU replica of the engine project() for the slab containment tests below:
// returns false when the point is behind the clip (w <= threshold).
bool SlabTestProject(float ru0, float ru1, float ru2, float ru3,
    float rv0, float rv1, float rv2, float rv3,
    float rw0, float rw1, float rw2, float rw3,
    float px, float py, float pz, float& u, float& v)
{
    const float nu = ru0 * px + ru1 * py + ru2 * pz + ru3;
    const float nv = rv0 * px + rv1 * py + rv2 * pz + rv3;
    const float w = rw0 * px + rw1 * py + rw2 * pz + rw3;
    if (!(w > 1e-4f))
        return false;
    u = 0.5f + 0.5f * nu / w;
    v = 0.5f - 0.5f * nv / w;
    return std::isfinite(u) && std::isfinite(v);
}

// Deterministic PRNG (fixed seed LCG): the containment tests must not depend on
// rand() or on any shared global state.
float SlabTestRand(std::uint32_t& s)
{
    s = s * 1664525u + 1013904223u;
    return float(s >> 8) * (1.f / 16777216.f);
}
} // namespace

// A tilted disc (30 deg about x) and a disc with thickness contain random sampled
// 3D points of the slab: with zero thickness the slab rect also sits inside the
// sphere rect for the same center and radius (same box center, smaller extents).
TEST(PipLensSlab, TiltedAndThickDiscsContainSampledPoints)
{
    // Camera rolled 20 deg about the view axis; w row exact.
    const float c20 = 0.9396926f, s20 = 0.3420201f;
    const float ru0 = c20, ru1 = s20, ru2 = 0.f, ru3 = 0.f;
    const float rv0 = -s20, rv1 = c20, rv2 = 0.f, rv3 = 0.f;
    const float rw0 = 0.f, rw1 = 0.f, rw2 = 1.f, rw3 = 0.f;
    // Lens plane tilted 30 deg about x: axisU along x, axisV in the y/z plane.
    const float c30 = 0.8660254f, s30 = 0.5f;
    const float aux = 2.f, auy = 0.f, auz = 0.f;
    const float avx = 0.f, avy = 2.f * c30, avz = 2.f * s30;
    const float cx = 0.3f, cy = -0.2f, cz = 10.f;
    const float rDisc = 1.2f;
    for (int thickCase = 0; thickCase < 2; ++thickCase)
    {
        const float thick = thickCase == 0 ? 0.f : 0.35f;
        PipLensSphereUv slab;
        CHECK(PipLensProjectSlab(
            ru0, ru1, ru2, ru3, rv0, rv1, rv2, rv3, rw0, rw1, rw2, rw3,
            cx, cy, cz, rDisc, thick, aux, auy, auz, avx, avy, avz, slab));
        // With zero thickness the slab box sits inside the sphere box (same
        // center, per-row extents no wider), so its rect does too.
        if (thick == 0.f)
        {
            PipLensSphereUv sphere;
            CHECK(PipLensProjectSphere(
                ru0, ru1, ru2, ru3, rv0, rv1, rv2, rv3, rw0, rw1, rw2, rw3,
                cx, cy, cz, rDisc, sphere));
            CHECK(slab.u0 >= sphere.u0 - 1e-6f);
            CHECK(slab.u1 <= sphere.u1 + 1e-6f);
            CHECK(slab.v0 >= sphere.v0 - 1e-6f);
            CHECK(slab.v1 <= sphere.v1 + 1e-6f);
        }
        // Sample the slab: random in-plane disc points at random off-plane
        // offsets in [-thick, +thick]. All must project inside the rect.
        const float ulen = std::sqrt(aux * aux + auy * auy + auz * auz);
        const float uh0 = aux / ulen, uh1 = auy / ulen, uh2 = auz / ulen;
        float nx = auy * avz - auz * avy, ny = auz * avx - aux * avz, nz = aux * avy - auy * avx;
        const float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
        nx /= nlen;
        ny /= nlen;
        nz /= nlen;
        const float vh0 = ny * uh2 - nz * uh1, vh1 = nz * uh0 - nx * uh2, vh2 = nx * uh1 - ny * uh0;
        std::uint32_t rng = 0x12345678u + std::uint32_t(thickCase);
        for (int k = 0; k < 200; ++k)
        {
            const float ang = SlabTestRand(rng) * 2.f * 3.14159265f;
            const float rho = SlabTestRand(rng) * rDisc;
            const float h = (SlabTestRand(rng) * 2.f - 1.f) * thick;
            const float ca = std::cos(ang), sa = std::sin(ang);
            const float px = cx + rho * (ca * uh0 + sa * vh0) + h * nx;
            const float py = cy + rho * (ca * uh1 + sa * vh1) + h * ny;
            const float pz = cz + rho * (ca * uh2 + sa * vh2) + h * nz;
            float u = 0.f, v = 0.f;
            CHECK(SlabTestProject(
                ru0, ru1, ru2, ru3, rv0, rv1, rv2, rv3, rw0, rw1, rw2, rw3, px, py, pz, u, v));
            CHECK(u >= slab.u0 - 1e-5f);
            CHECK(u <= slab.u1 + 1e-5f);
            CHECK(v >= slab.v0 - 1e-5f);
            CHECK(v <= slab.v1 + 1e-5f);
        }
    }
}

// The near-plane rule still applies to the slab: a w extent reaching the
// threshold falls back instead of shrinking the rect.
TEST(PipLensSlab, NearPlaneCrossingFails)
{
    PipLensSphereUv out;
    // Face-on disc at (0,0,1) with in-plane radius 2 under a sheared w row:
    // w = 0.9 * x + z reaches 1 - 1.8 < 0 over the disc -> fallback.
    CHECK(!PipLensProjectSlab(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.9f, 0.f, 1.f, 0.f,
        0.f, 0.f, 1.f, 2.f, 0.f,
        2.f, 0.f, 0.f, 0.f, 2.f, 0.f, out));
}

// Degenerate axes, a missing thickness, or non-finite input prove no bound: the
// caller keeps the sphere envelope (or the formula), never a smaller rect.
TEST(PipLensSlab, DegenerateAxesOrMissingThickFails)
{
    PipLensSphereUv out;
    // Zero-length axisU.
    CHECK(!PipLensProjectSlab(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 1.f, 0.f,
        0.f, 0.f, 0.f, 0.f, 2.f, 0.f, out));
    // Zero-length axisV.
    CHECK(!PipLensProjectSlab(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 1.f, 0.f,
        2.f, 0.f, 0.f, 0.f, 0.f, 0.f, out));
    // Exactly parallel axes span no stable plane (1-ulp cross products point
    // anywhere), so the slab has no proven normal.
    CHECK(!PipLensProjectSlab(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 1.f, 0.f,
        2.f, 0.f, 0.f, 4.f, 0.f, 0.f, out));
    // Missing thickness (fit without a proven normal): keep the sphere.
    CHECK(!PipLensProjectSlab(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 1.f, -1.f,
        2.f, 0.f, 0.f, 0.f, 2.f, 0.f, out));
    // Non-finite thickness or center: no bound.
    CHECK(!PipLensProjectSlab(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 10.f, 1.f, std::nanf(""),
        2.f, 0.f, 0.f, 0.f, 2.f, 0.f, out));
    CHECK(!PipLensProjectSlab(
        1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        std::nanf(""), 0.f, 10.f, 1.f, 0.f,
        2.f, 0.f, 0.f, 0.f, 2.f, 0.f, out));
}

// Fix round 8 (J2): expanded-bound vs passthrough-bound selection.
TEST(PipLensGs, BoundRadiusSelectsPassthrough)
{
    // At S == 1 (and on invalid scales) the plain-positions bound applies, even with
    // an unbounded expansion recorded.
    CHECK_NEAR(PipGsBoundRadius(1.3f, 0.2f, 5.f, 1.f), 1.3, 1e-6);
    CHECK_NEAR(PipGsBoundRadius(1.3f, 0.2f, 5.f, std::nanf("")), 1.3, 1e-6);
    CHECK_NEAR(PipGsBoundRadius(1.3f, 0.2f, 5.f, 0.5f), 1.3, 1e-6);
    // Above 1 the validated expansion applies.
    CHECK_NEAR(PipGsBoundRadius(0.5f, 0.2f, 0.5f, 2.f), 1.2, 1e-6);
    CHECK_NEAR(PipGsBoundRadius(0.5f, 0.2f, 0.5f, 1.5f), 0.95, 1e-6);
}

// Fix round 9 (K2): above 1 the expanded radius is the wider of the passthrough
// bound and the expanded shape, so passthrough triangles stay covered.
TEST(PipLensGs, PassthroughBoundsExpandedRadius)
{
    // Passthrough bound wider than the expanded shape: it wins.
    CHECK_NEAR(PipGsBoundRadius(1.3f, 0.2f, 0.5f, 2.f), 1.3, 1e-6);
    CHECK_NEAR(PipGsBoundRadius(1.3f, 0.2f, 0.5f, 1.5f), 1.3, 1e-6);
    // Expanded shape wider: it wins.
    CHECK_NEAR(PipGsBoundRadius(0.4f, 0.2f, 0.5f, 2.f), 1.2, 1e-6);
    // At S == 1 the passthrough bound still applies alone.
    CHECK_NEAR(PipGsBoundRadius(1.3f, 0.2f, 0.5f, 1.f), 1.3, 1e-6);
}

// Fix round 9 (K1, Gershgorin tightening): bind-space radii widen into HUD-world
// units by at most the Gershgorin bound of A'A, exact for rotations and uniform
// scales so the normal case pays no 73% tax.
TEST(PipLensGs, StretchBoundWidensWithScale)
{
    // Identity stretches nothing.
    CHECK_NEAR(PipStretchBoundGershgorin(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f), 1.f, 1e-6f);
    // Pure rotation stretches nothing either.
    CHECK_NEAR(
        PipStretchBoundGershgorin(0.f, -1.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f), 1.f, 1e-5f);
    // Uniform bone scale 1.3: exact.
    CHECK_NEAR(
        PipStretchBoundGershgorin(1.3f, 0.f, 0.f, 0.f, 1.3f, 0.f, 0.f, 0.f, 1.3f), 1.3f, 1e-5f);
    // Non-uniform scale diag(1, 1, 2): the largest stretch wins, exact.
    CHECK_NEAR(
        PipStretchBoundGershgorin(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 2.f), 2.f, 1e-6f);
    // Shear [[1,1,0],[0,1,0],[0,0,1]]: A'A = [[1,1,0],[1,2,0],[0,0,1]], row sums
    // 2, 3, 1, so the bound is sqrt(3); the true largest singular value is
    // sqrt((3 + sqrt(5)) / 2) ~= 1.618, covered with margin.
    const float sh =
        PipStretchBoundGershgorin(1.f, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f);
    CHECK_NEAR(sh, 1.7320508f, 1e-5f);
    CHECK(sh >= 1.618034f);
    // Scaled world radius still covers the scaled bind radius.
    CHECK(1.3f * PipGsBoundRadius(1.f, 0.2f, 0.5f, 2.f) >= 1.3f * 1.f);
    // Degenerate and non-finite maps: the caller falls back, never scales by them.
    CHECK(PipStretchBoundGershgorin(0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f) <= 0.f);
    CHECK(!std::isfinite(PipStretchBoundGershgorin(
        std::nanf(""), 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f)));
}

TEST(PipLensGs, CacheSeparatesMeshLifetimesAndShaderVariants)
{
    const PipLensKey first{1, false}, same{1, false}, changedShader{1, true}, reloaded{2, false};
    CHECK(first == same);
    CHECK(!(first == changedShader));
    CHECK(!(first == reloaded));
}

// Fix round 9 (K2): an early index-traversal failure invalidates the fit at every
// scale, since the partial passR covered only the walked prefix.
TEST(PipLensGs, IncompleteTraversalInvalidatesFit)
{
    CHECK(PipLensFitUsable(true, true));
    CHECK(!PipLensFitUsable(true, false));
    CHECK(!PipLensFitUsable(false, true));
    CHECK(!PipLensFitUsable(false, false));
}
