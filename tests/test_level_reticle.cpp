#include "mini_test.h"

#include "../ogsr_engine/Include/level_grade_shader.h"
#include "../ogsr_engine/Include/level_reticle.h"
#include "../ogsr_engine/Include/level_reticle_shader.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <limits>
#include <regex>
#include <string>
#include <vector>

#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

// CPU tests for the Batch 3 first slice reticle geometry contract:
// exact R4 3dss_reticle.gs / 3dss_reticle_susat.gs branches, attribute
// preservation, eyecup fit vs bezel fallback, degenerate UV handling,
// off-centre shifted zoom/reentry, invalid inputs, and pip_lens_clamp.h
// half-texel UV clamping.

namespace {
using namespace level_reticle;

Vertex makeVertex(float u, float v, float hx, float hy, float hz, float hw,
                  float vx, float vy, float vz,
                  float wx, float wy, float wz,
                  float tag) {
    Vertex vert{};
    vert.hpos = Vec4{hx, hy, hz, hw};
    vert.tc0 = Vec2{u, v};
    vert.w_P = Vec3{wx, wy, wz};
    vert.w_T = Vec3{1.f + tag, 0.f, 0.f};
    vert.w_B = Vec3{0.f, 1.f + tag, 0.f};
    vert.w_N = Vec3{0.f, 0.f, 1.f + tag};
    vert.v_P = Vec3{vx, vy, vz};
    vert.v_T = Vec3{0.f, 1.f, tag};
    vert.v_B = Vec3{tag, 0.f, 1.f};
    vert.v_N = Vec3{1.f, tag, 0.f};
    return vert;
}

std::array<Vertex, 3> makeStandardTri() {
    // Non-degenerate triangle containing UV (0.5, 0.5) off-centre.
    return {
        makeVertex(0.1f, 0.2f, -0.4f, -0.3f, 0.5f, 1.f, -0.04f, -0.03f, 0.20f, 10.f, 20.f, 30.f, 0.1f),
        makeVertex(0.9f, 0.2f,  0.4f, -0.3f, 0.6f, 1.2f,  0.04f, -0.03f, 0.21f, 11.f, 20.f, 30.5f, 0.2f),
        makeVertex(0.3f, 0.9f, -0.2f,  0.4f, 0.7f, 1.4f, -0.02f,  0.04f, 0.22f, 10.25f, 21.f, 31.f, 0.3f),
    };
}

void checkPreservedAttributes(const Vertex& in, const Vertex& out) {
    CHECK_NEAR(out.tc0.x, in.tc0.x, 0.0);
    CHECK_NEAR(out.tc0.y, in.tc0.y, 0.0);
    CHECK_NEAR(out.w_T.x, in.w_T.x, 0.0);
    CHECK_NEAR(out.w_T.y, in.w_T.y, 0.0);
    CHECK_NEAR(out.w_T.z, in.w_T.z, 0.0);
    CHECK_NEAR(out.w_B.x, in.w_B.x, 0.0);
    CHECK_NEAR(out.w_B.y, in.w_B.y, 0.0);
    CHECK_NEAR(out.w_B.z, in.w_B.z, 0.0);
    CHECK_NEAR(out.w_N.x, in.w_N.x, 0.0);
    CHECK_NEAR(out.w_N.y, in.w_N.y, 0.0);
    CHECK_NEAR(out.w_N.z, in.w_N.z, 0.0);
    CHECK_NEAR(out.v_T.x, in.v_T.x, 0.0);
    CHECK_NEAR(out.v_T.y, in.v_T.y, 0.0);
    CHECK_NEAR(out.v_T.z, in.v_T.z, 0.0);
    CHECK_NEAR(out.v_B.x, in.v_B.x, 0.0);
    CHECK_NEAR(out.v_B.y, in.v_B.y, 0.0);
    CHECK_NEAR(out.v_B.z, in.v_B.z, 0.0);
    CHECK_NEAR(out.v_N.x, in.v_N.x, 0.0);
    CHECK_NEAR(out.v_N.y, in.v_N.y, 0.0);
    CHECK_NEAR(out.v_N.z, in.v_N.z, 0.0);
}

TEST(LevelReticle, AnyMarkedVertexDiscardsOrPassesBeforeScaleAndDegenerateUv) {
    // Degenerate UV AND scale enabled, yet vertex 2 alone has tc0.x > 1.5.
    std::array<Vertex, 3> tri = makeStandardTri();
    tri[1].tc0 = tri[0].tc0;
    tri[2].tc0 = Vec2{1.51f, 0.9f};

    std::string error;
    Result r{};

    Params discardParams{};
    discardParams.pipParams = Vec4{1.f, 1.f, 0.f, 1.5f};
    CHECK(transformTriangle(tri, discardParams, r, error));
    CHECK(r.outcome == Outcome::Discard);
    CHECK(r.branch == Branch::MarkedDiscard);

    // Same triangle with pipParams.x <= 0.5 passes through untouched.
    Params passParams{};
    passParams.pipParams = Vec4{0.5f, 1.f, 0.f, 1.5f};
    CHECK(transformTriangle(tri, passParams, r, error));
    CHECK(r.outcome == Outcome::Pass);
    CHECK(r.branch == Branch::MarkedPass);
    CHECK_NEAR(r.meshScale, 1.0, 1e-6);
    CHECK_NEAR(r.out[2].hpos.x, tri[2].hpos.x, 0.0);
    CHECK_NEAR(r.out[2].v_P.z, tri[2].v_P.z, 0.0);
    CHECK_NEAR(r.out[2].w_P.x, tri[2].w_P.x, 0.0);
    checkPreservedAttributes(tri[2], r.out[2]);

    // Exactly 1.5 is NOT marked (strict > 1.5).
    tri = makeStandardTri();
    tri[0].tc0.x = 1.5f;
    CHECK(transformTriangle(tri, discardParams, r, error));
    CHECK(r.outcome == Outcome::Expand);
}

TEST(LevelReticle, ScaleDisabledOrAtOrBelowThresholdPassesThrough) {
    const auto tri = makeStandardTri();
    std::string error;
    Result r{};

    // y <= 0.5 disables scaling even with w > 1.001.
    Params disabled{};
    disabled.pipParams = Vec4{0.f, 0.5f, 0.f, 1.8f};
    CHECK(transformTriangle(tri, disabled, r, error));
    CHECK(r.outcome == Outcome::Pass);
    CHECK(r.branch == Branch::ScaleDisabledOrUnity);
    CHECK_NEAR(r.scaleK, 1.0, 1e-6);
    CHECK_NEAR(r.meshScale, 1.0, 1e-6);
    CHECK_NEAR(r.out[0].hpos.x, tri[0].hpos.x, 0.0);

    // w == 1.001 does not exceed threshold (> 1.001).
    Params unity{};
    unity.pipParams = Vec4{0.f, 1.f, 0.f, 1.001f};
    CHECK(transformTriangle(tri, unity, r, error));
    CHECK(r.outcome == Outcome::Pass);
    CHECK(r.branch == Branch::ScaleDisabledOrUnity);
    CHECK_NEAR(r.out[1].w_P.y, tri[1].w_P.y, 0.0);
}

TEST(LevelReticle, DegenerateUvPassesThroughWithoutNaN) {
    std::array<Vertex, 3> tri = makeStandardTri();
    tri[0].tc0 = Vec2{0.2f, 0.2f};
    tri[1].tc0 = Vec2{0.4f, 0.4f};
    tri[2].tc0 = Vec2{0.6f, 0.6f}; // collinear -> det == 0

    Params params{};
    params.pipParams = Vec4{0.f, 1.f, 0.f, 1.4f};
    std::string error;
    Result r{};
    CHECK(transformTriangle(tri, params, r, error));
    CHECK(r.outcome == Outcome::Pass);
    CHECK(r.branch == Branch::DegenerateUv);
    CHECK(std::fabs(r.detUv) < kDegenerateUvDet);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK_NEAR(r.out[i].hpos.x, tri[i].hpos.x, 0.0);
        CHECK_NEAR(r.out[i].v_P.x, tri[i].v_P.x, 0.0);
        CHECK_NEAR(r.out[i].w_P.z, tri[i].w_P.z, 0.0);
        checkPreservedAttributes(tri[i], r.out[i]);
    }
}

TEST(LevelReticle, StandardAndSusatBezelExpansionMatchExactR4Math) {
    const auto tri = makeStandardTri();
    std::string error;
    Result rStd{}, rSusat{};

    const float K = 1.425f;
    Params pStd{};
    pStd.variant = Variant::Standard;
    pStd.pipParams = Vec4{0.f, 1.f, 0.f, K};
    pStd.eyecupCW = 1.0f; // inactive (<= 1.001)

    Params pSusat = pStd;
    pSusat.variant = Variant::Susat;

    CHECK(transformTriangle(tri, pStd, rStd, error));
    CHECK(transformTriangle(tri, pSusat, rSusat, error));
    CHECK(rStd.outcome == Outcome::Expand);
    CHECK(rStd.branch == Branch::ExpandBezel);
    CHECK(rSusat.outcome == Outcome::Expand);
    CHECK(rSusat.branch == Branch::ExpandBezel);

    // Expected Standard S_mesh: rim_t = 1, hard_t = (1.425-1.35)/0.15 = 0.5,
    // bezel_extra = (0.09 + 0.04 * 0.5) * 1.0 = 0.11.
    const float expectedStd = K * (1.f + 0.11f) * (0.5f / 0.48f);
    // Expected SUSAT S_mesh: rim_t = 1, bezel_extra = 0.25 / K -> K + 0.25.
    const float expectedSusat = (K + 0.25f) * (0.5f / 0.48f);

    CHECK_NEAR(rStd.meshScale, expectedStd, 1e-5);
    CHECK_NEAR(rSusat.meshScale, expectedSusat, 1e-5);
    CHECK(std::fabs(rStd.meshScale - rSusat.meshScale) > 0.05f);

    // Barycentric UV centre reconstructs (0.5, 0.5).
    const float recU = rStd.w0 * tri[0].tc0.x + rStd.w1 * tri[1].tc0.x + rStd.w2 * tri[2].tc0.x;
    const float recV = rStd.w0 * tri[0].tc0.y + rStd.w1 * tri[1].tc0.y + rStd.w2 * tri[2].tc0.y;
    CHECK_NEAR(recU, 0.5, 1e-6);
    CHECK_NEAR(recV, 0.5, 1e-6);

    // Verify transformed clip/view/world positions and preserved attributes.
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK_NEAR(rStd.out[i].hpos.x,
                   rStd.hposCenter.x + expectedStd * (tri[i].hpos.x - rStd.hposCenter.x), 1e-5);
        CHECK_NEAR(rStd.out[i].hpos.w,
                   rStd.hposCenter.w + expectedStd * (tri[i].hpos.w - rStd.hposCenter.w), 1e-5);
        CHECK_NEAR(rStd.out[i].v_P.z,
                   rStd.vPCenter.z + expectedStd * (tri[i].v_P.z - rStd.vPCenter.z), 1e-5);
        CHECK_NEAR(rStd.out[i].w_P.x,
                   rStd.wPCenter.x + expectedStd * (tri[i].w_P.x - rStd.wPCenter.x), 1e-5);
        checkPreservedAttributes(tri[i], rStd.out[i]);
        checkPreservedAttributes(tri[i], rSusat.out[i]);
    }
}

