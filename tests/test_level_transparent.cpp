#include "mini_test.h"

#include "../ogsr_engine/Include/level_transparent.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

// CPU-only tests for the portable transparent stream contracts in
// level_transparent.h: exact VS/PS classify() over the ten pairings with
// suffix-equals-influences and unchanged output on every miss,
// validateNormals() over counts, finiteness and the FNV rehash split,
// validate() over inactive and active streams, the 4096 per-list bound,
// global ordinal gaps and ordering, sorted versus distort placement, the
// model-mirror rules (ordinal/lod, ST/PM, influence sets, WVP, base, normals,
// cube, hemi/sun, unused words), the catalog-rederived lightmap draws with
// the dual-UV layout, and the fast versus rehash split on forged payloads.
// No D3D/device/game state.
// Tests by Muse Spark (Meta, T3 Code).

namespace {

using level_transparent::Draw;
using level_transparent::Family;
using level_transparent::Normals;
using level_transparent::Stream;
using level_transparent::classify;
using level_transparent::validate;
using level_transparent::validateNormals;
using level_shadow_model::Mesh;
using level_skin::Bone;
using Image = level_model_surface::Image;
using Cube = level_reflection::Cube;
using Catalog = level_catalog::Catalog;
using TextureCatalog = level_texture::Catalog;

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

void Nonsymmetric(float (&m)[16]) {
    Identity(m);
    m[0] = 2.f;
    m[5] = 3.f;
    m[10] = -0.5f;
    m[12] = 1.f;
    m[13] = -2.f;
    m[14] = 0.5f;
}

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

std::shared_ptr<Mesh> MakeSkinnedMesh(std::uint32_t influences, const float (&w)[4], const std::uint16_t (&j)[4]) {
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

std::shared_ptr<const Cube> MakeCube(const char* name = "cube\\test") {
    auto cube = std::make_shared<Cube>();
    cube->name = name;
    cube->edge = 4;
    cube->levels = 1;
    cube->format = level_texture::Format::RGBA8;
    cube->bytes.assign(384, 0xCD);
    cube->hash = level_model_surface::hashBytes(cube->bytes.data(), cube->bytes.size());
    return cube;
}

std::shared_ptr<const Normals> MakeNormals(std::size_t count) {
    auto n = std::make_shared<Normals>();
    n->rows.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        n->rows[i].xyz[0] = static_cast<float>(i) + 0.25f;
        n->rows[i].xyz[1] = -static_cast<float>(i) - 0.5f;
        n->rows[i].xyz[2] = 1.f;
    }
    n->hash = level_model_surface::hashBytes(n->rows.data(), count * sizeof(level_transparent::Normal));
    return n;
}

// Rigid PM-style model core over the whole mesh, identity world, so the exact
// WVP is a copy of the view-projection.
void FillRigidModel(Draw& d, const std::shared_ptr<Mesh>& mesh, const float (&vp)[16]) {
    auto& g = d.model;
    g.ordinal = d.ordinal;
    g.type = 4;
    g.object = 7;
    g.child = 9;
    g.model = 0x12345678ABCDEF01ULL;
    g.lod = d.lod;
    g.first = 0;
    g.count = 6;
    g.vertices = 4;
    Identity(g.objectWorld);
    Identity(g.world);
    for (std::uint32_t i = 0; i < 16u; ++i)
        g.wvp[i] = vp[i];
    g.mesh = mesh;
    g.alphaRef = 0.f;
}

// One planes (family 1) rigid draw: the minimal valid model draw.
Draw MakePlanes(const std::shared_ptr<Mesh>& mesh, const float (&vp)[16], std::uint32_t ordinal, float distance2) {
    Draw d{};
    d.ordinal = ordinal;
    d.family = Family::Planes;
    d.distance2 = distance2;
    d.lod = 0.5f;
    FillRigidModel(d, mesh, vp);
    d.base = MakeImage();
    d.normals = MakeNormals(mesh->vb.size());
    return d;
}

level_geometry::VertexLayout LightLayout(std::uint32_t verts) {
    level_geometry::VertexLayout l{};
    l.stride = 32;
    l.vertexCount = verts;
    l.elementCount = 6;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    l.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    l.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    l.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    l.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};
    l.elements[5] = {0, level_geometry::Short2, level_geometry::TexCoord, 1, 0, 28};
    return l;
}

level_geometry::VertexLayout SingleUvLayout(std::uint32_t verts) {
    level_geometry::VertexLayout l = LightLayout(verts);
    l.elementCount = 5; // wallmark-legal single UV0, but not a lightmap layout
    return l;
}

level_geometry::GeometryRef MakeRef(std::uint32_t vb, std::uint32_t ib) {
    level_geometry::GeometryRef r{};
    r.valid = true;
    r.vbId = vb;
    r.ibId = ib;
    r.vBase = 0;
    r.vCount = 8;
    r.iBase = 0;
    r.iCount = 12;
    r.lodCount = 0;
    return r;
}

