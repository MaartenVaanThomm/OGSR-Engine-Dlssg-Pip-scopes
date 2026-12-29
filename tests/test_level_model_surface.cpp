#include "mini_test.h"

#include "../ogsr_engine/Include/level_model_surface.h"
#include "../ogsr_engine/Include/level_view.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string_view>

// CPU-only tests for the portable deferred animated surface bindings in
// level_model_surface.h: exact PS-name classification with hands and
// hull/domain flags, per-mode stage counts, fail-closed validateBinding
// (hands, material, hemisphere, scale, parallax, alphaRef, PN tessellation
// words, image slots, replica rows, rehash) and the trailing
// View::modelSurface default. No D3D/device/game state, no allocation
// beyond small fixtures.
// Tests by Muse Spark (Meta, T3 Code); alphaRef and PN tessellation cases by
// GLM 5.3 Flash (Z.ai, T3 Code).

namespace {

using level_model_surface::Binding;

TEST(LevelModelSurface, RigidWorldScopeOnly) {
    using namespace level_model_surface;
    CHECK(worldLensDepth("3dss_base_0", "3dss_base", "3dss_base", false));
    CHECK(!worldLensDepth("3dss_base_1", "3dss_base", "3dss_base", false));
    CHECK(!worldLensDepth("3dss_base_0", "", "3dss_base", false));
    CHECK(!worldLensDepth("3dss_base_0", "3dss_base", "3dss_zwrite", false));
    CHECK(!worldLensDepth("3dss_base_0", "3dss_base", "3dss_base", true));
    CHECK(stageCount(Mode::WorldLensDepth) == 1u);
    CHECK(!isPN(Mode::WorldLensDepth));
}

TEST(LevelModelSurface, ParticleHeatFollowsBaseTexture) {
    Binding b{};
    b.setParticleHeat(true, 1.f, 0.25f);
    CHECK(b.hotness == 1.f && b.transparency == 0.25f);
    b.setParticleHeat(false, 1.f, 0.25f);
    CHECK(b.hotness == 0.f && b.transparency == 0.f);
}
using level_model_surface::Geometry;
using level_model_surface::Image;
using level_model_surface::Mode;
using level_model_surface::Stream;
using level_model_surface::classify;
using level_model_surface::hashBytes;
using level_model_surface::isPN;
using level_model_surface::maxVertices;
using level_model_surface::stageCount;
using level_model_surface::tessFactor;
using level_model_surface::validateBinding;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

std::shared_ptr<const Image> MakeImage(const char* name = "test\\surf") {
    auto img = std::make_shared<Image>();
    img->name = name;
    img->width = 4;
    img->height = 4;
    img->levels = 1;
    img->format = level_texture::Format::RGBA8;
    img->bytes.assign(64, 0xAB);
    img->hash = hashBytes(img->bytes.data(), img->bytes.size());
    return img;
}

std::shared_ptr<const Geometry> MakeGeometry(std::size_t n) {
    auto geo = std::make_shared<Geometry>();
    geo->vertices.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        geo->vertices[i].uv[0] = 0.25f;
        geo->vertices[i].uv[1] = 0.75f;
        geo->vertices[i].tangent[0] = 1.f;
        geo->vertices[i].binormal[2] = 1.f;
    }
    geo->hash = level_model_surface::detail::hashVerticesLe(geo->vertices.data(), geo->vertices.size());
    return geo;
}

bool WantsHands(Mode mode) {
    return mode == Mode::Hud || mode == Mode::HudPN;
}

// The minimal row-major perspective projection the level_lighting.h contract
// accepts: finite, positive x/y scales, [11] approximately 1, [14] < 0 and
// an exact zero [15].
void SetProjection(float (&out)[16], float scale = 1.f, float wDiv = 1.f, float nearPush = -1.f) {
    for (float& v : out)
        v = 0.f;
    out[0] = scale;
    out[5] = scale;
    out[11] = wDiv;
    out[14] = nearPush;
}

