#include "mini_test.h"

#include "../ogsr_engine/Include/level_shadow.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

// CPU-only tests for the portable shadow caster contract in level_shadow.h:
// select() over normal and alternate geometry, full and progressive ranges,
// Cutout UV layouts at both byte offsets, every rejection leaving the output
// untouched, selectTree() over single/progressive tree visuals with the exact
// stride-32 Short4-UV0 layout, wind gating, and validate() over
// disabled/active streams, all three cascade matrix fits, ordinal gaps and
// the tree/draw caps plus tree rederivation, instance data and ordinal merge,
// plus validatePublished() parity: mode agreement on good streams, full-path
// rejection of forged stale payloads, and published fail-closed on forged
// windows, metadata, palettes, matrices and counts. validateDraws() shares
// the same draw-graph rules for independent local-light graphs: it permits
// empty, trees-only, models-only and mixed dense graphs under any finite
// transform, while the sun path keeps its orthographic fit and at-least-one
// static rules. No D3D/device/game state.
// Tests by Muse Spark 1.3 (Meta, T3 Code).

namespace
{
using level_catalog::Catalog;
using level_shadow::Cascade;
using level_shadow::Instance;
using level_shadow::Mode;
using level_shadow::Static;
using level_shadow::Stream;
using level_shadow::Tree;
using level_shadow::TreeMode;
using level_shadow::Wind;

constexpr uint32_t kImageCount = 5;
constexpr uint32_t kCutoutImage = 3;
constexpr float kCutoutRef = 0.5f;
constexpr uint32_t kWindImage = 2;
const uint32_t kSentinelImage = UINT32_MAX;

level_geometry::VertexLayout NormalLayout(uint32_t verts, uint16_t uvOffset)
{
    level_geometry::VertexLayout l{};
    l.stride = 32;
    l.vertexCount = verts;
    l.elementCount = 4;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    l.elements[1] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    l.elements[2] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    l.elements[3] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, uvOffset};
    return l;
}

level_geometry::VertexLayout NoUvLayout(uint32_t verts)
{
    level_geometry::VertexLayout l = NormalLayout(verts, 28);
    l.elementCount = 3; // position + tangent + binormal, no UV0
    return l;
}

level_geometry::VertexLayout AlternateLayout(uint32_t verts)
{
    level_geometry::VertexLayout l{};
    l.stride = 12;
    l.vertexCount = verts;
    l.elementCount = 1;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    return l;
}

// Exact observed tree layout: position Float3 at byte 0, Short4 UV0 at
// byte 24, stride 32.
level_geometry::VertexLayout TreeLayout(uint32_t verts)
{
    level_geometry::VertexLayout l{};
    l.stride = 32;
    l.vertexCount = verts;
    l.elementCount = 2;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    l.elements[1] = {0, level_geometry::Short4, level_geometry::TexCoord, 0, 0, 24};
    return l;
}

level_geometry::VertexLayout TreeNoUvLayout(uint32_t verts)
{
    level_geometry::VertexLayout l{};
    l.stride = 32;
    l.vertexCount = verts;
    l.elementCount = 1;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    return l;
}

level_geometry::GeometryRef MakeRef(uint32_t vb, uint32_t ib, uint32_t lodCount)
{
    level_geometry::GeometryRef r{};
    r.valid = true;
    r.vbId = vb;
    r.ibId = ib;
    r.vBase = 0;
    r.vCount = 8;
    r.iBase = 0;
    r.iCount = 12;
    r.lodCount = lodCount;
    return r;
}