TEST(LevelReticle, ActiveEyecupFitOverridesBezelForBothVariants) {
    const auto tri = makeStandardTri();
    std::string error;
    Result rStd{}, rSusat{};

    const float K = 1.5f;
    const float fit = 0.92f;
    Params pStd{};
    pStd.variant = Variant::Standard;
    pStd.pipParams = Vec4{0.f, 1.f, 0.f, K};
    pStd.eyecupCW = 1.25f; // active (> 1.001)
    pStd.eyecupFitZ = fit;

    Params pSusat = pStd;
    pSusat.variant = Variant::Susat;

    CHECK(transformTriangle(tri, pStd, rStd, error));
    CHECK(transformTriangle(tri, pSusat, rSusat, error));
    CHECK(rStd.branch == Branch::ExpandEyecupFit);
    CHECK(rSusat.branch == Branch::ExpandEyecupFit);

    const float expected = K * fit * (0.5f / 0.48f);
    CHECK_NEAR(rStd.meshScale, expected, 1e-6);
    CHECK_NEAR(rSusat.meshScale, expected, 1e-6);
    CHECK_NEAR(rStd.out[1].hpos.y, rSusat.out[1].hpos.y, 1e-6);
}

TEST(LevelReticle, OffCentreShiftedZoomAndReentryProduceExactDeltas) {
    // Triangle shifted entirely off-centre in UV (does not contain 0.5, 0.5).
    const std::array<Vertex, 3> tri{
        makeVertex(0.60f, 0.60f, 0.10f, 0.10f, 0.5f, 1.f, 0.01f, 0.01f, 0.25f, 1.f, 1.f, 2.f, 0.1f),
        makeVertex(0.80f, 0.60f, 0.30f, 0.10f, 0.5f, 1.f, 0.03f, 0.01f, 0.25f, 2.f, 1.f, 2.f, 0.2f),
        makeVertex(0.60f, 0.80f, 0.10f, 0.30f, 0.5f, 1.f, 0.01f, 0.03f, 0.25f, 1.f, 2.f, 2.f, 0.3f),
    };
    // Here u0=0.6, v0=0.6, du1=(0.2,0), du2=(0,0.2) -> UV centre (0.5,0.5) maps to
    // hposCenter=(0, 0, 0.5, 1), vPCenter=(0, 0, 0.25), wPCenter=(0.5, 0.5, 2.0).
    std::string error;
    Result rZoom1{}, rReentry{}, rZoom2{};

    Params pZoom{};
    pZoom.variant = Variant::Standard;
    pZoom.pipParams = Vec4{0.f, 1.f, 0.f, 1.35f};
    pZoom.eyecupCW = 1.35f;
    pZoom.eyecupFitZ = 0.96f;

    CHECK(transformTriangle(tri, pZoom, rZoom1, error));
    CHECK_NEAR(rZoom1.hposCenter.x, 0.0, 1e-6);
    CHECK_NEAR(rZoom1.hposCenter.y, 0.0, 1e-6);
    CHECK_NEAR(rZoom1.vPCenter.x, 0.0, 1e-6);
    CHECK_NEAR(rZoom1.wPCenter.x, 0.5, 1e-6);
    CHECK_NEAR(rZoom1.wPCenter.y, 0.5, 1e-6);

    const float s = 1.35f * 0.96f * (0.5f / 0.48f);
    CHECK_NEAR(rZoom1.out[0].hpos.x, 0.10f * s, 1e-5);
    CHECK_NEAR(rZoom1.out[1].hpos.x, 0.30f * s, 1e-5);

    // Reentry back to unity (K = 1.0) returns exact original vertices.
    Params pUnity = pZoom;
    pUnity.pipParams.w = 1.0f;
    CHECK(transformTriangle(tri, pUnity, rReentry, error));
    CHECK(rReentry.outcome == Outcome::Pass);
    CHECK_NEAR(rReentry.out[0].hpos.x, tri[0].hpos.x, 0.0);
    CHECK_NEAR(rReentry.out[1].w_P.x, tri[1].w_P.x, 0.0);

    // Second zoom entry produces identical result (stateless, no cached drift).
    CHECK(transformTriangle(tri, pZoom, rZoom2, error));
    CHECK_NEAR(rZoom2.out[0].hpos.x, rZoom1.out[0].hpos.x, 0.0);
    CHECK_NEAR(rZoom2.out[2].v_P.y, rZoom1.out[2].v_P.y, 0.0);
}

TEST(LevelReticle, BatchTransformCountsAndOmitsDiscarded) {
    const auto keepTri = makeStandardTri();
    auto discardTri = makeStandardTri();
    discardTri[0].tc0.x = 2.0f;
    auto passTri = makeStandardTri();
    passTri[1].tc0 = passTri[0].tc0; // degenerate UV

    std::vector<Vertex> input;
    input.insert(input.end(), keepTri.begin(), keepTri.end());
    input.insert(input.end(), discardTri.begin(), discardTri.end());
    input.insert(input.end(), passTri.begin(), passTri.end());

    Params params{};
    params.pipParams = Vec4{1.f, 1.f, 0.f, 1.25f};
    std::vector<Vertex> output;
    BatchStats stats{};
    std::string error;

    CHECK(transformTriangles(input.data(), input.size(), params, output, stats, error));
    CHECK_EQ(stats.inputTriangles, static_cast<std::size_t>(3));
    CHECK_EQ(stats.expanded, static_cast<std::size_t>(1));
    CHECK_EQ(stats.discarded, static_cast<std::size_t>(1));
    CHECK_EQ(stats.passed, static_cast<std::size_t>(1));
    CHECK_EQ(stats.emittedVertices, static_cast<std::size_t>(6));
    CHECK_EQ(output.size(), static_cast<std::size_t>(6));
}

TEST(LevelReticle, InvalidDataAndWrongVariantRejected) {
    const auto tri = makeStandardTri();
    std::string error;
    Result r{};
    const float nan = std::numeric_limits<float>::quiet_NaN();

    // Unknown variant.
    Params badVar{};
    badVar.variant = static_cast<Variant>(99);
    CHECK(!transformTriangle(tri, badVar, r, error));
    CHECK_EQ(error, "reticle_bad_variant");

    // Non-finite params.
    Params badParams{};
    badParams.pipParams = Vec4{0.f, 1.f, 0.f, nan};
    CHECK(!transformTriangle(tri, badParams, r, error));
    CHECK_EQ(error, "reticle_non_finite_params");

    // Active eyecup with missing/non-positive fit factor.
    Params badFit{};
    badFit.pipParams = Vec4{0.f, 1.f, 0.f, 1.3f};
    badFit.eyecupCW = 1.3f;
    badFit.eyecupFitZ = 0.f;
    CHECK(!transformTriangle(tri, badFit, r, error));
    CHECK_EQ(error, "reticle_bad_eyecup_fit");

    // Non-finite vertex attribute.
    auto badTri = tri;
    badTri[2].w_N.z = nan;
    Params ok{};
    ok.pipParams = Vec4{0.f, 1.f, 0.f, 1.2f};
    CHECK(!transformTriangle(badTri, ok, r, error));
    CHECK_EQ(error, "reticle_non_finite_vertex");

    // Bad triangle count in batch API.
    std::vector<Vertex> out;
    BatchStats stats{};
    CHECK(!transformTriangles(tri.data(), 2, ok, out, stats, error));
    CHECK_EQ(error, "reticle_bad_triangle_count");
    CHECK(!transformTriangles(nullptr, 3, ok, out, stats, error));
    CHECK_EQ(error, "reticle_null_input");
}

TEST(LevelReticle, HalfTexelClampBoundsAndInactiveNoOp) {
    // Inactive clamp leaves UVs untouched (including outside [0, 1]).
    const ClampRect off = inactiveClampRect();
    CHECK(!clampActive(off));
    const Vec2 raw = clampSampleUv(off, Vec2{-0.1f, 1.2f});
    CHECK_NEAR(raw.x, -0.1f, 0.0);
    CHECK_NEAR(raw.y, 1.2f, 0.0);

    // 100x50 RT, tight region [0.2, 0.1]..[0.8, 0.9] -> inset by (0.005, 0.01).
    const ClampRect r = insetHalfTexelClampRect(100, 50, 0.2f, 0.1f, 0.8f, 0.9f);
    CHECK(clampActive(r));
    CHECK(validClampRect(r));
    CHECK_NEAR(r.u0, 0.205, 1e-6);
    CHECK_NEAR(r.v0, 0.110, 1e-6);
    CHECK_NEAR(r.u1, 0.795, 1e-6);
    CHECK_NEAR(r.v1, 0.890, 1e-6);

    const Vec2 clampedLow = clampSampleUv(r, Vec2{0.0f, 0.05f});
    CHECK_NEAR(clampedLow.x, 0.205, 1e-6);
    CHECK_NEAR(clampedLow.y, 0.110, 1e-6);

    const Vec2 clampedHigh = clampSampleUv(r, Vec2{0.99f, 0.95f});
    CHECK_NEAR(clampedHigh.x, 0.795, 1e-6);
    CHECK_NEAR(clampedHigh.y, 0.890, 1e-6);

    const Vec2 inside = clampSampleUv(r, Vec2{0.5f, 0.5f});
    CHECK_NEAR(inside.x, 0.5, 1e-6);
    CHECK_NEAR(inside.y, 0.5, 1e-6);

    // Collapsed or out-of-bounds rect becomes inactive.
    CHECK(!clampActive(insetHalfTexelClampRect(100, 100, 0.5f, 0.5f, 0.505f, 0.9f)));
    CHECK(!clampActive(insetHalfTexelClampRect(0, 100, 0.1f, 0.1f, 0.9f, 0.9f)));
    CHECK(!clampActive(insetHalfTexelClampRect(100, 100, -0.1f, 0.1f, 0.9f, 0.9f)));
}