Binding MakeBinding(Mode mode, std::size_t verts = 4) {
    Binding b;
    b.mode = mode;
    b.material = 0.25f;
    b.positive[0] = b.positive[1] = b.positive[2] = 0.5f;
    b.negative[0] = b.negative[1] = b.negative[2] = 0.5f;
    if (mode == Mode::ColorClassic || mode == Mode::DetailClassic || mode == Mode::DetailPN)
        b.scale = 2.f;
    if (mode == Mode::ColorClassic || mode == Mode::Classic || mode == Mode::DetailClassic)
        b.parallax = 0.25f;
    if (isPN(mode)) {
        b.tessLod = 0.5f;
        SetProjection(b.tessProjection);
    }
    b.geometry = MakeGeometry(verts);
    auto img = MakeImage();
    for (std::uint32_t i = 0; i < stageCount(mode); ++i)
        b.images[i] = img;
    return b;
}

bool Valid(Mode mode, bool rehash = true, std::size_t verts = 4) {
    Binding b = MakeBinding(mode, verts);
    return validateBinding(b, WantsHands(mode), verts, rehash);
}

} // namespace

// Preview regression coverage by GPT-6.3 Astra (Codex).
TEST(LevelModelSurface, LensCoverageParametersAreIsolated) {
    Binding lens = MakeBinding(Mode::WorldLensDepth);
    lens.hideMarked = true;
    lens.lensHoleScale = 1.8f;
    CHECK(level_model_surface::validateBinding(lens, false, 4, true));
    lens.mode = Mode::Flat;
    CHECK(!level_model_surface::validateBinding(lens, false, 4, true));
    lens.mode = Mode::WorldLensDepth;
    lens.lensHoleScale = std::numeric_limits<float>::quiet_NaN();
    CHECK(!level_model_surface::validateBinding(lens, false, 4, true));
}

TEST(ModelSurface, OgsrWorldClassifier) {
    constexpr auto name = "deffer_base_aref_bump-hq";
    Mode mode = Mode::Hud;
    CHECK(!classify(name, true, false, false, mode));
    CHECK(!classify(name, false, true, false, mode));
    CHECK(!classify(name, false, false, true, mode));
    CHECK(!classify("deffer_base_aref_bump-hq_x", false, false, false, mode));
    CHECK(mode == Mode::Hud);
    CHECK(classify(name, false, false, false, mode));
    CHECK(mode == Mode::ArefFoliage);
    CHECK(classify("deffer_base_flat_d", false, false, false, mode));
    CHECK(mode == Mode::FlatDetail);
    CHECK(classify("deffer_base_bump-hq", false, false, false, mode));
    CHECK(mode == Mode::Classic);
}

TEST(ModelSurface, InteractiveFoliageBinding) {
    Binding b = MakeBinding(Mode::ArefFoliage);
    CHECK_EQ(stageCount(b.mode), 2u);
    b.material = 0.15f;
    b.foliageGloss = 0.2f;
    b.alphaRef = 0.5f;
    b.wetness = 0.75f;
    CHECK(validateBinding(b, false, 4, true));
    CHECK(!validateBinding(b, true, 4, false));
    for (float v : {-0.01f, 1.01f, kNaN, kInf}) {
        Binding bad = b;
        bad.wetness = v;
        CHECK(!validateBinding(bad, false, 4, false));
        bad = b;
        bad.foliageGloss = v;
        CHECK(!validateBinding(bad, false, 4, false));
        bad = b;
        bad.alphaRef = v;
        CHECK(!validateBinding(bad, false, 4, false));
    }
    b.images[2] = b.images[0];
    CHECK(!validateBinding(b, false, 4, false));
    b.images[2].reset();
    b.images[1].reset();
    CHECK(!validateBinding(b, false, 4, false));
    b = MakeBinding(Mode::Bump);
    b.foliageGloss = 0.25f;
    CHECK(!validateBinding(b, false, 4, false));
    b.foliageGloss = 0.f;
    b.wetness = 0.1f;
    CHECK(!validateBinding(b, false, 4, false));
}

TEST(ModelSurface, InteractiveFlatDetail) {
    Binding b = MakeBinding(Mode::FlatDetail);
    CHECK_EQ(stageCount(b.mode), 2u);
    CHECK(!validateBinding(b, false, 4, true));
    b.scale = 2.f;
    CHECK(validateBinding(b, false, 4, true));
    CHECK(!validateBinding(b, true, 4, true));
    b.images[1].reset();
    CHECK(!validateBinding(b, false, 4, false));
}