// Visuals: 0 full normal (UV28), 1 full normal+alternate, 2 progressive
// normal, 3 progressive normal+alternate, 4 full normal (UV24), 5 full normal
// without UVs, 6 unsupported type 1, 7 single tree, 8 progressive tree.
bool MakeCatalog(Catalog& cat)
{
    const std::vector<unsigned char> vb32(8 * 32, 0);
    const std::vector<unsigned char> alt12(8 * 12, 0);
    const std::vector<unsigned char> ib(12 * 2, 0);
    if (!cat.begin(false) || !cat.beginShaders(2) ||
        !cat.addShader(0, "shadow_direct_base") || !cat.addShader(1, "shadow_direct_base_aref") ||
        !cat.beginVertexBuffers(false, 4) || !cat.beginVertexBuffers(true, 1) ||
        !cat.addVertexBuffer(false, 0, NormalLayout(8, 28), vb32.data(),
                             static_cast<uint32_t>(vb32.size()), false, 0) ||
        !cat.addVertexBuffer(false, 1, NormalLayout(8, 24), vb32.data(),
                             static_cast<uint32_t>(vb32.size()), false, 0) ||
        !cat.addVertexBuffer(false, 2, NoUvLayout(8), vb32.data(), static_cast<uint32_t>(vb32.size()),
                             false, 0) ||
        !cat.addVertexBuffer(false, 3, TreeLayout(8), vb32.data(), static_cast<uint32_t>(vb32.size()),
                             false, 0) ||
        !cat.addVertexBuffer(true, 0, AlternateLayout(8), alt12.data(),
                             static_cast<uint32_t>(alt12.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 1) ||
        !cat.addIndexBuffer(false, 0, 12, ib.data(), static_cast<uint32_t>(ib.size()), false, 0) ||
        !cat.addIndexBuffer(true, 0, 12, ib.data(), static_cast<uint32_t>(ib.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return false;

    const level_catalog::SlideWindow wins3[3] = {{0, 2, 5}, {6, 1, 6}, {9, 1, 8}};
    const level_catalog::SlideWindow altWins2[2] = {{0, 2, 5}, {6, 2, 8}};
    const level_catalog::SlideWindow treeWins3[3] = {{0, 2, 5}, {6, 1, 6}, {9, 1, 8}};

    level_catalog::VisualEntry v{};
    v.shaderId = 0;
    v.type = 0;
    v.levelIndex = 0;
    v.normal.ref = MakeRef(0, 0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 1;
    v.normal.ref = MakeRef(0, 0, 0);
    v.alternate.ref = MakeRef(0, 0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 2;
    v.type = 2;
    v.normal.ref = MakeRef(0, 0, 3);
    v.alternate.ref = level_geometry::GeometryRef{};
    if (!cat.addVisual(v, wins3, 3, nullptr, 0))
        return false;
    v.levelIndex = 3;
    v.normal.ref = MakeRef(0, 0, 3);
    v.alternate.ref = MakeRef(0, 0, 2);
    if (!cat.addVisual(v, wins3, 3, altWins2, 2))
        return false;
    v.levelIndex = 4;
    v.type = 0;
    v.shaderId = 1;
    v.normal.ref = MakeRef(1, 0, 0);
    v.alternate.ref = level_geometry::GeometryRef{};
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 5;
    v.shaderId = 0;
    v.normal.ref = MakeRef(2, 0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 6;
    v.type = 1;
    v.normal.ref = MakeRef(0, 0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 7;
    v.type = 7;
    v.shaderId = 0;
    v.normal.ref = MakeRef(3, 0, 0);
    v.alternate.ref = level_geometry::GeometryRef{};
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 8;
    v.type = 11;
    v.shaderId = 1;
    v.normal.ref = MakeRef(3, 0, 3);
    v.alternate.ref = level_geometry::GeometryRef{};
    if (!cat.addVisual(v, treeWins3, 3, nullptr, 0))
        return false;
    return cat.finalize();
}

Static Sentinel()
{
    Static s{};
    s.ordinal = 0xDEADBEEFu;
    s.visual = 11u;
    s.material = 13u;
    s.vb = 17u;
    s.ib = 19u;
    s.stride = 23u;
    s.baseVertex = 29u;
    s.vertexCount = 31u;
    s.firstIndex = 37u;
    s.indexCount = 41u;
    s.lod = 12345;
    s.alternate = true;
    s.mode = static_cast<Mode>(7);
    s.image = 43u;
    s.alphaRef = 3.14f;
    s.uvOffset = 77u;
    return s;
}

bool SameAsSentinel(const Static& s)
{
    const Static ref = Sentinel();
    return s.ordinal == ref.ordinal && s.visual == ref.visual && s.material == ref.material && s.vb == ref.vb &&
           s.ib == ref.ib && s.stride == ref.stride && s.baseVertex == ref.baseVertex &&
           s.vertexCount == ref.vertexCount && s.firstIndex == ref.firstIndex && s.indexCount == ref.indexCount &&
           s.lod == ref.lod && s.alternate == ref.alternate && s.mode == ref.mode && s.image == ref.image &&
           s.alphaRef == ref.alphaRef && s.uvOffset == ref.uvOffset;
}

void Ortho(float* t, float span)
{
    for (int i = 0; i < 16; ++i)
        t[i] = 0;
    t[0] = 2.f / span;
    t[5] = 2.f / span;
    t[10] = -0.002f;
    t[12] = 1.f;
    t[13] = -2.f;
    t[14] = 0.5f;
    t[15] = 1.f;
}

// Column-0/column-1 basis rotated 90 degrees about Y (x/z swap) with an
// unequal third-column scale: row lengths differ from 2/span, so a
// row-based check would wrongly reject it.
void RotatedOrtho(float* t, float span, float zScale)
{
    for (int i = 0; i < 16; ++i)
        t[i] = 0;
    const float L = 2.f / span;
    t[2] = zScale * L;
    t[5] = L;
    t[8] = L;
    t[15] = 1.f;
}

bool SelectOk(const Catalog& cat, uint32_t visual, float renderLod, Mode mode, uint32_t image, float alphaRef,
              uint32_t ordinal, Static& out)
{
    out = Static{};
    return level_shadow::select(cat, visual, renderLod, mode, image, alphaRef, kImageCount, ordinal, out);
}

void ExpectFailUntouched(const Catalog& cat, uint32_t visual, float renderLod, Mode mode, uint32_t image,
                         float alphaRef, uint32_t imageCount, uint32_t ordinal)
{
    Static out = Sentinel();
    CHECK(!level_shadow::select(cat, visual, renderLod, mode, image, alphaRef, imageCount, ordinal, out));
    CHECK(SameAsSentinel(out));
}

bool SelectTreeOk(const Catalog& cat, uint32_t visual, int32_t lod, TreeMode kind, uint32_t image,
                  float alphaRef, uint32_t ordinal, Static& out)
{
    out = Static{};
    return level_shadow::selectTree(cat, visual, lod, kind, image, alphaRef, kImageCount, ordinal, out);
}

void ExpectTreeFailUntouched(const Catalog& cat, uint32_t visual, int32_t lod, TreeMode kind, uint32_t image,
                             float alphaRef, uint32_t imageCount, uint32_t ordinal)
{
    Static out = Sentinel();
    CHECK(!level_shadow::selectTree(cat, visual, lod, kind, image, alphaRef, imageCount, ordinal, out));
    CHECK(SameAsSentinel(out));
}

Wind TestWind()
{
    Wind w{};
    w.image = kWindImage;
    w.direction = 1.f;
    w.velocity = 2.f;
    w.anim[0] = 0.1f;
    w.anim[1] = 0.2f;
    w.anim[2] = 0.3f;
    w.setup[0] = 1.f;
    w.setup[1] = 2.f;
    w.setup[2] = 3.f;
    w.setup[3] = 4.f;
    return w;
}

Tree MakeTree(const Catalog& cat, uint32_t visual, int32_t lod, TreeMode kind, uint32_t image,
              float alphaRef, uint32_t ordinal, uint32_t instances)
{
    Tree t{};
    t.kind = kind;
    CHECK(level_shadow::selectTree(cat, visual, lod, kind, image, alphaRef, kImageCount, ordinal, t.draw));
    t.instances.resize(instances);
    for (Instance& in : t.instances)
        for (float& w : in.data)
            w = 1.5f;
    return t;
}

using ModelDraw = level_shadow_model::Draw;
using ModelMesh = level_shadow_model::Mesh;

std::shared_ptr<ModelMesh> MakeModelMesh()
{
    auto m = std::make_shared<ModelMesh>();
    m->influences = 0;
    m->maxJoint = 0;
    m->vb.resize(4);
    for (uint32_t i = 0; i < 4; ++i) {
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

std::shared_ptr<const level_model_surface::Image> MakeModelImage()
{
    auto img = std::make_shared<level_model_surface::Image>();
    img->name = "test\\model";
    img->width = 4;
    img->height = 4;
    img->levels = 1;
    img->format = level_texture::Format::RGBA8;
    img->bytes.assign(64, 0xAB);
    img->hash = level_model_surface::hashBytes(img->bytes.data(), img->bytes.size());
    return img;
}

// Identity-world model draw, so the exact WVP is a copy of the cascade
// transform. Cascade 1 of MakeValidStream holds statics at ordinals 0 and
// 1 with no trees, so its models start at ordinal 2.
ModelDraw MakeModelDraw(const std::shared_ptr<ModelMesh>& mesh, const float (&transform)[16],
                        uint32_t ordinal)
{
    ModelDraw d{};
    d.ordinal = ordinal;
    d.type = 4;
    d.object = 11;
    d.child = 13;
    d.model = 0xABCDULL;
    d.lod = 0.5f;
    d.first = 0;
    d.count = 6;
    d.vertices = 4;
    for (int i = 0; i < 16; ++i) {
        d.objectWorld[i] = (i % 5 == 0) ? 1.f : 0.f;
        d.world[i] = d.objectWorld[i];
        d.wvp[i] = transform[i];
    }
    d.mesh = mesh;
    d.alphaRef = 0.f;
    return d;
}

// Skinned cutout model draw with one bone and a valid alpha image.
ModelDraw MakeModelSkinnedDraw(const float (&transform)[16], uint32_t ordinal)
{
    const float q = std::floor(0.3f * 255.f + 0.5f) / 255.f;
    auto mesh = std::make_shared<ModelMesh>();
    mesh->influences = 2;
    mesh->maxJoint = 1;
    mesh->vb.resize(1);
    mesh->vb[0].position[0] = 1.f;
    mesh->vb[0].position[1] = 2.f;
    mesh->vb[0].position[2] = 3.f;
    mesh->vb[0].uv[0] = 0.5f;
    mesh->vb[0].uv[1] = 0.5f;
    mesh->vb[0].joints[0] = 0;
    mesh->vb[0].joints[1] = 1;
    mesh->vb[0].weights[0] = 1.f - q;
    mesh->vb[0].weights[1] = q;
    mesh->ib.assign({0, 0, 0});
    mesh->hash = level_shadow_model::meshHash(*mesh);
    ModelDraw d{};
    d.ordinal = ordinal;
    d.type = 5;
    d.object = 17;
    d.child = 19;
    d.model = 0xDCBAULL;
    d.lod = 0.75f;
    d.first = 0;
    d.count = 3;
    d.vertices = 1;
    for (int i = 0; i < 16; ++i) {
        d.objectWorld[i] = (i % 5 == 0) ? 1.f : 0.f;
        d.world[i] = d.objectWorld[i];
        d.wvp[i] = transform[i];
    }
    d.mesh = mesh;
    level_skin::Bone b{};
    b.rows[0] = 1.f;
    b.rows[5] = 1.f;
    b.rows[10] = 1.f;
    d.palette.push_back(b);
    d.palette.push_back(b);
    d.alpha = MakeModelImage();
    d.alphaRef = 0.5f;
    return d;
}

// Two-static happy cascade content is built with select() itself so the
// stream tests exercise validate(), not a hand copy of the ranges.
Stream MakeValidStream(const Catalog& cat)
{
    Stream s{};
    s.active = true;
    s.generation = 7;
    s.wind = TestWind();
    for (uint32_t c = 0; c < 3; ++c)
        Ortho(s.cascades[c].transform, level_shadow::kCascadeSpans[c]);
    Static a{}, b{};
    CHECK(SelectOk(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, 0, a));
    CHECK(SelectOk(cat, 1, 1.f, Mode::Opaque, kSentinelImage, 0, 2, b));
    s.cascades[0].statics.push_back(a);
    s.cascades[0].statics.push_back(b);
    s.cascades[0].treeBatches = 1;
    s.cascades[0].treeInstances = 2;
    s.cascades[0].trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 1, 2));
    CHECK(SelectOk(cat, 2, 1.f, Mode::Opaque, kSentinelImage, 0, 0, a));
    CHECK(SelectOk(cat, 5, 1.f, Mode::Opaque, kSentinelImage, 0, 1, b));
    s.cascades[1].statics.push_back(a);
    s.cascades[1].statics.push_back(b);
    CHECK(SelectOk(cat, 4, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, 0, a));
    CHECK(SelectOk(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, 1, b));
    s.cascades[2].statics.push_back(a);
    s.cascades[2].statics.push_back(b);
    return s;
}

bool ValidateOk(const Stream& s, const Catalog& cat)
{
    return level_shadow::validate(s, cat, kImageCount);
}

TEST(LevelShadow, SelectOpaqueNormal)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Static out{};
    CHECK(SelectOk(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, 9, out));
    CHECK_EQ(out.ordinal, 9u);
    CHECK_EQ(out.visual, 0u);
    CHECK_EQ(out.material, 0u);
    CHECK_EQ(out.vb, 0u);
    CHECK_EQ(out.ib, 0u);
    CHECK_EQ(out.stride, 32u);
    CHECK_EQ(out.baseVertex, 0u);
    CHECK_EQ(out.vertexCount, 8u);
    CHECK_EQ(out.firstIndex, 0u);
    CHECK_EQ(out.indexCount, 12u);
    CHECK_EQ(out.lod, -1);
    CHECK(!out.alternate);
    CHECK(out.mode == Mode::Opaque);
    CHECK_EQ(out.image, kSentinelImage);
    CHECK_EQ(out.alphaRef, 0.f);
    CHECK_EQ(out.uvOffset, 0u);
}

TEST(LevelShadow, SelectOpaqueAlternate)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Static out{};
    CHECK(SelectOk(cat, 1, 0.5f, Mode::Opaque, kSentinelImage, 0, 4, out));
    CHECK(out.alternate);
    CHECK_EQ(out.stride, 12u);
    CHECK_EQ(out.vertexCount, 8u);
    CHECK_EQ(out.indexCount, 12u);
    CHECK_EQ(out.lod, -1);
    CHECK_EQ(out.uvOffset, 0u);
}

TEST(LevelShadow, SelectCutoutUvLayouts)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Static uv28{};
    CHECK(SelectOk(cat, 0, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, 0, uv28));
    CHECK(!uv28.alternate);
    CHECK_EQ(uv28.stride, 32u);
    CHECK_EQ(uv28.uvOffset, 28u);
    CHECK_EQ(uv28.image, kCutoutImage);
    CHECK_EQ(uv28.alphaRef, kCutoutRef);
    Static uv24{};
    CHECK(SelectOk(cat, 4, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, 1, uv24));
    CHECK_EQ(uv24.material, 1u);
    CHECK_EQ(uv24.vb, 1u);
    CHECK_EQ(uv24.uvOffset, 24u);
}

TEST(LevelShadow, SelectCutoutRejectedWhenAlternateValid)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    // R4 takes the fast geometry whenever valid; it carries no UVs.
    ExpectFailUntouched(cat, 1, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, kImageCount, 0);
    ExpectFailUntouched(cat, 3, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, kImageCount, 0);
}

TEST(LevelShadow, SelectCutoutNeedsUv)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    ExpectFailUntouched(cat, 5, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, kImageCount, 0);
    Static out{};
    CHECK(SelectOk(cat, 5, 1.f, Mode::Opaque, kSentinelImage, 0, 0, out));
    CHECK_EQ(out.uvOffset, 0u);
}

TEST(LevelShadow, SelectProgressiveWindows)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Static w0{};
    CHECK(SelectOk(cat, 2, 1.f, Mode::Opaque, kSentinelImage, 0, 0, w0));
    CHECK_EQ(w0.lod, 0);
    CHECK_EQ(w0.firstIndex, 0u);
    CHECK_EQ(w0.indexCount, 6u);
    CHECK_EQ(w0.vertexCount, 5u);
    CHECK_EQ(w0.baseVertex, 0u);
    Static w2{};
    CHECK(SelectOk(cat, 2, 0.01f, Mode::Opaque, kSentinelImage, 0, 1, w2));
    CHECK_EQ(w2.lod, 2);
    CHECK_EQ(w2.firstIndex, 9u);
    CHECK_EQ(w2.indexCount, 3u);
    CHECK_EQ(w2.vertexCount, 8u);
    Static w1{};
    CHECK(SelectOk(cat, 2, 0.505f, Mode::Opaque, kSentinelImage, 0, 2, w1));
    CHECK_EQ(w1.lod, 1);
    CHECK_EQ(w1.firstIndex, 6u);
    CHECK_EQ(w1.indexCount, 3u);
    CHECK_EQ(w1.vertexCount, 6u);
    // Alternate progressive windows resolve against the alternate set.
    Static alt{};
    CHECK(SelectOk(cat, 3, 1.f, Mode::Opaque, kSentinelImage, 0, 3, alt));
    CHECK(alt.alternate);
    CHECK_EQ(alt.stride, 12u);
    CHECK_EQ(alt.lod, 0);
    CHECK_EQ(alt.firstIndex, 0u);
    CHECK_EQ(alt.indexCount, 6u);
    CHECK_EQ(alt.vertexCount, 5u);
    Static alt1{};
    CHECK(SelectOk(cat, 3, 0.5f, Mode::Opaque, kSentinelImage, 0, 4, alt1));
    CHECK_EQ(alt1.lod, 1);
    CHECK_EQ(alt1.firstIndex, 6u);
    CHECK_EQ(alt1.indexCount, 6u);
    CHECK_EQ(alt1.vertexCount, 8u);
}

TEST(LevelShadow, SelectRejectsInputs)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    ExpectFailUntouched(cat, 99, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 6, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 0.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 0.009f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.01f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, nan, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, inf, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, -inf, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, static_cast<Mode>(0), kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, static_cast<Mode>(3), kSentinelImage, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, 0, 0, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0.5f, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, nan, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, Mode::Cutout, kImageCount, kCutoutRef, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, Mode::Cutout, kSentinelImage, kCutoutRef, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, Mode::Cutout, kCutoutImage, nan, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, Mode::Cutout, kCutoutImage, -0.1f, kImageCount, 0);
    ExpectFailUntouched(cat, 0, 1.f, Mode::Cutout, kCutoutImage, 1.1f, kImageCount, 0);
    // Opaque needs no image table at all.
    Static out{};
    CHECK(SelectOk(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, 0, out));
    out = Static{};
    CHECK(level_shadow::select(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, 0, 0, out));
    // Unready catalog and missing shader/material state.
    Catalog unready;
    ExpectFailUntouched(unready, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    Catalog noShader = cat;
    noShader.shaders.pop_back();
    ExpectFailUntouched(noShader, 4, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, kImageCount, 0);
    // Cutout alphaRef edges are inclusive.
    CHECK(SelectOk(cat, 0, 1.f, Mode::Cutout, kCutoutImage, 0, 0, out));
    CHECK(SelectOk(cat, 0, 1.f, Mode::Cutout, kImageCount - 1, 1.f, 0, out));
}

TEST(LevelShadow, SelectRejectsMalformedCatalog)
{
    Catalog base;
    CHECK(MakeCatalog(base));
    { // Invalid normal reference selects nothing.
        Catalog cat = base;
        cat.visuals[0].normal.ref.valid = false;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Position must sit exactly at stream 0 offset 0.
        Catalog cat = base;
        cat.normalVBs[0].layout.elements[0].offset = 4;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Stride must match the chosen set: 12 alternate, 32 regular.
        Catalog cat = base;
        cat.normalVBs[0].layout.stride = 20;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Truncated or empty layouts never select.
        Catalog cat = base;
        cat.normalVBs[0].layout.truncated = true;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.normalVBs[0].layout.elementCount = 0;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Full-range draws reject progressive window state.
        Catalog cat = base;
        cat.visuals[0].normal.windowCount = 1;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Zero vertex or index ranges never select.
        Catalog cat = base;
        cat.visuals[0].normal.ref.vCount = 0;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.visuals[0].normal.ref.iCount = 0;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Non-multiple-of-3 index ranges never select.
        Catalog cat = base;
        cat.visuals[0].normal.ref.iCount = 10;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Widened ref ranges must fit the containers without wrapping.
        Catalog cat = base;
        cat.visuals[0].normal.ref.iBase = UINT32_MAX - 4;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.visuals[0].normal.ref.vBase = UINT32_MAX;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Vertex/index container extents are re-checked in 64 bit.
        Catalog cat = base;
        cat.normalVBs[0].layout.vertexCount = 1000;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.normalIBs[0].indexCount = 9;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Whole index-buffer byte range must hold the 16-bit indices.
        Catalog cat = base;
        cat.normalIBs[0].byteSize = 20;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Empty, unbounded, foreign or count-mismatched windows never select.
        Catalog cat = base;
        const uint32_t wb = cat.visuals[2].normal.windowBegin;
        cat.windows[wb].num_tris = 0;
        ExpectFailUntouched(cat, 2, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.windows[cat.visuals[2].normal.windowBegin].offset = 100;
        ExpectFailUntouched(cat, 2, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.visuals[2].normal.windowBegin = 1000;
        ExpectFailUntouched(cat, 2, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.visuals[2].normal.ref.lodCount = 5;
        ExpectFailUntouched(cat, 2, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
}

TEST(LevelShadow, SelectRejectsDuplicateSemantics)
{
    Catalog base;
    CHECK(MakeCatalog(base));
    { // Two UV0 candidates: the sampler offset is ambiguous.
        Catalog cat = base;
        level_geometry::VertexLayout& l = cat.normalVBs[0].layout;
        l.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};
        l.elementCount = 5;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, kImageCount, 0);
        // Opaque draws sample nothing, so the same layout still selects.
        Static out{};
        CHECK(SelectOk(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, 0, out));
    }
    { // Two positions: the required semantic is no longer unique.
        Catalog cat = base;
        level_geometry::VertexLayout& l = cat.normalVBs[0].layout;
        l.elements[4] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 12};
        l.elementCount = 5;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // Two tangents: Cutout rejects, even with a good UV0.
        Catalog cat = base;
        level_geometry::VertexLayout& l = cat.normalVBs[0].layout;
        l.elements[4] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
        l.elementCount = 5;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, kImageCount, 0);
    }
    { // Wrong-type UV0 copy: same usage+index with a different type still rejects.
        Catalog cat = base;
        level_geometry::VertexLayout& l = cat.normalVBs[0].layout;
        l.elements[4] = {0, level_geometry::Float3, level_geometry::TexCoord, 0, 0, 8};
        l.elementCount = 5;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, kImageCount, 0);
    }
    { // Wrong-stream position copy: same usage+index on stream 1 still rejects.
        Catalog cat = base;
        level_geometry::VertexLayout& l = cat.normalVBs[0].layout;
        l.elements[4] = {1, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
        l.elementCount = 5;
        ExpectFailUntouched(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, kImageCount, 0);
    }
    { // UV1 stays distinct: an extra TexCoord index 1 never affects the UV0 count.
        Catalog cat = base;
        level_geometry::VertexLayout& l = cat.normalVBs[0].layout;
        l.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 1, 0, 8};
        l.elementCount = 5;
        Static out{};
        CHECK(SelectOk(cat, 0, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, 0, out));
        CHECK_EQ(out.uvOffset, 28u);
    }
}

TEST(LevelShadow, SelectCutoutRejectsForgedAlternate)
{
    Catalog base;
    CHECK(MakeCatalog(base));
    // Forged alternate: stride stays 12 but the layout carries otherwise valid
    // Cutout words (position, tangent, binormal, UV0). The explicit
    // useAlternate && Cutout rule still rejects; Opaque keeps the fast path.
    Catalog cat = base;
    level_geometry::VertexLayout& l = cat.alternateVBs[0].layout;
    l.elements[1] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    l.elements[2] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    l.elements[3] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 28};
    l.elementCount = 4;
    ExpectFailUntouched(cat, 1, 1.f, Mode::Cutout, kCutoutImage, kCutoutRef, kImageCount, 0);
    Static out{};
    CHECK(SelectOk(cat, 1, 1.f, Mode::Opaque, kSentinelImage, 0, 0, out));
    CHECK(out.alternate);
}

TEST(LevelShadow, ValidateDisabled)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    CHECK(ValidateOk(Stream{}, cat));
    Stream gen = Stream{};
    gen.generation = 3;
    CHECK(!ValidateOk(gen, cat));
    Stream windImage = Stream{};
    windImage.wind.image = 0;
    CHECK(!ValidateOk(windImage, cat));
    Stream windValue = Stream{};
    windValue.wind.direction = 1.f;
    CHECK(!ValidateOk(windValue, cat));
    Stream windSetup = Stream{};
    windSetup.wind.setup[3] = -2.f;
    CHECK(!ValidateOk(windSetup, cat));
    Stream treesVec = Stream{};
    treesVec.cascades[0].trees.push_back(Tree{});
    CHECK(!ValidateOk(treesVec, cat));
    Stream withStatic = Stream{};
    withStatic.cascades[1].statics.push_back(Static{});
    CHECK(!ValidateOk(withStatic, cat));
    for (uint32_t c = 0; c < 3; ++c) {
        Stream trees = Stream{};
        trees.cascades[c].treeBatches = 1;
        CHECK(!ValidateOk(trees, cat));
        Stream inst = Stream{};
        inst.cascades[c].treeInstances = 1;
        CHECK(!ValidateOk(inst, cat));
        Stream dyn = Stream{};
        dyn.cascades[c].dynamic = 1;
        CHECK(!ValidateOk(dyn, cat));
        Stream word = Stream{};
        word.cascades[c].transform[7] = 1e-6f;
        CHECK(!ValidateOk(word, cat));
        Stream nan = Stream{};
        nan.cascades[c].transform[0] = std::numeric_limits<float>::quiet_NaN();
        CHECK(!ValidateOk(nan, cat));
    }
}

