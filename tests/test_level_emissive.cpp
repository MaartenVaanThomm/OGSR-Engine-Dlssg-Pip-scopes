#include "mini_test.h"

#include "../ogsr_engine/Include/level_emissive.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

// CPU-only tests for the portable lamp and emissive stream in
// level_emissive.h: exact-name classify() over the 2x2 VS/PS cross product
// with unchanged output on every miss, validate() for inactive and active
// streams, the 4096 draw bound, dense ordinals, mode, geometry alpha and
// influence rules, the type 4 and type 5 window rules, WVP, palette and
// nonfinite checks through level_shadow_model::validateDraw, the true/false
// rehash split and base image rules. No D3D/device/game state.
// Tests by Claude Haiku 5.5 (Anthropic, T3 Code).

namespace {

using level_emissive::Draw;
using level_emissive::Mode;
using level_emissive::Stream;
using level_emissive::classify;
using level_emissive::validate;
using level_shadow_model::Mesh;
using level_skin::Bone;
using Image = level_model_surface::Image;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

const float kSingleWeight[4] = {1.f, 0.f, 0.f, 0.f};
const std::uint16_t kZeroJoints[4] = {0, 0, 0, 0};

void Identity(float (&m)[16]) {
    for (float& v : m)
        v = 0.f;
    m[0] = 1.f;
    m[5] = 1.f;
    m[10] = 1.f;
    m[15] = 1.f;
}

// Finite affine and deliberately nonsymmetric: a swapped WVP order or a
// dropped transform cannot pass by symmetry.
void Nonsymmetric(float (&m)[16]) {
    Identity(m);
    m[0] = 2.f;
    m[5] = 3.f;
    m[10] = -0.5f;
    m[12] = 1.f;
    m[13] = -2.f;
    m[14] = 0.5f;
}

// Skin-style quantization: q(w) = float(floor(w * 255 + .5)) / 255.
float Quant(float w) {
    return std::floor(w * 255.f + 0.5f) / 255.f;
}

std::shared_ptr<Mesh> MakeRigidMesh() {
    auto m = std::make_shared<Mesh>();
    m->influences = 0;
    m->maxJoint = 0;
    m->vb.resize(4);
    for (std::uint32_t i = 0; i < 4u; ++i) {
        m->vb[i].position[0] = static_cast<float>(i);
        m->vb[i].position[1] = 1.f;
        m->vb[i].position[2] = 2.f;
        m->vb[i].uv[0] = 0.25f;
        m->vb[i].uv[1] = 0.75f;
    }
    m->ib.assign({0, 1, 2, 0, 2, 3});
    m->hash = level_shadow_model::meshHash(*m);
    return m;
}

std::shared_ptr<Mesh> MakeSkinnedMesh(std::uint32_t influences, const float (&w)[4],
                                      const std::uint16_t (&j)[4]) {
    auto m = std::make_shared<Mesh>();
    m->influences = influences;
    m->vb.resize(1);
    m->vb[0].position[0] = 1.f;
    m->vb[0].position[1] = 2.f;
    m->vb[0].position[2] = 3.f;
    m->vb[0].uv[0] = 0.5f;
    m->vb[0].uv[1] = 0.5f;
    std::uint32_t maxJoint = 0;
    for (std::uint32_t i = 0; i < 4u; ++i) {
        m->vb[0].joints[i] = j[i];
        m->vb[0].weights[i] = w[i];
        if (i < influences && j[i] > maxJoint)
            maxJoint = j[i];
    }
    m->ib.assign({0, 0, 0});
    m->maxJoint = maxJoint;
    m->hash = level_shadow_model::meshHash(*m);
    return m;
}

std::shared_ptr<const Image> MakeImage(const char* name = "level\\lamp") {
    auto img = std::make_shared<Image>();
    img->name = name;
    img->width = 4;
    img->height = 4;
    img->levels = 1;
    img->format = level_texture::Format::RGBA8;
    img->bytes.assign(64, 0xAB);
    img->hash = level_model_surface::hashBytes(img->bytes.data(), img->bytes.size());
    return img;
}

// Rigid PM-style draw (type 4) over the whole mesh, identity world, so the
// exact WVP is a copy of the view-projection.
Draw MakeRigidDraw(const std::shared_ptr<Mesh>& mesh, const float (&vp)[16], std::uint32_t ordinal,
                   Mode mode, std::shared_ptr<const Image> base) {
    Draw d{};
    d.mode = mode;
    auto& g = d.geometry;
    g.ordinal = ordinal;
    g.type = 4;
    g.object = 7;
    g.child = 9;
    g.model = 0x12345678ABCDEF01ULL;
    g.lod = 0.5f;
    g.first = 0;
    g.count = 6;
    g.vertices = 4;
    Identity(g.objectWorld);
    Identity(g.world);
    for (std::uint32_t i = 0; i < 16u; ++i)
        g.wvp[i] = vp[i];
    g.mesh = mesh;
    g.alphaRef = 0.f;
    d.base = std::move(base);
    return d;
}

// Skinned ST draw (type 5) over the whole mesh with one identity bone.
Draw MakeSkinnedDraw(const std::shared_ptr<Mesh>& mesh, const float (&vp)[16], std::uint32_t ordinal,
                     Mode mode, std::shared_ptr<const Image> base) {
    Draw d{};
    d.mode = mode;
    auto& g = d.geometry;
    g.ordinal = ordinal;
    g.type = 5;
    g.object = 3;
    g.child = 5;
    g.model = 0x0FEDCBA987654321ULL;
    g.lod = 0.09f;
    g.first = 0;
    g.count = static_cast<std::uint32_t>(mesh->ib.size());
    g.vertices = static_cast<std::uint32_t>(mesh->vb.size());
    Identity(g.objectWorld);
    Identity(g.world);
    for (std::uint32_t i = 0; i < 16u; ++i)
        g.wvp[i] = vp[i];
    g.mesh = mesh;
    Bone b{};
    b.rows[0] = 1.f;
    b.rows[5] = 1.f;
    b.rows[10] = 1.f;
    g.palette.push_back(b);
    g.alphaRef = 0.f;
    d.base = std::move(base);
    return d;
}

Stream MakeStream(std::vector<Draw> draws) {
    Stream s;
    s.active = true;
    s.generation = 7u;
    s.affects = 0.5f;
    s.draws = std::move(draws);
    return s;
}

// One lamp rigid draw (ordinal 0) and one emissive skinned draw (ordinal 1).
Stream Good(const float (&vp)[16]) {
    std::vector<Draw> draws;
    draws.push_back(MakeRigidDraw(MakeRigidMesh(), vp, 0, Mode::Lamp, MakeImage("level\\lamp")));
    draws.push_back(MakeSkinnedDraw(MakeSkinnedMesh(1, kSingleWeight, kZeroJoints), vp, 1, Mode::Emissive,
                                    MakeImage("level\\emissive")));
    return MakeStream(std::move(draws));
}

bool BothPaths(const Stream& s, const float (&vp)[16]) {
    return validate(s, vp, true) && validate(s, vp, false);
}

bool NeitherPath(const Stream& s, const float (&vp)[16]) {
    return !validate(s, vp, true) && !validate(s, vp, false);
}

TEST(LevelEmissive, ClassifyAllKindsAndModes) {
    Mode m = Mode::Emissive;
    CHECK(classify("deffer_model_flat_0", "accum_lamp", 0, m));
    CHECK_EQ(static_cast<std::uint32_t>(m), 1u);
    CHECK(classify("deffer_model_flat_0", "accum_emissivel", 0, m));
    CHECK_EQ(static_cast<std::uint32_t>(m), 2u);
    CHECK(classify("deffer_model_flat_1", "accum_lamp", 1, m));
    CHECK_EQ(static_cast<std::uint32_t>(m), 1u);
    CHECK(classify("deffer_model_flat_1", "accum_emissivel", 1, m));
    CHECK_EQ(static_cast<std::uint32_t>(m), 2u);
}

TEST(LevelEmissive, ClassifyNearMissesLeaveOutUntouched) {
    // VS name near misses on a rigid mesh: case, suffix, prefix, digit.
    const char* badVs[] = {"deffer_model_flat",   "deffer_model_flat_01", "DEFFER_MODEL_FLAT_0",
                           "deffer_model_flat_0 ", "deffer_model_flat_2", "deffer_model_flat_",
                           "deffer_model_flat_0_", ""};
    for (const char* vs : badVs) {
        Mode m = Mode::Emissive;
        CHECK(!classify(vs, "accum_lamp", 0, m));
        CHECK_EQ(static_cast<std::uint32_t>(m), 2u);
    }
    // PS name near misses: case, suffix, spelling, empty.
    const char* badPs[] = {"accum_emissive", "accum_Lamp", "ACCUM_LAMP", "accum_lamp ",
                           "accum_emissivel ", "accum_lam", "accum_", ""};
    for (const char* ps : badPs) {
        Mode m = Mode::Lamp;
        CHECK(!classify("deffer_model_flat_1", ps, 1, m));
        CHECK_EQ(static_cast<std::uint32_t>(m), 1u);
    }
    // Influence counts other than 0 and 1 are unknown, even with a right name.
    for (std::uint32_t inf : {2u, 3u, 4u, 5u, 0xFFFFFFFFu}) {
        Mode m = Mode::Emissive;
        CHECK(!classify("deffer_model_flat_0", "accum_lamp", inf, m));
        CHECK(!classify("deffer_model_flat_1", "accum_lamp", inf, m));
        CHECK_EQ(static_cast<std::uint32_t>(m), 2u);
    }
    // Each VS pairs only with its own influence count, for both PSs.
    for (const char* ps : {"accum_lamp", "accum_emissivel"}) {
        Mode m = Mode::Emissive;
        CHECK(!classify("deffer_model_flat_0", ps, 1, m));
        CHECK(!classify("deffer_model_flat_1", ps, 0, m));
        CHECK_EQ(static_cast<std::uint32_t>(m), 2u);
    }
}

TEST(LevelEmissive, ValidateInactive) {
    float vp[16];
    Nonsymmetric(vp);
    Stream s;
    CHECK(BothPaths(s, vp));
    // An inactive stream never reads the transform.
    CHECK(validate(s, nullptr, true));
    CHECK(validate(s, nullptr, false));
    Stream gen = s;
    gen.generation = 1u;
    CHECK(NeitherPath(gen, vp));
    Stream affects = s;
    affects.affects = 0.5f;
    CHECK(NeitherPath(affects, vp));
    affects.affects = kNaN;
    CHECK(NeitherPath(affects, vp));
    Stream draws = Good(vp);
    draws.active = false;
    draws.generation = 0u;
    draws.affects = 0.f;
    CHECK(NeitherPath(draws, vp));
    draws.draws.clear();
    CHECK(BothPaths(draws, vp));
}

TEST(LevelEmissive, ValidateActiveEmptyAndTransform) {
    float vp[16];
    Nonsymmetric(vp);
    Stream s;
    s.active = true;
    s.generation = 1u;
    s.affects = 0.5f;
    // Zero draws is legal with a finite transform.
    CHECK(BothPaths(s, vp));
    // Active needs a nonzero generation and a finite affects.
    Stream gen = s;
    gen.generation = 0u;
    CHECK(NeitherPath(gen, vp));
    Stream inf = s;
    inf.affects = kInf;
    CHECK(NeitherPath(inf, vp));
    inf.affects = kNaN;
    CHECK(NeitherPath(inf, vp));
    // Non-null and finite viewProjection, even when empty.
    CHECK(!validate(s, nullptr, true));
    CHECK(!validate(s, nullptr, false));
    for (std::uint32_t e = 0; e < 16u; ++e) {
        float bad[16];
        for (std::uint32_t i = 0; i < 16u; ++i)
            bad[i] = vp[i];
        bad[e] = kNaN;
        CHECK(NeitherPath(s, bad));
        bad[e] = kInf;
        CHECK(NeitherPath(s, bad));
    }
}

TEST(LevelEmissive, ValidateGoodAndSharing) {
    float vp[16];
    Nonsymmetric(vp);
    CHECK(BothPaths(Good(vp), vp));
    // Sharing one mesh and one base image across draws with both modes is legal.
    auto rigid = MakeRigidMesh();
    auto img = MakeImage();
    Stream shared = MakeStream({MakeRigidDraw(rigid, vp, 0, Mode::Lamp, img),
                                MakeRigidDraw(rigid, vp, 1, Mode::Emissive, img),
                                MakeRigidDraw(rigid, vp, 2, Mode::Lamp, img)});
    CHECK(BothPaths(shared, vp));
}

TEST(LevelEmissive, ValidateBounds) {
    float vp[16];
    Nonsymmetric(vp);
    auto rigid = MakeRigidMesh();
    auto img = MakeImage();
    std::vector<Draw> draws;
    draws.reserve(level_emissive::kMaxDraws + 1u);
    for (std::uint32_t i = 0; i < level_emissive::kMaxDraws; ++i)
        draws.push_back(MakeRigidDraw(rigid, vp, i, Mode::Lamp, img));
    Stream s = MakeStream(draws);
    CHECK_EQ(s.draws.size(), static_cast<std::size_t>(4096));
    CHECK(BothPaths(s, vp));
    draws.push_back(MakeRigidDraw(rigid, vp, level_emissive::kMaxDraws, Mode::Emissive, img));
    Stream over = MakeStream(draws);
    CHECK_EQ(over.draws.size(), static_cast<std::size_t>(4097));
    CHECK(NeitherPath(over, vp));
}

TEST(LevelEmissive, ValidateOrdinals) {
    float vp[16];
    Nonsymmetric(vp);
    Stream gap = Good(vp);
    gap.draws[1].geometry.ordinal = 2;
    CHECK(NeitherPath(gap, vp));
    Stream dup = Good(vp);
    dup.draws[1].geometry.ordinal = 0;
    CHECK(NeitherPath(dup, vp));
    Stream swapped = Good(vp);
    std::swap(swapped.draws[0], swapped.draws[1]);
    CHECK(NeitherPath(swapped, vp));
}

TEST(LevelEmissive, ValidateMode) {
    float vp[16];
    Nonsymmetric(vp);
    Stream unknown = Good(vp);
    unknown.draws[0].mode = Mode{};
    CHECK(NeitherPath(unknown, vp));
    unknown = Good(vp);
    unknown.draws[1].mode = static_cast<Mode>(0u);
    CHECK(NeitherPath(unknown, vp));
    unknown = Good(vp);
    unknown.draws[1].mode = static_cast<Mode>(4u);
    CHECK(NeitherPath(unknown, vp));
}

TEST(LevelEmissive, ValidateGeometryAlpha) {
    float vp[16];
    Nonsymmetric(vp);
    Stream cutout = Good(vp);
    cutout.draws[0].geometry.alpha = MakeImage("level\\cutout");
    cutout.draws[0].geometry.alphaRef = 0.f;
    CHECK(NeitherPath(cutout, vp));
    Stream ref = Good(vp);
    ref.draws[0].geometry.alphaRef = 0.5f;
    CHECK(NeitherPath(ref, vp));
    ref.draws[0].geometry.alphaRef = 1e-7f;
    CHECK(NeitherPath(ref, vp));
}

TEST(LevelEmissive, ValidateInfluences) {
    float vp[16];
    Nonsymmetric(vp);
    // Weighted HUD lamps are skinned with every influence.
    const float q = Quant(0.4f);
    const float w[4] = {1.f - q, q, 0.f, 0.f};
    auto two = MakeSkinnedMesh(2, w, kZeroJoints);
    Draw d = MakeSkinnedDraw(two, vp, 0, Mode::Emissive, MakeImage());
    CHECK(level_shadow_model::validateDraw(d.geometry, vp, true));
    CHECK(level_shadow_model::validateDraw(d.geometry, vp, false));
    CHECK(BothPaths(MakeStream({d}), vp));
    Draw five = d;
    auto meshFive = std::make_shared<level_shadow_model::Mesh>(*d.geometry.mesh);
    meshFive->influences = 5;
    five.geometry.mesh = meshFive;
    CHECK(NeitherPath(MakeStream({five}), vp));
    CHECK(BothPaths(MakeStream({MakeSkinnedDraw(MakeSkinnedMesh(1, kSingleWeight, kZeroJoints), vp, 0,
                                                Mode::Emissive, MakeImage())}),
                    vp));
}

TEST(LevelEmissive, ValidateStWindow) {
    float vp[16];
    Nonsymmetric(vp);
    // Full-range ST is legal: first 0, count == ib.size(), vertices == vb.size().
    CHECK(BothPaths(Good(vp), vp));
    // A partial ST window is not: validateDraw accepts it, this header rejects it.
    Stream partial = MakeStream({MakeRigidDraw(MakeRigidMesh(), vp, 0, Mode::Lamp, MakeImage())});
    partial.draws[0].geometry.type = 5;
    partial.draws[0].geometry.count = 3;
    CHECK(level_shadow_model::validateDraw(partial.draws[0].geometry, vp, true));
    CHECK(NeitherPath(partial, vp));
    // Vertices short of the VB size is not full range either: the IB covers
    // only 0..2, so validateDraw accepts vertices 3 and this header rejects it.
    auto narrow = MakeRigidMesh();
    narrow->ib.assign({0, 1, 2});
    narrow->hash = level_shadow_model::meshHash(*narrow);
    Stream fullNarrow = MakeStream({MakeRigidDraw(narrow, vp, 0, Mode::Lamp, MakeImage())});
    fullNarrow.draws[0].geometry.type = 5;
    fullNarrow.draws[0].geometry.count = 3;
    CHECK(BothPaths(fullNarrow, vp));
    Stream shortVb = fullNarrow;
    shortVb.draws[0].geometry.vertices = 3;
    CHECK(level_shadow_model::validateDraw(shortVb.draws[0].geometry, vp, true));
    CHECK(NeitherPath(shortVb, vp));
    // Offset ST windows are rejected even when they stay in range.
    Stream offset = MakeStream({MakeRigidDraw(MakeRigidMesh(), vp, 0, Mode::Lamp, MakeImage())});
    offset.draws[0].geometry.type = 5;
    offset.draws[0].geometry.first = 3;
    offset.draws[0].geometry.count = 3;
    CHECK(NeitherPath(offset, vp));
    // Any type other than 4 or 5 is rejected.
    Stream type3 = Good(vp);
    type3.draws[0].geometry.type = 3;
    CHECK(NeitherPath(type3, vp));
}

TEST(LevelEmissive, ValidateTypePmWindow) {
    float vp[16];
    Nonsymmetric(vp);
    // Type 4 may use a real partial window: ib[3..5] = 0, 2, 3 under 4 vertices.
    Stream pm = MakeStream({MakeRigidDraw(MakeRigidMesh(), vp, 0, Mode::Lamp, MakeImage())});
    pm.draws[0].geometry.first = 3;
    pm.draws[0].geometry.count = 3;
    CHECK(BothPaths(pm, vp));
    // Window past the IB end.
    Stream past = pm;
    past.draws[0].geometry.first = 6;
    CHECK(NeitherPath(past, vp));
    // Count must be a positive multiple of 3.
    Stream zero = Good(vp);
    zero.draws[0].geometry.count = 0;
    CHECK(NeitherPath(zero, vp));
    Stream four = Good(vp);
    four.draws[0].geometry.count = 4;
    CHECK(NeitherPath(four, vp));
    // Vertices must cover every selected index: index 3 needs 4 vertices.
    Stream few = Good(vp);
    few.draws[0].geometry.vertices = 3;
    CHECK(NeitherPath(few, vp));
    Stream none = Good(vp);
    none.draws[0].geometry.vertices = 0;
    CHECK(NeitherPath(none, vp));
    Stream more = Good(vp);
    more.draws[0].geometry.vertices = 5;
    CHECK(NeitherPath(more, vp));
}

TEST(LevelEmissive, ValidateMeshPresence) {
    float vp[16];
    Nonsymmetric(vp);
    Stream missing = Good(vp);
    missing.draws[0].geometry.mesh.reset();
    CHECK(NeitherPath(missing, vp));
}

TEST(LevelEmissive, ValidateWvpPaletteAndWorld) {
    float vp[16];
    Nonsymmetric(vp);
    Stream wvp = Good(vp);
    wvp.draws[0].geometry.wvp[5] += 0.5f;
    CHECK(NeitherPath(wvp, vp));
    Stream wvpSkin = Good(vp);
    wvpSkin.draws[1].geometry.wvp[12] += 1.f;
    CHECK(NeitherPath(wvpSkin, vp));
    // Rigid draws reference no bones.
    Stream rigidPalette = Good(vp);
    Bone b{};
    b.rows[0] = 1.f;
    rigidPalette.draws[0].geometry.palette.push_back(b);
    CHECK(NeitherPath(rigidPalette, vp));
    // Skinned draws need at least one bone.
    Stream noBones = Good(vp);
    noBones.draws[1].geometry.palette.clear();
    CHECK(NeitherPath(noBones, vp));
    // Skinned world must equal objectWorld bitwise.
    Stream world = Good(vp);
    world.draws[1].geometry.world[12] += 1.f;
    CHECK(NeitherPath(world, vp));
    // The viewProjection the caller passes is the one checked against the WVP.
    float other[16];
    Nonsymmetric(other);
    other[0] = 4.f;
    CHECK(NeitherPath(Good(vp), other));
}

TEST(LevelEmissive, ValidateNonfiniteDraw) {
    float vp[16];
    Nonsymmetric(vp);
    Stream lod = Good(vp);
    lod.draws[0].geometry.lod = kNaN;
    CHECK(NeitherPath(lod, vp));
    Stream world = Good(vp);
    world.draws[0].geometry.world[0] = kNaN;
    CHECK(NeitherPath(world, vp));
    Stream objectWorld = Good(vp);
    objectWorld.draws[0].geometry.objectWorld[5] = kInf;
    CHECK(NeitherPath(objectWorld, vp));
    Stream alphaRef = Good(vp);
    alphaRef.draws[0].geometry.alphaRef = kNaN;
    CHECK(NeitherPath(alphaRef, vp));
}

TEST(LevelEmissive, ValidateRehashTrueFalse) {
    float vp[16];
    Nonsymmetric(vp);
    // Corrupt mesh hash: the full path rehashes and fails, the O(1) path
    // trusts the publication-time hash and passes.
    Stream mesh = Good(vp);
    auto corrupt = std::make_shared<Mesh>(*mesh.draws[0].geometry.mesh);
    corrupt->hash ^= 1u;
    mesh.draws[0].geometry.mesh = corrupt;
    CHECK(!validate(mesh, vp, true));
    CHECK(validate(mesh, vp, false));
    // Corrupt base image hash: same split through validateImage.
    Stream base = Good(vp);
    auto badImage = std::make_shared<Image>(*base.draws[1].base);
    badImage->hash ^= 1u;
    base.draws[1].base = badImage;
    CHECK(!validate(base, vp, true));
    CHECK(validate(base, vp, false));
    // A good stream passes both ways.
    CHECK(BothPaths(Good(vp), vp));
}

TEST(LevelEmissive, ValidateBaseImage) {
    float vp[16];
    Nonsymmetric(vp);
    Stream none = Good(vp);
    none.draws[0].base.reset();
    CHECK(NeitherPath(none, vp));
    Stream name = Good(vp);
    name.draws[0].base = MakeImage("BAD\\NAME");
    CHECK(NeitherPath(name, vp));
    Stream bytes = Good(vp);
    auto shortBytes = std::make_shared<Image>(*bytes.draws[0].base);
    shortBytes->bytes.pop_back();
    bytes.draws[0].base = shortBytes;
    CHECK(NeitherPath(bytes, vp));
    Stream zeroHash = Good(vp);
    auto unhashed = std::make_shared<Image>(*zeroHash.draws[1].base);
    unhashed->hash = 0u;
    zeroHash.draws[1].base = unhashed;
    CHECK(NeitherPath(zeroHash, vp));
    Stream format = Good(vp);
    auto invalid = std::make_shared<Image>(*format.draws[1].base);
    invalid->format = level_texture::Format::Invalid;
    format.draws[1].base = invalid;
    CHECK(NeitherPath(format, vp));
}

} // namespace