TEST(ModelSurface, ClassifyTable) {
    struct Row {
        const char* ps;
        bool hands;
        bool hs;
        bool ds;
        Mode mode;
    };
    static constexpr Row kRows[] = {
        {"deffer_base_flat", false, false, false, Mode::Flat},
        {"deffer_base_aref_flat", false, false, false, Mode::Aref},
        {"deffer_base_bump", false, false, false, Mode::Bump},
        {"deffer_base_bump-hq", false, false, false, Mode::Classic},
        {"deffer_base_bump_d-hq", false, false, false, Mode::ColorClassic},
        {"deffer_base_bump_db-hq", false, false, false, Mode::DetailClassic},
        {"deffer_base_bump(TESS_PN,)", false, true, true, Mode::BumpPN},
        {"deffer_base_bump(TESS_PN,USE_TDETAIL,USE_TDETAIL_BUMP,)", false, true, true, Mode::DetailPN},
        {"deffer_base_hud_bump-hq", true, false, false, Mode::Hud},
        {"deffer_base_hud_bump(TESS_PN,)", true, true, true, Mode::HudPN},
    };
    for (const Row& row : kRows) {
        Mode out = static_cast<Mode>(0);
        CHECK(classify(row.ps, row.hands, row.hs, row.ds, out));
        CHECK(out == row.mode);
    }
}

TEST(ModelSurface, ColorDetailWithoutDetailBump) {
    Mode out = Mode::Hud;
    CHECK(!classify("deffer_base_bump_d-hq", false, true, true, out));
    CHECK(!classify("deffer_base_bump_d-hq", true, false, false, out));
    CHECK(out == Mode::Hud);
    CHECK_EQ(stageCount(Mode::ColorClassic), 4u);
    CHECK(Valid(Mode::ColorClassic, true));
    Binding b = MakeBinding(Mode::ColorClassic);
    b.images[4] = b.images[3];
    CHECK(!validateBinding(b, false, 4, false));
    b.images[4].reset();
    b.images[3].reset();
    CHECK(!validateBinding(b, false, 4, false));
}

TEST(ModelSurface, ClassifyRejectsFlagMismatch) {
    Mode out = static_cast<Mode>(0);
    // Hands pairing flipped on both sides.
    CHECK(!classify("deffer_base_flat", true, false, false, out));
    CHECK(!classify("deffer_base_hud_bump-hq", false, false, false, out));
    CHECK(!classify("deffer_base_hud_bump(TESS_PN,)", false, true, true, out));
    // Tessellation flags flipped or split.
    CHECK(!classify("deffer_base_bump", false, true, true, out));
    CHECK(!classify("deffer_base_bump(TESS_PN,)", false, false, false, out));
    CHECK(!classify("deffer_base_bump(TESS_PN,)", false, true, false, out));
    CHECK(!classify("deffer_base_bump(TESS_PN,)", false, false, true, out));
    CHECK(!classify("deffer_base_bump(TESS_PN,USE_TDETAIL,USE_TDETAIL_BUMP,)", false, true, false, out));
    CHECK(!classify("deffer_base_hud_bump(TESS_PN,)", true, false, false, out));
    CHECK(out == static_cast<Mode>(0));
}

TEST(ModelSurface, ClassifyNearMiss) {
    Mode out = static_cast<Mode>(0);
    CHECK(!classify("", false, false, false, out));
    CHECK(!classify("Deffer_base_flat", false, false, false, out));
    CHECK(!classify("deffer_base_flat ", false, false, false, out));
    CHECK(!classify("deffer_base_flat_d", true, false, false, out));
    CHECK(!classify("deffer_base_bump-hq ", false, false, false, out));
    CHECK(!classify("deffer_base_bump(TESS_PN)", false, true, true, out));
    CHECK(!classify("deffer_base_bump(TESS_PN,,)", false, true, true, out));
    CHECK(!classify("deffer_base_hud_bump-hq", true, true, true, out));
    CHECK(!classify("deffer_base_bump-hq", true, false, false, out));
    CHECK(!classify("deffer_base_unknown", false, false, false, out));
    CHECK(out == static_cast<Mode>(0));
}