// Interactive preset coverage by GPT-6.3 Astra (Codex).
TEST(LevelShadow, PreviewCascadeDimensions)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    auto stream = MakeValidStream(cat);
    for (uint32_t edge : {1024u, 1536u, 2048u, 2560u, 3072u, 4096u})
    {
        stream.sizes.nearEdge = edge;
        CHECK(ValidateOk(stream, cat));
        CHECK(stream.sizes.edge(0) == edge);
        CHECK(stream.sizes.edge(1) == edge);
        CHECK(stream.sizes.edge(2) == 1024);
        CHECK(stream.sizes.edge(3) == 0);
    }
    for (uint32_t invalid : {0u, 512u, 2049u, 8192u})
    {
        stream.sizes = {invalid, 1024};
        CHECK(!ValidateOk(stream, cat));
        stream.sizes = {2048, invalid};
        CHECK(!ValidateOk(stream, cat));
    }
    Stream inactive{};
    inactive.sizes.nearEdge = 4096;
    CHECK(!ValidateOk(inactive, cat));
}

TEST(LevelShadow, ValidateActiveHappy)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    CHECK(ValidateOk(MakeValidStream(cat), cat));
}

TEST(LevelShadow, ValidateMatrixFits)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    for (uint32_t c = 0; c < 3; ++c) {
        // Each cascade accepts its own span and rejects the other two.
        Stream good = MakeValidStream(cat);
        RotatedOrtho(good.cascades[c].transform, level_shadow::kCascadeSpans[c], 2.f);
        CHECK(ValidateOk(good, cat));
        for (uint32_t other = 0; other < 3; ++other) {
            if (other == c)
                continue;
            Stream bad = MakeValidStream(cat);
            Ortho(bad.cascades[c].transform, level_shadow::kCascadeSpans[other]);
            CHECK(!ValidateOk(bad, cat));
        }
        // Exact affine row, finiteness, column-length tolerance, degeneracy.
        Stream w3 = MakeValidStream(cat);
        w3.cascades[c].transform[3] = 1e-9f;
        CHECK(!ValidateOk(w3, cat));
        Stream w15 = MakeValidStream(cat);
        w15.cascades[c].transform[15] = 0;
        CHECK(!ValidateOk(w15, cat));
        Stream wnan = MakeValidStream(cat);
        wnan.cascades[c].transform[0] = nan;
        CHECK(!ValidateOk(wnan, cat));
        Stream winf = MakeValidStream(cat);
        winf.cascades[c].transform[5] = inf;
        CHECK(!ValidateOk(winf, cat));
        Stream off = MakeValidStream(cat);
        off.cascades[c].transform[0] *= 1.0001f;
        CHECK(!ValidateOk(off, cat));
        Stream near = MakeValidStream(cat);
        near.cascades[c].transform[0] *= 1.000001f;
        CHECK(ValidateOk(near, cat));
        Stream degen = MakeValidStream(cat);
        degen.cascades[c].transform[10] = 0;
        CHECK(!ValidateOk(degen, cat));
    }
}