TEST(LevelReticle, ShaderClassificationMatches3dssScriptVerbatim) {
    Variant gs = Variant::Susat;
    PsVariant ps = PsVariant::Unknown;

    // crosshair/crosshair_pso1sn contains "pso1sn", NOT "3dss_pso" -> Generic PS.
    classifyShaderByTexture("crosshair/crosshair_pso1sn", gs, ps);
    CHECK(gs == Variant::Standard);
    CHECK(ps == PsVariant::Generic);
    CHECK_EQ(std::string(expectedGsName(gs)), "3dss_reticle");
    CHECK_EQ(std::string(expectedPsName(ps)), "3dss_reticle");

    // Only "3dss_pso" selects the PSO pixel shader.
    classifyShaderByTexture("crosshair\\3DSS_PSO_1", gs, ps);
    CHECK(gs == Variant::Standard);
    CHECK(ps == PsVariant::Pso);
    CHECK_EQ(std::string(expectedPsName(ps)), "3dss_reticle_pso");

    // "susat" selects both SUSAT GS and PS.
    classifyShaderByTexture("wpn\\Susat_Cross", gs, ps);
    CHECK(gs == Variant::Susat);
    CHECK(ps == PsVariant::Susat);
    CHECK_EQ(std::string(expectedGsName(gs)), "3dss_reticle_susat");
    CHECK_EQ(std::string(expectedPsName(ps)), "3dss_reticle_susat");
}

TEST(LevelReticle, IsReticlePassAcceptsValidPairsAndRejectsMismatches) {
    Variant gs = Variant::Standard;
    PsVariant ps = PsVariant::Unknown;

    // Non-skinned (SKIN_NONE) and rigid single-bone (RM_SINGLE -> "_0") VS names.
    CHECK(isReticleVsName("3dss_reticle"));
    CHECK(isReticleVsName("3dss_reticle_0"));
    CHECK(isReticleVsName("3DSS_RETICLE_0"));

    // Skinned layouts are accepted; other suffixes are not.
    CHECK(isReticleVsName("3dss_reticle_1"));
    CHECK(isReticleVsName("3dss_reticle_4"));
    CHECK(!isReticleVsName("3dss_reticle_5"));
    CHECK(!isReticleVsName("3dss_reticle_00"));
    CHECK(!isReticleVsName("3dss_reticle_"));
    CHECK(!isReticleVsName("3dss_reticle_extra"));
    CHECK(!isReticleVsName("3dss_base"));
    CHECK(!isReticleVsName("3dss_base_0"));

    CHECK(isReticlePass("3dss_reticle", "3dss_reticle", "3dss_reticle", gs, ps));
    CHECK(gs == Variant::Standard);
    CHECK(ps == PsVariant::Generic);

    CHECK(isReticlePass("3dss_reticle_0", "3dss_reticle", "3dss_reticle", gs, ps));
    CHECK(gs == Variant::Standard);
    CHECK(ps == PsVariant::Generic);

    CHECK(isReticlePass("3dss_reticle", "3dss_reticle", "3dss_reticle_pso", gs, ps));
    CHECK(gs == Variant::Standard);
    CHECK(ps == PsVariant::Pso);

    CHECK(isReticlePass("3dss_reticle_0", "3dss_reticle", "3dss_reticle_pso", gs, ps));
    CHECK(gs == Variant::Standard);
    CHECK(ps == PsVariant::Pso);

    CHECK(isReticlePass("3dss_reticle", "3dss_reticle_susat", "3dss_reticle_susat", gs, ps));
    CHECK(gs == Variant::Susat);
    CHECK(ps == PsVariant::Susat);

    CHECK(isReticlePass("3DSS_RETICLE_0", "3dss_reticle_susat", "3dss_reticle_susat", gs, ps));
    CHECK(gs == Variant::Susat);
    CHECK(ps == PsVariant::Susat);

    // Non-reticle, skinned VS, suffixed GS/PS, or mismatched GS/PS pairings rejected.
    CHECK(!isReticlePass("3dss_base", "3dss_base", "3dss_base", gs, ps));
    CHECK(!isReticlePass("3dss_base_0", "3dss_base", "3dss_zwrite", gs, ps));
    CHECK(isReticlePass("3dss_reticle_1", "3dss_reticle", "3dss_reticle", gs, ps));
    CHECK(!isReticlePass("3dss_reticle_5", "3dss_reticle", "3dss_reticle", gs, ps));
    CHECK(!isReticlePass("3dss_reticle_", "3dss_reticle", "3dss_reticle_pso", gs, ps));
    CHECK(!isReticlePass("3dss_reticle_0", "3dss_reticle_0", "3dss_reticle", gs, ps));
    CHECK(!isReticlePass("3dss_reticle_0", "3dss_reticle", "3dss_reticle_0", gs, ps));
    CHECK(!isReticlePass("3dss_reticle", "3dss_reticle_susat", "3dss_reticle", gs, ps));
    CHECK(!isReticlePass("3dss_reticle", "3dss_reticle", "3dss_reticle_susat", gs, ps));
    CHECK(!isReticlePass("3dss_reticle", "3dss_reticle", "unknown_ps", gs, ps));
}

TEST(LevelReticle, KnownBaseAndZwritePassClassification) {
    CHECK(isKnownBaseOrZwritePass("3dss_base", "3dss_base", "3dss_base"));
    CHECK(isKnownBaseOrZwritePass("3dss_base_0", "3dss_base", "3dss_base"));
    CHECK(isKnownBaseOrZwritePass("3dss_base_0", "3dss_base", "3dss_zwrite"));
    CHECK(isKnownBaseOrZwritePass("3DSS_BASE_4", "3dss_base", "3dss_zwrite"));

    CHECK(!isKnownBaseOrZwritePass("3dss_base_5", "3dss_base", "3dss_base"));
    CHECK(!isKnownBaseOrZwritePass("3dss_base_0", "3dss_base_0", "3dss_base"));
    CHECK(!isKnownBaseOrZwritePass("3dss_base_0", "3dss_base", "3dss_reticle"));
    CHECK(!isKnownBaseOrZwritePass("3dss_reticle_0", "3dss_reticle", "3dss_reticle"));
}

TEST(LevelReticle, BuildVertexFromRigidMatchesReticleVs) {
    Mat4 world{};
    world.m[0] = 1.f; world.m[5] = 1.f; world.m[10] = 1.f; world.m[15] = 1.f;
    world.m[12] = 2.f; world.m[13] = 3.f; world.m[14] = 4.f;

    Mat4 wv{};
    wv.m[0] = 2.f; wv.m[5] = 2.f; wv.m[10] = 2.f; wv.m[15] = 1.f;
    wv.m[12] = -1.f; wv.m[13] = 0.5f; wv.m[14] = 5.f;

    Mat4 wvp{};
    wvp.m[0] = 1.f; wvp.m[5] = 1.f; wvp.m[10] = 0.5f; wvp.m[11] = 1.f;
    wvp.m[14] = 1.f; wvp.m[15] = 2.f;

    const Vertex v = buildVertexFromRigid(
        Vec3{1.f, 2.f, 3.f},
        Vec3{0.f, 1.f, 0.f},
        Vec3{1.f, 0.f, 0.f},
        Vec3{0.f, 0.f, 1.f},
        Vec2{0.25f, 0.75f},
        world, wv, wvp);

    CHECK_NEAR(v.tc0.x, 0.25, 1e-6);
    CHECK_NEAR(v.tc0.y, 0.75, 1e-6);
    CHECK_NEAR(v.w_P.x, 3.0, 1e-6);
    CHECK_NEAR(v.w_P.y, 5.0, 1e-6);
    CHECK_NEAR(v.w_P.z, 7.0, 1e-6);
    CHECK_NEAR(v.w_N.y, 1.0, 1e-6);
    CHECK_NEAR(v.v_P.x, 1.0, 1e-6);
    CHECK_NEAR(v.v_P.y, 4.5, 1e-6);
    CHECK_NEAR(v.v_P.z, 11.0, 1e-6);
    CHECK_NEAR(v.v_T.x, 2.0, 1e-6);
    CHECK_NEAR(v.hpos.x, 1.0, 1e-6);
    CHECK_NEAR(v.hpos.y, 2.0, 1e-6);
    CHECK_NEAR(v.hpos.z, 2.5, 1e-6);
    CHECK_NEAR(v.hpos.w, 5.0, 1e-6);
}