TEST(ModelSurface, StageCounts) {
    CHECK_EQ(stageCount(Mode::Flat), 1u);
    CHECK_EQ(stageCount(Mode::Aref), 1u);
    CHECK_EQ(stageCount(Mode::Bump), 2u);
    CHECK_EQ(stageCount(Mode::Classic), 3u);
    CHECK_EQ(stageCount(Mode::DetailClassic), 6u);
    CHECK_EQ(stageCount(Mode::BumpPN), 2u);
    CHECK_EQ(stageCount(Mode::DetailPN), 5u);
    CHECK_EQ(stageCount(Mode::Hud), 2u);
    CHECK_EQ(stageCount(Mode::HudPN), 2u);
    CHECK_EQ(stageCount(static_cast<Mode>(0)), 0u);
    CHECK_EQ(stageCount(static_cast<Mode>(42)), 0u);
}

TEST(ModelSurface, ValidateAccept) {
    for (Mode mode : {Mode::Flat, Mode::Aref, Mode::Bump, Mode::Classic, Mode::DetailClassic,
                      Mode::BumpPN, Mode::DetailPN, Mode::Hud, Mode::HudPN}) {
        CHECK(Valid(mode, true));
        CHECK(Valid(mode, false));
    }
    // Sharing one image across slots stays allowed.
    CHECK(Valid(Mode::DetailClassic, true));
    // Boundary material words pass.
    for (Mode mode : {Mode::Flat, Mode::Hud}) {
        Binding b = MakeBinding(mode);
        b.material = 0.f;
        CHECK(validateBinding(b, WantsHands(mode), 4, true));
        b.material = 4.f / 3.f;
        CHECK(validateBinding(b, WantsHands(mode), 4, true));
    }
    // Unknown mode fails closed.
    Binding b = MakeBinding(Mode::Flat);
    b.mode = static_cast<Mode>(0);
    CHECK(!validateBinding(b, false, 4, true));
}

TEST(ModelSurface, ValidateHandsMismatch) {
    Binding flat = MakeBinding(Mode::Flat);
    CHECK(!validateBinding(flat, true, 4, true));
    Binding hud = MakeBinding(Mode::Hud);
    CHECK(!validateBinding(hud, false, 4, true));
    Binding hudPn = MakeBinding(Mode::HudPN);
    CHECK(!validateBinding(hudPn, false, 4, false));
    Binding bumpPn = MakeBinding(Mode::BumpPN);
    CHECK(!validateBinding(bumpPn, true, 4, false));
}

TEST(ModelSurface, ValidateMaterialBounds) {
    for (float bad : {kNaN, kInf, -kInf, -0.1f, 1.5f, 4.f}) {
        Binding b = MakeBinding(Mode::Bump);
        b.material = bad;
        CHECK(!validateBinding(b, false, 4, true));
    }
}

TEST(ModelSurface, ValidateHemisphere) {
    for (int slot = 0; slot < 6; ++slot) {
        for (float bad : {kNaN, kInf, -1.f}) {
            Binding b = MakeBinding(Mode::Bump);
            (slot < 3 ? b.positive[slot] : b.negative[slot - 3]) = bad;
            CHECK(!validateBinding(b, false, 4, true));
        }
    }
    Binding zeros = MakeBinding(Mode::Bump);
    for (float& v : zeros.positive)
        v = 0.f;
    for (float& v : zeros.negative)
        v = 0.f;
    CHECK(validateBinding(zeros, false, 4, true));
}

TEST(ModelSurface, ValidateScale) {
    // Detail modes require finite positive scale.
    for (Mode mode : {Mode::ColorClassic, Mode::DetailClassic, Mode::DetailPN}) {
        for (float bad : {0.f, -2.f, kNaN, kInf}) {
            Binding b = MakeBinding(mode);
            b.scale = bad;
            CHECK(!validateBinding(b, WantsHands(mode), 4, true));
        }
    }
    // Every other mode requires exactly zero.
    for (Mode mode : {Mode::Flat, Mode::Aref, Mode::Bump, Mode::Classic, Mode::BumpPN, Mode::Hud, Mode::HudPN}) {
        Binding b = MakeBinding(mode);
        b.scale = 0.5f;
        CHECK(!validateBinding(b, WantsHands(mode), 4, true));
        b.scale = kNaN;
        CHECK(!validateBinding(b, WantsHands(mode), 4, true));
    }
}