TEST(LevelShadow, ValidateOrdinalsAndTrees)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    { // Duplicate and decreasing ordinals never validate.
        Stream s = MakeValidStream(cat);
        s.cascades[1].statics[1].ordinal = 0;
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[1].statics[0].ordinal = 1;
        s.cascades[1].statics[1].ordinal = 0;
        CHECK(!ValidateOk(s, cat));
    }
    { // Ordinals stay below static count + tree batches; trees cover gaps.
        Stream s = MakeValidStream(cat);
        s.cascades[1].statics[1].ordinal = 2;
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[1].statics[1].ordinal = 2;
        s.cascades[1].treeBatches = 1;
        s.cascades[1].treeInstances = 1;
        s.cascades[1].trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 1, 1));
        CHECK(ValidateOk(s, cat));
    }
    { // treeInstances >= treeBatches, zero iff zero.
        Stream s = MakeValidStream(cat);
        s.cascades[1].treeBatches = 2;
        s.cascades[1].treeInstances = 1;
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[1].treeBatches = 1;
        s.cascades[1].treeInstances = 0;
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[1].treeInstances = 1;
        CHECK(!ValidateOk(s, cat));
    }
    { // Large batch counts validate up to the tree cap.
        Stream s = MakeValidStream(cat);
        s.cascades[1].treeBatches = 65534;
        s.cascades[1].treeInstances = 65534;
        // Cascade 1 holds statics at ordinals 0 and 1, so the trees own 2..65535.
        for (uint32_t o = 2; o < 65536; ++o)
            s.cascades[1].trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, o, 1));
        CHECK(ValidateOk(s, cat));
        s.cascades[1].treeInstances = 1048576;
        s.cascades[1].trees.back().instances.resize(1048576u - 65533u);
        CHECK(ValidateOk(s, cat));
        s.cascades[1].treeInstances = 1048577;
        CHECK(!ValidateOk(s, cat));
    }
}