TEST(LevelReticle, StreamValidationAndDigestEnforceInvariants) {
    std::string error;

    // Inactive empty stream is valid.
    Stream s{};
    CHECK(validateStream(s, error));

    // Build a valid active stream with one draw and owned texture payload.
    const auto tri = makeStandardTri();
    Draw d{};
    d.ordinal = 0;
    d.sortKey = 1.5f;
    d.influences = 0;
    d.modelHash = 0x123456789ABCDEF0ULL;
    d.modelName = "wpn_ak74_hud";
    d.vsName = "3dss_reticle";
    d.gsName = "3dss_reticle";
    d.psName = "3dss_reticle";
    d.gsVariant = Variant::Standard;
    d.psVariant = PsVariant::Generic;
    d.world.m[0] = d.world.m[5] = d.world.m[10] = d.world.m[15] = 1.f;
    d.view = d.world;
    d.projection = d.world;
    d.wv = d.world;
    d.wvp = d.world;
    d.inputVertices.assign(tri.begin(), tri.end());
    d.params.variant = Variant::Standard;
    d.params.pipParams = Vec4{1.f, 1.f, 1.f, 1.3f};
    CHECK(transformTriangles(d.inputVertices.data(), d.inputVertices.size(),
                             d.params, d.vertices, d.stats, error));

    auto pixels = std::make_shared<std::vector<std::uint8_t>>(std::size_t{16}, std::uint8_t{0xAB});
    d.sBase.name = "crosshair\\crosshair_pso1sn";
    d.sBase.hash = 0xFEEDFACECAFEBABEULL;
    d.sBase.width = 2;
    d.sBase.height = 2;
    d.sBase.mipCount = 1;
    d.sBase.format = 4;
    d.sBase.byteSize = 16;
    d.sBase.hasData = true;
    d.sBase.ownedPixels = pixels;

    s.active = true;
    s.frame = 42;
    s.play = 10;
    s.generation = 1;
    s.sourceMap = SourceMap::ScopeHudSorted2;
    s.upscaled = true;
    s.clampActive = true;
    s.clampRect = insetHalfTexelClampRect(1024, 1024, 0.25f, 0.25f, 0.75f, 0.75f);
    s.pipParams = d.params.pipParams;
    s.counts.draws = 1;
    s.counts.inputTriangles = static_cast<std::uint32_t>(d.stats.inputTriangles);
    s.counts.discardedTriangles = static_cast<std::uint32_t>(d.stats.discarded);
    s.counts.passedTriangles = static_cast<std::uint32_t>(d.stats.passed);
    s.counts.expandedTriangles = static_cast<std::uint32_t>(d.stats.expanded);
    s.counts.emittedVertices = static_cast<std::uint32_t>(d.stats.emittedVertices);
    s.counts.texturedDraws = 1;
    s.draws.push_back(d);

    CHECK(validateStream(s, error));
    const std::uint64_t digest1 = digestStream(s);
    CHECK(digest1 != 0ULL);

    // Changing texture hash changes digest.
    s.draws[0].sBase.hash ^= 1ULL;
    CHECK(digestStream(s) != digest1);
    s.draws[0].sBase.hash ^= 1ULL;

    // Rigid RM_SINGLE "_0" VS name is accepted in stream validation.
    s.draws[0].vsName = "3dss_reticle_0";
    CHECK(validateStream(s, error));

    // A skin suffix that does not match the captured layout is rejected.
    s.draws[0].vsName = "3dss_reticle_1";
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_unsupported_influences");
    s.draws[0].vsName = "3dss_reticle";

    // Variant / shader-name mismatch rejected in stream validation.
    s.draws[0].psName = "3dss_reticle_pso";
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_bad_pass_names");
    s.draws[0].psName = "3dss_reticle";

    // Bad clamp rect rejected.
    const ClampRect savedClamp = s.clampRect;
    s.clampRect = ClampRect{0.8f, 0.2f, 0.2f, 0.8f};
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_invalid_clamp_rect");
    s.clampRect = savedClamp;

    // Bad texture payload byte size rejected.
    s.draws[0].sBase.byteSize = 32;
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_bad_texture_payload");
    s.draws[0].sBase.byteSize = 16;

    // Inactive stream with draws rejected.
    s.active = false;
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_inactive_with_draws");
}

TEST(LevelReticle, ShaderExportsValidation) {
    ShaderExports ex{};
    ex.param1 = Vec4{2.0f, 1.5f, 1.2f, 0.0f};
    ex.param2 = Vec4{0.1f, 0.0f, 0.0f, 1.5f};
    ex.param3 = Vec4{0.0f, 0.0f, 0.1f, 0.2f};
    ex.param4 = Vec4{1.0f, 1.0f, 1.0f, 6.0f};
    ex.markNumber = Vec4{0.0f, 0.0f, 0.075f, 0.0f};
    ex.markColor = Vec4{1.0f, 0.2f, 0.2f, 1.0f};
    ex.hudParams = Vec4{1.0f, 55.0f, 0.0f, 20.0f};
    ex.fov = 67.5f;
    ex.valid = true;
    CHECK(isFiniteShaderExports(ex));

    ex.fov = std::numeric_limits<float>::quiet_NaN();
    CHECK(!isFiniteShaderExports(ex));

    // ValidateStream rejects non-finite active exports.
    Stream s{};
    Draw d{};
    d.ordinal = 0;
    d.vsName = "3dss_reticle_0";
    d.gsName = "3dss_reticle";
    d.psName = "3dss_reticle";
    d.gsVariant = Variant::Standard;
    d.psVariant = PsVariant::Generic;
    d.world.m[0] = d.world.m[5] = d.world.m[10] = d.world.m[15] = 1.f;
    d.view = d.world;
    d.projection = d.world;
    d.wv = d.world;
    d.wvp = d.world;
    s.active = true;
    s.frame = 250;
    s.play = 250;
    s.generation = 1;
    s.sourceMap = SourceMap::ScopeHudSorted2;
    s.counts.draws = 1;
    s.draws.push_back(d);
    s.exports = ex;
    std::string err;
    CHECK(!validateStream(s, err));
    CHECK_EQ(err, "reticle_non_finite_shader_exports");

    s.exports.fov = 67.5f;
    CHECK(validateStream(s, err));
}

TEST(LevelReticle, GenericDrawClassification) {
    Draw d{};
    d.gsVariant = Variant::Standard;
    d.psVariant = PsVariant::Generic;
    CHECK(isGenericDraw(d));
    d.psName = "3dss_reticle";
    d.sBase.name = "crosshair\\crosshair_pso1sn";
    CHECK(!usesR4PixelShader(d));
    d.sBase.name = "crosshair\\crosshair_elcan";
    CHECK(usesR4PixelShader(d));
    d.gsVariant = Variant::Susat;
    CHECK(!usesR4PixelShader(d));
    d.gsVariant = Variant::Standard;

    d.psVariant = PsVariant::Pso;
    CHECK(!isGenericDraw(d));

    d.gsVariant = Variant::Susat;
    d.psVariant = PsVariant::Susat;
    CHECK(!isGenericDraw(d));

    Stream s{};
    CHECK(!s.lensMaskControl);
    CHECK(!hasEligibleGenericDraws(s));

    s.active = true;
    d.gsVariant = Variant::Standard;
    d.psVariant = PsVariant::Pso;
    const auto tri = makeStandardTri();
    d.vertices.assign(tri.begin(), tri.end());
    s.draws.push_back(d);
    CHECK(!hasEligibleGenericDraws(s));

    // Generic draw without vertices is not eligible.
    s.draws[0].psVariant = PsVariant::Generic;
    s.draws[0].vertices.clear();
    CHECK(!hasEligibleGenericDraws(s));

    // Generic draw with a full triangle is eligible.
    s.draws[0].vertices.assign(tri.begin(), tri.end());
    CHECK(hasEligibleGenericDraws(s));

    // Inactive stream is never eligible even with valid generic draws.
    s.active = false;
    CHECK(!hasEligibleGenericDraws(s));
}

TEST(LevelReticle, PsoPupilEligibilityRequiresLiveValOptics) {
    Stream s{};
    s.active = true;
    s.exports.valid = true;
    s.exports.fov = 67.5f;
    s.exports.hudParams.x = 0.16f;
    s.exports.param1 = {3.527f, 3.958f, 0.3f, 0.f};
    s.exports.param4.w = 30.f;
    s.eyecupPupil = {0.4f, -0.1f, 1.f, 0.2f};
    Draw& d = s.draws.emplace_back();
    d.modelName = "dynamics\\weapons\\wpn_val\\wpn_val_hud:5";
    d.vsName = "3dss_reticle_0";
    d.gsName = "3dss_reticle";
    d.psName = "3dss_reticle_pso";
    d.psVariant = PsVariant::Pso;
    d.params.pipParams = {1.f, 1.f, 1.f, 1.006f};
    d.params.eyecupCW = 1.006f;
    d.params.eyecupFitZ = 1.f;
    const auto tri = makeStandardTri();
    d.vertices.assign(tri.begin(), tri.end());
    d.sBase = {"wpn\\wpn_3dss_pso1", 1u, 1u, 1u, 1u, 14u, 4u, true,
        std::make_shared<const std::vector<std::uint8_t>>(std::size_t{4}, std::uint8_t{255})};
    d.sInside = d.sBase;
    d.sInside.name = "shaders\\scope_utility\\inside";

    CHECK(hasEligiblePsoPupilDraws(s));
    CHECK(!hasEligibleGenericDraws(s));
    const auto checkRejected = [&](auto& value, auto disabled) {
        const auto saved = value;
        value = disabled;
        CHECK(!hasEligiblePsoPupilDraws(s));
        value = saved;
    };
    checkRejected(s.active, false);
    checkRejected(s.eyecupPupil.x, std::numeric_limits<float>::quiet_NaN());
    checkRejected(s.eyecupPupil.z, 0.f);
    checkRejected(s.eyecupPupil.w, 0.f);
    checkRejected(d.params.pipParams.y, 0.f);
    checkRejected(d.params.pipParams.w, kScaleThreshold);
    checkRejected(d.params.eyecupCW, kScaleThreshold);
    checkRejected(d.params.eyecupFitZ, 0.f);
    checkRejected(d.influences, 1u);
    checkRejected(d.gsVariant, Variant::Susat);
    checkRejected(d.psVariant, PsVariant::Generic);
    checkRejected(d.vsName, "3dss_reticle_1");
    checkRejected(d.modelName, "dynamics\\weapons\\wpn_svd\\wpn_svd_hud:5");
    checkRejected(d.sBase.name, "wpn\\wpn_3dss_other");
    checkRejected(d.sBase.hasData, false);
    checkRejected(d.sInside.hasData, false);
    checkRejected(s.exports.valid, false);
    checkRejected(s.exports.param1.x, 0.f);
    checkRejected(s.exports.param1.w, 1.f);
    checkRejected(s.exports.param3.x, 1.f);
    checkRejected(s.exports.param3.y, 1.f);
    checkRejected(s.exports.param4.w, 31.f);
    d.vertices.pop_back();
    CHECK(!hasEligiblePsoPupilDraws(s));
}