TEST(ModelSurface, ValidateParallax) {
    // Classic family requires finite [0, 0.5].
    for (Mode mode : {Mode::ColorClassic, Mode::Classic, Mode::DetailClassic}) {
        for (float bad : {-0.1f, 0.6f, kNaN, kInf}) {
            Binding b = MakeBinding(mode);
            b.parallax = bad;
            CHECK(!validateBinding(b, false, 4, true));
        }
        Binding edge = MakeBinding(mode);
        edge.parallax = 0.5f;
        CHECK(validateBinding(edge, false, 4, true));
        edge.parallax = 0.f;
        CHECK(validateBinding(edge, false, 4, true));
    }
    // Every other mode requires exactly zero.
    for (Mode mode : {Mode::Flat, Mode::Aref, Mode::Bump, Mode::BumpPN,
                      Mode::DetailPN, Mode::Hud, Mode::HudPN}) {
        Binding b = MakeBinding(mode);
        b.parallax = 0.25f;
        CHECK(!validateBinding(b, WantsHands(mode), 4, true));
    }
}

TEST(ModelSurface, ValidateAlphaRefBoundaries) {
    // Default is exactly zero and valid on every mode.
    for (Mode mode : {Mode::Flat, Mode::Aref, Mode::Bump, Mode::Classic, Mode::DetailClassic,
                      Mode::BumpPN, Mode::DetailPN, Mode::Hud, Mode::HudPN}) {
        Binding b = MakeBinding(mode);
        CHECK(b.alphaRef == 0.f);
        CHECK(validateBinding(b, WantsHands(mode), 4, true));
    }
    // Aref accepts the exact 0 and 1 boundaries.
    Binding zero = MakeBinding(Mode::Aref);
    zero.alphaRef = 0.f;
    CHECK(validateBinding(zero, false, 4, true));
    Binding one = MakeBinding(Mode::Aref);
    one.alphaRef = 1.f;
    CHECK(validateBinding(one, false, 4, true));
    CHECK(validateBinding(one, false, 4, false));
}

TEST(ModelSurface, ValidateAlphaRefRange) {
    // Aref rejects nonfinite and out-of-range words.
    for (float bad : {kNaN, kInf, -kInf, -0.1f, 1.0001f, 2.f}) {
        Binding b = MakeBinding(Mode::Aref);
        b.alphaRef = bad;
        CHECK(!validateBinding(b, false, 4, true));
        CHECK(!validateBinding(b, false, 4, false));
    }
}

TEST(ModelSurface, ValidateAlphaRefDisabledGate) {
    // The alpha test is disabled on every non-Aref mode: any nonzero word,
    // nonfinite included, fails closed.
    for (Mode mode : {Mode::Flat, Mode::Bump, Mode::Classic, Mode::DetailClassic,
                      Mode::BumpPN, Mode::DetailPN, Mode::Hud, Mode::HudPN}) {
        for (float bad : {0.5f, 1.f, kNaN, -1.f}) {
            Binding b = MakeBinding(mode);
            b.alphaRef = bad;
            CHECK(!validateBinding(b, WantsHands(mode), 4, true));
            CHECK(!validateBinding(b, WantsHands(mode), 4, false));
        }
    }
}