TEST(LevelEmissive, SkinnedLayoutsAndLightRed) {
    Mode m{};
    for (std::uint32_t n = 0; n <= 4u; ++n) {
        const std::string flat = "deffer_model_flat_" + std::to_string(n);
        const std::string direct = "shadow_direct_model_" + std::to_string(n);
        CHECK(classify(flat, "accum_emissivel", n, m));
        CHECK(classify(direct, "models_light_red", n, m));
        CHECK(m == Mode::Red);
        // Negatives: each pixel shader keeps its own vertex shader.
        CHECK(!classify(flat, "models_light_red", n, m));
        CHECK(!classify(direct, "accum_emissivel", n, m));
        CHECK(!classify(direct, "models_detector_3", n, m));
    }
    CHECK(!classify("deffer_model_flat_5", "accum_lamp", 5u, m));
    CHECK(!classify("deffer_model_flat_2", "accum_lamp", 3u, m));
}

// HUD emissive parts (mapHUDEmissive) are checked against the HUD matrices.
TEST(LevelEmissive, HudDrawsUseTheHudViewProjection) {
    float vp[16];
    Nonsymmetric(vp);
    float hudVp[16];
    for (std::uint32_t i = 0; i < 16u; ++i)
        hudVp[i] = vp[i] * 2.f;
    Stream s = MakeStream({MakeRigidDraw(MakeRigidMesh(), hudVp, 0, Mode::Lamp, MakeImage())});
    s.draws[0].hud = true;
    for (std::uint32_t i = 0; i < 16u; ++i)
        s.hudViewProjection[i] = hudVp[i];
    CHECK(BothPaths(s, vp));
    s.draws[0].hud = false;
    CHECK(NeitherPath(s, vp));
}