TEST(LevelReticle, PsoPupilApertureAndRigidValMark) {
    const Vec2 rim = psoPupilLensUv({0.98f, 0.5f});
    CHECK_NEAR(rim.x, 1.f, 1e-6f);
    CHECK_NEAR(rim.y, 0.5f, 1e-6f);
    const Vec2 center = psoPupilMarkUv(psoPupilLensUv({0.5f, 0.5f}), 3.527f, 3.958f);
    CHECK_NEAR(center.x, 0.5f, 1e-6f);
    CHECK_NEAR(center.y, 0.5f, 1e-6f);
    const Vec2 mark = psoPupilMarkUv(psoPupilLensUv({0.74f, 0.26f}), 3.527f, 3.958f);
    CHECK_NEAR(mark.x, 0.75f, 0.001f);
    CHECK_NEAR(mark.y, 0.25f, 0.001f);
}

TEST(LevelReticle, PsoPupilPenumbraAndTubeDepth) {
    const Vec4 pupil{0.4f, 0.f, 1.f, 0.2f};
    CHECK_NEAR(psoPupilAlpha({0.7f, 0.f}, pupil), 0.f, 1e-6f);
    CHECK_NEAR(psoPupilAlpha({-0.7f, 0.f}, pupil), 0.5f, 1e-6f);
    CHECK_NEAR(psoPupilAlpha({-0.85f, 0.f}, pupil), 1.f, 1e-6f);
    CHECK_NEAR(psoPupilAlpha({1.f, 0.f}, {0.f, 0.f, 1.f, 0.2f}), 0.f, 1e-6f);
    CHECK_NEAR(psoPupilDepth({-0.8f, 0.f}, {0.4f, 0.f}), 0.5f, 1e-6f);
    CHECK_NEAR(psoPupilDepth({-0.6f, 0.f}, {0.4f, 0.f}), 1.f, 1e-6f);
    CHECK_NEAR(psoPupilDepth({-0.8f, 0.f}, {}), 1.f, 1e-6f);
}

TEST(LevelReticle, PsoPupilReplacesParallaxAndCoversTheMark) {
    const std::string src(level_reticle_shader::source);
    const auto suppress = src.find("if (pso_pupil)\n        shadow_texture = 0.0f;");
    const auto mark = src.find("final_scope_2 = rgba_blend(final_scope_2, mark_texture);", suppress);
    const auto blend = src.find("final_scope = lerp(final_scope, final_scope_2.rgb, final_scope_2.a);", mark);
    const auto pupil = src.find("final_scope = lerp(final_scope, wall, pupil_a);", blend);
    CHECK(suppress != std::string::npos && mark != std::string::npos && blend != std::string::npos);
    CHECK(pupil != std::string::npos);
}

TEST(LevelReticle, EffectiveClampRect) {
    Stream s{};
    s.clampActive = false;
    s.clampRect = inactiveClampRect();

    // Falls back to half-texel inset of committed pipSampling.bounds when tight.
    const ClampRect r = resolveEffectiveClampRect(s, true, 128, 64, 512, 512, 1024, 1024);
    CHECK(clampActive(r));
    CHECK(validClampRect(r));
    CHECK_NEAR(r.u0, 128.0f / 1024.0f + 0.5f / 1024.0f, 1e-6f);
    CHECK_NEAR(r.v0, 64.0f / 1024.0f + 0.5f / 1024.0f, 1e-6f);
    CHECK_NEAR(r.u1, 640.0f / 1024.0f - 0.5f / 1024.0f, 1e-6f);
    CHECK_NEAR(r.v1, 576.0f / 1024.0f - 0.5f / 1024.0f, 1e-6f);

    // Prefers valid R4 clamp rect when active.
    s.clampActive = true;
    s.clampRect = insetHalfTexelClampRect(512, 512, 0.1f, 0.1f, 0.9f, 0.9f);
    const ClampRect pref = resolveEffectiveClampRect(s, true, 128, 64, 512, 512, 1024, 1024);
    CHECK_NEAR(pref.u0, s.clampRect.u0, 1e-6f);
    CHECK_NEAR(pref.u1, s.clampRect.u1, 1e-6f);

    // Out-of-range bounds with inactive R4 clamp returns inactive.
    s.clampActive = false;
    const ClampRect bad = resolveEffectiveClampRect(s, true, 900, 0, 512, 512, 1024, 1024);
    CHECK(!clampActive(bad));

    // Both inactive returns inactive.
    const ClampRect none = resolveEffectiveClampRect(s, false, 0, 0, 0, 0, 1024, 1024);
    CHECK(!clampActive(none));
}

TEST(LevelReticle, CoverageEstimate) {
    std::vector<Vertex> verts;
    // Valid triangle covering NDC [-0.5..0.5, -0.5..0.5]
    verts.push_back(makeVertex(0.f, 0.f, -0.5f, -0.5f, 0.5f, 1.f, 0.f, 0.f, 0.2f, 0.f, 0.f, 0.f, 0.f));
    verts.push_back(makeVertex(1.f, 0.f,  0.5f, -0.5f, 0.5f, 1.f, 0.f, 0.f, 0.2f, 0.f, 0.f, 0.f, 0.f));
    verts.push_back(makeVertex(0.f, 1.f,  0.0f,  0.5f, 0.5f, 1.f, 0.f, 0.f, 0.2f, 0.f, 0.f, 0.f, 0.f));
    // Behind-camera triangle (w <= 0) should be skipped
    verts.push_back(makeVertex(0.f, 0.f, -1.0f, -1.0f, 0.5f, -1.f, 0.f, 0.f, 0.2f, 0.f, 0.f, 0.f, 0.f));
    verts.push_back(makeVertex(1.f, 0.f,  1.0f, -1.0f, 0.5f, -1.f, 0.f, 0.f, 0.2f, 0.f, 0.f, 0.f, 0.f));
    verts.push_back(makeVertex(0.f, 1.f,  0.0f,  1.0f, 0.5f, -1.f, 0.f, 0.f, 0.2f, 0.f, 0.f, 0.f, 0.f));

    const CoverageEstimate c = estimateCoverage(verts, 1920u, 1080u);
    CHECK(c.hasCoverage);
    CHECK_EQ(c.totalTriangles, 2u);
    CHECK_EQ(c.validTriangles, 1u);
    CHECK_NEAR(c.minNdcX, -0.5f, 1e-6f);
    CHECK_NEAR(c.maxNdcX,  0.5f, 1e-6f);
    CHECK_NEAR(c.minNdcY, -0.5f, 1e-6f);
    CHECK_NEAR(c.maxNdcY,  0.5f, 1e-6f);
    CHECK_EQ(c.minPxX, 480u);
    CHECK_EQ(c.maxPxX, 1440u);
    CHECK_EQ(c.minPxY, 270u);
    CHECK_EQ(c.maxPxY, 810u);
}

TEST(LevelReticle, InsideBindingValidationAndSkipRules) {
    std::string error;
    const auto tri = makeStandardTri();

    Draw d{};
    d.ordinal = 0;
    d.sortKey = 1.0f;
    d.influences = 0;
    d.modelHash = 0x1122334455667788ULL;
    d.modelName = "wpn_ak74_hud";
    d.vsName = "3dss_reticle_0";
    d.gsName = "3dss_reticle";
    d.psName = "3dss_reticle";
    d.gsVariant = Variant::Standard;
    d.psVariant = PsVariant::Generic;
    d.world.m[0] = d.world.m[5] = d.world.m[10] = d.world.m[15] = 1.f;
    d.view = d.world;
    d.projection = d.world;
    d.wv = d.world;
    d.wvp = d.world;
    d.inputVertices.assign(tri.begin(), tri.end());
    d.params.variant = Variant::Standard;
    d.params.pipParams = Vec4{1.f, 1.f, 1.f, 1.3f};
    CHECK(transformTriangles(d.inputVertices.data(), d.inputVertices.size(),
                             d.params, d.vertices, d.stats, error));

    auto basePixels = std::make_shared<std::vector<std::uint8_t>>(std::size_t{16}, std::uint8_t{0xAA});
    d.sBase.name = "crosshair\\crosshair_pso1sn";
    d.sBase.hash = 0x1234000000000001ULL;
    d.sBase.width = 2;
    d.sBase.height = 2;
    d.sBase.mipCount = 1;
    d.sBase.format = 4;
    d.sBase.byteSize = 16;
    d.sBase.hasData = true;
    d.sBase.ownedPixels = basePixels;

    auto insidePixels = std::make_shared<std::vector<std::uint8_t>>(std::size_t{16}, std::uint8_t{0x80});
    d.sInside.name = "shaders\\scope_utility\\inside";
    d.sInside.hash = 0xABCDEF0000000002ULL;
    d.sInside.width = 4;
    d.sInside.height = 4;
    d.sInside.mipCount = 1;
    d.sInside.format = 2; // BC3
    d.sInside.byteSize = 16;
    d.sInside.hasData = true;
    d.sInside.ownedPixels = insidePixels;

    Stream s{};
    s.active = true;
    s.frame = 250;
    s.play = 250;
    s.generation = 1;
    s.sourceMap = SourceMap::ScopeHudSorted2;
    s.upscaled = true;
    s.pipParams = d.params.pipParams;
    s.counts.draws = 1;
    s.counts.inputTriangles = static_cast<std::uint32_t>(d.stats.inputTriangles);
    s.counts.discardedTriangles = static_cast<std::uint32_t>(d.stats.discarded);
    s.counts.passedTriangles = static_cast<std::uint32_t>(d.stats.passed);
    s.counts.expandedTriangles = static_cast<std::uint32_t>(d.stats.expanded);
    s.counts.emittedVertices = static_cast<std::uint32_t>(d.stats.emittedVertices);
    s.counts.texturedDraws = 1;
    s.counts.insideDraws = 1;
    s.draws.push_back(d);

    // Positive: valid s_inside binding passes validation and updates digest.
    CHECK(hasValidTexturePayload(s.draws[0].sInside));
    CHECK(canBindInsideTexture(s.draws[0]));
    CHECK(validateStream(s, error));
    const std::uint64_t digestWithInside = digestStream(s);
    s.draws[0].sInside.hash ^= 1ULL;
    CHECK(digestStream(s) != digestWithInside);
    s.draws[0].sInside.hash ^= 1ULL;

    // Negative: non-generic variants cannot bind s_inside on the generic DX12 path.
    Draw pso = s.draws[0];
    pso.psVariant = PsVariant::Pso;
    CHECK(!canBindInsideTexture(pso));
    Draw susat = s.draws[0];
    susat.gsVariant = Variant::Susat;
    susat.psVariant = PsVariant::Susat;
    CHECK(!canBindInsideTexture(susat));

    // Negative: invalid s_inside payloads fail validation cleanly.
    const TextureIdentity savedInside = s.draws[0].sInside;
    s.draws[0].sInside.ownedPixels.reset();
    CHECK(!hasValidTexturePayload(s.draws[0].sInside));
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_bad_inside_payload");

    s.draws[0].sInside = savedInside;
    s.draws[0].sInside.byteSize = 32;
    CHECK(!hasValidTexturePayload(s.draws[0].sInside));
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_bad_inside_payload");

    s.draws[0].sInside = savedInside;
    s.draws[0].sInside.mipCount = 0;
    CHECK(!hasValidTexturePayload(s.draws[0].sInside));
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_bad_inside_payload");

    s.draws[0].sInside = savedInside;
    s.draws[0].sInside.width = 0;
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_bad_inside_payload");

    s.draws[0].sInside = savedInside;
    s.draws[0].sInside.hash = 0;
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_bad_inside_payload");

    // Negative: insideDraws count mismatch fails validation.
    s.draws[0].sInside = savedInside;
    s.counts.insideDraws = 0;
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_counts_mismatch");

    s.counts.insideDraws = 1;
    s.draws[0].sInside = TextureIdentity{};
    CHECK(!validateStream(s, error));
    CHECK_EQ(error, "reticle_counts_mismatch");

    // Positive: unbound s_inside (no substitute) is valid when insideDraws == 0.
    s.counts.insideDraws = 0;
    CHECK(!canBindInsideTexture(s.draws[0]));
    CHECK(validateStream(s, error));

    // R4 conditional skip rules (3dss_reticle.ps:802).
    // Play 250/251: p1.w (FFP)=0, p3.y (RETICLE_TYPE)=0 (RT_NONE) -> active even with black mark_color.
    CHECK(!insideSkippedByMode(0, 0));
    CHECK(!insideSkippedByMode(1, 0)); // RT_LED
    CHECK(!insideSkippedByMode(2, 0)); // RT_LED_MASKED
    CHECK(!insideSkippedByMode(5, 0)); // RT_GIPERON
    CHECK(!insideSkippedByMode(7, 0)); // RT_ADDITIVE
    CHECK(insideSkippedByMode(3, 0));  // RT_ACOG
    CHECK(insideSkippedByMode(4, 0));  // RT_SPECTER
    CHECK(insideSkippedByMode(6, 0));  // RT_SCREEN
    CHECK(insideSkippedByMode(0, 1));  // FFP != 0
}