TEST(LevelShadow, ValidateDynamicWidensCapOnly)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Stream s = MakeValidStream(cat);
    // A pending dynamic count with no stored models never validates, even
    // exactly at the cap: 2 + 0 + 65534 submitted.
    s.cascades[1].dynamic = 65534;
    CHECK(!ValidateOk(s, cat));
    s.cascades[1].dynamic = 65535;
    CHECK(!ValidateOk(s, cat));
    // Dynamics never raise the static ordinal ceiling (2 here); missing
    // models reject regardless of the ordinal probe.
    s = MakeValidStream(cat);
    s.cascades[1].dynamic = 100;
    s.cascades[1].statics[1].ordinal = 50;
    CHECK(!ValidateOk(s, cat));
}

TEST(LevelShadow, ValidateModelsHappyGroup)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Stream s = MakeValidStream(cat);
    auto mesh = MakeModelMesh();
    // A valid group mixes rigid opaque and skinned cutout draws.
    s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 2));
    s.cascades[1].models.push_back(MakeModelSkinnedDraw(s.cascades[1].transform, 3));
    s.cascades[1].dynamic = 2;
    CHECK(ValidateOk(s, cat));
}

TEST(LevelShadow, ValidateModelsMissingCount)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    auto mesh = MakeModelMesh();
    Stream s = MakeValidStream(cat);
    s.cascades[1].dynamic = 2;
    CHECK(!ValidateOk(s, cat));
    s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 2));
    CHECK(!ValidateOk(s, cat));
    s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 3));
    CHECK(ValidateOk(s, cat));
    s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 4));
    CHECK(!ValidateOk(s, cat));
}

TEST(LevelShadow, ValidateModelsOrdinals)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    auto mesh = MakeModelMesh();
    { // Duplicates reject.
        Stream s = MakeValidStream(cat);
        s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 2));
        s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 2));
        s.cascades[1].dynamic = 2;
        CHECK(!ValidateOk(s, cat));
    }
    { // Gaps reject: ordinals 2 and 4 skip 3 with dynamic 2.
        Stream s = MakeValidStream(cat);
        s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 2));
        s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 4));
        s.cascades[1].dynamic = 2;
        CHECK(!ValidateOk(s, cat));
    }
    { // Models start where statics stop: ordinal 1 collides with static 1.
        Stream s = MakeValidStream(cat);
        s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 1));
        s.cascades[1].dynamic = 1;
        CHECK(!ValidateOk(s, cat));
    }
    { // Decreasing ordinals reject.
        Stream s = MakeValidStream(cat);
        s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 3));
        s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 2));
        s.cascades[1].dynamic = 2;
        CHECK(!ValidateOk(s, cat));
    }
}

TEST(LevelShadow, ValidateModelsDrawRejected)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    auto mesh = MakeModelMesh();
    { // A bad lod on the stored draw fails the cascade.
        Stream s = MakeValidStream(cat);
        ModelDraw d = MakeModelDraw(mesh, s.cascades[1].transform, 2);
        d.lod = 0.05f;
        s.cascades[1].models.push_back(d);
        s.cascades[1].dynamic = 1;
        CHECK(!ValidateOk(s, cat));
    }
    { // An unknown type on the stored draw fails the cascade.
        Stream s = MakeValidStream(cat);
        ModelDraw d = MakeModelDraw(mesh, s.cascades[1].transform, 2);
        d.type = 3;
        s.cascades[1].models.push_back(d);
        s.cascades[1].dynamic = 1;
        CHECK(!ValidateOk(s, cat));
    }
    { // A stale mesh hash on the stored draw fails the cascade.
        auto stale = MakeModelMesh();
        stale->vb[0].position[0] += 2.f;
        Stream s = MakeValidStream(cat);
        s.cascades[1].models.push_back(MakeModelDraw(stale, s.cascades[1].transform, 2));
        s.cascades[1].dynamic = 1;
        CHECK(!ValidateOk(s, cat));
    }
}

TEST(LevelShadow, ValidateModelsDisabledRequiresEmpty)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Stream s{};
    auto mesh = MakeModelMesh();
    float identity[16]{};
    identity[0] = 1.f;
    identity[5] = 1.f;
    identity[10] = 1.f;
    identity[15] = 1.f;
    s.cascades[0].models.push_back(MakeModelDraw(mesh, identity, 0));
    CHECK(!ValidateOk(s, cat));
}

TEST(LevelShadow, ValidateModelsCapExact)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    auto mesh = MakeModelMesh();
    Stream s = MakeValidStream(cat);
    Cascade& c = s.cascades[1];
    // Small repeated draws up to exactly 65536 submitted validate.
    for (uint32_t i = 0; i < 65534; ++i)
        c.models.push_back(MakeModelDraw(mesh, c.transform, 2 + i));
    c.dynamic = 65534;
    CHECK(ValidateOk(s, cat));
    // One more valid draw overflows the cap.
    c.models.push_back(MakeModelDraw(mesh, c.transform, 65536));
    c.dynamic = 65535;
    CHECK(!ValidateOk(s, cat));
}

TEST(LevelShadow, ValidateDrawCap)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    for (uint32_t n : {65536u, 65537u}) {
        Stream s = MakeValidStream(cat);
        Cascade& c = s.cascades[1];
        const Static tpl = c.statics[0];
        c.statics.clear();
        c.statics.reserve(n);
        for (uint32_t i = 0; i < n; ++i) {
            Static d = tpl;
            d.ordinal = i;
            c.statics.push_back(d);
        }
        CHECK(ValidateOk(s, cat) == (n <= 65536u));
    }
}

TEST(LevelShadow, ValidateRederiveMismatch)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Stream base = MakeValidStream(cat);
    const Static& prog = base.cascades[1].statics[0];
    const Static& cut = base.cascades[2].statics[0];
    const Static& alt = base.cascades[0].statics[1];
    auto mutated = [&](uint32_t cascade, uint32_t index, Static changed) {
        Stream s = base;
        s.cascades[cascade].statics[index] = changed;
        return !ValidateOk(s, cat);
    };
    Static m = prog;
    m.stride = 99;
    CHECK(mutated(1, 0, m));
    m = prog;
    m.lod = 1;
    CHECK(mutated(1, 0, m));
    m = prog;
    m.firstIndex += 1;
    CHECK(mutated(1, 0, m));
    m = prog;
    m.vertexCount += 1;
    CHECK(mutated(1, 0, m));
    m = prog;
    m.material = 9;
    CHECK(mutated(1, 0, m));
    m = prog;
    m.mode = Mode::Cutout;
    CHECK(mutated(1, 0, m));
    m = cut;
    m.uvOffset = 28; // visual 4 carries UV0 at byte 24
    CHECK(mutated(2, 0, m));
    m = cut;
    m.alphaRef = 1.5f;
    CHECK(mutated(2, 0, m));
    m = cut;
    m.image = kImageCount;
    CHECK(mutated(2, 0, m));
    m = alt;
    m.alternate = false;
    CHECK(mutated(0, 1, m));
    m = alt;
    m.ordinal = 5;
    CHECK(mutated(0, 1, m));
}

TEST(LevelShadow, ValidateActiveBasics)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Stream s = MakeValidStream(cat);
    s.generation = 0;
    CHECK(!ValidateOk(s, cat));
    s = MakeValidStream(cat);
    CHECK(!level_shadow::validate(s, Catalog{}, kImageCount));
    s = MakeValidStream(cat);
    s.cascades[1].statics.clear();
    CHECK(!ValidateOk(s, cat));
    // A pending dynamic count without stored models never validates.
    s = MakeValidStream(cat);
    s.cascades[1].dynamic = 999;
    CHECK(!ValidateOk(s, cat));
}