TEST(ModelSurface, ValidateSlots) {
    const std::uint32_t stages = stageCount(Mode::Classic);
    CHECK_EQ(stages, 3u);
    // Null inside the used range fails.
    Binding hole = MakeBinding(Mode::Classic);
    hole.images[1].reset();
    CHECK(!validateBinding(hole, false, 4, true));
    // Present past the used range fails.
    Binding spill = MakeBinding(Mode::Classic);
    spill.images[3] = MakeImage("test\\spill");
    CHECK(!validateBinding(spill, false, 4, true));
    // An image failing validation fails the binding.
    Binding corrupt = MakeBinding(Mode::Flat);
    auto bad = std::make_shared<Image>(*corrupt.images[0]);
    bad->bytes.push_back(0x00);
    corrupt.images[0] = std::move(bad);
    CHECK(!validateBinding(corrupt, false, 4, true));
    CHECK(!validateBinding(corrupt, false, 4, false));
    // A wrong (but nonzero) hash fails only under rehash.
    Binding rehash = MakeBinding(Mode::Flat);
    auto wrong = std::make_shared<Image>(*rehash.images[0]);
    wrong->hash ^= 0xFFu;
    if (wrong->hash == 0u)
        wrong->hash = 1u;
    rehash.images[0] = std::move(wrong);
    CHECK(!validateBinding(rehash, false, 4, true));
    CHECK(validateBinding(rehash, false, 4, false));
}

TEST(ModelSurface, ValidateReplicaRows) {
    Binding b = MakeBinding(Mode::Bump, 4);
    CHECK(!validateBinding(b, false, 3, true));
    CHECK(!validateBinding(b, false, 5, false));
    CHECK(!validateBinding(b, false, 0, true));
    CHECK(!validateBinding(b, false, maxVertices + std::size_t{1}, false));
    Binding null = MakeBinding(Mode::Bump, 4);
    null.geometry.reset();
    CHECK(!validateBinding(null, false, 4, true));
    Binding zeroHash = MakeBinding(Mode::Bump, 4);
    auto geo = std::make_shared<Geometry>(*zeroHash.geometry);
    geo->hash = 0u;
    zeroHash.geometry = std::move(geo);
    CHECK(!validateBinding(zeroHash, false, 4, true));
    CHECK(!validateBinding(zeroHash, false, 4, false));
}

TEST(ModelSurface, ValidateRehashGate) {
    // Nonfinite vertex: caught only under rehash.
    Binding nan = MakeBinding(Mode::Bump, 4);
    auto geo = std::make_shared<Geometry>(*nan.geometry);
    geo->vertices[2].uv[0] = kNaN;
    nan.geometry = std::move(geo);
    CHECK(!validateBinding(nan, false, 4, true));
    CHECK(validateBinding(nan, false, 4, false));
    // Mutated vertex bytes: hash mismatch caught only under rehash.
    Binding drift = MakeBinding(Mode::Bump, 4);
    auto geo2 = std::make_shared<Geometry>(*drift.geometry);
    geo2->vertices[0].uv[1] = 0.5f;
    drift.geometry = std::move(geo2);
    CHECK(!validateBinding(drift, false, 4, true));
    CHECK(validateBinding(drift, false, 4, false));
}

TEST(ModelSurface, IsPnExactModes) {
    CHECK(isPN(Mode::BumpPN));
    CHECK(isPN(Mode::DetailPN));
    CHECK(isPN(Mode::HudPN));
    for (Mode mode : {Mode::Flat, Mode::Aref, Mode::Bump, Mode::Classic, Mode::DetailClassic, Mode::Hud})
        CHECK(!isPN(mode));
    CHECK(!isPN(static_cast<Mode>(0)));
    CHECK(!isPN(static_cast<Mode>(42)));
}

TEST(ModelSurface, TessFactorBoundaries) {
    // The R_Backend_LOD formula: ceil(lod^5 * 8) clamped into [1, 7].
    CHECK_EQ(tessFactor(1.f), 7.f);   // ceil(8) clamps to 7
    CHECK_EQ(tessFactor(0.f), 1.f);   // ceil(0) clamps to 1
    CHECK_EQ(tessFactor(0.1f), 1.f);  // the calcLOD minimum sqrt(0.01)
    CHECK_EQ(tessFactor(0.75f), 2.f); // ceil(1.8984375), exact dyadic lod
    // Every lod word inside the validated harvest range stays in [1, 7]
    // and the factor never decreases as lod grows.
    float previous = 0.f;
    for (int i = 0; i <= 91; ++i) {
        const float lod = 0.09f + (1.f - 0.09f) * static_cast<float>(i) / 91.f;
        const float factor = tessFactor(lod);
        CHECK(factor >= 1.f);
        CHECK(factor <= 7.f);
        CHECK(factor >= previous);
        previous = factor;
    }
    CHECK_EQ(previous, 7.f);
}

