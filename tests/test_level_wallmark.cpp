#include "mini_test.h"

#include "../ogsr_engine/Include/level_wallmark.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

// CPU-only tests for the portable wallmark contract in level_wallmark.h:
// select() over the full-range and progressive normal-only geometry gates
// (visual type, window choice from renderLod, shader id, texture material
// slot 0, image range, the exact stride-32 static layout at both UV offsets,
// reference ranges and declared byte sizes, ordinal cap and distance), every
// rejection leaving the output untouched, and validate() over disabled
// streams (zero fields, independent catalogs), active streams (generation,
// catalog readiness, finite eye, unit direction tolerance, draw cap, dense
// ordinals, nondecreasing distances, an empty active list, exact
// rederivation of every field including the stored lod). No D3D/device/game
// state.
// Tests by DeepSeek V4.1 Flash Free (OpenCode, T3 Code).

namespace
{
using Catalog = level_catalog::Catalog;
using TextureCatalog = level_texture::Catalog;
using level_wallmark::Draw;
using level_wallmark::Stream;

constexpr uint32_t kGoodVisual = 0;
constexpr uint32_t kUv24Visual = 1;
constexpr uint32_t kNoUvVisual = 2;
constexpr uint32_t kProgressiveVisual = 3;
constexpr uint32_t kTreeVisual = 4;
constexpr uint32_t kShaderZeroVisual = 5;
constexpr uint32_t kEmptyMaterialVisual = 6;
constexpr uint32_t kAlternateOnlyVisual = 7;
constexpr uint32_t kBothGeometryVisual = 8;
constexpr uint32_t kOrphanMaterialVisual = 9;
constexpr uint32_t kWrongTypeVisual = 10;
constexpr uint32_t kProgressiveBothVisual = 11;
constexpr uint32_t kFullWithWindowsVisual = 12;
constexpr uint32_t kProgressiveNoWindowsVisual = 13;
constexpr uint32_t kProgressiveAlternateOnlyVisual = 14;
constexpr uint32_t kMaterialId = 1;
constexpr uint32_t kImage = 2;

level_geometry::VertexLayout WallLayout(uint32_t verts, uint16_t uvOffset)
{
    level_geometry::VertexLayout l{};
    l.stride = 32;
    l.vertexCount = verts;
    l.elementCount = 5;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    l.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    l.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    l.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    l.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, uvOffset};
    return l;
}