// Detector3 (elite detector screen) by Claude Sonnet 5.6 (Anthropic, T3 Code).
TEST(LevelEmissive, DetectorClassifyAndValidate) {
    Mode m = Mode::Lamp;
    CHECK(classify("deffer_model_flat_0", "models_detector_3", 0, m));
    CHECK(m == Mode::Detector3);
    CHECK(!classify("shadow_direct_model_0", "models_detector_3", 0, m));
    CHECK(!classify("deffer_model_flat_0", "models_detector_3_base", 0, m));

    float vp[16];
    Identity(vp);
    std::vector<Draw> draws;
    draws.push_back(MakeRigidDraw(MakeRigidMesh(), vp, 0, Mode::Detector3, MakeImage("wpn\\screen")));
    draws.back().numbers = MakeImage("ogse\\effects\\detector_upgrade");
    Stream s = MakeStream(std::move(draws));
    s.detector.artefacts[0][0] = 1.f;
    CHECK(BothPaths(s, vp));

    Stream missing = s;
    missing.draws[0].numbers.reset();
    CHECK(NeitherPath(missing, vp));

    Stream bad = s;
    bad.detector.anomalies[23][1] = kNaN;
    CHECK(NeitherPath(bad, vp));
    bad = s;
    bad.detector.time = kInf;
    CHECK(NeitherPath(bad, vp));

    // A second image on any other mode is refused.
    Stream extra = s;
    extra.draws[0].mode = Mode::Emissive;
    CHECK(NeitherPath(extra, vp));
}