// Catalog with two full-range visuals: 0 uses the dual-UV lightmap layout,
// 1 the single-UV wallmark layout (select passes, transparent rejects).
bool MakeCatalog(Catalog& cat) {
    const std::vector<unsigned char> vb(8 * 32, 0);
    const std::vector<unsigned char> ib(12 * 2, 0);
    const std::uint64_t vbHash = level_catalog::Fnv1a64::hashBytes(vb.data(), static_cast<std::uint32_t>(vb.size()));
    const std::uint64_t ibHash = level_catalog::Fnv1a64::hashBytes(ib.data(), static_cast<std::uint32_t>(ib.size()));
    if (!cat.begin(true) || !cat.beginShaders(2) || !cat.addShader(0, "reserved") ||
        !cat.addShader(1, "lmap_base") || !cat.beginVertexBuffers(false, 2) ||
        !cat.addVertexBuffer(false, 0, LightLayout(8), vb.data(), static_cast<std::uint32_t>(vb.size()), true,
                             vbHash) ||
        !cat.addVertexBuffer(false, 1, SingleUvLayout(8), vb.data(), static_cast<std::uint32_t>(vb.size()), true,
                             vbHash) ||
        !cat.beginVertexBuffers(true, 0) || !cat.beginIndexBuffers(false, 1) ||
        !cat.addIndexBuffer(false, 0, 12, ib.data(), static_cast<std::uint32_t>(ib.size()), true, ibHash) ||
        !cat.beginIndexBuffers(true, 0) || !cat.beginGlobalSWIs(0))
        return false;
    level_catalog::VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
    v.shaderId = 1;
    v.normal.ref = MakeRef(0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 1;
    v.normal.ref = MakeRef(1, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    return cat.finalize();
}

void MakeTextures(TextureCatalog& tex) {
    tex.names = {"lmap_base", "lmap_hemi", "lmap_light"};
    tex.materials.assign(2, level_texture::Material{});
    tex.materials[1].family = "lightmap";
    tex.materials[1].textures = {0};
    tex.ready = true;
}

// One lightmap draw rederived from the catalogs: visual/image/distance2/lod
// select the stored level draw, hemi/light name texture slots.
bool MakeLightmap(const Catalog& cat, const TextureCatalog& tex, std::uint32_t ordinal, std::uint32_t visual,
                  float distance2, float lod, Draw& out) {
    Draw d{};
    d.ordinal = ordinal;
    d.family = Family::Lightmap;
    d.distance2 = distance2;
    d.lod = lod;
    d.hemiImage = 1;
    d.lightImage = 2;
    if (!level_wallmark::select(cat, tex, ordinal, visual, 0, distance2, lod, d.level))
        return false;
    out = d;
    return true;
}

bool BothPaths(const Stream& s, const float (&vp)[16], const Catalog& cat, const TextureCatalog& tex) {
    return validate(s, vp, cat, tex, true) && validate(s, vp, cat, tex, false);
}

bool NeitherPath(const Stream& s, const float (&vp)[16], const Catalog& cat, const TextureCatalog& tex) {
    return !validate(s, vp, cat, tex, true) && !validate(s, vp, cat, tex, false);
}

// Skinned ST model core over the whole mesh with one identity bone.
void FillSkinnedModel(Draw& d, const std::shared_ptr<Mesh>& mesh, const float (&vp)[16]) {
    auto& g = d.model;
    g.ordinal = d.ordinal;
    g.type = 5;
    g.object = 3;
    g.child = 5;
    g.model = 0x0FEDCBA987654321ULL;
    g.lod = d.lod;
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
}

// One environment (family 2) rigid draw with cube and finite hemi/sun.
Draw MakeEnvironment(const std::shared_ptr<Mesh>& mesh, const float (&vp)[16], std::uint32_t ordinal,
                     float distance2) {
    Draw d = MakePlanes(mesh, vp, ordinal, distance2);
    d.family = Family::Environment;
    d.cube = MakeCube();
    d.hemi = 0.5f;
    d.sun = 0.75f;
    return d;
}

// One glass (family 6) distort draw: distance2 is exactly 0.
Draw MakeGlass(const std::shared_ptr<Mesh>& mesh, const float (&vp)[16], std::uint32_t ordinal) {
    Draw d = MakePlanes(mesh, vp, ordinal, 0.f);
    d.family = Family::Glass;
    return d;
}

TEST(LevelTransparent, PreviewScreenPassPreservesStrictClassification) {
    Family f = Family::Glass;
    CHECK(!classify("stub_notransform_t", "stub_default", 0, f));
    CHECK(f == Family::Glass);
}

TEST(LevelTransparent, ClassifyAllEleven) {
    Family f = Family::Scope;
    CHECK(classify("model_def_lplanes_0", "base_lplanes", 0, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 1u);
    CHECK(classify("model_def_lplanes_1", "base_lplanes", 1, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 1u);
    CHECK(classify("model_env_lq_0", "model_env_lq", 0, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 2u);
    CHECK(classify("model_env_lq_1", "model_env_lq", 1, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 2u);
    CHECK(classify("model_def_lq_0", "model_def_lq", 0, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 3u);
    CHECK(classify("model_def_lplanes_1", "models_collimsight", 1, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 4u);
    f = Family::Scope;
    CHECK(classify("model_def_lplanes_0", "models_collimsight", 0, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 4u);
    CHECK(classify("lmapE", "lmapE", 0, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 5u);
    CHECK(classify("model_distort4glass_0", "particle_distort", 0, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 6u);
    CHECK(classify("model_distort4glass_1", "particle_distort", 1, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 6u);
    CHECK(classify("3dss_reticle_0", "3dss_reticle", 0, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 7u);
}

TEST(LevelTransparent, ClassifyMissesLeaveOutUntouched) {
    const char* badVs[] = {"model_def_lplanes", "model_def_lplanes_00", "MODEL_DEF_LPLANES_0",
                           "model_def_lplanes_0 ", "lmap", "lmapE ", ""};
    for (const char* vs : badVs) {
        Family f = Family::Planes;
        CHECK(!classify(vs, "base_lplanes", 0, f));
        CHECK_EQ(static_cast<std::uint32_t>(f), 1u);
    }
    const char* badPs[] = {"base_lplane", "BASE_LPLANES", "base_lplanes ", "particle_distor", ""};
    for (const char* ps : badPs) {
        Family f = Family::Glass;
        CHECK(!classify("model_distort4glass_0", ps, 0, f));
        CHECK_EQ(static_cast<std::uint32_t>(f), 6u);
    }
    // Suffix must equal influences: each VS pairs only with its own count.
    Family f = Family::Environment;
    CHECK(!classify("model_env_lq_0", "model_env_lq", 1, f));
    CHECK(!classify("model_env_lq_1", "model_env_lq", 0, f));
    CHECK(!classify("model_def_lplanes_1", "models_collimsight", 0, f));
    CHECK(!classify("model_def_lplanes_0", "models_collimsight", 1, f));
    CHECK(!classify("model_def_lplanes_1", "base_lplanes", 0, f));
    CHECK(!classify("model_def_lplanes_1", "base_lplanes", 2, f));
    CHECK(!classify("model_def_lplanes_0", "base_lplanes", 1, f));
    CHECK(!classify("model_distort4glass_1", "particle_distort", 0, f));
    CHECK(!classify("3dss_reticle_0", "3dss_reticle", 1, f));
    CHECK(!classify("lmapE", "lmapE", 1, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 2u);
    // Cross-family VS/PS swaps never match.
    CHECK(!classify("model_env_lq_0", "base_lplanes", 0, f));
    CHECK(!classify("model_def_lplanes_0", "model_env_lq", 0, f));
    CHECK(!classify("lmapE", "model_env_lq", 0, f));
    CHECK_EQ(static_cast<std::uint32_t>(f), 2u);
}

TEST(LevelTransparent, NormalsGoodAndBadCounts) {
    Normals n{};
    CHECK(!validateNormals(n, 0, true));
    CHECK(!validateNormals(n, 0, false));
    CHECK(!validateNormals(n, 1, true));
    auto good = MakeNormals(4);
    CHECK(validateNormals(*good, 4, true));
    CHECK(validateNormals(*good, 4, false));
    // Wrong expected count and zero hash both fail on either path.
    CHECK(!validateNormals(*good, 3, true));
    CHECK(!validateNormals(*good, 3, false));
    auto zeroHash = std::make_shared<Normals>(*good);
    zeroHash->hash = 0;
    CHECK(!validateNormals(*zeroHash, 4, true));
    CHECK(!validateNormals(*zeroHash, 4, false));
    // Oversized counts fail without hashing.
    CHECK(!validateNormals(*good, level_model_surface::maxVertices + 1u, true));
    CHECK(!validateNormals(*good, level_model_surface::maxVertices + 1u, false));
}

TEST(LevelTransparent, NormalsFastVsRehash) {
    // Nonfinite xyz passes the fast path but fails the rehash.
    auto bad = std::make_shared<Normals>(*MakeNormals(2));
    bad->rows[1].xyz[2] = kNaN;
    CHECK(validateNormals(*bad, 2, false));
    CHECK(!validateNormals(*bad, 2, true));
    // Forged bytes with a stale hash pass fast and fail the rehash.
    auto forged = std::make_shared<Normals>(*MakeNormals(2));
    forged->rows[0].xyz[0] += 1.f;
    CHECK(validateNormals(*forged, 2, false));
    CHECK(!validateNormals(*forged, 2, true));
}

TEST(LevelTransparent, ValidateInactive) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    Stream s;
    CHECK(BothPaths(s, vp, cat, tex));
    CHECK(validate(s, nullptr, cat, tex, true));
    CHECK(validate(s, nullptr, cat, tex, false));
    Stream gen = s;
    gen.generation = 1u;
    CHECK(NeitherPath(gen, vp, cat, tex));
    Stream affects = s;
    affects.affects = 0.5f;
    CHECK(NeitherPath(affects, vp, cat, tex));
    Stream draws = s;
    draws.sorted.push_back(MakePlanes(MakeRigidMesh(), vp, 0, 1.f));
    CHECK(NeitherPath(draws, vp, cat, tex));
    draws.sorted.clear();
    draws.distort.push_back(MakeGlass(MakeRigidMesh(), vp, 0));
    CHECK(NeitherPath(draws, vp, cat, tex));
}

TEST(LevelTransparent, ValidateActiveEmptyAndTransform) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    Stream s;
    s.active = true;
    s.generation = 1u;
    s.affects = 0.5f;
    CHECK(BothPaths(s, vp, cat, tex));
    Stream gen = s;
    gen.generation = 0u;
    CHECK(NeitherPath(gen, vp, cat, tex));
    Stream inf = s;
    inf.affects = kInf;
    CHECK(NeitherPath(inf, vp, cat, tex));
    inf.affects = kNaN;
    CHECK(NeitherPath(inf, vp, cat, tex));
    CHECK(!validate(s, nullptr, cat, tex, true));
    CHECK(!validate(s, nullptr, cat, tex, false));
    for (std::uint32_t e = 0; e < 16u; ++e) {
        float bad[16];
        for (std::uint32_t i = 0; i < 16u; ++i)
            bad[i] = vp[i];
        bad[e] = kNaN;
        CHECK(NeitherPath(s, bad, cat, tex));
    }
}

TEST(LevelTransparent, ValidateGoodStream) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);
    auto rigid = MakeRigidMesh();
    auto skin1 = MakeSkinnedMesh(1, kSingleWeight, kZeroJoints);
    Draw planes = MakePlanes(rigid, vp, 0, 9.f);
    Draw env = MakeEnvironment(rigid, vp, 1, 9.f); // ties allowed
    Draw diffuse = MakePlanes(rigid, vp, 3, 4.f);
    diffuse.family = Family::Diffuse;
    diffuse.hemi = 0.25f;
    diffuse.sun = 0.5f;
    Draw collimator = MakePlanes(rigid, vp, 4, 2.f);
    collimator.family = Family::Collimator;
    FillSkinnedModel(collimator, skin1, vp);
    collimator.normals = MakeNormals(skin1->vb.size());
    Draw lightmap{};
    CHECK(MakeLightmap(cat, tex, 7, 0, 1.f, 0.5f, lightmap));
    Draw glass = MakeGlass(rigid, vp, 2); // gaps in global positions are legal
    Stream s;
    s.active = true;
    s.generation = 7u;
    s.affects = 0.5f;
    s.sorted = {planes, env, diffuse, collimator, lightmap};
    s.distort = {glass};
    CHECK(BothPaths(s, vp, cat, tex));
    // Sharing one mesh, base, cube and normal table across draws is legal.
    auto img = MakeImage();
    auto cube = MakeCube();
    auto normals = MakeNormals(rigid->vb.size());
    Stream shared;
    shared.active = true;
    shared.generation = 1u;
    shared.affects = 1.f;
    for (std::uint32_t i = 0; i < 3u; ++i) {
        Draw d = MakePlanes(rigid, vp, i * 2u, 9.f - static_cast<float>(i));
        d.base = img;
        d.normals = normals;
        if (i == 1u) {
            d.family = Family::Environment;
            d.cube = cube;
            d.hemi = 1.f;
            d.sun = 2.f;
        }
        shared.sorted.push_back(std::move(d));
    }
    CHECK(BothPaths(shared, vp, cat, tex));
}

TEST(LevelTransparent, ValidateHudDraws) {
    float vp[16];
    Nonsymmetric(vp);
    float hud[16];
    for (std::uint32_t i = 0; i < 16u; ++i)
        hud[i] = vp[i] * 2.f;
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);
    auto rigid = MakeRigidMesh();
    Draw world = MakePlanes(rigid, vp, 0, 1.f);
    Draw item = MakePlanes(rigid, hud, 1, 9.f); // the HUD order starts again
    item.state = level_transparent::kHudState | 1u;
    Stream s;
    s.active = true;
    s.generation = 1u;
    s.sorted = {world, item};
    CHECK(validate(s, vp, cat, tex, true, hud));
    CHECK(validate(s, vp, cat, tex, false, hud));
    CHECK(!validate(s, vp, cat, tex, false)); // HUD draws need their transform
    CHECK(!validate(s, vp, cat, tex, false, vp));
    Stream late = s; // a world draw after a HUD draw
    late.sorted.push_back(MakePlanes(rigid, vp, 2, 0.5f));
    CHECK(!validate(late, vp, cat, tex, false, hud));
    Stream distort = s;
    distort.distort = {MakeGlass(rigid, vp, 2)};
    CHECK(validate(distort, vp, cat, tex, false, hud));
    distort.distort[0].state = level_transparent::kHudState;
    CHECK(!validate(distort, vp, cat, tex, false, hud));
}

TEST(LevelTransparent, ValidateBounds) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    auto rigid = MakeRigidMesh();
    Stream s;
    s.active = true;
    s.generation = 1u;
    s.affects = 0.5f;
    for (std::uint32_t i = 0; i < level_transparent::kMaxDraws; ++i)
        s.sorted.push_back(MakePlanes(rigid, vp, i, 0.f));
    CHECK_EQ(s.sorted.size(), static_cast<std::size_t>(4096));
    CHECK(BothPaths(s, vp, cat, tex));
    s.sorted.push_back(MakePlanes(rigid, vp, level_transparent::kMaxDraws, 0.f));
    CHECK(NeitherPath(s, vp, cat, tex));
    Stream d;
    d.active = true;
    d.generation = 1u;
    d.affects = 0.5f;
    for (std::uint32_t i = 0; i < level_transparent::kMaxDraws; ++i)
        d.distort.push_back(MakeGlass(rigid, vp, i));
    CHECK(BothPaths(d, vp, cat, tex));
    d.distort.push_back(MakeGlass(rigid, vp, level_transparent::kMaxDraws));
    CHECK(NeitherPath(d, vp, cat, tex));
}

TEST(LevelTransparent, ValidateOrdinals) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    auto rigid = MakeRigidMesh();
    Stream gap;
    gap.active = true;
    gap.generation = 1u;
    gap.affects = 0.5f;
    gap.sorted = {MakePlanes(rigid, vp, 0, 3.f), MakePlanes(rigid, vp, 2, 2.f), MakePlanes(rigid, vp, 5, 1.f)};
    CHECK(BothPaths(gap, vp, cat, tex));
    Stream dup = gap;
    dup.sorted[2].ordinal = 2;
    dup.sorted[2].model.ordinal = 2;
    CHECK(NeitherPath(dup, vp, cat, tex));
    Stream falling = gap;
    falling.sorted[1].ordinal = 5;
    falling.sorted[1].model.ordinal = 5;
    falling.sorted[2].ordinal = 2;
    falling.sorted[2].model.ordinal = 2;
    CHECK(NeitherPath(falling, vp, cat, tex));
    Stream atCap = gap;
    atCap.sorted[2].ordinal = level_transparent::kMaxDraws;
    atCap.sorted[2].model.ordinal = level_transparent::kMaxDraws;
    CHECK(NeitherPath(atCap, vp, cat, tex));
    // The model ordinal must equal the outer global position.
    Stream modelGap = gap;
    modelGap.sorted[1].model.ordinal = 9;
    CHECK(NeitherPath(modelGap, vp, cat, tex));
}

TEST(LevelTransparent, ValidateDistances) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    auto rigid = MakeRigidMesh();
    Stream rising;
    rising.active = true;
    rising.generation = 1u;
    rising.affects = 0.5f;
    rising.sorted = {MakePlanes(rigid, vp, 0, 1.f), MakePlanes(rigid, vp, 1, 2.f)};
    CHECK(NeitherPath(rising, vp, cat, tex));
    Stream negative = rising;
    negative.sorted[0].distance2 = -1.f;
    negative.sorted[1].distance2 = -1.f;
    CHECK(NeitherPath(negative, vp, cat, tex));
    Stream nan = rising;
    nan.sorted[0].distance2 = kNaN;
    nan.sorted[1].distance2 = kNaN;
    CHECK(NeitherPath(nan, vp, cat, tex));
    Stream glass = rising;
    glass.sorted.clear();
    glass.distort = {MakeGlass(rigid, vp, 0)};
    CHECK(BothPaths(glass, vp, cat, tex));
    glass.distort[0].distance2 = 1.f;
    CHECK(NeitherPath(glass, vp, cat, tex));
    glass.distort[0].distance2 = kNaN;
    CHECK(NeitherPath(glass, vp, cat, tex));
}

TEST(LevelTransparent, ValidatePlacement) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);
    auto rigid = MakeRigidMesh();
    Stream glassSorted;
    glassSorted.active = true;
    glassSorted.generation = 1u;
    glassSorted.affects = 0.5f;
    glassSorted.sorted = {MakeGlass(rigid, vp, 0)};
    CHECK(NeitherPath(glassSorted, vp, cat, tex));
    Stream planesDistort = glassSorted;
    planesDistort.sorted.clear();
    planesDistort.distort = {MakePlanes(rigid, vp, 0, 0.f)};
    CHECK(NeitherPath(planesDistort, vp, cat, tex));
    // Scope classifies for N8 recognition but no list accepts it yet.
    Family scope = Family::Planes;
    CHECK(classify("3dss_reticle_0", "3dss_reticle", 0, scope));
    Stream scopeSorted = glassSorted;
    scopeSorted.sorted = {MakePlanes(rigid, vp, 0, 1.f)};
    scopeSorted.sorted[0].family = Family::Scope;
    CHECK(NeitherPath(scopeSorted, vp, cat, tex));
    Stream scopeDistort = glassSorted;
    scopeDistort.distort = {MakeGlass(rigid, vp, 0)};
    scopeDistort.distort[0].family = Family::Scope;
    CHECK(NeitherPath(scopeDistort, vp, cat, tex));
    for (std::uint32_t raw : {0u, 8u}) {
        Stream unknown = glassSorted;
        unknown.sorted = {MakePlanes(rigid, vp, 0, 1.f)};
        unknown.sorted[0].family = static_cast<Family>(raw);
        CHECK(NeitherPath(unknown, vp, cat, tex));
    }
}

Stream SingleDraw(Draw d) {
    Stream s;
    s.active = true;
    s.generation = 1u;
    s.affects = 0.5f;
    s.sorted.push_back(std::move(d));
    return s;
}

TEST(LevelTransparent, ValidateLod) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    auto rigid = MakeRigidMesh();
    for (float lod : {kNaN, kInf, -0.5f, 1.5f}) {
        Draw d = MakePlanes(rigid, vp, 0, 1.f);
        d.lod = lod;
        d.model.lod = lod;
        CHECK(NeitherPath(SingleDraw(d), vp, cat, tex));
    }
    // Outer and model lod must match; the model lod keeps the [0.09, 1] rule.
    Draw mismatch = MakePlanes(rigid, vp, 0, 1.f);
    mismatch.model.lod = 0.6f;
    CHECK(NeitherPath(SingleDraw(mismatch), vp, cat, tex));
    Draw low = MakePlanes(rigid, vp, 0, 1.f);
    low.lod = 0.05f;
    low.model.lod = 0.05f;
    CHECK(NeitherPath(SingleDraw(low), vp, cat, tex));
}

TEST(LevelTransparent, ValidateModelMirror) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    auto rigid = MakeRigidMesh();
    auto skin1 = MakeSkinnedMesh(1, kSingleWeight, kZeroJoints);
    // No cutout alpha image and an exactly zero threshold.
    Draw cutout = MakePlanes(rigid, vp, 0, 1.f);
    cutout.model.alpha = MakeImage("level\\cutout");
    CHECK(NeitherPath(SingleDraw(cutout), vp, cat, tex));
    Draw ref = MakePlanes(rigid, vp, 0, 1.f);
    ref.model.alphaRef = 0.5f;
    CHECK(NeitherPath(SingleDraw(ref), vp, cat, tex));
    // The mesh must be present with a family-allowed influence count.
    Draw missing = MakePlanes(rigid, vp, 0, 1.f);
    missing.model.mesh.reset();
    missing.normals.reset();
    CHECK(NeitherPath(SingleDraw(missing), vp, cat, tex));
    // One-weight planes is valid with its real one-bone palette.
    Draw planesOne = MakePlanes(skin1, vp, 0, 1.f);
    FillSkinnedModel(planesOne, skin1, vp);
    planesOne.normals = MakeNormals(skin1->vb.size());
    CHECK(BothPaths(SingleDraw(planesOne), vp, cat, tex));
    const float q1 = Quant(0.4f);
    const float wPlanes2[4] = {1.f - q1, q1, 0.f, 0.f};
    auto skinPlanes2 = MakeSkinnedMesh(2, wPlanes2, kZeroJoints);
    Draw planesTwo = MakePlanes(skinPlanes2, vp, 0, 1.f);
    FillSkinnedModel(planesTwo, skinPlanes2, vp);
    planesTwo.normals = MakeNormals(skinPlanes2->vb.size());
    CHECK(NeitherPath(SingleDraw(planesTwo), vp, cat, tex)); // planes allows 0..1 only
    Draw diffuseOne = MakePlanes(skin1, vp, 0, 1.f);
    diffuseOne.family = Family::Diffuse;
    diffuseOne.hemi = 0.25f;
    diffuseOne.sun = 0.5f;
    FillSkinnedModel(diffuseOne, skin1, vp);
    diffuseOne.normals = MakeNormals(skin1->vb.size());
    CHECK(NeitherPath(SingleDraw(diffuseOne), vp, cat, tex)); // diffuse stays rigid
    Draw collimatorRigid = MakePlanes(rigid, vp, 0, 1.f);
    collimatorRigid.family = Family::Collimator;
    CHECK(BothPaths(SingleDraw(collimatorRigid), vp, cat, tex)); // model_def_lplanes_0
    const float q = Quant(0.4f);
    const float w2[4] = {1.f - q, q, 0.f, 0.f};
    auto skin2 = MakeSkinnedMesh(2, w2, kZeroJoints);
    Draw envTwo = MakeEnvironment(rigid, vp, 0, 1.f);
    FillSkinnedModel(envTwo, skin2, vp);
    envTwo.normals = MakeNormals(skin2->vb.size());
    CHECK(level_shadow_model::validateDraw(envTwo.model, vp, true));
    CHECK(NeitherPath(SingleDraw(envTwo), vp, cat, tex)); // header allows 0..1
    // ST covers the whole mesh; PM accepts a real partial window.
    Draw partial = MakePlanes(rigid, vp, 0, 1.f);
    partial.model.type = 5;
    partial.model.count = 3;
    CHECK(level_shadow_model::validateDraw(partial.model, vp, true));
    CHECK(NeitherPath(SingleDraw(partial), vp, cat, tex));
    Draw pm = MakePlanes(rigid, vp, 0, 1.f);
    pm.model.first = 3;
    pm.model.count = 3;
    CHECK(BothPaths(SingleDraw(pm), vp, cat, tex));
    Draw type3 = MakePlanes(rigid, vp, 0, 1.f);
    type3.model.type = 3;
    CHECK(NeitherPath(SingleDraw(type3), vp, cat, tex));
    Draw wvp = MakePlanes(rigid, vp, 0, 1.f);
    wvp.model.wvp[5] += 0.5f;
    CHECK(NeitherPath(SingleDraw(wvp), vp, cat, tex));
    Draw rigidPalette = MakePlanes(rigid, vp, 0, 1.f);
    Bone b{};
    rigidPalette.model.palette.push_back(b);
    CHECK(NeitherPath(SingleDraw(rigidPalette), vp, cat, tex));
    Draw noBones = MakePlanes(skin1, vp, 0, 1.f);
    FillSkinnedModel(noBones, skin1, vp);
    noBones.normals = MakeNormals(skin1->vb.size());
    noBones.model.palette.clear();
    CHECK(NeitherPath(SingleDraw(noBones), vp, cat, tex)); // 1W planes needs palette
}

TEST(LevelTransparent, ValidateBaseFastVsRehash) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    auto rigid = MakeRigidMesh();
    Draw missing = MakePlanes(rigid, vp, 0, 1.f);
    missing.base.reset();
    CHECK(NeitherPath(SingleDraw(missing), vp, cat, tex));
    // Forged base bytes pass the fast path and fail the rehash.
    Draw forged = MakePlanes(rigid, vp, 0, 1.f);
    auto img = std::make_shared<Image>(*forged.base);
    img->bytes[0] ^= 0xFFu;
    forged.base = img;
    Stream s = SingleDraw(forged);
    CHECK(validate(s, vp, cat, tex, false));
    CHECK(!validate(s, vp, cat, tex, true));
    // A missing normal table fails both; forged normals split the paths.
    Draw noNormals = MakePlanes(rigid, vp, 0, 1.f);
    noNormals.normals.reset();
    CHECK(NeitherPath(SingleDraw(noNormals), vp, cat, tex));
    Draw badNormals = MakePlanes(rigid, vp, 0, 1.f);
    auto n = std::make_shared<Normals>(*badNormals.normals);
    n->rows[0].xyz[1] += 2.f;
    badNormals.normals = n;
    Stream ns = SingleDraw(badNormals);
    CHECK(validate(ns, vp, cat, tex, false));
    CHECK(!validate(ns, vp, cat, tex, true));
}

TEST(LevelTransparent, ValidateCube) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    auto rigid = MakeRigidMesh();
    // Cube required exactly on Environment.
    Draw noCube = MakeEnvironment(rigid, vp, 0, 1.f);
    noCube.cube.reset();
    CHECK(NeitherPath(SingleDraw(noCube), vp, cat, tex));
    Draw strayCube = MakePlanes(rigid, vp, 0, 1.f);
    strayCube.cube = MakeCube();
    CHECK(NeitherPath(SingleDraw(strayCube), vp, cat, tex));
    Draw strayGlass = MakeGlass(rigid, vp, 0);
    strayGlass.cube = MakeCube();
    Stream gs;
    gs.active = true;
    gs.generation = 1u;
    gs.affects = 0.5f;
    gs.distort.push_back(strayGlass);
    CHECK(NeitherPath(gs, vp, cat, tex));
    // Forged cube bytes split fast and rehash; a broken cube fails both.
    Draw forged = MakeEnvironment(rigid, vp, 0, 1.f);
    auto cube = std::make_shared<Cube>(*forged.cube);
    cube->bytes[7] ^= 0xFFu;
    forged.cube = cube;
    Stream s = SingleDraw(forged);
    CHECK(validate(s, vp, cat, tex, false));
    CHECK(!validate(s, vp, cat, tex, true));
    Draw broken = MakeEnvironment(rigid, vp, 0, 1.f);
    auto bad = std::make_shared<Cube>(*broken.cube);
    bad->edge = 0;
    broken.cube = bad;
    CHECK(NeitherPath(SingleDraw(broken), vp, cat, tex));
}