level_geometry::VertexLayout NoUvLayout(uint32_t verts)
{
    level_geometry::VertexLayout l = WallLayout(verts, 28);
    l.elementCount = 4; // position + normal + tangent + binormal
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

level_geometry::GeometryRef MakeRef(uint32_t vb, uint32_t ib, uint32_t lodCount = 0)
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

// Visuals: 0 good (UV28), 1 good (UV24), 2 no UV0, 3 progressive type 2,
// 4 tree type 7, 5 shaderId 0, 6 texture material without slot 0, 7 alternate
// geometry only, 8 both sets (normal uses the UV24 buffer, alternate the
// 12-byte one), 9 shader outside the texture material table, 10 unsupported
// type 1, 11 progressive with both sets, 12 full range with a window table,
// 13 progressive without windows, 14 progressive with alternate geometry only.
bool MakeCatalog(Catalog& cat)
{
    const std::vector<unsigned char> vb(8 * 32, 0);
    const std::vector<unsigned char> alt(8 * 12, 0);
    const std::vector<unsigned char> ib(12 * 2, 0);
    const uint64_t vbHash = level_catalog::Fnv1a64::hashBytes(vb.data(), static_cast<uint32_t>(vb.size()));
    const uint64_t altHash = level_catalog::Fnv1a64::hashBytes(alt.data(), static_cast<uint32_t>(alt.size()));
    const uint64_t ibHash = level_catalog::Fnv1a64::hashBytes(ib.data(), static_cast<uint32_t>(ib.size()));

    if (!cat.begin(true) || !cat.beginShaders(4) ||
        !cat.addShader(0, "wm_reserved") || !cat.addShader(1, "wm_base") ||
        !cat.addShader(2, "wm_noimage") || !cat.addShader(3, "wm_orphan") ||
        !cat.beginVertexBuffers(false, 3) || !cat.beginVertexBuffers(true, 1) ||
        !cat.addVertexBuffer(false, 0, WallLayout(8, 28), vb.data(), static_cast<uint32_t>(vb.size()), true, vbHash) ||
        !cat.addVertexBuffer(false, 1, WallLayout(8, 24), vb.data(), static_cast<uint32_t>(vb.size()), true, vbHash) ||
        !cat.addVertexBuffer(false, 2, NoUvLayout(8), vb.data(), static_cast<uint32_t>(vb.size()), true, vbHash) ||
        !cat.addVertexBuffer(true, 0, AlternateLayout(8), alt.data(), static_cast<uint32_t>(alt.size()), true, altHash) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 1) ||
        !cat.addIndexBuffer(false, 0, 12, ib.data(), static_cast<uint32_t>(ib.size()), true, ibHash) ||
        !cat.addIndexBuffer(true, 0, 12, ib.data(), static_cast<uint32_t>(ib.size()), true, ibHash) ||
        !cat.beginGlobalSWIs(0))
        return false;

    // Slide windows: offset, triangle count, vertex count. Every window plus
    // half of the mark fits the 8-vertex / 12-index reference.
    const level_catalog::SlideWindow wins3[3] = {{0, 2, 5}, {6, 1, 6}, {9, 1, 3}};
    const level_catalog::SlideWindow wins1[1] = {{0, 2, 5}};

    level_catalog::VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
    v.shaderId = kMaterialId;
    v.normal.ref = MakeRef(0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kUv24Visual;
    v.normal.ref = MakeRef(1, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kNoUvVisual;
    v.normal.ref = MakeRef(2, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kProgressiveVisual;
    v.type = 2;
    v.normal.ref = MakeRef(0, 0, 3);
    if (!cat.addVisual(v, wins3, 3, nullptr, 0))
        return false;

    v.levelIndex = kTreeVisual;
    v.type = 7;
    v.normal.ref = MakeRef(0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kShaderZeroVisual;
    v.type = 0;
    v.shaderId = 0;
    v.normal.ref = MakeRef(0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kEmptyMaterialVisual;
    v.shaderId = 2;
    v.normal.ref = MakeRef(0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kAlternateOnlyVisual;
    v.shaderId = kMaterialId;
    v.normal.ref = level_geometry::GeometryRef{};
    v.alternate.ref = MakeRef(0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kBothGeometryVisual;
    v.normal.ref = MakeRef(1, 0);
    v.alternate.ref = MakeRef(0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kOrphanMaterialVisual;
    v.normal.ref = MakeRef(0, 0);
    v.alternate.ref = level_geometry::GeometryRef{};
    v.shaderId = 3;
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kWrongTypeVisual;
    v.shaderId = kMaterialId;
    v.type = 1;
    v.normal.ref = MakeRef(0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kProgressiveBothVisual;
    v.type = 2;
    v.normal.ref = MakeRef(1, 0, 3);
    v.alternate.ref = MakeRef(0, 0, 1);
    if (!cat.addVisual(v, wins3, 3, wins1, 1))
        return false;

    v.levelIndex = kFullWithWindowsVisual;
    v.type = 0;
    v.normal.ref = MakeRef(0, 0, 1);
    v.alternate.ref = level_geometry::GeometryRef{};
    if (!cat.addVisual(v, wins1, 1, nullptr, 0))
        return false;

    v.levelIndex = kProgressiveNoWindowsVisual;
    v.type = 2;
    v.normal.ref = MakeRef(0, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    v.levelIndex = kProgressiveAlternateOnlyVisual;
    v.type = 2;
    v.normal.ref = level_geometry::GeometryRef{};
    v.alternate.ref = MakeRef(0, 0, 1);
    if (!cat.addVisual(v, nullptr, 0, wins1, 1))
        return false;

    return cat.finalize();
}

// Materials: 0 empty, 1 slot 0 = kImage, 2 empty (the no-image visual).
void MakeTextures(TextureCatalog& tex)
{
    tex.names = {"wm_base", "wm_bump", "wm_detail"};
    tex.materials.assign(3, level_texture::Material{});
    tex.materials[1].family = "wallmark";
    tex.materials[1].textures = {kImage};
    tex.ready = true;
}

Draw Sentinel()
{
    Draw d{};
    d.ordinal = 0xDEADBEEFu;
    d.visual = 11u;
    d.material = 13u;
    d.vb = 17u;
    d.ib = 19u;
    d.stride = 23u;
    d.baseVertex = 29u;
    d.vertexCount = 31u;
    d.firstIndex = 37u;
    d.indexCount = 41u;
    d.image = 43u;
    d.uvOffset = 77u;
    d.distance2 = 3.14f;
    d.lod = 5;
    return d;
}

bool SameAsSentinel(const Draw& d)
{
    const Draw ref = Sentinel();
    return d.ordinal == ref.ordinal && d.visual == ref.visual && d.material == ref.material && d.vb == ref.vb &&
           d.ib == ref.ib && d.stride == ref.stride && d.baseVertex == ref.baseVertex &&
           d.vertexCount == ref.vertexCount && d.firstIndex == ref.firstIndex && d.indexCount == ref.indexCount &&
           d.image == ref.image && d.uvOffset == ref.uvOffset && d.distance2 == ref.distance2 && d.lod == ref.lod;
}

void SetEye(Stream& s, float x, float y, float z)
{
    s.eye[0] = x;
    s.eye[1] = y;
    s.eye[2] = z;
}

void SetDirection(Stream& s, float x, float y, float z)
{
    s.direction[0] = x;
    s.direction[1] = y;
    s.direction[2] = z;
}

// Sets a valid perspective viewProjection matrix (finite, non-degenerate,
// fourth column XYZ length ~1, W ~ 1).
void SetViewProjection(Stream& s)
{
    // Simple orthographic-like matrix that passes validation:
    // fourth column (indices 3, 7, 11, 15) = (0, 0, 1, 1)
    // This gives colLen = 1.0 and W = 1.0.
    float m[16] = {
        1.f, 0.f, 0.f, 0.f,
        0.f, 1.f, 0.f, 0.f,
        0.f, 0.f, 1.f, 1.f,
        0.f, 0.f, 0.f, 1.f
    };
    std::memcpy(s.viewProjection, m, sizeof(m));
}

// Three accepted draws with a repeated distance (ties are allowed), the UV24
// visual in the middle and a progressive draw last.
bool MakeGoodStream(const Catalog& cat, const TextureCatalog& tex, Stream& s)
{
    s.active = true;
    s.generation = 7;
    SetEye(s, 1.f, 2.f, 3.f);
    SetDirection(s, 0.f, 0.f, 1.f);
    SetViewProjection(s);
    s.draws.assign(3, Draw{});
    return level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, 1.f, 0.5f, s.draws[0]) &&
           level_wallmark::select(cat, tex, 1, kUv24Visual, kImage, 1.f, 0.5f, s.draws[1]) &&
           level_wallmark::select(cat, tex, 2, kProgressiveVisual, kImage, 4.f, 0.25f, s.draws[2]);
}
} // namespace

TEST(level_wallmark, SelectsFullNormalDrawUv28)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(level_wallmark::select(cat, tex, 7, kGoodVisual, kImage, 4.5f, 0.5f, d));
    CHECK_EQ(d.ordinal, 7u);
    CHECK_EQ(d.visual, kGoodVisual);
    CHECK_EQ(d.material, kMaterialId);
    CHECK_EQ(d.vb, 0u);
    CHECK_EQ(d.ib, 0u);
    CHECK_EQ(d.stride, 32u);
    CHECK_EQ(d.baseVertex, 0u);
    CHECK_EQ(d.vertexCount, 8u);
    CHECK_EQ(d.firstIndex, 0u);
    CHECK_EQ(d.indexCount, 12u);
    CHECK_EQ(d.image, kImage);
    CHECK_EQ(d.uvOffset, 28u);
    CHECK(d.distance2 == 4.5f);
    CHECK_EQ(d.lod, -1);
}

TEST(level_wallmark, SelectsUv24Layout)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(level_wallmark::select(cat, tex, 0, kUv24Visual, kImage, 0.f, 1.f, d));
    CHECK_EQ(d.visual, kUv24Visual);
    CHECK_EQ(d.vb, 1u);
    CHECK_EQ(d.uvOffset, 24u);
    CHECK_EQ(d.stride, 32u);
    CHECK_EQ(d.lod, -1);
}

TEST(level_wallmark, PrefersNormalGeometryOverAlternate)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(level_wallmark::select(cat, tex, 0, kBothGeometryVisual, kImage, 0.f, 0.5f, d));
    CHECK_EQ(d.vb, 1u); // the UV24 normal buffer, never the 12-byte alternate one
    CHECK_EQ(d.stride, 32u);
    CHECK_EQ(d.uvOffset, 24u);
}

TEST(level_wallmark, SelectsProgressiveWindow)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    // calcLOD with count 3: floor((1-renderLod) * 2 + 0.5).
    Draw d = Sentinel();
    CHECK(level_wallmark::select(cat, tex, 0, kProgressiveVisual, kImage, 0.f, 1.f, d));
    CHECK_EQ(d.lod, 0);
    CHECK_EQ(d.baseVertex, 0u);
    CHECK_EQ(d.vertexCount, 5u);
    CHECK_EQ(d.firstIndex, 0u);
    CHECK_EQ(d.indexCount, 6u);
    CHECK_EQ(d.stride, 32u);
    CHECK_EQ(d.uvOffset, 28u);

    d = Sentinel();
    CHECK(level_wallmark::select(cat, tex, 0, kProgressiveVisual, kImage, 0.f, 0.75f, d));
    CHECK_EQ(d.lod, 1);
    CHECK_EQ(d.vertexCount, 6u);
    CHECK_EQ(d.firstIndex, 6u);
    CHECK_EQ(d.indexCount, 3u);

    d = Sentinel();
    CHECK(level_wallmark::select(cat, tex, 0, kProgressiveVisual, kImage, 0.f, 0.5f, d));
    CHECK_EQ(d.lod, 1);

    d = Sentinel();
    CHECK(level_wallmark::select(cat, tex, 0, kProgressiveVisual, kImage, 0.f, 0.f, d));
    CHECK_EQ(d.lod, 2);
    CHECK_EQ(d.vertexCount, 3u);
    CHECK_EQ(d.firstIndex, 9u);
    CHECK_EQ(d.indexCount, 3u);

    // A quiet renderLod still floors to the coarsest window.
    d = Sentinel();
    CHECK(level_wallmark::select(cat, tex, 0, kProgressiveVisual, kImage, 0.f, 0.1f, d));
    CHECK_EQ(d.lod, 2);
}

TEST(level_wallmark, ProgressiveIgnoresAlternateGeometry)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(level_wallmark::select(cat, tex, 0, kProgressiveBothVisual, kImage, 0.f, 1.f, d));
    CHECK_EQ(d.vb, 1u); // the normal UV24 buffer
    CHECK_EQ(d.ib, 0u);
    CHECK_EQ(d.stride, 32u);
    CHECK_EQ(d.uvOffset, 24u);
    CHECK_EQ(d.lod, 0);
}

TEST(level_wallmark, RejectsTypeMismatchedWindows)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    // A full-range visual may not carry a window table.
    CHECK(!level_wallmark::select(cat, tex, 0, kFullWithWindowsVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
    // A progressive visual needs a nonempty, consistent window table.
    CHECK(!level_wallmark::select(cat, tex, 0, kProgressiveNoWindowsVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
    // Progressive visuals never fall back to alternate geometry.
    CHECK(!level_wallmark::select(cat, tex, 0, kProgressiveAlternateOnlyVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, RejectsBadSlideWindow)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    const uint32_t begin = cat.visuals[kProgressiveVisual].normal.windowBegin;
    Draw d = Sentinel();

    Catalog zeroTris = cat;
    zeroTris.windows[begin + 1u].num_tris = 0;
    CHECK(!level_wallmark::select(zeroTris, tex, 0, kProgressiveVisual, kImage, 0.f, 0.5f, d));

    Catalog zeroVerts = cat;
    zeroVerts.windows[begin + 1u].num_verts = 0;
    CHECK(!level_wallmark::select(zeroVerts, tex, 0, kProgressiveVisual, kImage, 0.f, 0.5f, d));

    Catalog pastIndices = cat;
    pastIndices.windows[begin + 1u].offset = 10; // 10 + 3 > 12
    CHECK(!level_wallmark::select(pastIndices, tex, 0, kProgressiveVisual, kImage, 0.f, 0.5f, d));

    Catalog pastVerts = cat;
    pastVerts.windows[begin + 1u].num_verts = 9;
    CHECK(!level_wallmark::select(pastVerts, tex, 0, kProgressiveVisual, kImage, 0.f, 0.5f, d));

    Catalog countMismatch = cat;
    countMismatch.visuals[kProgressiveVisual].normal.windowCount = 2; // ref.lodCount stays 3
    CHECK(!level_wallmark::select(countMismatch, tex, 0, kProgressiveVisual, kImage, 0.f, 0.5f, d));

    Catalog lodCountMismatch = cat;
    lodCountMismatch.visuals[kProgressiveVisual].normal.ref.lodCount = 2;
    CHECK(!level_wallmark::select(lodCountMismatch, tex, 0, kProgressiveVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, RejectsOrdinalAtCap)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(!level_wallmark::select(cat, tex, level_wallmark::kMaxDraws, kGoodVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
    CHECK(level_wallmark::select(cat, tex, level_wallmark::kMaxDraws - 1u, kGoodVisual, kImage, 0.f, 0.5f, d));
    CHECK_EQ(d.ordinal, level_wallmark::kMaxDraws - 1u);
}

TEST(level_wallmark, RejectsInvalidDistanceAndRenderLod)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    Draw d = Sentinel();
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, nan, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, inf, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, -inf, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, -1.f, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, -0.5f, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, 0.f, nan, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, 0.f, inf, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, 0.f, -0.01f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, 0.f, 1.01f, d));
    // The renderLod gate applies to both visual types.
    CHECK(!level_wallmark::select(cat, tex, 0, kProgressiveVisual, kImage, 0.f, nan, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kProgressiveVisual, kImage, 0.f, 1.5f, d));
    CHECK(SameAsSentinel(d));
    CHECK(level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, 0.f, 0.f, d));
    CHECK(d.distance2 == 0.f);
    CHECK(level_wallmark::select(cat, tex, 0, kGoodVisual, kImage, 0.f, 1.f, d));
}

TEST(level_wallmark, RejectsUnreadyCatalogs)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    Catalog notReady = cat;
    notReady.ready = false;
    CHECK(!level_wallmark::select(notReady, tex, 0, kGoodVisual, kImage, 0.f, 0.5f, d));
    Catalog notNative = cat;
    notNative.nativeMode = false;
    CHECK(!level_wallmark::select(notNative, tex, 0, kGoodVisual, kImage, 0.f, 0.5f, d));
    TextureCatalog texturesNotReady = tex;
    texturesNotReady.ready = false;
    CHECK(!level_wallmark::select(cat, texturesNotReady, 0, kGoodVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, RejectsUnknownOrForeignVisual)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(!level_wallmark::select(cat, tex, 0, static_cast<uint32_t>(cat.visuals.size()), kImage, 0.f, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, 0xFFFFFFFFu, kImage, 0.f, 0.5f, d));
    Catalog forged = cat;
    forged.visuals[kGoodVisual].levelIndex = 99u;
    CHECK(!level_wallmark::select(forged, tex, 0, kGoodVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, RejectsNonFullVisualTypes)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(!level_wallmark::select(cat, tex, 0, kTreeVisual, kImage, 0.f, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kWrongTypeVisual, kImage, 0.f, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kNoUvVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, RejectsShaderZeroAndUnmatchedMaterials)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(!level_wallmark::select(cat, tex, 0, kShaderZeroVisual, kImage, 0.f, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kEmptyMaterialVisual, kImage, 0.f, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kOrphanMaterialVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, RejectsImageOutsideTextureSlotZero)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, kImage + 1u, 0.f, 0.5f, d));
    CHECK(!level_wallmark::select(cat, tex, 0, kGoodVisual, 0u, 0.f, 0.5f, d));
    TextureCatalog texturesOutOfRange = tex;
    texturesOutOfRange.materials[kMaterialId].textures[0] = static_cast<uint32_t>(texturesOutOfRange.names.size());
    CHECK(!level_wallmark::select(cat, texturesOutOfRange, 0, kGoodVisual, kImage, 0.f, 0.5f, d));
    CHECK(!level_wallmark::select(cat, texturesOutOfRange, 0, kGoodVisual,
                                 static_cast<uint32_t>(texturesOutOfRange.names.size()), 0.f, 0.5f, d));
    TextureCatalog emptySlot0 = tex;
    emptySlot0.materials[kMaterialId].textures.clear();
    CHECK(!level_wallmark::select(cat, emptySlot0, 0, kGoodVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, RejectsAlternateOnlyVisual)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(!level_wallmark::select(cat, tex, 0, kAlternateOnlyVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, RejectsInvalidVertexLayouts)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    auto rejectWith = [&](const level_geometry::VertexLayout& layout) {
        Catalog forged = cat;
        forged.normalVBs[0].layout = layout;
        forged.normalVBs[0].byteSize = 8u * layout.stride;
        Draw out = Sentinel();
        CHECK(!level_wallmark::select(forged, tex, 0, kGoodVisual, kImage, 0.f, 0.5f, out));
        CHECK(SameAsSentinel(out));
    };

    rejectWith(WallLayout(8, 20));
    rejectWith(WallLayout(8, 30));
    rejectWith(NoUvLayout(8));

    level_geometry::VertexLayout duplicateUv = WallLayout(8, 28);
    duplicateUv.elementCount = 6;
    duplicateUv.elements[5] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};
    rejectWith(duplicateUv);

    level_geometry::VertexLayout duplicateUvOtherStream = WallLayout(8, 28);
    duplicateUvOtherStream.elementCount = 6;
    duplicateUvOtherStream.elements[5] = {1, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 28};
    rejectWith(duplicateUvOtherStream);

    level_geometry::VertexLayout badStride = WallLayout(8, 28);
    badStride.stride = 24;
    rejectWith(badStride);

    level_geometry::VertexLayout badPosition = WallLayout(8, 28);
    badPosition.elements[0].offset = 4;
    rejectWith(badPosition);

    level_geometry::VertexLayout badNormalType = WallLayout(8, 28);
    badNormalType.elements[1].type = level_geometry::Short2;
    rejectWith(badNormalType);

    level_geometry::VertexLayout badNormalOffset = WallLayout(8, 28);
    badNormalOffset.elements[1].offset = 24;
    rejectWith(badNormalOffset);

    level_geometry::VertexLayout badTangentOffset = WallLayout(8, 28);
    badTangentOffset.elements[2].offset = 20;
    rejectWith(badTangentOffset);

    level_geometry::VertexLayout badBinormalOffset = WallLayout(8, 28);
    badBinormalOffset.elements[3].offset = 24;
    rejectWith(badBinormalOffset);

    level_geometry::VertexLayout badBinormalType = WallLayout(8, 28);
    badBinormalType.elements[3].type = level_geometry::UByte4;
    rejectWith(badBinormalType);

    level_geometry::VertexLayout truncated = WallLayout(8, 28);
    truncated.truncated = true;
    rejectWith(truncated);

    level_geometry::VertexLayout oversized = WallLayout(8, 28);
    oversized.elementCount = level_geometry::maxElements + 1u;
    rejectWith(oversized);

    level_geometry::VertexLayout noVerts = WallLayout(0, 28);
    rejectWith(noVerts);
}

TEST(level_wallmark, RejectsOutOfRangeRefsAndBytes)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    auto rejectWithRef = [&](const level_geometry::GeometryRef& ref) {
        Catalog forged = cat;
        forged.visuals[kGoodVisual].normal.ref = ref;
        Draw out = Sentinel();
        CHECK(!level_wallmark::select(forged, tex, 0, kGoodVisual, kImage, 0.f, 0.5f, out));
        CHECK(SameAsSentinel(out));
    };

    level_geometry::GeometryRef ref = MakeRef(0, 0);
    ref.vBase = 4; // 4 + 8 > 8 vertices
    rejectWithRef(ref);
    ref = MakeRef(0, 0);
    ref.vCount = 9;
    rejectWithRef(ref);
    ref = MakeRef(0, 0);
    ref.vCount = 0;
    rejectWithRef(ref);
    ref = MakeRef(0, 0);
    ref.iBase = 6; // 6 + 12 > 12 indices
    rejectWithRef(ref);
    ref = MakeRef(0, 0);
    ref.iCount = 14;
    rejectWithRef(ref);
    ref = MakeRef(0, 0);
    ref.iCount = 11; // not a whole triangle list
    rejectWithRef(ref);
    ref = MakeRef(0, 0);
    ref.iCount = 0;
    rejectWithRef(ref);
    ref = MakeRef(0, 0);
    ref.vbId = 3; // buffer id outside the normal table
    rejectWithRef(ref);
    ref = MakeRef(0, 0);
    ref.ibId = 1;
    rejectWithRef(ref);

    Catalog shortVertexBytes = cat;
    shortVertexBytes.normalVBs[0].byteSize = 8u * 32u - 1u;
    CHECK(!level_wallmark::select(shortVertexBytes, tex, 0, kGoodVisual, kImage, 0.f, 0.5f, d));
    Catalog shortIndexBytes = cat;
    shortIndexBytes.normalIBs[0].byteSize = 12u * 2u - 1u;
    CHECK(!level_wallmark::select(shortIndexBytes, tex, 0, kGoodVisual, kImage, 0.f, 0.5f, d));
    Catalog emptyContainer = cat;
    emptyContainer.normalVBs[0].layout.vertexCount = 0;
    CHECK(!level_wallmark::select(emptyContainer, tex, 0, kGoodVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, LeavesOutputUntouchedOnFailure)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Draw d = Sentinel();
    CHECK(!level_wallmark::select(cat, tex, level_wallmark::kMaxDraws, kGoodVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
    CHECK(!level_wallmark::select(cat, tex, 0, kTreeVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
    CHECK(!level_wallmark::select(cat, tex, 0, kShaderZeroVisual, kImage, 0.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
    Catalog notReady = cat;
    notReady.ready = false;
    CHECK(!level_wallmark::select(notReady, tex, 0, kGoodVisual, kImage, -2.f, 0.5f, d));
    CHECK(SameAsSentinel(d));
}

TEST(level_wallmark, ZeroDefaultsAndCap)
{
    Stream s{};
    CHECK(!s.active);
    CHECK_EQ(s.generation, 0u);
    CHECK(s.eye[0] == 0.f && s.eye[1] == 0.f && s.eye[2] == 0.f);
    CHECK(s.direction[0] == 0.f && s.direction[1] == 0.f && s.direction[2] == 0.f);
    CHECK(s.draws.empty());

    const Draw d{};
    CHECK_EQ(d.ordinal, 0u);
    CHECK_EQ(d.visual, 0u);
    CHECK_EQ(d.material, 0u);
    CHECK_EQ(d.vb, 0u);
    CHECK_EQ(d.ib, 0u);
    CHECK_EQ(d.stride, 0u);
    CHECK_EQ(d.baseVertex, 0u);
    CHECK_EQ(d.vertexCount, 0u);
    CHECK_EQ(d.firstIndex, 0u);
    CHECK_EQ(d.indexCount, 0u);
    CHECK_EQ(d.image, 0u);
    CHECK_EQ(d.uvOffset, 0u);
    CHECK(d.distance2 == 0.f);
    CHECK_EQ(d.lod, -1);

    const volatile uint32_t cap = level_wallmark::kMaxDraws;
    CHECK_EQ(cap, 4096u);
}

TEST(level_wallmark, AcceptsDisabledStreamWithEmptyCatalogs)
{
    Catalog cat; // not ready, not native
    TextureCatalog tex; // not ready
    const Stream s{};
    CHECK(level_wallmark::validate(s, cat, tex));
    CHECK(level_wallmark::validate(Stream{}, Catalog{}, TextureCatalog{}));
}

TEST(level_wallmark, RejectsDisabledStreamWithData)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s{};
    s.generation = 1;
    CHECK(!level_wallmark::validate(s, cat, tex));
    s.generation = 0;
    s.draws.push_back(Draw{});
    CHECK(!level_wallmark::validate(s, cat, tex));
    s.draws.clear();
    s.eye[1] = 0.5f;
    CHECK(!level_wallmark::validate(s, cat, tex));
    s.eye[1] = 0.f;
    s.direction[2] = 1.f;
    CHECK(!level_wallmark::validate(s, cat, tex));
    s.direction[2] = 0.f;
    CHECK(level_wallmark::validate(s, cat, tex));
    s.active = true; // active still needs a nonzero generation
    CHECK(!level_wallmark::validate(s, cat, tex));
}

TEST(level_wallmark, AcceptsActiveEmptyStream)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    s.active = true;
    s.generation = 11;
    SetEye(s, 3.f, -1.f, 8.f);
    SetDirection(s, 0.f, -1.f, 0.f);
    SetViewProjection(s);
    CHECK(s.draws.empty());
    CHECK(level_wallmark::validate(s, cat, tex));

    // Only the generation, eye and direction rules still apply.
    Stream noGeneration = s;
    noGeneration.generation = 0;
    CHECK(!level_wallmark::validate(noGeneration, cat, tex));
    Stream badEye = s;
    SetEye(badEye, std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f);
    CHECK(!level_wallmark::validate(badEye, cat, tex));
    Catalog notReady = cat;
    notReady.ready = false;
    CHECK(!level_wallmark::validate(s, notReady, tex));
}

TEST(level_wallmark, RejectsActiveWithoutGenerationOrCatalogs)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));
    CHECK(level_wallmark::validate(s, cat, tex));

    Stream noGeneration = s;
    noGeneration.generation = 0;
    CHECK(!level_wallmark::validate(noGeneration, cat, tex));

    Catalog notReady = cat;
    notReady.ready = false;
    CHECK(!level_wallmark::validate(s, notReady, tex));
    Catalog notNative = cat;
    notNative.nativeMode = false;
    CHECK(!level_wallmark::validate(s, notNative, tex));
    TextureCatalog texturesNotReady = tex;
    texturesNotReady.ready = false;
    CHECK(!level_wallmark::validate(s, cat, texturesNotReady));
    CHECK(level_wallmark::validate(s, cat, tex));
}

TEST(level_wallmark, RejectsBadEyeOrDirection)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();

    Stream bad = s;
    SetEye(bad, nan, 2.f, 3.f);
    CHECK(!level_wallmark::validate(bad, cat, tex));
    bad = s;
    SetEye(bad, 1.f, inf, 3.f);
    CHECK(!level_wallmark::validate(bad, cat, tex));
    bad = s;
    SetDirection(bad, 0.f, 0.f, 0.f);
    CHECK(!level_wallmark::validate(bad, cat, tex));
    bad = s;
    SetDirection(bad, 0.f, 0.f, 2.f);
    CHECK(!level_wallmark::validate(bad, cat, tex));
    bad = s;
    SetDirection(bad, 0.f, 0.f, 0.99f); // just outside the 0.001 tolerance
    CHECK(!level_wallmark::validate(bad, cat, tex));
    bad = s;
    SetDirection(bad, 0.f, 0.f, 1.002f);
    CHECK(!level_wallmark::validate(bad, cat, tex));
    bad = s;
    SetDirection(bad, nan, 0.f, 1.f);
    CHECK(!level_wallmark::validate(bad, cat, tex));
    bad = s;
    SetDirection(bad, 0.f, 0.f, 1.0005f); // inside the tolerance
    CHECK(level_wallmark::validate(bad, cat, tex));
    bad = s;
    SetDirection(bad, 0.6f, 0.8f, 0.f); // 0.36 + 0.64 = 1
    CHECK(level_wallmark::validate(bad, cat, tex));
}

// Sets a perspective-like viewProjection with a given fourth column (3,7,11,15).
void SetViewProjectionCustom(Stream& s, float colX, float colY, float colZ, float colW)
{
    float m[16] = {
        1.f, 0.f, 0.f, colX,
        0.f, 1.f, 0.f, colY,
        0.f, 0.f, 1.f, colZ,
        0.f, 0.f, 0.f, colW
    };
    std::memcpy(s.viewProjection, m, sizeof(m));
}

TEST(level_wallmark, AcceptsRealisticViewProjectionTranslations)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));

    // Origin translation: VP[15] = 0
    SetViewProjectionCustom(s, 0.f, 0.f, 1.f, 0.f);
    CHECK(level_wallmark::validate(s, cat, tex));

    // Nonzero translation: VP[15] large negative (camera behind origin)
    SetViewProjectionCustom(s, 0.f, 0.f, 1.f, -1000.f);
    CHECK(level_wallmark::validate(s, cat, tex));

    // Nonzero translation: VP[15] large positive (camera far in front)
    SetViewProjectionCustom(s, 0.f, 0.f, 1.f, 1000.f);
    CHECK(level_wallmark::validate(s, cat, tex));

    // Nonzero XYZ in fourth column with unit length, VP[15] arbitrary
    SetViewProjectionCustom(s, 0.6f, 0.8f, 0.f, -500.f);
    CHECK(level_wallmark::validate(s, cat, tex));
}

TEST(level_wallmark, RejectsNonUnitFourthColumnXYZ)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));

    // XYZ length > 1.001
    SetViewProjectionCustom(s, 1.1f, 0.f, 0.f, 1.f);
    CHECK(!level_wallmark::validate(s, cat, tex));

    // XYZ length < 0.999
    SetViewProjectionCustom(s, 0.5f, 0.f, 0.f, 1.f);
    CHECK(!level_wallmark::validate(s, cat, tex));

    // XYZ length zero
    SetViewProjectionCustom(s, 0.f, 0.f, 0.f, 1.f);
    CHECK(!level_wallmark::validate(s, cat, tex));
}

TEST(level_wallmark, RejectsNonfiniteViewProjection)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();

    // NaN in XYZ of fourth column
    SetViewProjectionCustom(s, nan, 0.f, 1.f, 1.f);
    CHECK(!level_wallmark::validate(s, cat, tex));
    SetViewProjectionCustom(s, 0.f, nan, 1.f, 1.f);
    CHECK(!level_wallmark::validate(s, cat, tex));
    SetViewProjectionCustom(s, 0.f, 0.f, nan, 1.f);
    CHECK(!level_wallmark::validate(s, cat, tex));

    // Inf in XYZ of fourth column
    SetViewProjectionCustom(s, inf, 0.f, 1.f, 1.f);
    CHECK(!level_wallmark::validate(s, cat, tex));

    // NaN in element [15] (translated depth)
    SetViewProjectionCustom(s, 0.f, 0.f, 1.f, nan);
    CHECK(!level_wallmark::validate(s, cat, tex));

    // Inf in element [15]
    SetViewProjectionCustom(s, 0.f, 0.f, 1.f, inf);
    CHECK(!level_wallmark::validate(s, cat, tex));

    // NaN elsewhere in the matrix
    SetViewProjection(s);
    s.viewProjection[5] = nan;
    CHECK(!level_wallmark::validate(s, cat, tex));
}

TEST(level_wallmark, RejectsInactiveStreamWithNonzeroData)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s{};
    s.active = false;

    // Nonzero generation
    s.generation = 1;
    CHECK(!level_wallmark::validate(s, cat, tex));
    s.generation = 0;

    // Nonzero eye
    s.eye[0] = 1.f;
    CHECK(!level_wallmark::validate(s, cat, tex));
    s.eye[0] = 0.f;

    // Nonzero direction
    s.direction[2] = 1.f;
    CHECK(!level_wallmark::validate(s, cat, tex));
    s.direction[2] = 0.f;

    // Nonzero viewProjection
    s.viewProjection[0] = 1.f;
    CHECK(!level_wallmark::validate(s, cat, tex));
    s.viewProjection[0] = 0.f;

    // Nonzero draws
    s.draws.push_back(Draw{});
    CHECK(!level_wallmark::validate(s, cat, tex));
    s.draws.clear();

    // All zero should pass
    CHECK(level_wallmark::validate(s, cat, tex));
}