TEST(LevelReticle, TubeReflectionUsesAspectCorrectedViewTangent) {
    const std::string src(level_reticle_shader::source);
    const std::size_t tangent = src.find("float2 vt_scaled = V_tangent.xy;");
    CHECK(tangent != std::string::npos);
    const std::size_t aspect = src.find("vt_scaled.x = vt_scaled.x * screen_res.z * screen_res.y;", tangent);
    CHECK(aspect != std::string::npos);
    const std::size_t reflection = src.find(
        "float4 tube_refl = pip_tube_wall_reflection(scope_tc, lg_r, r_norm, lg_dir, vt_scaled,", aspect);
    CHECK(reflection != std::string::npos);
}

TEST(LevelReticle, BevelTraceUsesCounterfactualTubeReflectionAndOpaquePayload) {
    const std::string src(level_reticle_shader::source);
    CHECK(src.find("bool trace_bevel = misc_params2.y > 0.5f && misc_params2.y < 1.5f;") != std::string::npos);
    const std::size_t optical = src.find("if (s3ds_pip_params.y > 0.5f && !blur && abs(lg_det) > 1e-14f)");
    const std::size_t radius = src.find("if (trace_bevel)\n                trace_radius = r_norm;", optical);
    CHECK(radius != std::string::npos);
    CHECK(src.find("back_no_bevel += max(0.0f, refl_target - back_no_bevel) * tube_refl.a;") != std::string::npos);
    const std::size_t emit = src.find("if (trace_radius >= 0.0f)\n    {", radius);
    CHECK(src.find("return float4(dot(scope_no_bevel, mean_rgb), dot(scope_with_bevel, mean_rgb), trace_radius, 1.0f);", emit)
        != std::string::npos);
}

TEST(LevelReticle, FoldTraceReportsSampleBeforeAndAfterShadow) {
    const std::string src(level_reticle_shader::source);
    const std::size_t optical = src.find("if (s3ds_pip_params.y > 0.5f && !blur && abs(lg_det) > 1e-14f)");
    const std::size_t sample = src.find("back = pip_thick_glass_sample(", optical);
    const std::size_t trace = src.find("if (trace_fold)", sample);
    const std::size_t folded = src.find("dot(back * fold_shadow, mean_rgb), 1.0f)", trace);
    const std::size_t bevel = src.find("back = back * fold_shadow +", folded);
    CHECK(optical != std::string::npos && sample != std::string::npos && trace != std::string::npos);
    CHECK(folded != std::string::npos && bevel != std::string::npos);
    CHECK(src.find("bezel_blend > 0.001f ? -3.0f : -2.0f, sampled_mean", trace) != std::string::npos);
    CHECK(src.find("sampled_mean, sampled_mean, 1.0f", bevel) != std::string::npos);
}

TEST(LevelReticle, LayersTraceUsesPureOpticalGlassAfterTintAndBeforeCompositing) {
    const std::string src(level_reticle_shader::source);
    CHECK(src.find("bool trace_fold = misc_params2.y > 1.5f && misc_params2.y < 2.5f;") != std::string::npos);
    const auto optical = src.find("if (s3ds_pip_params.y > 0.5f && !blur && abs(lg_det) > 1e-14f)");
    const auto gate = src.find("trace_layers = misc_params2.y > 2.5f && bezel_blend <= 0.001f;", optical);
    const auto thickGlass = src.find("if (r_norm > PIP_GLASS_START)", gate);
    const auto tube = src.find("back += max(0.0f, refl_target - back) * tube_refl.a;", thickGlass);
    const auto tint = src.find("back *= LENS_COLOR;", tube);
    const auto layer1 = src.find("final_scope_1 = rgba_blend(final_scope_1, vignette);", tint);
    const auto layer2 = src.find("final_scope_2 = rgba_blend(final_scope_2, zoom_switch_shadow);", layer1);
    const auto trace = src.find("if (trace_layers)", layer2);
    const auto payload = src.find(
        "return float4(dot(back, float3(1.0f, 1.0f, 1.0f) / 3.0f), final_scope_1.a, final_scope_2.a, 1.0f);", trace);
    const auto composite = src.find("float3 final_scope = lerp(back, final_scope_1.rgb, final_scope_1.a);", layer2);
    CHECK(payload != std::string::npos && payload < composite && composite != std::string::npos);
}

TEST(LevelReticle, LensMrtExportsStraightLayersOnlyOnPureGlass) {
    const std::string src(level_reticle_shader::source);
    const auto entry = src.find(
        "float4 PSMainLayers(PSInput I, out float4 backLayer : SV_Target1,\n"
        "                    out float4 scope1Layer : SV_Target2, out float4 scope2Layer : SV_Target3) : SV_Target0");
    CHECK(entry != std::string::npos);
    const auto backZero = src.find("backLayer = float4(0.0f, 0.0f, 0.0f, 0.0f);", entry);
    const auto scope1Zero = src.find("scope1Layer = float4(0.0f, 0.0f, 0.0f, 0.0f);", entry);
    const auto scope2Zero = src.find("scope2Layer = float4(0.0f, 0.0f, 0.0f, 0.0f);", entry);
    const auto firstDiscard = src.find("discard;", entry);
    CHECK(backZero != std::string::npos && backZero < firstDiscard);
    CHECK(scope1Zero != std::string::npos && scope1Zero < firstDiscard);
    CHECK(scope2Zero != std::string::npos && scope2Zero < firstDiscard);
    CHECK(firstDiscard != std::string::npos);
    CHECK(src.find("if (lmask <= 0.001f)\n        discard;", firstDiscard) != std::string::npos);

    const auto tube = src.find("back += max(0.0f, refl_target - back) * tube_refl.a;");
    const auto tint = src.find("back *= LENS_COLOR;", tube);
    const auto layer1 = src.find("final_scope_1 = rgba_blend(final_scope_1, vignette);", tint);
    const auto layer2 = src.find("final_scope_2 = rgba_blend(final_scope_2, zoom_switch_shadow);", layer1);
    const auto composite = src.find("float3 final_scope = lerp(back, final_scope_1.rgb, final_scope_1.a);", layer2);
    const auto traceReturn = src.find(
        "return float4(dot(scope_no_bevel, mean_rgb), dot(scope_with_bevel, mean_rgb), trace_radius, 1.0f);", composite);
    const auto seamReturn = src.find("return float4(blended, alpha * lmask);", traceReturn);
    CHECK(seamReturn != std::string::npos);
    CHECK(src.find(
        "if (asuint(lmask) != asuint(1.0f))\n"
        "        return float4(final_scope, lmask);\n\n"
        "    backLayer = float4(back, 1.0f);\n"
        "    scope1Layer = final_scope_1;\n"
        "    scope2Layer = final_scope_2;\n"
        "#endif\n"
        "    return float4(final_scope, lmask);", seamReturn) != std::string::npos);
}