TEST(LevelTransparent, ValidateHemiSun) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    auto rigid = MakeRigidMesh();
    Draw envBad = MakeEnvironment(rigid, vp, 0, 1.f);
    envBad.hemi = kNaN;
    CHECK(NeitherPath(SingleDraw(envBad), vp, cat, tex));
    Draw diffuseBad = MakePlanes(rigid, vp, 0, 1.f);
    diffuseBad.family = Family::Diffuse;
    diffuseBad.sun = kInf;
    CHECK(NeitherPath(SingleDraw(diffuseBad), vp, cat, tex));
    // Every other family needs exact zeros.
    Draw planesBad = MakePlanes(rigid, vp, 0, 1.f);
    planesBad.hemi = 0.5f;
    CHECK(NeitherPath(SingleDraw(planesBad), vp, cat, tex));
    Draw glassBad = MakeGlass(rigid, vp, 0);
    glassBad.sun = 1e-7f;
    Stream gs;
    gs.active = true;
    gs.generation = 1u;
    gs.affects = 0.5f;
    gs.distort.push_back(glassBad);
    CHECK(NeitherPath(gs, vp, cat, tex));
}

TEST(LevelTransparent, ValidateUnusedWords) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    TextureCatalog tex;
    auto rigid = MakeRigidMesh();
    Draw dirty = MakePlanes(rigid, vp, 0, 1.f);
    dirty.level.ordinal = 3;
    CHECK(NeitherPath(SingleDraw(dirty), vp, cat, tex));
    Draw imageSet = MakePlanes(rigid, vp, 0, 1.f);
    imageSet.hemiImage = 0;
    CHECK(NeitherPath(SingleDraw(imageSet), vp, cat, tex));
    Draw lightSet = MakePlanes(rigid, vp, 0, 1.f);
    lightSet.lightImage = 1;
    CHECK(NeitherPath(SingleDraw(lightSet), vp, cat, tex));
}