TEST(level_wallmark, AcceptsOrderedStream)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));
    CHECK(level_wallmark::validate(s, cat, tex));
    CHECK_EQ(s.draws[1].visual, kUv24Visual);
    CHECK_EQ(s.draws[2].distance2, 4.f);
    CHECK_EQ(s.draws[2].lod, 2); // progressive draw, coarsest window
    CHECK_EQ(s.draws[0].lod, -1);
}

TEST(level_wallmark, AcceptsCapAndRejectsOverCap)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    s.active = true;
    s.generation = 3;
    SetEye(s, -4.f, 0.5f, 10.f);
    SetDirection(s, 0.f, 0.f, -1.f);
    SetViewProjection(s);
    s.draws.assign(level_wallmark::kMaxDraws, Draw{});
    for (uint32_t i = 0; i < level_wallmark::kMaxDraws; ++i)
        CHECK(level_wallmark::select(cat, tex, i, kGoodVisual, kImage, static_cast<float>(i), 0.5f, s.draws[i]));
    CHECK(level_wallmark::validate(s, cat, tex));

    s.draws.push_back(Draw{}); // one past the cap
    CHECK(!level_wallmark::validate(s, cat, tex));
}

TEST(level_wallmark, RejectsOrdinalGapsAndDuplicates)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));

    Stream gap = s;
    gap.draws[2].ordinal = 3u;
    CHECK(!level_wallmark::validate(gap, cat, tex));
    gap = s;
    gap.draws[0].ordinal = 1u; // duplicate of the second ordinal, gap at 0
    CHECK(!level_wallmark::validate(gap, cat, tex));
    gap = s;
    gap.draws[1].ordinal = 0u;
    CHECK(!level_wallmark::validate(gap, cat, tex));
}