TEST(LevelShadow, SelectTreeHappySingle)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    // 64-byte rows are enforced by static_assert in level_shadow.h.
    Static trunk{};
    CHECK(SelectTreeOk(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 9, trunk));
    CHECK_EQ(trunk.ordinal, 9u);
    CHECK_EQ(trunk.visual, 7u);
    CHECK_EQ(trunk.material, 0u);
    CHECK_EQ(trunk.vb, 3u);
    CHECK_EQ(trunk.ib, 0u);
    CHECK_EQ(trunk.stride, 32u);
    CHECK_EQ(trunk.baseVertex, 0u);
    CHECK_EQ(trunk.vertexCount, 8u);
    CHECK_EQ(trunk.firstIndex, 0u);
    CHECK_EQ(trunk.indexCount, 12u);
    CHECK_EQ(trunk.lod, -1);
    CHECK(!trunk.alternate);
    CHECK(trunk.mode == Mode::Opaque);
    CHECK_EQ(trunk.image, kSentinelImage);
    CHECK_EQ(trunk.alphaRef, 0.f);
    CHECK_EQ(trunk.uvOffset, 0u);
    Static still{};
    CHECK(SelectTreeOk(cat, 7, -1, TreeMode::Still, kSentinelImage, 0, 10, still));
    CHECK(still.mode == Mode::Opaque);
    CHECK_EQ(still.uvOffset, 0u);
    CHECK_EQ(still.stride, 32u);
    CHECK(!still.alternate);
    Static branch{};
    CHECK(SelectTreeOk(cat, 7, -1, TreeMode::Branch, kCutoutImage, kCutoutRef, 11, branch));
    CHECK(branch.mode == Mode::Cutout);
    CHECK_EQ(branch.uvOffset, 24u);
    CHECK_EQ(branch.image, kCutoutImage);
    CHECK_EQ(branch.alphaRef, kCutoutRef);
    CHECK_EQ(branch.stride, 32u);
    CHECK(!branch.alternate);
}

TEST(LevelShadow, SelectTreeHappyProgressive)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Static w0{};
    CHECK(SelectTreeOk(cat, 8, 0, TreeMode::Trunk, kSentinelImage, 0, 0, w0));
    CHECK_EQ(w0.lod, 0);
    CHECK_EQ(w0.firstIndex, 0u);
    CHECK_EQ(w0.indexCount, 6u);
    CHECK_EQ(w0.vertexCount, 5u);
    CHECK_EQ(w0.material, 1u);
    CHECK_EQ(w0.uvOffset, 0u);
    Static w2{};
    CHECK(SelectTreeOk(cat, 8, 2, TreeMode::Branch, kCutoutImage, kCutoutRef, 1, w2));
    CHECK_EQ(w2.lod, 2);
    CHECK_EQ(w2.firstIndex, 9u);
    CHECK_EQ(w2.indexCount, 3u);
    CHECK_EQ(w2.vertexCount, 8u);
    CHECK_EQ(w2.uvOffset, 24u);
}

TEST(LevelShadow, SelectTreeRejectsInputs)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    ExpectTreeFailUntouched(cat, 7, -1, static_cast<TreeMode>(0), kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -1, static_cast<TreeMode>(4), kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 0, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 2, 1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 6, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 99, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, 0, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -2, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 8, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 8, 3, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 8, 99, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Branch, kImageCount, kCutoutRef, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Branch, kSentinelImage, kCutoutRef, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Branch, kCutoutImage, nan, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Branch, kCutoutImage, -0.1f, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Branch, kCutoutImage, 1.1f, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, 0, 0, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0.5f, kImageCount, 0);
    ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Still, kSentinelImage, nan, kImageCount, 0);
    // Branch alphaRef edges are inclusive.
    Static out{};
    CHECK(SelectTreeOk(cat, 7, -1, TreeMode::Branch, kCutoutImage, 0, 0, out));
    CHECK(SelectTreeOk(cat, 7, -1, TreeMode::Branch, kImageCount - 1, 1.f, 1, out));
    // Unready catalog and missing shader state.
    Catalog unready;
    ExpectTreeFailUntouched(unready, 7, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    Catalog noShader = cat;
    noShader.shaders.pop_back();
    ExpectTreeFailUntouched(noShader, 8, 1, TreeMode::Branch, kCutoutImage, kCutoutRef, kImageCount, 0);
}

TEST(LevelShadow, SelectTreeRejectsMalformedLayout)
{
    Catalog base;
    CHECK(MakeCatalog(base));
    { // Opaque paths need the UV words too: a missing UV0 rejects every kind.
        Catalog cat = base;
        cat.normalVBs[3].layout = TreeNoUvLayout(8);
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Still, kSentinelImage, 0, kImageCount, 0);
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Branch, kCutoutImage, kCutoutRef, kImageCount, 0);
    }
    { // UV0 at the wrong offset rejects every kind, opaque included.
        Catalog cat = base;
        cat.normalVBs[3].layout.elements[1].offset = 28;
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Still, kSentinelImage, 0, kImageCount, 0);
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Branch, kCutoutImage, kCutoutRef, kImageCount, 0);
    }
    { // Wrong UV0 element type rejects every kind, opaque included.
        Catalog cat = base;
        cat.normalVBs[3].layout.elements[1].type = level_geometry::Short2;
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Still, kSentinelImage, 0, kImageCount, 0);
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Branch, kCutoutImage, kCutoutRef, kImageCount, 0);
    }
    { // A second UV0 copy rejects even the opaque paths that never sample it.
        Catalog cat = base;
        level_geometry::VertexLayout& l = cat.normalVBs[3].layout;
        l.elements[2] = {0, level_geometry::Short4, level_geometry::TexCoord, 0, 0, 8};
        l.elementCount = 3;
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Branch, kCutoutImage, kCutoutRef, kImageCount, 0);
    }
    { // Position must sit exactly at offset 0 and the stride must stay 32.
        Catalog cat = base;
        cat.normalVBs[3].layout.elements[0].offset = 4;
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.normalVBs[3].layout.stride = 20;
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.normalVBs[3].layout.truncated = true;
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    }
    { // A valid alternate set is ignored, never taken: still the regular draw.
        Catalog cat = base;
        cat.visuals[7].alternate.ref = MakeRef(0, 0, 0);
        Static out{};
        CHECK(SelectTreeOk(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 0, out));
        CHECK(!out.alternate);
        CHECK_EQ(out.stride, 32u);
        CHECK_EQ(out.vb, 3u);
    }
    { // Single visuals reject window state; progressive visuals need matching windows.
        Catalog cat = base;
        cat.visuals[7].normal.windowCount = 1;
        ExpectTreeFailUntouched(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.visuals[8].normal.ref.lodCount = 5;
        ExpectTreeFailUntouched(cat, 8, 1, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
        cat = base;
        cat.windows[cat.visuals[8].normal.windowBegin].num_tris = 0;
        ExpectTreeFailUntouched(cat, 8, 0, TreeMode::Trunk, kSentinelImage, 0, kImageCount, 0);
    }
}

TEST(LevelShadow, ValidateWind)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    CHECK(ValidateOk(MakeValidStream(cat), cat));
    Stream direction = MakeValidStream(cat);
    direction.wind.direction = nan;
    CHECK(!ValidateOk(direction, cat));
    Stream velocity = MakeValidStream(cat);
    velocity.wind.velocity = inf;
    CHECK(!ValidateOk(velocity, cat));
    Stream anim = MakeValidStream(cat);
    anim.wind.anim[1] = nan;
    CHECK(!ValidateOk(anim, cat));
    Stream setup = MakeValidStream(cat);
    setup.wind.setup[0] = -inf;
    CHECK(!ValidateOk(setup, cat));
    Stream image = MakeValidStream(cat);
    image.wind.image = kImageCount;
    CHECK(!ValidateOk(image, cat));
    Stream top = MakeValidStream(cat);
    top.wind.image = kImageCount - 1;
    CHECK(ValidateOk(top, cat));
}