TEST(ModelSurface, ValidatePnRequiresWords) {
    // A PN binding without harvest words fails closed, with and without
    // rehash; with the words attached the same binding passes.
    for (Mode mode : {Mode::BumpPN, Mode::DetailPN, Mode::HudPN}) {
        Binding bare = MakeBinding(mode);
        bare.tessLod = 0.f;
        for (float& v : bare.tessProjection)
            v = 0.f;
        CHECK(!validateBinding(bare, WantsHands(mode), 4, true));
        CHECK(!validateBinding(bare, WantsHands(mode), 4, false));
        Binding words = MakeBinding(mode);
        CHECK(words.tessLod == 0.5f);
        CHECK(words.tessProjection[11] == 1.f);
        CHECK(validateBinding(words, WantsHands(mode), 4, true));
        CHECK(validateBinding(words, WantsHands(mode), 4, false));
    }
}

TEST(ModelSurface, ValidatePnLodBounds) {
    for (float bad : {kNaN, kInf, -kInf, 0.f, 0.08f, -0.5f, 1.0001f, 2.f}) {
        Binding b = MakeBinding(Mode::BumpPN);
        b.tessLod = bad;
        CHECK(!validateBinding(b, false, 4, true));
        CHECK(!validateBinding(b, false, 4, false));
    }
    // Exact boundaries of the accepted range pass.
    for (float edge : {0.09f, 0.1f, 0.5f, 1.f}) {
        Binding b = MakeBinding(Mode::BumpPN);
        b.tessLod = edge;
        CHECK(validateBinding(b, false, 4, true));
    }
}

TEST(ModelSurface, ValidatePnProjectionMalformed) {
    // A nonfinite word in any slot fails, on every PN mode.
    for (int slot = 0; slot < 16; ++slot) {
        Binding nan = MakeBinding(Mode::BumpPN);
        nan.tessProjection[slot] = kNaN;
        CHECK(!validateBinding(nan, false, 4, true));
        Binding inf = MakeBinding(Mode::HudPN);
        inf.tessProjection[slot] = kInf;
        CHECK(!validateBinding(inf, true, 4, false));
    }
    // The exact level_lighting.h perspective contract on the five words.
    const struct {
        int slot;
        float bad;
    } kBad[] = {
        {0, 0.f}, {0, -1.f}, {5, 0.f}, {5, -0.5f}, {11, 1.01f}, {11, 0.99f},
        {14, 0.f}, {14, 1.f}, {15, 1.f}, {15, 1e-30f},
    };
    for (const auto& row : kBad) {
        Binding b = MakeBinding(Mode::DetailPN);
        b.tessProjection[row.slot] = row.bad;
        CHECK(!validateBinding(b, false, 4, false));
    }
    // [11] inside the 1e-4 tolerance passes on both sides of 1.
    for (float near1 : {1.f + 5e-5f, 1.f - 5e-5f, 1.f}) {
        Binding b = MakeBinding(Mode::DetailPN);
        b.tessProjection[11] = near1;
        CHECK(validateBinding(b, false, 4, false));
    }
}

TEST(ModelSurface, ValidateNonPnWordsStayZero) {
    // Every non-PN mode requires exactly zero tess words: any nonzero or
    // nonfinite word fails closed.
    for (Mode mode : {Mode::Flat, Mode::Aref, Mode::Bump, Mode::Classic,
                      Mode::DetailClassic, Mode::Hud}) {
        Binding lod = MakeBinding(mode);
        lod.tessLod = 0.5f;
        CHECK(!validateBinding(lod, WantsHands(mode), 4, true));
        Binding nan = MakeBinding(mode);
        nan.tessLod = kNaN;
        CHECK(!validateBinding(nan, WantsHands(mode), 4, false));
        Binding word = MakeBinding(mode);
        word.tessProjection[7] = 1.f;
        CHECK(!validateBinding(word, WantsHands(mode), 4, false));
        Binding nanWord = MakeBinding(mode);
        nanWord.tessProjection[7] = kNaN;
        CHECK(!validateBinding(nanWord, WantsHands(mode), 4, false));
    }
    // Fresh bindings carry exactly zero words on every mode.
    for (Mode mode : {Mode::Flat, Mode::Aref, Mode::Bump, Mode::Classic, Mode::DetailClassic,
                      Mode::BumpPN, Mode::DetailPN, Mode::Hud, Mode::HudPN}) {
        Binding b;
        b.mode = mode;
        CHECK(b.tessLod == 0.f);
        for (float v : b.tessProjection)
            CHECK(v == 0.f);
    }
}