TEST(level_wallmark, RejectsDecreasingDistance)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));
    CHECK(level_wallmark::validate(s, cat, tex)); // 1, 1, 4 with the tie allowed

    Stream decreasing = s;
    decreasing.draws[2].distance2 = 0.5f;
    CHECK(!level_wallmark::validate(decreasing, cat, tex));

    Stream reordered = s;
    reordered.draws[0].distance2 = 9.f;
    CHECK(!level_wallmark::validate(reordered, cat, tex));
}

TEST(level_wallmark, RejectsForgedDrawFields)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));
    CHECK(level_wallmark::validate(s, cat, tex));

    auto rejects = [&](void (*mutate)(Stream&)) {
        Stream forged = s;
        mutate(forged);
        CHECK(!level_wallmark::validate(forged, cat, tex));
    };

    rejects([](Stream& f) { f.draws[2].material = 2u; });
    rejects([](Stream& f) { f.draws[2].vb = 1u; });
    rejects([](Stream& f) { f.draws[2].ib = 1u; });
    rejects([](Stream& f) { f.draws[2].stride = 24u; });
    rejects([](Stream& f) { f.draws[2].baseVertex = 1u; });
    rejects([](Stream& f) { f.draws[2].vertexCount = 4u; });
    rejects([](Stream& f) { f.draws[2].firstIndex = 3u; });
    rejects([](Stream& f) { f.draws[2].indexCount = 6u; });
    rejects([](Stream& f) { f.draws[2].image = 1u; });
    rejects([](Stream& f) { f.draws[2].uvOffset = 24u; });
    rejects([](Stream& f) { f.draws[2].distance2 = std::numeric_limits<float>::quiet_NaN(); });
    rejects([](Stream& f) { f.draws[1].visual = kGoodVisual; }); // stored UV24 words no longer rederive
    rejects([](Stream& f) { f.draws[1].visual = kTreeVisual; });
    rejects([](Stream& f) { f.draws[0].visual = kAlternateOnlyVisual; });
    // Stored lod must match the visual type exactly.
    rejects([](Stream& f) { f.draws[0].lod = 0; });
    rejects([](Stream& f) { f.draws[2].lod = -1; });
    rejects([](Stream& f) { f.draws[2].lod = 0; }); // rederived window 2, not window 0

    Stream forgedVisual = s;
    forgedVisual.draws[0].visual = 0xFFFFFFFFu;
    CHECK(!level_wallmark::validate(forgedVisual, cat, tex));

    // The lod word is rederived from the stored value, never from a fresh
    // renderLod: a window index past the table never validates.
    Stream outOfRange = s;
    outOfRange.draws[2].lod = 3;
    CHECK(!level_wallmark::validate(outOfRange, cat, tex));
    outOfRange.draws[2].lod = 1;
    CHECK(!level_wallmark::validate(outOfRange, cat, tex));
}