TEST(LevelShadow, ValidateTrees)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    { // Declared batches need a matching tree vector.
        Stream s = MakeValidStream(cat);
        s.cascades[0].trees.clear();
        CHECK(!ValidateOk(s, cat));
    }
    { // Instance rows must be nonempty and finite.
        Stream s = MakeValidStream(cat);
        s.cascades[0].trees[0].instances.clear();
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[0].trees[0].instances[1].data[7] = nan;
        CHECK(!ValidateOk(s, cat));
    }
    { // An oversized vector and a wrong sum both reject.
        Stream s = MakeValidStream(cat);
        s.cascades[0].trees[0].instances.resize(3);
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[0].treeInstances = 3;
        CHECK(!ValidateOk(s, cat));
    }
    { // Every tree draw must rederive via selectTree.
        Stream s = MakeValidStream(cat);
        s.cascades[0].trees[0].kind = TreeMode::Branch;
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[0].trees[0].kind = static_cast<TreeMode>(9);
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[0].trees[0].draw.image = kImageCount;
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[0].trees[0].draw.stride = 12;
        CHECK(!ValidateOk(s, cat));
    }
    { // Ordinal merge: collisions, gaps and unordered trees reject.
        Stream s = MakeValidStream(cat);
        s.cascades[0].trees[0].draw.ordinal = 0;
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[0].trees[0].draw.ordinal = 3;
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[1].treeBatches = 2;
        s.cascades[1].treeInstances = 2;
        s.cascades[1].trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 2, 1));
        s.cascades[1].trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 2, 1));
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[1].treeBatches = 2;
        s.cascades[1].treeInstances = 2;
        s.cascades[1].trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 3, 1));
        s.cascades[1].trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 2, 1));
        CHECK(!ValidateOk(s, cat));
        s = MakeValidStream(cat);
        s.cascades[1].treeBatches = 2;
        s.cascades[1].treeInstances = 2;
        s.cascades[1].trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 2, 1));
        s.cascades[1].trees.push_back(MakeTree(cat, 8, 1, TreeMode::Branch, kCutoutImage, kCutoutRef, 3, 1));
        CHECK(ValidateOk(s, cat));
    }
}

Stream MakeNoWindStream(const Catalog& cat)
{
    Stream s = MakeValidStream(cat);
    s.wind.none = true;
    s.wind.image = UINT32_MAX;
    return s;
}

// The three wind states of M4 A2: a real image, none needed, and missing.
TEST(LevelShadow, ValidateNoWindNeeded)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(ValidateOk(MakeNoWindStream(cat), cat)); // one trunk batch
    CHECK(level_shadow::validatePublished(MakeNoWindStream(cat), cat, kImageCount));
    { // No tree at all.
        Stream s = MakeNoWindStream(cat);
        s.cascades[0].trees.clear();
        s.cascades[0].treeBatches = 0;
        s.cascades[0].treeInstances = 0;
        s.cascades[0].statics[1].ordinal = 1; // close the gap the tree left
        CHECK(ValidateOk(s, cat));
    }
    { // A branch crown samples the waves image.
        Stream s = MakeNoWindStream(cat);
        s.cascades[1].treeBatches = 1;
        s.cascades[1].treeInstances = 1;
        s.cascades[1].trees.push_back(MakeTree(cat, 8, 1, TreeMode::Branch, kCutoutImage, kCutoutRef, 2, 1));
        CHECK(!ValidateOk(s, cat));
        s.wind = TestWind();
        CHECK(ValidateOk(s, cat)); // the same draws after a level with wind
    }
    { // Missing: no image and not declared as none.
        Stream s = MakeNoWindStream(cat);
        s.wind.none = false;
        CHECK(!ValidateOk(s, cat));
    }
    { // Malformed: none with an image, or with a bad word.
        Stream s = MakeNoWindStream(cat);
        s.wind.image = kWindImage;
        CHECK(!ValidateOk(s, cat));
        s = MakeNoWindStream(cat);
        s.wind.setup[2] = nan;
        CHECK(!ValidateOk(s, cat));
    }
    { // A disabled stream carries no wind state.
        Stream s{};
        s.wind.none = true;
        CHECK(!ValidateOk(s, cat));
    }
}

TEST(LevelShadow, ValidateEmptySunCascades)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    for (uint32_t empty = 0; empty < 3; ++empty) {
        Stream s = MakeValidStream(cat);
        s.emptyCascades = true;
        level_shadow::Cascade& c = s.cascades[empty];
        c.statics.clear();
        c.trees.clear();
        c.treeBatches = 0;
        c.treeInstances = 0;
        CHECK(ValidateOk(s, cat));
        CHECK(level_shadow::validatePublished(s, cat, kImageCount));
        s.emptyCascades = false; // hybrid keeps the sun-only rule
        CHECK(!ValidateOk(s, cat));
        CHECK(!level_shadow::validatePublished(s, cat, kImageCount));
    }
    Stream all = MakeValidStream(cat);
    all.emptyCascades = true;
    for (level_shadow::Cascade& c : all.cascades) {
        c.statics.clear();
        c.trees.clear();
        c.treeBatches = 0;
        c.treeInstances = 0;
    }
    CHECK(ValidateOk(all, cat));
    // Its transform is still checked.
    all.cascades[2].transform[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!ValidateOk(all, cat));
}

Stream MakePublishedModelStream(const Catalog& cat)
{
    Stream s = MakeValidStream(cat);
    auto mesh = MakeModelMesh();
    s.cascades[1].models.push_back(MakeModelDraw(mesh, s.cascades[1].transform, 2));
    s.cascades[1].models.push_back(MakeModelSkinnedDraw(s.cascades[1].transform, 3));
    s.cascades[1].dynamic = 2;
    return s;
}

bool ValidatePublishedOk(const Stream& s, const Catalog& cat)
{
    return level_shadow::validatePublished(s, cat, kImageCount);
}

TEST(LevelShadow, ValidatePublishedAgreesOnGoodStreams)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    // Good streams validate identically on both paths: the published O(1)
    // model check is exact when the payload was sealed at publication.
    CHECK(ValidatePublishedOk(MakePublishedModelStream(cat), cat));
    Stream off{};
    CHECK(level_shadow::validate(off, cat, kImageCount));
    CHECK(ValidatePublishedOk(off, cat));
}

TEST(LevelShadow, ValidateFullRejectsForgedStalePayload)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    // Forged stale payload: vertex content mutated after the hash was
    // sealed. The full path rehashes the whole immutable mesh and fails
    // closed; the published path skips that rescan by design (the rehash
    // ran at publication and on first registration), so it still accepts.
    auto stale = MakeModelMesh();
    stale->vb[0].position[0] += 2.f;
    Stream s = MakeValidStream(cat);
    s.cascades[1].models.push_back(MakeModelDraw(stale, s.cascades[1].transform, 2));
    s.cascades[1].dynamic = 1;
    CHECK(!ValidateOk(s, cat));
    CHECK(ValidatePublishedOk(s, cat));
}

TEST(LevelShadow, ValidatePublishedRejectsBadModelPayloads)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Stream base = MakeValidStream(cat);
    const float (&xf)[16] = base.cascades[1].transform;
    // Every forgery below must fail closed on both paths: the published
    // check keeps the full window, metadata, palette, matrix and count
    // rules, skipping only the vertex and hash rescans.
    auto forged = [&](ModelDraw d) {
        Stream s = MakeValidStream(cat);
        s.cascades[1].models.push_back(d);
        s.cascades[1].dynamic = 1;
        return !ValidateOk(s, cat) && !ValidatePublishedOk(s, cat);
    };
    { // Selected index window: overrun, unaligned count, short vertices,
      // and a selected index past the vertex count.
        auto m = MakeModelMesh();
        ModelDraw d = MakeModelDraw(m, xf, 2);
        d.first = 10;
        CHECK(forged(d));
        d = MakeModelDraw(m, xf, 2);
        d.count = 4;
        CHECK(forged(d));
        d = MakeModelDraw(m, xf, 2);
        d.vertices = 3;
        CHECK(forged(d));
        d = MakeModelDraw(m, xf, 2);
        d.count = 9;
        CHECK(forged(d));
    }
    { // Immutable metadata: zero hash, too many influences, cached joint.
        auto m = MakeModelMesh();
        ModelDraw d = MakeModelDraw(m, xf, 2);
        m->hash = 0;
        CHECK(forged(d));
        m = MakeModelMesh();
        d = MakeModelDraw(m, xf, 2);
        m->influences = 5;
        CHECK(forged(d));
        m = MakeModelMesh();
        d = MakeModelDraw(m, xf, 2);
        m->maxJoint = 5;
        CHECK(forged(d));
    }
    { // Matrices: non-finite objectWorld, non-affine world, stale wvp.
        auto m = MakeModelMesh();
        ModelDraw d = MakeModelDraw(m, xf, 2);
        d.objectWorld[0] = std::numeric_limits<float>::quiet_NaN();
        CHECK(forged(d));
        d = MakeModelDraw(m, xf, 2);
        d.world[15] = 0.f;
        CHECK(forged(d));
        d = MakeModelDraw(m, xf, 2);
        d.wvp[12] += 1.f;
        CHECK(forged(d));
        d = MakeModelSkinnedDraw(xf, 2);
        d.palette.clear();
        CHECK(forged(d));
        d = MakeModelDraw(m, xf, 2);
        level_skin::Bone bone{};
        d.palette.push_back(bone);
        CHECK(forged(d));
    }
    { // Model lod/type and the pending count rule hold on both paths.
        auto m = MakeModelMesh();
        ModelDraw d = MakeModelDraw(m, xf, 2);
        d.lod = 0.05f;
        CHECK(forged(d));
        d = MakeModelDraw(m, xf, 2);
        d.type = 3;
        CHECK(forged(d));
        Stream s = MakeValidStream(cat);
        s.cascades[1].models.push_back(MakeModelDraw(m, s.cascades[1].transform, 2));
        s.cascades[1].dynamic = 2;
        CHECK(!ValidateOk(s, cat));
        CHECK(!ValidatePublishedOk(s, cat));
    }
    { // Stream-level rules agree too: a non-finite cascade transform and
      // a bad wind image fail on both paths.
        Stream s = MakePublishedModelStream(cat);
        s.cascades[1].transform[0] = std::numeric_limits<float>::infinity();
        CHECK(!ValidateOk(s, cat));
        CHECK(!ValidatePublishedOk(s, cat));
        s = MakePublishedModelStream(cat);
        s.wind.image = kImageCount;
        CHECK(!ValidateOk(s, cat));
        CHECK(!ValidatePublishedOk(s, cat));
    }
}