TEST(LevelReticle, LensMrtDxbcWritesLiveLayers) {
    const D3D_SHADER_MACRO macros[] = {{"OGSR_RETICLE_LENS_MRT", "1"}, {nullptr, nullptr}};
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
                           D3DCOMPILE_WARNINGS_ARE_ERRORS;
    Microsoft::WRL::ComPtr<ID3DBlob> bytecode;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const HRESULT compiled = D3DCompile(level_reticle_shader::source, sizeof(level_reticle_shader::source) - 1,
        "level_reticle_shader.h", macros, nullptr, "PSMainLayers", "ps_5_0", flags, 0,
        bytecode.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(compiled)) {
        mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "D3DCompile failed");
        return;
    }

    Microsoft::WRL::ComPtr<ID3DBlob> disassembly;
    const HRESULT disassembled = D3DDisassemble(bytecode->GetBufferPointer(), bytecode->GetBufferSize(),
        0, nullptr, disassembly.GetAddressOf());
    CHECK(SUCCEEDED(disassembled));
    if (FAILED(disassembled))
        return;

    const std::string dxbc(static_cast<const char*>(disassembly->GetBufferPointer()), disassembly->GetBufferSize());
    // A declared target with only literal-zero writes is insufficient.
    for (int target = 1; target <= 3; ++target) {
        const std::string reg = "o" + std::to_string(target);
        const std::regex write("(^|\\n)[ \\t]*[a-z][a-z0-9_]* " + reg + "\\.[xyzw]+,[^\\r\\n]*\\br[0-9]+");
        if (!std::regex_search(dxbc, write))
            mini::Fail(__FILE__, __LINE__, "No register-sourced DXBC write to " + reg);
    }
    CHECK(std::regex_search(dxbc, std::regex(R"(mov o1\.w, l\(1\.0+\))")));
}

// The lens-display variant carries the scope ACES code (W1, Claude Sonnet 5.6).
TEST(LevelReticle, LensDisplayVariantCompiles) {
    const D3D_SHADER_MACRO macros[] = {{"OGSR_RETICLE_LENS_MRT", "1"}, {"R5_LENS_DISPLAY", "1"}, {nullptr, nullptr}};
    Microsoft::WRL::ComPtr<ID3DBlob> bytecode, errors;
    const HRESULT compiled = D3DCompile(level_reticle_shader::source, sizeof(level_reticle_shader::source) - 1,
        "level_reticle_shader.h", macros, nullptr, "PSMainLayers", "ps_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_WARNINGS_ARE_ERRORS, 0,
        bytecode.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(compiled))
        mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "D3DCompile failed");
}

TEST(LevelReticle, PsoPupilDxbcBindsRealPupilAndEmitsOneTarget) {
    const D3D_SHADER_MACRO macros[] = {{"OGSR_RETICLE_PSO_PUPIL", "1"}, {nullptr, nullptr}};
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
                           D3DCOMPILE_WARNINGS_ARE_ERRORS;
    Microsoft::WRL::ComPtr<ID3DBlob> bytecode, errors;
    const HRESULT compiled = D3DCompile(level_reticle_shader::source, sizeof(level_reticle_shader::source) - 1,
        "level_reticle_shader.h", macros, nullptr, "PSMain", "ps_5_0", flags, 0,
        bytecode.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(compiled)) {
        mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "D3DCompile failed");
        return;
    }

    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> reflection;
    const HRESULT reflected = D3DReflect(bytecode->GetBufferPointer(), bytecode->GetBufferSize(),
        IID_PPV_ARGS(reflection.GetAddressOf()));
    CHECK(SUCCEEDED(reflected));
    if (FAILED(reflected))
        return;

    D3D11_SHADER_DESC desc{};
    CHECK(SUCCEEDED(reflection->GetDesc(&desc)));
    CHECK_EQ(desc.OutputParameters, 1u);
    D3D11_SHADER_VARIABLE_DESC pupil{};
    CHECK(SUCCEEDED(reflection->GetConstantBufferByName("ReticleConstants")
        ->GetVariableByName("pip_eyecup_p")->GetDesc(&pupil)));
    CHECK((pupil.uFlags & D3D_SVF_USED) != 0u);
    CHECK_EQ(pupil.StartOffset, 13u * 16u);
    CHECK_EQ(pupil.Size, 16u);
}

TEST(LevelReticle, LensLayersGradeKeepsSceneFallbackAndAlpha) {
    const std::string src(level_grade_shader::source);
    CHECK(src.find("uint consumeLensLayers;\n    uint useMainAces;") != std::string::npos);
    CHECK(src.find("t_lensBack : register(t2);") != std::string::npos);
    CHECK(src.find("t_lensScope1 : register(t3);") != std::string::npos);
    CHECK(src.find("t_lensScope2 : register(t4);") != std::string::npos);
    const auto selectScene = src.find(
        "float3 sceneRgb = c.rgb;\n"
        "    bool pureGlass = false;\n"
        "    [branch] if (consumeLensLayers != 0u)\n"
        "    {\n"
        "        const float4 back = t_lensBack.Load(int3(pixel, 0));\n"
        "        pureGlass = back.a == 1.0f;\n"
        "        if (pureGlass)\n"
        "            sceneRgb = back.rgb;");
    const auto expose = src.find("float3 sceneLinear = sceneRgb * exposureScale;", selectScene);
    const auto bloom = src.find("if (consumeBloom != 0u)", expose);
    const auto encode = src.find("encodeSrgb(displayMap(sceneLinear.r))", bloom);
    CHECK(encode != std::string::npos);
    CHECK(src.find("return float4(mapped, c.a);", encode) != std::string::npos);
}

TEST(LevelReticle, LensLayersGradeBlendsStraightOverlaysInDisplayOrder) {
    const std::string src(level_grade_shader::source);
    CHECK(src.find(
        "float3 r5LensOverlayResponse(float3 rgb, float exposure)\n"
        "{\n"
        "    const float3 x = rgb * exposure;\n"
        "    return x * (1.0f + x / (1.7f * 1.7f)) / (1.0f + x);\n"
        "}") != std::string::npos);
    const auto encode = src.find("encodeSrgb(displayMap(sceneLinear.b))");
    const auto overlays = src.find(
        "[branch] if (pureGlass)\n"
        "    {\n"
        "        const float4 scope1 = t_lensScope1.Load(int3(pixel, 0));\n"
        "        const float4 scope2 = t_lensScope2.Load(int3(pixel, 0));\n"
        "        mapped = r5LensOverlays(mapped, scope1, scope2, exposureScale);\n", encode);
    CHECK(src.find("mapped = imgCorrections(mapped);", overlays) != std::string::npos);
}

TEST(LevelReticle, ShaderSourceContract) {
    const std::string src(level_reticle_shader::source);
    CHECK(src.find("PSInput VSMain(VSInput input)") != std::string::npos);
    CHECK(src.find("float4 PSMain(PSInput I) : SV_Target0") != std::string::npos);
    CHECK(src.find("pip_lens_clamp_rect") != std::string::npos);
    CHECK(src.find("lens_circle_mask") != std::string::npos);
    CHECK(src.find("cotangent_frame_dd") != std::string::npos);
    CHECK(src.find("1e-12f") == std::string::npos);
    CHECK(src.find("1e-36f") != std::string::npos);
    CHECK(src.find("lg_pixels") != std::string::npos);
    CHECK(src.find("sample_real_housing_light") != std::string::npos);
    CHECK(src.find("safe_det") != std::string::npos);
    CHECK(src.find("render_pip_bezel") != std::string::npos);
    CHECK(src.find("pip_prev_sample0") != std::string::npos);
    CHECK(src.find("pip_thick_glass_sample") != std::string::npos);
    CHECK(src.find("pip_mirror_response") != std::string::npos);
    CHECK(src.find("pip_tube_wall_reflection") != std::string::npos);
    CHECK(src.find("ST_NVG_BLUR") != std::string::npos);
    CHECK(src.find("PIP_GLASS_START           0.56f") != std::string::npos);
    CHECK(src.find("PIP_GLASS_BEND            0.38f") != std::string::npos);
    CHECK(src.find("PIP_GLASS_DISPERSION      0.14f") != std::string::npos);
    CHECK(src.find("PIP_GLASS_SOFTNESS        0.004f") != std::string::npos);
    CHECK(src.find("PIP_GLASS_TAPS            33") != std::string::npos);
    CHECK(src.find("PIP_TUBE_REFL_STRENGTH    2.4f") != std::string::npos);
    CHECK(src.find("PIP_TUBE_RIM_CRISP        1.75f") != std::string::npos);
    CHECK(src.find("PIP_GLASS_EDGE_DARK       0.26f") != std::string::npos);
    CHECK(src.find("PIP_MIRROR_START          0.82f") != std::string::npos);
    CHECK(src.find("PIP_MIRROR_POWER          1.48f") != std::string::npos);
    CHECK(src.find("PIP_MIRROR_ROUGH_TANG     0.032f") != std::string::npos);
    CHECK(src.find("PIP_MIRROR_ROUGH_RAD      0.028f") != std::string::npos);
    CHECK(src.find("PIP_MIRROR_BAFFLE_FALLOFF 0.6f") != std::string::npos);
    CHECK(src.find("if (r_norm > PIP_GLASS_START)") != std::string::npos);
    CHECK(src.find("if (r_norm > PIP_MIRROR_START)") != std::string::npos);
    CHECK(src.find("s3ds_pip_params.y > 0.5f && !blur && abs(lg_det) > 1e-14f") != std::string::npos);
    CHECK(src.find("float3 result = float3(0.0f, 0.0f, 0.0f);") != std::string::npos);
    CHECK(src.find("t_base") != std::string::npos);
    CHECK(src.find("t_scope") != std::string::npos);
    CHECK(src.find("t_scene") != std::string::npos);
    CHECK(src.find("t_inside") != std::string::npos);
    CHECK(src.find("misc_params2") != std::string::npos);
    CHECK(src.find("clamp((reticle_lens_tc - 0.5f) * 0.62f + 0.5f, 0.0f, 1.0f)") != std::string::npos);
    CHECK(src.find("mark_color.rgb * inside_tex.r, inside_tex.a") != std::string::npos);
    const std::size_t insideBlend1 = src.find("rgba_blend(final_scope_2, inside)");
    CHECK(insideBlend1 != std::string::npos);
    CHECK(src.find("rgba_blend(final_scope_2, inside)", insideBlend1 + 1) != std::string::npos);
    CHECK(src.find("tonemap(") == std::string::npos);
    // Ensure sample_real_housing_light has a single return statement (strict /O3 X4000).
    const std::size_t hPos = src.find("float3 sample_real_housing_light(");
    const std::size_t hEnd = src.find("float3 pip_thick_glass_sample(", hPos);
    CHECK(hPos != std::string::npos && hEnd != std::string::npos);
    const std::string hBody = src.substr(hPos, hEnd - hPos);
    const std::size_t firstRet = hBody.find("return ");
    CHECK(firstRet != std::string::npos);
    CHECK(hBody.find("return ", firstRet + 1) == std::string::npos);
}
} // namespace