TEST(level_wallmark, RederivesImageAndGeometryExactly)
{
    Catalog cat;
    TextureCatalog tex;
    CHECK(MakeCatalog(cat));
    MakeTextures(tex);

    // A catalog drift after publication (buffer range moved) invalidates the
    // stored stream even though every stored word is internally consistent.
    Stream s;
    CHECK(MakeGoodStream(cat, tex, s));
    Catalog drifted = cat;
    drifted.visuals[kGoodVisual].normal.ref.vCount = 7u;
    drifted.visuals[kGoodVisual].normal.ref.iCount = 9u;
    CHECK(!level_wallmark::validate(s, drifted, tex));

    // The same holds for a texture slot change: the image no longer matches.
    TextureCatalog texturesDrift = tex;
    texturesDrift.materials[kMaterialId].textures[0] = 1u;
    CHECK(!level_wallmark::validate(s, cat, texturesDrift));

    // And for a window change under a progressive draw.
    Catalog windowDrift = cat;
    windowDrift.windows[cat.visuals[kProgressiveVisual].normal.windowBegin + 2u].offset = 6;
    CHECK(!level_wallmark::validate(s, windowDrift, tex));
}

// effects_wallmarkblend, mult and set.s. By Claude Sonnet 5.6.
TEST(level_wallmark, PassModeFromTheState)
{
    using level_wallmark::passMode;
    CHECK(passMode(true, true, 5, 6, false) == 1u);
    CHECK(passMode(true, true, 9, 3, false) == 2u);
    CHECK(passMode(false, true, 2, 1, true) == 3u);
    CHECK(passMode(false, true, 2, 1, false) == 0u);
    CHECK(passMode(true, true, 5, 6, true) == 0u);
    CHECK(passMode(true, false, 5, 6, false) == 0u);
    CHECK(passMode(true, true, 2, 2, false) == 0u);
}

// Runtime marks. By Claude Sonnet 5.6.
TEST(level_wallmark, RuntimeModeAndFlush)
{
    using level_wallmark::runtimeMode;
    CHECK(runtimeMode("effects_wallmark", 2, 7) == 2u);
    CHECK(runtimeMode("effects_wallmark_blood", 1, 15) == 4u);
    CHECK(runtimeMode("effects_wallmark", 1, 7) == 0u);
    CHECK(runtimeMode("effects_wallmark", 2, 15) == 0u);
    CHECK(runtimeMode("effects_wallmark_blood", 1, 7) == 0u);
    CHECK(runtimeMode("wmark", 1, 7) == 0u);
    CHECK(!level_wallmark::flushBefore(0, level_wallmark::kRuntimeVertices - 1));
    CHECK(level_wallmark::flushBefore(3, level_wallmark::kRuntimeVertices - 3));
}