TEST(ModelSurface, ViewDefaultEmpty) {
    level_view::View view{};
    CHECK(view.modelSurface.rigid.empty());
    CHECK(view.modelSurface.skin.empty());
    CHECK(view.modelSurface.hands.empty());
    Stream stream{};
    CHECK(stream.rigid.empty());
    CHECK(stream.skin.empty());
    CHECK(stream.hands.empty());
    // Older validators stay independent of the new stream.
    view.width = 64;
    view.height = 64;
    view.directory = L"a";
    std::string error;
    CHECK(level_view::validateViewHeader(view, error));
}

TEST(LevelModelSurface, HudEquipmentModes) {
    using level_model_surface::classify;
    using level_model_surface::Mode;
    using level_model_surface::stageCount;
    Mode mode{};
    CHECK(classify("deffer_base_hud_flat", false, false, false, mode));
    CHECK(mode == Mode::HudFlat);
    CHECK_EQ(stageCount(mode), 1u);
    CHECK(classify("deffer_base_hud_aref_flat", false, false, false, mode));
    CHECK(mode == Mode::Aref);
    CHECK(classify("deffer_base_hud_aref_bump-hq", false, false, false, mode));
    CHECK(mode == Mode::HudAref);
    CHECK_EQ(stageCount(mode), 2u);
    // Negatives: not a hands pairing, no tessellation, no suffix guessing.
    CHECK(!classify("deffer_base_hud_flat", true, false, false, mode));
    CHECK(!classify("deffer_base_hud_flat", false, true, true, mode));
    CHECK(!classify("deffer_base_hud_flat_d", false, false, false, mode));
}

// Detector and computer screens by Claude Sonnet 5.6 (Anthropic, T3 Code).
TEST(LevelModelSurface, ScreenModes) {
    using level_model_surface::classify;
    using level_model_surface::Mode;
    Mode mode{};
    CHECK(classify("models_detector_3_base", false, false, false, mode));
    CHECK(mode == Mode::Flat);
    CHECK(classify("models_compscreen", false, false, false, mode));
    CHECK(mode == Mode::ScreenFlat);
    CHECK_EQ(level_model_surface::stageCount(mode), 1u);
    CHECK(!classify("models_compscreen", true, false, false, mode));
    Binding b = MakeBinding(Mode::Flat);
    b.mode = Mode::ScreenFlat;
    CHECK(validateBinding(b, false, 4, true));
    b.scale = 12.5f;
    b.parallax = 30.f;
    CHECK(validateBinding(b, false, 4, true));
    b.parallax = -1.f;
    CHECK(!validateBinding(b, false, 4, true));
    b.parallax = kNaN;
    CHECK(!validateBinding(b, false, 4, true));
}

TEST(LevelModelSurface, ThermalTablePreservesIdOffsetsIncludingColdAndEmptyLanes)
{
    using namespace level_model_surface;
    Binding warm{}, cold{};
    warm.setParticleHeat(true, .75f, .25f);
    cold.setParticleHeat(false, 1.f, 1.f);
    HeatTable table;
    table.append(0, {cold});
    table.append(1, {warm, cold});
    table.append(2, {});
    table.append(3, {warm});
    const std::array<std::uint32_t, 8> expected{0, 1, 3, 3, 1, 2, 0, 1};
    CHECK(table.ranges == expected);
    CHECK_EQ(table.values.size(), 4u);
    CHECK(table.values[0][0] == 0.f && table.values[0][1] == 0.f);
    CHECK(table.values[1][0] == .75f && table.values[1][1] == .25f);
    CHECK(table.values[2] == table.values[0]);
    CHECK(table.values[3] == table.values[1]);
}