TEST(LevelReticle, SkinnedSuffixMustMatchGeometry) {
    CHECK(reticleVsMatches("3dss_reticle", 0u));
    CHECK(reticleVsMatches("3dss_reticle_0", 0u));
    CHECK(reticleVsMatches("3dss_reticle_2", 2u));
    CHECK(!reticleVsMatches("3dss_reticle_2", 0u));
    CHECK(!reticleVsMatches("3dss_reticle_0", 2u));
    CHECK(!reticleVsMatches("3dss_reticle_1", 2u));
    CHECK(!reticleVsMatches("3dss_reticle_5", 5u));
}

TEST(LevelReticle, SkinReticleVertexBlendsBonesAndRejectsBadJoint) {
    struct Vertex_ { float position[3]; float normal[3]; std::uint16_t joints[4]; float weights[4]; };
    struct Bone_ { float rows[12]; };
    const Bone_ palette[2] = {
        {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}},
        {{0, -1, 0, 4, 1, 0, 0, 0, 0, 0, 1, 0}}, // 90 degrees about z, moved +4 in x
    };
    Vertex_ v{{2, 0, 0}, {1, 0, 0}, {0, 1, 0, 0}, {0.5f, 0.5f, 0, 0}};
    Vec3 P{}, N{}, T{0, 1, 0}, B{0, 0, 1};
    CHECK(skinReticleVertex(v, palette, 2u, P, N, T, B));
    CHECK_EQ(P.x, 3.f);
    CHECK_EQ(P.y, 1.f);
    CHECK_EQ(N.x, 0.5f);
    CHECK_EQ(N.y, 0.5f);
    CHECK_EQ(T.x, -0.5f); // directions take no translation
    CHECK_EQ(T.y, 0.5f);
    CHECK_EQ(B.z, 1.f);
    v.joints[1] = 2u;
    CHECK(!skinReticleVertex(v, palette, 2u, P, N, T, B));
    // A zero-weight slot is never read.
    v.weights[0] = 1.f;
    v.weights[1] = 0.f;
    CHECK(skinReticleVertex(v, palette, 2u, P, N, T, B));
    CHECK_EQ(P.x, 2.f);
}

TEST(LevelReticle, ThermalOmissionsLogEachGenericSightOncePerLevel) {
    ThermalSightOmissions omissions;
    Stream stream{};
    stream.generation = 1;
    stream.exports.param3.x = 2.f;
    stream.exports.markNumber.x = 1.f;
    CHECK(!omissions.shouldLog(stream, false, "sight_a")); // hybrid or invalid exports
    stream.r4.valid = true;
    CHECK(!omissions.shouldLog(stream, false, "sight_a"));
    stream.exports.valid = true;
    CHECK(!omissions.shouldLog(stream, true, "sight_a")); // pupil path
    stream.exports.param3.x = 1.f;
    CHECK(!omissions.shouldLog(stream, false, "sight_a")); // ordinary sight
    stream.exports.param3.x = 2.f;
    stream.exports.markNumber.x = 2.f;
    CHECK(!omissions.shouldLog(stream, false, "sight_a")); // alternate mark mode
    stream.exports.markNumber.x = 1.f;
    CHECK(omissions.shouldLog(stream, false, "sight_a"));
    ++stream.frame;
    CHECK(!omissions.shouldLog(stream, false, "sight_a"));
    CHECK(omissions.shouldLog(stream, false, "sight_b"));
    ++stream.generation;
    CHECK(omissions.shouldLog(stream, false, "sight_a"));
}

TEST(LevelReticle, ThermalOmissionSightHistoryIsBounded) {
    ThermalSightOmissions omissions;
    Stream stream{};
    stream.r4.valid = true;
    stream.exports.valid = true;
    stream.exports.param3.x = 2.f;
    CHECK(!omissions.shouldLog(stream, false, ""));
    for (std::size_t i = 0; i < kMaxReticleDraws; ++i)
        CHECK(omissions.shouldLog(stream, false, std::to_string(i)));
    CHECK(!omissions.shouldLog(stream, false, "overflow"));
    CHECK(!omissions.shouldLog(stream, false, "0"));
    ++stream.generation;
    CHECK(omissions.shouldLog(stream, false, "overflow"));
}

TEST(LevelReticle, CompiledBloomRequiresCompleteHarvestAndRecording) {
    Stream stream{};
    stream.active = true;
    stream.r4.valid = true;
    stream.draws.resize(2);
    stream.counts.visited = 3;
    stream.counts.skippedNonReticle = 1;
    stream.counts.draws = 2;
    CHECK(completeCompiledStack(stream, 2));
    CHECK(!completeCompiledStack(stream, 1)); // generic fallback or omitted at record
    CHECK(!completeCompiledStack(stream, 0));

    ++stream.counts.visited;
    CHECK(!completeCompiledStack(stream, 2)); // unaccounted item at harvest
    --stream.counts.visited;
    ++stream.counts.rejected;
    CHECK(!completeCompiledStack(stream, 2));
    --stream.counts.rejected;
    --stream.counts.draws;
    CHECK(!completeCompiledStack(stream, 2));
    stream = {};
    CHECK(!completeCompiledStack(stream, 2));
}

TEST(LevelReticle, CompiledBloomInputLifetimeFollowsSlotRecording) {
    const auto dir = std::filesystem::path(__FILE__).parent_path() / ".." /
        "ogsr_engine" / "Layers" / "xrRenderDX10";
    const auto source = [&](const char* name) {
        std::ifstream file(dir / name);
        std::ostringstream text;
        text << file.rdbuf();
        return text.str();
    };
    const auto reticle = source("r5_native_reticle.h");
    CHECK(reticle.find("slots_[slotIndex].compiledDisplay = nullptr;") <
        reticle.find("LensLayerInputs lensLayers("));
    CHECK(reticle.find("s.compiledDisplay = nullptr;") < reticle.find("r4_.reset();"));
    const auto live = source("r5_native_live.h");
    CHECK(live.find("reticle_.invalidateLensLayers(slotIndex);") <
        live.find("if (mainView == nullptr || !mainView->reticle.active)"));
    const auto compiled = source("r5_native_reticle_r4.h");
    CHECK(compiled.find("if (v.a <= 0.0) discard;") < compiled.find("back = float4(0.0, 0.0, 0.0, 0.5);"));
}

TEST(LevelReticle, RefusedItemDropsOnlyItself) {
    Stream s{};
    s.sourceMap = SourceMap::ScopeHudSorted;
    Draw& d = s.draws.emplace_back();
    d.vsName = "3dss_reticle_0";
    d.gsName = "3dss_reticle";
    d.psName = "3dss_reticle";
    d.psVariant = PsVariant::Generic;
    s.counts.draws = 1u;
    s.counts.rejected = 1u; // the other item of this frame was refused
    publishStream(s);
    CHECK(s.active);
    CHECK_EQ(s.draws.size(), std::size_t{1});
    CHECK_EQ(s.counts.rejected, 1u);

    // Negative: an invalid accepted draw still clears the stream.
    s.draws[0].influences = 2u; // suffix _0 does not match
    publishStream(s);
    CHECK(!s.active);
    CHECK(s.draws.empty());
    CHECK_EQ(s.lastRejectDetail, std::string("reticle_unsupported_influences"));

    // Only refused items: inactive, no extra reject.
    Stream only{};
    only.counts.rejected = 1u;
    publishStream(only);
    CHECK(!only.active);
    CHECK_EQ(only.counts.rejected, 1u);
    // No item accepted and none refused: the missing element is reported.
    Stream none{};
    publishStream(none);
    CHECK_EQ(none.counts.rejected, 1u);
}

// Lead 44A: hybrid keeps M1, where one refused item cleared the whole stream.
TEST(LevelReticle, HybridRefusalClearsTheStream) {
    Stream s{};
    s.sourceMap = SourceMap::ScopeHudSorted;
    Draw& d = s.draws.emplace_back();
    d.vsName = "3dss_reticle_0";
    s.counts.draws = 1u;
    s.counts.rejected = 1u;
    s.lastRejectDetail = "not_rigid_single";
    publishStream(s, false);
    CHECK(!s.active);
    CHECK(s.draws.empty());
    CHECK_EQ(s.counts.rejected, 1u);
    CHECK_EQ(s.lastRejectDetail, std::string("not_rigid_single"));
}

// Lead 499 A: a rejected sight draw is written without -r5_frame_log, but not in every frame.
TEST(LevelReticle, RejectionIsLoggedWhenItsCountOrReasonChanges) {
    level_reticle::RejectionLog log;
    level_reticle::Stream s;
    CHECK(!log.shouldLog(s));
    s.counts.rejected = 1;
    s.lastReject = level_reticle::RejectReason::MissingTexture;
    s.lastRejectDetail = "a";
    CHECK(log.shouldLog(s));
    s.frame = 2;
    CHECK(!log.shouldLog(s));
    s.counts.rejected = 2;
    CHECK(log.shouldLog(s));
    s.lastRejectDetail = "b";
    CHECK(log.shouldLog(s));
    s.lastReject = level_reticle::RejectReason::BadGeometry;
    CHECK(log.shouldLog(s));
    CHECK(!log.shouldLog(s));
    // Rejected in every second frame: one line.
    const level_reticle::Stream good;
    for (int i = 0; i < 10; ++i) {
        CHECK(!log.shouldLog(good));
        CHECK(!log.shouldLog(s));
    }
}