TEST(LevelTransparent, ValidateLightmap) {
    float vp[16];
    Nonsymmetric(vp);
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);
    Draw good{};
    CHECK(MakeLightmap(cat, tex, 4, 0, 2.f, 0.5f, good));
    CHECK(BothPaths(SingleDraw(good), vp, cat, tex));
    // The stored draw must rederive exactly: tampered fields fail.
    Draw tampered = good;
    tampered.level.image = 1;
    CHECK(NeitherPath(SingleDraw(tampered), vp, cat, tex));
    // Full-range visuals ignore the render word: another finite lod rederives
    // the same stored draw and stays valid.
    Draw relod = good;
    relod.lod = 0.9f;
    CHECK(BothPaths(SingleDraw(relod), vp, cat, tex));
    Draw reord = good;
    reord.ordinal = 5;
    CHECK(NeitherPath(SingleDraw(reord), vp, cat, tex));
    // Extra image ids must name textures.
    Draw noImages = good;
    noImages.hemiImage = UINT32_MAX;
    noImages.lightImage = UINT32_MAX;
    CHECK(NeitherPath(SingleDraw(noImages), vp, cat, tex));
    Draw farImage = good;
    farImage.lightImage = 99;
    CHECK(NeitherPath(SingleDraw(farImage), vp, cat, tex));
    // No model payload of any kind on family 5.
    Draw payload = good;
    payload.model.type = 4;
    CHECK(NeitherPath(SingleDraw(payload), vp, cat, tex));
    Draw withNormals = good;
    withNormals.normals = MakeNormals(1);
    CHECK(NeitherPath(SingleDraw(withNormals), vp, cat, tex));
    Draw withBase = good;
    withBase.base = MakeImage();
    CHECK(NeitherPath(SingleDraw(withBase), vp, cat, tex));
    Draw withCube = good;
    withCube.cube = MakeCube();
    CHECK(NeitherPath(SingleDraw(withCube), vp, cat, tex));
    Draw withHemi = good;
    withHemi.hemi = 0.5f;
    CHECK(NeitherPath(SingleDraw(withHemi), vp, cat, tex));
    // The single-UV visual passes wallmark select but is not a lightmap.
    Draw singleUv{};
    CHECK(MakeLightmap(cat, tex, 4, 1, 2.f, 0.5f, singleUv));
    CHECK(NeitherPath(SingleDraw(singleUv), vp, cat, tex));
    // Unready catalogs fail closed.
    Catalog notReady = cat;
    notReady.ready = false;
    CHECK(!validate(SingleDraw(good), vp, notReady, tex, true));
    CHECK(!validate(SingleDraw(good), vp, notReady, tex, false));
    TextureCatalog texNotReady = tex;
    texNotReady.ready = false;
    CHECK(!validate(SingleDraw(good), vp, cat, texNotReady, true));
    CHECK(!validate(SingleDraw(good), vp, cat, texNotReady, false));
}

} // namespace



// The three scripts: forward_collimator.s srcalpha/invsrcalpha, models_collimator.s and
// models_collimsight.s srcalpha/one; all zb(true, false). D3D11_BLEND: one 2, srcalpha 5, invsrcalpha 6.
// By Claude Sonnet 5.6.
TEST(level_transparent, PassStateFromTheBlend)
{
    using level_transparent::passState;
    CHECK(passState(true, true, 5, 6, false) == 1u); // forward_collimator
    CHECK(passState(true, true, 5, 2, false) == 3u); // models_collimator
    CHECK(passState(true, true, 5, 2, false) == 3u); // models_collimsight
    CHECK(passState(true, true, 2, 2, false) == 2u);
    CHECK(passState(true, true, 5, 6, true) == 0x101u);
    CHECK(passState(false, true, 5, 6, false) == 0u);
    CHECK(passState(true, false, 5, 6, false) == 0u);
    CHECK(passState(true, true, 9, 3, false) == 0u);
}