bool ValidateDrawsOk(const Cascade& c, const Catalog& cat, bool inspect = true)
{
    return level_shadow::validateDraws(c, cat, kImageCount, inspect);
}

TEST(LevelShadow, ValidateDrawsEmptyGraph)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    // A zeroed cascade is finite with all counts zero: the shared graph
    // check accepts it, and so does the sun path.
    CHECK(ValidateDrawsOk(Cascade{}, cat));
    Stream s = MakeValidStream(cat);
    s.cascades[1].statics.clear();
    CHECK(ValidateDrawsOk(s.cascades[1], cat));
    CHECK(!ValidateOk(s, cat));
    // An unready catalog fails even the empty graph standalone.
    CHECK(!level_shadow::validateDraws(Cascade{}, Catalog{}, kImageCount, true));
}

TEST(LevelShadow, ValidateDrawsPerspectiveVsSun)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    // Finite but non-orthographic (perspective-style) projection: local
    // graphs accept it, the sun fit rejects it.
    Stream s = MakeValidStream(cat);
    Cascade& c = s.cascades[1];
    for (int i = 0; i < 16; ++i)
        c.transform[i] = 0;
    c.transform[0] = 1.f;
    c.transform[5] = 1.f;
    c.transform[10] = 0.5f;
    c.transform[11] = -1.f;
    c.transform[14] = -0.5f;
    CHECK(ValidateDrawsOk(c, cat));
    CHECK(!ValidateOk(s, cat));
    // A non-finite word fails the shared finiteness gate too.
    s = MakeValidStream(cat);
    s.cascades[1].transform[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!ValidateDrawsOk(s.cascades[1], cat));
    CHECK(!ValidateOk(s, cat));
}

TEST(LevelShadow, ValidateDrawsTreesOnly)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Cascade c{};
    Ortho(c.transform, level_shadow::kCascadeSpans[0]);
    c.treeBatches = 2;
    c.treeInstances = 2;
    c.trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 0, 1));
    c.trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 1, 1));
    CHECK(ValidateDrawsOk(c, cat));
    // The sun path accepts it only when the producer allows empty cascades.
    Stream s = MakeValidStream(cat);
    s.cascades[0] = c;
    CHECK(!ValidateOk(s, cat));
    s.emptyCascades = true;
    CHECK(ValidateOk(s, cat));
}

TEST(LevelShadow, ValidateDrawsModelsOnly)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    Cascade c{};
    Ortho(c.transform, level_shadow::kCascadeSpans[0]);
    auto mesh = MakeModelMesh();
    c.models.push_back(MakeModelDraw(mesh, c.transform, 0));
    c.models.push_back(MakeModelDraw(mesh, c.transform, 1));
    c.dynamic = 2;
    CHECK(ValidateDrawsOk(c, cat));
    Stream s = MakeValidStream(cat);
    s.cascades[0] = c;
    CHECK(!ValidateOk(s, cat));
    s.emptyCascades = true;
    CHECK(ValidateOk(s, cat));
}

TEST(LevelShadow, ValidateDrawsMixedDense)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    // Statics own ordinals 0 and 2 with a tree interleaved at 1, then two
    // models continue at 3 and 4: valid under both inspect depths.
    Cascade c{};
    Ortho(c.transform, level_shadow::kCascadeSpans[0]);
    Static a{}, b{};
    CHECK(SelectOk(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, 0, a));
    CHECK(SelectOk(cat, 1, 1.f, Mode::Opaque, kSentinelImage, 0, 2, b));
    c.statics.push_back(a);
    c.statics.push_back(b);
    c.treeBatches = 1;
    c.treeInstances = 1;
    c.trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 1, 1));
    auto mesh = MakeModelMesh();
    c.models.push_back(MakeModelDraw(mesh, c.transform, 3));
    c.models.push_back(MakeModelDraw(mesh, c.transform, 4));
    c.dynamic = 2;
    CHECK(ValidateDrawsOk(c, cat, true));
    CHECK(ValidateDrawsOk(c, cat, false));
}

TEST(LevelShadow, ValidateDrawsRejectsMalformed)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto mesh = MakeModelMesh();
    { // Pending count without a matching stored model vector.
        Cascade c{};
        Ortho(c.transform, level_shadow::kCascadeSpans[0]);
        c.models.push_back(MakeModelDraw(mesh, c.transform, 0));
        c.dynamic = 2;
        CHECK(!ValidateDrawsOk(c, cat));
        c.models.push_back(MakeModelDraw(mesh, c.transform, 1));
        c.dynamic = 1;
        CHECK(!ValidateDrawsOk(c, cat));
    }
    { // Tree counts must stay zero-iff-zero with an exact instance sum.
        Cascade c{};
        Ortho(c.transform, level_shadow::kCascadeSpans[0]);
        c.treeBatches = 1;
        c.treeInstances = 0;
        CHECK(!ValidateDrawsOk(c, cat));
        c.treeBatches = 0;
        c.treeInstances = 1;
        c.trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 0, 1));
        CHECK(!ValidateDrawsOk(c, cat));
    }
    { // A static gap with no tree covering ordinal 1 rejects.
        Cascade c{};
        Ortho(c.transform, level_shadow::kCascadeSpans[0]);
        Static a{}, b{};
        CHECK(SelectOk(cat, 0, 1.f, Mode::Opaque, kSentinelImage, 0, 0, a));
        CHECK(SelectOk(cat, 1, 1.f, Mode::Opaque, kSentinelImage, 0, 2, b));
        c.statics.push_back(a);
        c.statics.push_back(b);
        CHECK(!ValidateDrawsOk(c, cat));
    }
    { // Non-finite instance rows reject.
        Cascade c{};
        Ortho(c.transform, level_shadow::kCascadeSpans[0]);
        c.treeBatches = 1;
        c.treeInstances = 1;
        c.trees.push_back(MakeTree(cat, 7, -1, TreeMode::Trunk, kSentinelImage, 0, 0, 1));
        c.trees[0].instances[0].data[7] = nan;
        CHECK(!ValidateDrawsOk(c, cat));
    }
    { // A standalone unready catalog rejects an otherwise valid graph.
        Cascade c{};
        Ortho(c.transform, level_shadow::kCascadeSpans[0]);
        c.models.push_back(MakeModelDraw(mesh, c.transform, 0));
        c.dynamic = 1;
        CHECK(!level_shadow::validateDraws(c, Catalog{}, kImageCount, true));
    }
}
} // namespace

// M4 A2: local and wet graphs refuse a branch crown on a level with no wind.
TEST(LevelShadowM4, BranchWithoutWindIsRefusedOnlyWithNoneSet)
{
    level_shadow::Cascade c{};
    level_shadow::Wind wind{};
    wind.none = true;
    CHECK(!level_shadow::branchWithoutWind(c, wind));
    c.trees.push_back({});
    c.trees.back().kind = level_shadow::TreeMode::Trunk;
    CHECK(!level_shadow::branchWithoutWind(c, wind));
    c.trees.push_back({});
    c.trees.back().kind = level_shadow::TreeMode::Branch;
    CHECK(level_shadow::branchWithoutWind(c, wind));
    wind.none = false;
    CHECK(!level_shadow::branchWithoutWind(c, wind));
}
