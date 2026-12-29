#include "mini_test.h"

#include "../ogsr_engine/Include/level_forward.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

// CPU-only tests for the portable forward static pass stream in
// level_forward.h: struct/kind constants, the exact six-element forward
// declaration, select() wrapping level_wallmark::select with distance2 0,
// Vertex and Water type 0/2 rules, real material slot 0 and exact
// rederivation from the stored lod. validate() covers disabled zero/empty
// streams, active header/catalog/generation checks, finite ambient/hemi, unit
// sunDirection tolerance 0.001, active empty streams, dense ordinals, the 4096
// cap and every geometry/kind/type/lod field. Synthetic catalogs only; no D3D,
// device or game state.
// Tests by DeepSeek V4.1 Flash (OpenCode Go).
// validateMaterials() water image slots, underground flag and rehash mode,
// plus skyRotation (exactly 0 disabled, finite active).
// tests by Claude Haiku 5.5.
// Progressive vertex-lit regression by GPT-6.3 Astra (Codex).

namespace
{
using Catalog = level_catalog::Catalog;
using TextureCatalog = level_texture::Catalog;
using level_forward::Draw;
using level_forward::Kind;
using level_forward::Stream;

constexpr uint32_t kImage = 2;
constexpr uint32_t kOtherImage = 1;

constexpr uint32_t kVtx = 0;
constexpr uint32_t kWaterFull = 1;
constexpr uint32_t kWaterProg = 2;
constexpr uint32_t kUv24 = 3;
constexpr uint32_t kBadColType = 4;
constexpr uint32_t kExtraElem = 5;
constexpr uint32_t kMissingColor = 6;
constexpr uint32_t kBadUvType = 7;
constexpr uint32_t kSwapped = 8;
constexpr uint32_t kBadStride = 9;
constexpr uint32_t kUnsupportedType = 10;
constexpr uint32_t kShaderZero = 11;
constexpr uint32_t kEmptyMaterial = 12;
constexpr uint32_t kSlot0Other = 13;
constexpr uint32_t kOrphanShader = 14;
constexpr uint32_t kAltOnly = 15;
constexpr uint32_t kProgNoWindows = 16;

level_geometry::VertexLayout ForwardLayout(uint32_t verts)
{
    level_geometry::VertexLayout l{};
    l.stride = 32;
    l.vertexCount = verts;
    l.elementCount = 6;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    l.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    l.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    l.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    l.elements[4] = {0, level_geometry::Color4x8, level_geometry::Color, 0, 0, 24};
    l.elements[5] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 28};
    return l;
}

level_geometry::VertexLayout Uv24Layout(uint32_t verts)
{
    level_geometry::VertexLayout l = ForwardLayout(verts);
    l.elementCount = 5;
    l.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};
    return l;
}

level_geometry::VertexLayout MissingColorLayout(uint32_t verts)
{
    level_geometry::VertexLayout l = ForwardLayout(verts);
    l.elementCount = 5;
    l.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 28};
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

uint64_t HashBytes(const std::vector<unsigned char>& bytes)
{
    return level_catalog::Fnv1a64::hashBytes(bytes.data(), static_cast<uint32_t>(bytes.size()));
}

bool AddVisual(Catalog& cat, uint32_t type, uint32_t shader, const level_geometry::GeometryRef& normal,
               const level_catalog::SlideWindow* wins = nullptr, uint32_t winCount = 0,
               const level_geometry::GeometryRef& alternate = {})
{
    level_catalog::VisualEntry v{};
    v.levelIndex = static_cast<uint32_t>(cat.visuals.size());
    v.type = type;
    v.shaderId = shader;
    v.normal.ref = normal;
    v.alternate.ref = alternate;
    return cat.addVisual(v, wins, winCount, nullptr, 0);
}

bool MakeCatalog(Catalog& cat)
{
    const std::vector<unsigned char> data32(8 * 32, 0);
    const std::vector<unsigned char> data36(8 * 36, 0);
    const std::vector<unsigned char> altData(8 * 12, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);
    const uint64_t hash32 = HashBytes(data32);
    const uint64_t hash36 = HashBytes(data36);
    const uint64_t altHash = HashBytes(altData);
    const uint64_t ibHash = HashBytes(ibData);

    level_geometry::VertexLayout badColType = ForwardLayout(8);
    badColType.elements[4].type = level_geometry::UByte4;
    level_geometry::VertexLayout extraElem = ForwardLayout(8);
    extraElem.stride = 36;
    extraElem.elementCount = 7;
    extraElem.elements[6] = {0, level_geometry::Float4, level_geometry::Color, 1, 0, 32};
    level_geometry::VertexLayout badUvType = ForwardLayout(8);
    badUvType.elements[5].type = level_geometry::Float2;
    level_geometry::VertexLayout swapped = ForwardLayout(8);
    swapped.elements[4].offset = 28;
    swapped.elements[5].offset = 24;
    level_geometry::VertexLayout badStride = ForwardLayout(8);
    badStride.stride = 36;
    level_geometry::VertexLayout altLayout{};
    altLayout.stride = 12;
    altLayout.vertexCount = 8;
    altLayout.elementCount = 1;
    altLayout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};

    if (!cat.begin(true) || !cat.beginShaders(5) ||
        !cat.addShader(0, "forward_reserved") || !cat.addShader(1, "default/vert") ||
        !cat.addShader(2, "default/water") || !cat.addShader(3, "default/slot") ||
        !cat.addShader(4, "default/orphan") ||
        !cat.beginVertexBuffers(false, 8) || !cat.beginVertexBuffers(true, 1) ||
        !cat.addVertexBuffer(false, 0, ForwardLayout(8), data32.data(), static_cast<uint32_t>(data32.size()), true, hash32) ||
        !cat.addVertexBuffer(false, 1, Uv24Layout(8), data32.data(), static_cast<uint32_t>(data32.size()), true, hash32) ||
        !cat.addVertexBuffer(false, 2, badColType, data32.data(), static_cast<uint32_t>(data32.size()), true, hash32) ||
        !cat.addVertexBuffer(false, 3, extraElem, data36.data(), static_cast<uint32_t>(data36.size()), true, hash36) ||
        !cat.addVertexBuffer(false, 4, MissingColorLayout(8), data32.data(), static_cast<uint32_t>(data32.size()), true, hash32) ||
        !cat.addVertexBuffer(false, 5, badUvType, data32.data(), static_cast<uint32_t>(data32.size()), true, hash32) ||
        !cat.addVertexBuffer(false, 6, swapped, data32.data(), static_cast<uint32_t>(data32.size()), true, hash32) ||
        !cat.addVertexBuffer(false, 7, badStride, data36.data(), static_cast<uint32_t>(data36.size()), true, hash36) ||
        !cat.addVertexBuffer(true, 0, altLayout, altData.data(), static_cast<uint32_t>(altData.size()), true, altHash) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 1) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), true, ibHash) ||
        !cat.addIndexBuffer(true, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), true, ibHash) ||
        !cat.beginGlobalSWIs(0))
        return false;

    const level_catalog::SlideWindow wins3[3] = {{0, 2, 5}, {6, 1, 6}, {9, 1, 3}};
    const level_geometry::GeometryRef full = MakeRef(0, 0);
    const level_geometry::GeometryRef noNormal{};
    const level_geometry::GeometryRef alt = MakeRef(0, 0);

    return AddVisual(cat, 0, 1, full) &&                       // kVtx
        AddVisual(cat, 0, 1, full) &&                          // kWaterFull
        AddVisual(cat, 2, 1, MakeRef(0, 0, 3), wins3, 3) &&    // kWaterProg
        AddVisual(cat, 0, 1, MakeRef(1, 0)) &&                 // kUv24
        AddVisual(cat, 0, 1, MakeRef(2, 0)) &&                 // kBadColType
        AddVisual(cat, 0, 1, MakeRef(3, 0)) &&                 // kExtraElem
        AddVisual(cat, 0, 1, MakeRef(4, 0)) &&                 // kMissingColor
        AddVisual(cat, 0, 1, MakeRef(5, 0)) &&                 // kBadUvType
        AddVisual(cat, 0, 1, MakeRef(6, 0)) &&                 // kSwapped
        AddVisual(cat, 0, 1, MakeRef(7, 0)) &&                 // kBadStride
        AddVisual(cat, 1, 1, full) &&                          // kUnsupportedType
        AddVisual(cat, 0, 0, full) &&                          // kShaderZero
        AddVisual(cat, 0, 2, full) &&                          // kEmptyMaterial
        AddVisual(cat, 0, 3, full) &&                          // kSlot0Other
        AddVisual(cat, 0, 4, full) &&                          // kOrphanShader
        AddVisual(cat, 0, 1, noNormal, nullptr, 0, alt) &&     // kAltOnly
        AddVisual(cat, 2, 1, MakeRef(0, 0)) &&                 // kProgNoWindows
        cat.finalize();
}

void MakeTextures(TextureCatalog& tex)
{
    tex.names = {"forward_base", "forward_bump", "forward_detail"};
    tex.materials.assign(4, level_texture::Material{});
    tex.materials[1].family = "forward";
    tex.materials[1].textures = {kImage};
    tex.materials[2].family = "forward_empty";
    tex.materials[3].family = "forward_slot";
    tex.materials[3].textures = {kOtherImage, kImage};
    tex.ready = true;
}

Draw Sentinel()
{
    Draw d{};
    d.geometry.ordinal = 0xDEADBEEFu;
    d.geometry.visual = 0xCAFEBABEu;
    d.geometry.material = 0x11111111u;
    d.geometry.vb = 0x22222222u;
    d.geometry.ib = 0x33333333u;
    d.geometry.stride = 0x44444444u;
    d.geometry.baseVertex = 0x55555555u;
    d.geometry.vertexCount = 0x66666666u;
    d.geometry.firstIndex = 0x77777777u;
    d.geometry.indexCount = 0x88888888u;
    d.geometry.image = 0x99999999u;
    d.geometry.uvOffset = 0xAAAAAAAAu;
    d.geometry.distance2 = 123.5f;
    d.geometry.lod = 7;
    d.kind = Kind::Water;
    return d;
}

bool SameGeometry(const level_wallmark::Draw& a, const level_wallmark::Draw& b)
{
    return a.ordinal == b.ordinal && a.visual == b.visual && a.material == b.material &&
           a.vb == b.vb && a.ib == b.ib && a.stride == b.stride &&
           a.baseVertex == b.baseVertex && a.vertexCount == b.vertexCount &&
           a.firstIndex == b.firstIndex && a.indexCount == b.indexCount &&
           a.image == b.image && a.uvOffset == b.uvOffset &&
           a.distance2 == b.distance2 && a.lod == b.lod;
}

bool SameDraw(const Draw& a, const Draw& b)
{
    return SameGeometry(a.geometry, b.geometry) && a.kind == b.kind;
}

Draw MakeSelected(const Catalog& cat, const TextureCatalog& tex, uint32_t ordinal, uint32_t visual,
                  float renderLod, Kind kind, uint32_t image = kImage)
{
    Draw d{};
    const bool ok = level_forward::select(cat, tex, ordinal, visual, image, renderLod, kind, d);
    CHECK(ok);
    return d;
}

Stream MakeStream(const std::vector<Draw>& draws)
{
    Stream s{};
    s.active = true;
    s.generation = 7;
    s.ambient[0] = 0.125f;
    s.ambient[1] = 0.25f;
    s.ambient[2] = 0.5f;
    s.hemi[0] = 0.75f;
    s.hemi[1] = 1.0f;
    s.hemi[2] = 1.25f;
    s.sunDirection[0] = 0.0f;
    s.sunDirection[1] = 1.0f;
    s.sunDirection[2] = 0.0f;
    s.heightFog = true;
    s.draws = draws;
    return s;
}

using ImagePtr = std::shared_ptr<const level_model_surface::Image>;

ImagePtr MakeImage(uint8_t seed, const char* name)
{
    auto image = std::make_shared<level_model_surface::Image>();
    image->name = name;
    image->width = 4;
    image->height = 4;
    image->levels = 1;
    image->format = level_texture::Format::RGBA8;
    image->bytes.assign(4 * 4 * 4, seed);
    image->hash = level_model_surface::hashBytes(image->bytes.data(), image->bytes.size());
    return image;
}

// Copy of src with one mutation applied; the hash field is left as mutated.
template <typename Mutate>
ImagePtr CloneImage(const ImagePtr& src, Mutate mutate)
{
    auto image = std::make_shared<level_model_surface::Image>(*src);
    mutate(*image);
    return image;
}

std::array<ImagePtr, 4> WaterSet()
{
    return {MakeImage(1, "forward_normal"), MakeImage(2, "forward_noise"), MakeImage(3, "forward_rain"),
            MakeImage(4, "forward_caustics")};
}

// Vertex draw (ordinal 0, no images) then Water draw (ordinal 1, four images).
Stream WaterStream(const Catalog& cat, const TextureCatalog& tex)
{
    Draw v = MakeSelected(cat, tex, 0, kVtx, 0.5f, Kind::Vertex);
    Draw w = MakeSelected(cat, tex, 1, kWaterFull, 0.5f, Kind::Water);
    w.waterImages = WaterSet();
    return MakeStream({v, w});
}

} // namespace

TEST(LevelForward, LayoutAndKinds)
{
    uint32_t vertexKind = static_cast<uint32_t>(Kind::Vertex);
    uint32_t waterKind = static_cast<uint32_t>(Kind::Water);
    uint32_t maxDraws = level_forward::kMaxDraws;
    CHECK_EQ(vertexKind, 1u);
    CHECK_EQ(waterKind, 2u);
    CHECK_EQ(maxDraws, 4096u);
    CHECK(level_forward::isForwardLayout(ForwardLayout(8)));

    {
        level_geometry::VertexLayout l = ForwardLayout(8);
        l.stride = 36;
        CHECK(!level_forward::isForwardLayout(l));
    }
    {
        level_geometry::VertexLayout l = ForwardLayout(8);
        l.truncated = true;
        CHECK(!level_forward::isForwardLayout(l));
    }
    {
        level_geometry::VertexLayout l = ForwardLayout(8);
        l.vertexCount = 0;
        CHECK(!level_forward::isForwardLayout(l));
    }
    {
        level_geometry::VertexLayout l = ForwardLayout(8);
        l.elementCount = 5;
        CHECK(!level_forward::isForwardLayout(l));
    }
    {
        level_geometry::VertexLayout l = ForwardLayout(8);
        l.elementCount = 7;
        l.elements[6] = {0, level_geometry::Float4, level_geometry::Color, 1, 0, 32};
        CHECK(!level_forward::isForwardLayout(l));
    }
    for (uint32_t i = 0; i < 6u; ++i)
    {
        {
            level_geometry::VertexLayout l = ForwardLayout(8);
            l.elements[i].offset = static_cast<uint16_t>(l.elements[i].offset + 4u);
            CHECK(!level_forward::isForwardLayout(l));
        }
        {
            level_geometry::VertexLayout l = ForwardLayout(8);
            l.elements[i].type = static_cast<uint8_t>(l.elements[i].type + 1u);
            CHECK(!level_forward::isForwardLayout(l));
        }
        {
            level_geometry::VertexLayout l = ForwardLayout(8);
            l.elements[i].usageIndex = 1;
            CHECK(!level_forward::isForwardLayout(l));
        }
        {
            level_geometry::VertexLayout l = ForwardLayout(8);
            l.elements[i].stream = 1;
            CHECK(!level_forward::isForwardLayout(l));
        }
        {
            level_geometry::VertexLayout l = ForwardLayout(8);
            l.elements[i].method = 1;
            CHECK(!level_forward::isForwardLayout(l));
        }
    }
}

TEST(LevelForward, SelectAcceptsVertexAndWater)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    Draw v = MakeSelected(cat, tex, 0, kVtx, 0.5f, Kind::Vertex);
    CHECK(v.kind == Kind::Vertex);
    CHECK_EQ(v.geometry.ordinal, 0u);
    CHECK_EQ(v.geometry.visual, kVtx);
    CHECK_EQ(v.geometry.material, 1u);
    CHECK_EQ(v.geometry.vb, 0u);
    CHECK_EQ(v.geometry.ib, 0u);
    CHECK_EQ(v.geometry.stride, 32u);
    CHECK_EQ(v.geometry.baseVertex, 0u);
    CHECK_EQ(v.geometry.vertexCount, 8u);
    CHECK_EQ(v.geometry.firstIndex, 0u);
    CHECK_EQ(v.geometry.indexCount, 12u);
    CHECK_EQ(v.geometry.image, kImage);
    CHECK_EQ(v.geometry.uvOffset, 28u);
    CHECK_EQ(v.geometry.distance2, 0.0f);
    CHECK_EQ(v.geometry.lod, -1);

    Draw wf = MakeSelected(cat, tex, 0, kWaterFull, 0.5f, Kind::Water);
    CHECK(wf.kind == Kind::Water);
    CHECK_EQ(wf.geometry.visual, kWaterFull);
    CHECK_EQ(wf.geometry.lod, -1);
    CHECK_EQ(wf.geometry.distance2, 0.0f);

    // A type-0 full-range visual is legal for both Vertex and Water kinds.
    Draw vw = MakeSelected(cat, tex, 0, kVtx, 1.0f, Kind::Water);
    CHECK(vw.kind == Kind::Water);
}

TEST(LevelForward, SelectProgressiveWindowsAndLod)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    Draw w0 = MakeSelected(cat, tex, 0, kWaterProg, 1.0f, Kind::Water);
    CHECK(w0.kind == Kind::Water);
    CHECK_EQ(w0.geometry.lod, 0);
    CHECK_EQ(w0.geometry.baseVertex, 0u);
    CHECK_EQ(w0.geometry.vertexCount, 5u);
    CHECK_EQ(w0.geometry.firstIndex, 0u);
    CHECK_EQ(w0.geometry.indexCount, 6u);

    Draw w1 = MakeSelected(cat, tex, 0, kWaterProg, 0.5f, Kind::Water);
    CHECK_EQ(w1.geometry.lod, 1);
    CHECK_EQ(w1.geometry.vertexCount, 6u);
    CHECK_EQ(w1.geometry.firstIndex, 6u);
    CHECK_EQ(w1.geometry.indexCount, 3u);

    Draw w2 = MakeSelected(cat, tex, 0, kWaterProg, 0.0f, Kind::Water);
    CHECK_EQ(w2.geometry.lod, 2);
    CHECK_EQ(w2.geometry.vertexCount, 3u);
    CHECK_EQ(w2.geometry.firstIndex, 9u);
    CHECK_EQ(w2.geometry.indexCount, 3u);

    Draw sentinel = Sentinel();
    CHECK(!level_forward::select(cat, tex, 0, kProgNoWindows, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(SameDraw(sentinel, Sentinel()));
    CHECK(!level_forward::select(cat, tex, 0, kProgNoWindows, kImage, 0.5f, Kind::Water, sentinel));
    CHECK(SameDraw(sentinel, Sentinel()));
}

TEST(LevelForward, ProgressiveVertexUsesNormalWindowsAndVertexMaterials)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    for (float lod : {1.f, 0.5f, 0.f})
    {
        const Draw vertex = MakeSelected(cat, tex, 0, kWaterProg, lod, Kind::Vertex);
        const Draw water = MakeSelected(cat, tex, 0, kWaterProg, lod, Kind::Water);
        CHECK(vertex.kind == Kind::Vertex);
        CHECK(SameGeometry(vertex.geometry, water.geometry));
        Stream s = MakeStream({vertex});
        CHECK(level_forward::validateMaterials(s, cat, tex, true));

        s.draws[0].geometry.firstIndex += 3;
        CHECK(!level_forward::validate(s, cat, tex));
        s.draws[0] = vertex;
        s.draws[0].geometry.lod = -1;
        CHECK(!level_forward::validate(s, cat, tex));
        s.draws[0] = vertex;
        s.draws[0].waterImages[0] = MakeImage(1, "unexpected");
        CHECK(!level_forward::validateMaterials(s, cat, tex, false));
    }
}

TEST(LevelForward, OgsrStaticEffects)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);
    for (Kind kind : {Kind::LightPlane, Kind::SelfLight})
    {
        Draw draw = MakeSelected(cat, tex, 0, kVtx, 0.5f, kind);
        CHECK(draw.kind == kind);
        CHECK(level_forward::validateMaterials(MakeStream({draw}), cat, tex, true));
        // Progressive visuals (Agroprom base_lplanes) use the same slide window.
        Draw prog{};
        CHECK(level_forward::select(cat, tex, 0, kWaterProg, kImage, 0.5f, kind, prog));
        CHECK(prog.geometry.visual == kWaterProg && prog.kind == kind);
        CHECK(level_forward::validateMaterials(MakeStream({prog}), cat, tex, true));
        CHECK(!level_forward::select(cat, tex, 0, kUnsupportedType, kImage, 0.5f, kind, draw));
        CHECK(draw.geometry.visual == kVtx);
        draw.waterImages[0] = MakeImage(1, "unexpected");
        CHECK(!level_forward::validateMaterials(MakeStream({draw}), cat, tex, true));
    }
}

TEST(LevelForward, SelectRejectsForwardLayoutDeviations)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    const uint32_t bad[] = {kUv24, kBadColType, kExtraElem, kMissingColor, kBadUvType, kSwapped, kBadStride};
    for (uint32_t visual : bad)
    {
        Draw sentinel = Sentinel();
        CHECK(!level_forward::select(cat, tex, 0, visual, kImage, 0.5f, Kind::Vertex, sentinel));
        CHECK(SameDraw(sentinel, Sentinel()));
        CHECK(!level_forward::select(cat, tex, 0, visual, kImage, 0.5f, Kind::Water, sentinel));
        CHECK(SameDraw(sentinel, Sentinel()));
    }
}

TEST(LevelForward, SelectRejectsMaterialKindAndInputErrors)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    Draw sentinel = Sentinel();
    CHECK(!level_forward::select(cat, tex, 0, kUnsupportedType, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(SameDraw(sentinel, Sentinel()));
    CHECK(!level_forward::select(cat, tex, 0, kAltOnly, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(SameDraw(sentinel, Sentinel()));
    CHECK(!level_forward::select(cat, tex, 0, kShaderZero, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kEmptyMaterial, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kOrphanShader, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(SameDraw(sentinel, Sentinel()));

    // Real slot 0 only: material 3 has images {kOtherImage, kImage}.
    CHECK(!level_forward::select(cat, tex, 0, kSlot0Other, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(SameDraw(sentinel, Sentinel()));
    Draw slot0{};
    CHECK(level_forward::select(cat, tex, 0, kSlot0Other, kOtherImage, 0.5f, Kind::Vertex, slot0));
    CHECK_EQ(slot0.geometry.image, kOtherImage);

    CHECK(!level_forward::select(cat, tex, 0, kVtx, 0u, 0.5f, Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kVtx, 3u, 0.5f, Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, 999u, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 4096u, kVtx, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kVtx, kImage, std::numeric_limits<float>::quiet_NaN(), Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kVtx, kImage, std::numeric_limits<float>::infinity(), Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kVtx, kImage, -0.01f, Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kVtx, kImage, 1.01f, Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kVtx, kImage, 0.5f, static_cast<Kind>(0), sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kVtx, kImage, 0.5f, static_cast<Kind>(5), sentinel));
    CHECK(SameDraw(sentinel, Sentinel()));

    Catalog notReady = cat;
    notReady.ready = false;
    CHECK(!level_forward::select(notReady, tex, 0, kVtx, kImage, 0.5f, Kind::Vertex, sentinel));
    Catalog nonNative = cat;
    nonNative.nativeMode = false;
    CHECK(!level_forward::select(nonNative, tex, 0, kVtx, kImage, 0.5f, Kind::Vertex, sentinel));
    TextureCatalog texNotReady = tex;
    texNotReady.ready = false;
    CHECK(!level_forward::select(cat, texNotReady, 0, kVtx, kImage, 0.5f, Kind::Vertex, sentinel));
    TextureCatalog outOfRange = tex;
    outOfRange.materials[1].textures[0] = static_cast<uint32_t>(outOfRange.names.size());
    CHECK(!level_forward::select(cat, outOfRange, 0, kVtx, kImage, 0.5f, Kind::Vertex, sentinel));
    TextureCatalog noSlot0 = tex;
    noSlot0.materials[1].textures.clear();
    CHECK(!level_forward::select(cat, noSlot0, 0, kVtx, kImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(SameDraw(sentinel, Sentinel()));
}

TEST(LevelForward, ValidateDisabledStrict)
{
    Catalog unready;
    TextureCatalog texUnready;
    Stream disabled{};
    CHECK(level_forward::validate(disabled, unready, texUnready));

    Stream s = disabled;
    s.generation = 1;
    CHECK(!level_forward::validate(s, unready, texUnready));
    s = disabled;
    s.ambient[0] = 0.5f;
    CHECK(!level_forward::validate(s, unready, texUnready));
    s = disabled;
    s.hemi[2] = -0.25f;
    CHECK(!level_forward::validate(s, unready, texUnready));
    s = disabled;
    s.sunDirection[1] = 1.0f;
    CHECK(!level_forward::validate(s, unready, texUnready));
    s = disabled;
    s.heightFog = true;
    CHECK(!level_forward::validate(s, unready, texUnready));
    s = disabled;
    s.draws.push_back(Draw{});
    CHECK(!level_forward::validate(s, unready, texUnready));
}

TEST(LevelForward, ValidateActiveHeaderAndEmpty)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    Stream s = MakeStream({});
    CHECK(level_forward::validate(s, cat, tex)); // active empty is legal

    Stream noGen = s;
    noGen.generation = 0;
    CHECK(!level_forward::validate(noGen, cat, tex));

    Catalog notReady = cat;
    notReady.ready = false;
    CHECK(!level_forward::validate(s, notReady, tex));
    Catalog nonNative = cat;
    nonNative.nativeMode = false;
    CHECK(!level_forward::validate(s, nonNative, tex));
    TextureCatalog texNotReady = tex;
    texNotReady.ready = false;
    CHECK(!level_forward::validate(s, cat, texNotReady));

    const float bad[] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                         -std::numeric_limits<float>::infinity()};
    for (float b : bad)
    {
        Stream a = s;
        a.ambient[1] = b;
        CHECK(!level_forward::validate(a, cat, tex));
        Stream h = s;
        h.hemi[0] = b;
        CHECK(!level_forward::validate(h, cat, tex));
        Stream d = s;
        d.sunDirection[2] = b;
        CHECK(!level_forward::validate(d, cat, tex));
    }

    Stream hfOff = s;
    hfOff.heightFog = false;
    CHECK(level_forward::validate(hfOff, cat, tex));
}

TEST(LevelForward, ValidateSunDirectionUnitTolerance)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);
    Stream s = MakeStream({});

    Stream zero = s;
    zero.sunDirection[0] = zero.sunDirection[1] = zero.sunDirection[2] = 0.0f;
    CHECK(!level_forward::validate(zero, cat, tex));

    Stream shortDir = s;
    shortDir.sunDirection[0] = 0.0f;
    shortDir.sunDirection[1] = 0.999f;
    shortDir.sunDirection[2] = 0.0f;
    CHECK(level_forward::validate(shortDir, cat, tex));

    shortDir.sunDirection[1] = 0.9989f;
    CHECK(!level_forward::validate(shortDir, cat, tex));

    Stream longDir = s;
    longDir.sunDirection[0] = 0.0f;
    longDir.sunDirection[1] = 1.0009f;
    longDir.sunDirection[2] = 0.0f;
    CHECK(level_forward::validate(longDir, cat, tex));

    longDir.sunDirection[1] = 1.0011f;
    CHECK(!level_forward::validate(longDir, cat, tex));

    Stream diagonal = s;
    diagonal.sunDirection[0] = 0.6f;
    diagonal.sunDirection[1] = 0.8f;
    diagonal.sunDirection[2] = 0.0f;
    CHECK(level_forward::validate(diagonal, cat, tex));
}

TEST(LevelForward, ValidateDenseOrdinalsAndCap)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    Draw a = MakeSelected(cat, tex, 0, kVtx, 0.5f, Kind::Vertex);
    Draw b = MakeSelected(cat, tex, 1, kWaterProg, 0.5f, Kind::Water);
    Stream s = MakeStream({a, b});
    CHECK(level_forward::validate(s, cat, tex));

    Stream gap = s;
    gap.draws[1].geometry.ordinal = 2;
    CHECK(!level_forward::validate(gap, cat, tex));
    Stream duplicate = s;
    duplicate.draws[1].geometry.ordinal = 0;
    CHECK(!level_forward::validate(duplicate, cat, tex));

    Draw base = MakeSelected(cat, tex, 0, kVtx, 0.5f, Kind::Vertex);
    std::vector<Draw> many(level_forward::kMaxDraws + 1u, base);
    for (uint32_t i = 0; i < many.size(); ++i)
        many[i].geometry.ordinal = i;
    Stream tooMany = MakeStream(many);
    CHECK(!level_forward::validate(tooMany, cat, tex));

    std::vector<Draw> maxDraws(level_forward::kMaxDraws, base);
    for (uint32_t i = 0; i < maxDraws.size(); ++i)
        maxDraws[i].geometry.ordinal = i;
    Stream atMax = MakeStream(maxDraws);
    CHECK(level_forward::validate(atMax, cat, tex));
}

TEST(LevelForward, ValidateRederivesGeometryAndKind)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    Draw v = MakeSelected(cat, tex, 0, kVtx, 0.5f, Kind::Vertex);
    Draw p = MakeSelected(cat, tex, 1, kWaterProg, 0.5f, Kind::Water);
    Stream base = MakeStream({v, p});
    CHECK(level_forward::validate(base, cat, tex));

    auto rejectsGeometry = [&](auto mutate) {
        Stream s = base;
        mutate(s);
        CHECK(!level_forward::validate(s, cat, tex));
    };

    rejectsGeometry([](Stream& s) { s.draws[0].geometry.visual = kUnsupportedType; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.visual = kSlot0Other; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.material = 2u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.vb = 1u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.ib = 1u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.stride = 33u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.baseVertex = 1u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.vertexCount = 7u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.firstIndex = 3u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.indexCount = 9u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.image = 0u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.uvOffset = 24u; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.distance2 = 1.0f; });
    rejectsGeometry([](Stream& s) { s.draws[0].geometry.lod = 0; });
    rejectsGeometry([](Stream& s) { s.draws[1].geometry.lod = 3; });
    rejectsGeometry([](Stream& s) { s.draws[1].geometry.lod = -1; });
    rejectsGeometry([](Stream& s) { s.draws[1].geometry.firstIndex = 0u; });
    rejectsGeometry([](Stream& s) { s.draws[1].geometry.vertexCount = 5u; });
    rejectsGeometry([](Stream& s) { s.draws[1].kind = static_cast<Kind>(5); });
    rejectsGeometry([](Stream& s) { s.draws[0].kind = static_cast<Kind>(0); });
    rejectsGeometry([](Stream& s) { s.draws[0].kind = static_cast<Kind>(5); });

    // The validator re-reads both catalogs: layout and material drift reject.
    TextureCatalog drift = tex;
    drift.materials[1].textures[0] = 0u;
    CHECK(!level_forward::validate(base, cat, drift));

    Catalog catDrift = cat;
    catDrift.normalVBs[0].layout.elementCount = 5;
    CHECK(!level_forward::validate(base, catDrift, tex));

    Catalog catDriftType = cat;
    catDriftType.visuals[kVtx].type = 2;
    // Type 2 is still legal for Water, but not for Vertex: first draw is Vertex.
    CHECK(!level_forward::validate(base, catDriftType, tex));

    // Water kind on a type-0 visual is structurally legal in the stream.
    Draw w = MakeSelected(cat, tex, 0, kVtx, 0.5f, Kind::Water);
    Stream waterFull = MakeStream({w});
    CHECK(level_forward::validate(waterFull, cat, tex));
}

TEST(LevelForward, MaterialsDisabledAndVertexOnly)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    const Draw defaults{};
    for (const ImagePtr& image : defaults.waterImages)
        CHECK(!image);

    Stream disabled{};
    CHECK(level_forward::validateMaterials(disabled, cat, tex, false));
    CHECK(level_forward::validateMaterials(disabled, cat, tex, true));
    disabled.underground = true;
    CHECK(!level_forward::validateMaterials(disabled, cat, tex, false));
    disabled.underground = false;
    disabled.generation = 1;
    CHECK(!level_forward::validateMaterials(disabled, cat, tex, false));

    Draw v = MakeSelected(cat, tex, 0, kVtx, 0.5f, Kind::Vertex);
    Stream vertexOnly = MakeStream({v});
    CHECK(level_forward::validateMaterials(vertexOnly, cat, tex, false));
    CHECK(level_forward::validateMaterials(vertexOnly, cat, tex, true));
    vertexOnly.underground = true;
    CHECK(level_forward::validateMaterials(vertexOnly, cat, tex, false));
    CHECK(level_forward::validateMaterials(MakeStream({}), cat, tex, false));

    // Validate() failures propagate: stream-level generation and catalog state.
    Stream zeroGen = vertexOnly;
    zeroGen.generation = 0;
    CHECK(!level_forward::validateMaterials(zeroGen, cat, tex, false));
    Catalog notReady = cat;
    notReady.ready = false;
    CHECK(!level_forward::validateMaterials(vertexOnly, notReady, tex, false));
    TextureCatalog texNotReady = tex;
    texNotReady.ready = false;
    CHECK(!level_forward::validateMaterials(vertexOnly, cat, texNotReady, false));

    // Vertex draws with any image pointer are rejected (wrong kind of input).
    for (size_t slot = 0; slot < 4; ++slot) {
        Stream s = vertexOnly;
        s.draws[0].waterImages[slot] = MakeImage(9, "forward_normal");
        CHECK(!level_forward::validateMaterials(s, cat, tex, false));
    }
}

TEST(LevelForward, MaterialsWaterSlotsRequired)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    Stream good = WaterStream(cat, tex);
    CHECK(level_forward::validateMaterials(good, cat, tex, false));
    CHECK(level_forward::validateMaterials(good, cat, tex, true));

    // Each Water slot must be present; a missing slot fails whichever it is.
    for (size_t slot = 0; slot < 4; ++slot) {
        Stream s = good;
        s.draws[1].waterImages[slot] = nullptr;
        CHECK(!level_forward::validateMaterials(s, cat, tex, false));
        CHECK(!level_forward::validateMaterials(s, cat, tex, true));
    }

    Stream allNull = good;
    allNull.draws[1].waterImages = {};
    CHECK(!level_forward::validateMaterials(allNull, cat, tex, false));

    // Progressive (type 2) Water draws take the same four images.
    Draw p = MakeSelected(cat, tex, 0, kWaterProg, 0.5f, Kind::Water);
    p.waterImages = WaterSet();
    Stream progressive = MakeStream({p});
    CHECK(level_forward::validateMaterials(progressive, cat, tex, false));
    progressive.draws[0].waterImages[3] = nullptr;
    CHECK(!level_forward::validateMaterials(progressive, cat, tex, false));

    // Images on a Water draw are not compared against each other: every slot
    // is validated as an independent image.
    Stream sameBytes = good;
    sameBytes.draws[1].waterImages = {MakeImage(1, "forward_normal"), MakeImage(1, "forward_noise"),
        MakeImage(1, "forward_rain"), MakeImage(1, "forward_caustics")};
    CHECK(level_forward::validateMaterials(sameBytes, cat, tex, true));
}

TEST(LevelForward, MaterialsCorruptImageRehash)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);
    const Stream good = WaterStream(cat, tex);

    // Hash field corrupted, bytes intact: only rehash notices.
    const ImagePtr badHash = CloneImage(good.draws[1].waterImages[1], [](level_model_surface::Image& i) {
        i.hash ^= 1u;
    });
    // Bytes corrupted, hash field kept: same size, only rehash notices.
    const ImagePtr badBytes = CloneImage(good.draws[1].waterImages[2], [](level_model_surface::Image& i) {
        i.bytes[0] = static_cast<std::uint8_t>(i.bytes[0] ^ 0xFFu);
    });
    // Zero hash and wrong byte count fail with or without rehash.
    const ImagePtr zeroHash = CloneImage(good.draws[1].waterImages[0], [](level_model_surface::Image& i) {
        i.hash = 0u;
    });
    const ImagePtr shortBytes = CloneImage(good.draws[1].waterImages[3], [](level_model_surface::Image& i) {
        i.bytes.pop_back();
    });
    const ImagePtr badFormat = CloneImage(good.draws[1].waterImages[3], [](level_model_surface::Image& i) {
        i.format = level_texture::Format::Invalid;
    });

    Stream s = good;
    s.draws[1].waterImages[1] = badHash;
    CHECK(level_forward::validateMaterials(s, cat, tex, false));
    CHECK(!level_forward::validateMaterials(s, cat, tex, true));

    s = good;
    s.draws[1].waterImages[2] = badBytes;
    CHECK(level_forward::validateMaterials(s, cat, tex, false));
    CHECK(!level_forward::validateMaterials(s, cat, tex, true));

    s = good;
    s.draws[1].waterImages[0] = zeroHash;
    CHECK(!level_forward::validateMaterials(s, cat, tex, false));
    CHECK(!level_forward::validateMaterials(s, cat, tex, true));

    s = good;
    s.draws[1].waterImages[3] = shortBytes;
    CHECK(!level_forward::validateMaterials(s, cat, tex, false));
    CHECK(!level_forward::validateMaterials(s, cat, tex, true));

    s = good;
    s.draws[1].waterImages[3] = badFormat;
    CHECK(!level_forward::validateMaterials(s, cat, tex, false));
    CHECK(!level_forward::validateMaterials(s, cat, tex, true));

    // Each slot is checked on its own, in both modes.
    for (size_t slot = 0; slot < 4; ++slot) {
        Stream t = good;
        t.draws[1].waterImages[slot] = badHash;
        CHECK(level_forward::validateMaterials(t, cat, tex, false));
        CHECK(!level_forward::validateMaterials(t, cat, tex, true));
    }
}

TEST(LevelForward, MaterialsSharingAndExistingFields)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    // One decoded Image may fill every slot of every Water draw.
    const ImagePtr shared = MakeImage(5, "forward_shared");
    Draw v = MakeSelected(cat, tex, 0, kVtx, 0.5f, Kind::Vertex);
    Draw w0 = MakeSelected(cat, tex, 1, kWaterFull, 0.5f, Kind::Water);
    Draw w1 = MakeSelected(cat, tex, 2, kWaterProg, 0.25f, Kind::Water);
    w0.waterImages = {shared, shared, shared, shared};
    w1.waterImages = {shared, shared, shared, shared};
    Stream s = MakeStream({v, w0, w1});
    const long before = shared.use_count();
    CHECK(level_forward::validateMaterials(s, cat, tex, true));
    CHECK(shared.use_count() == before);

    // Existing fields still gate validateMaterials.
    Stream base = WaterStream(cat, tex);
    CHECK(level_forward::validateMaterials(base, cat, tex, true));

    Stream badLod = base;
    badLod.draws[1].geometry.lod = 3;
    CHECK(!level_forward::validateMaterials(badLod, cat, tex, false));

    Stream badAmbient = base;
    badAmbient.ambient[1] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!level_forward::validateMaterials(badAmbient, cat, tex, false));

    Stream badSun = base;
    badSun.sunDirection[0] = 0.5f;
    CHECK(!level_forward::validateMaterials(badSun, cat, tex, false));

    Stream badOrdinal = base;
    badOrdinal.draws[1].geometry.ordinal = 0;
    CHECK(!level_forward::validateMaterials(badOrdinal, cat, tex, false));

    Stream overCap = base;
    const Draw extra = base.draws[1];
    overCap.draws.resize(level_forward::kMaxDraws + 1u, extra);
    CHECK(!level_forward::validateMaterials(overCap, cat, tex, false));

    // underground is free on active streams (disabled case is tested above).
    Stream underground = base;
    underground.underground = true;
    CHECK(level_forward::validateMaterials(underground, cat, tex, false));
    CHECK(level_forward::validateMaterials(underground, cat, tex, true));

    // validate() itself is unchanged: the geometry-only check still accepts
    // the same stream whatever images it carries.
    Stream plain = base;
    plain.draws[1].waterImages = {};
    CHECK(level_forward::validate(plain, cat, tex));
    CHECK(!level_forward::validateMaterials(plain, cat, tex, false));
}

TEST(LevelForward, MaterialsSkyRotation)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const float negInf = -inf;

    // Disabled: exactly zero is the only legal value; geometry-only validate()
    // ignores it.
    Stream disabled{};
    CHECK(level_forward::validateMaterials(disabled, cat, tex, false));
    disabled.skyRotation = 0.5f;
    CHECK(level_forward::validate(disabled, cat, tex));
    CHECK(!level_forward::validateMaterials(disabled, cat, tex, false));
    disabled.skyRotation = -0.5f;
    CHECK(!level_forward::validateMaterials(disabled, cat, tex, false));
    disabled.skyRotation = nan;
    CHECK(!level_forward::validateMaterials(disabled, cat, tex, false));
    disabled.skyRotation = inf;
    CHECK(!level_forward::validateMaterials(disabled, cat, tex, false));
    disabled.skyRotation = 0.f;
    CHECK(level_forward::validateMaterials(disabled, cat, tex, false));

    // Active: any finite value, including negative and multi-turn angles, is
    // accepted for both empty and vertex-only streams.
    Stream empty = MakeStream({});
    for (float rotation : {0.f, 1.25f, -0.75f, 6.5f, -12.0f}) {
        empty.skyRotation = rotation;
        CHECK(level_forward::validateMaterials(empty, cat, tex, false));
        CHECK(level_forward::validateMaterials(empty, cat, tex, true));
    }

    Draw v = MakeSelected(cat, tex, 0, kVtx, 0.5f, Kind::Vertex);
    Stream rotated = MakeStream({v});
    rotated.skyRotation = -0.75f;
    CHECK(level_forward::validateMaterials(rotated, cat, tex, false));
    rotated.skyRotation = 1.25f;
    CHECK(level_forward::validateMaterials(rotated, cat, tex, true));

    // Active nonfinite rotation fails materials; validate() still accepts the
    // same geometry because it never reads skyRotation.
    for (float bad : {nan, inf, negInf}) {
        rotated.skyRotation = bad;
        CHECK(level_forward::validate(rotated, cat, tex));
        CHECK(!level_forward::validateMaterials(rotated, cat, tex, false));
        CHECK(!level_forward::validateMaterials(rotated, cat, tex, true));
        empty.skyRotation = bad;
        CHECK(!level_forward::validateMaterials(empty, cat, tex, false));
    }
    rotated.skyRotation = 0.f;
    CHECK(level_forward::validateMaterials(rotated, cat, tex, false));
}


// Water pass names (Claude Sonnet 5.6).
TEST(LevelForwardPassKind, WaterVariantsUseWaterKind)
{
    for (const char* name : {"water_regular", "water_studen", "water_ryaska"})
    {
        level_forward::Kind kind{};
        CHECK(level_forward::passKind(name, name, kind));
        CHECK(kind == level_forward::Kind::Water);
    }
    level_forward::Kind kind{};
    CHECK(!level_forward::passKind("water_studen", "water_regular", kind));
    CHECK(!level_forward::passKind("water_soft", "water_soft", kind));
    CHECK(!level_forward::passKind(nullptr, "vert", kind));
}

// Military's water_ryaska: the script binds water_ryaska1, the level names
// water_ryska, so the draw's image is not the material's slot 0.
TEST(LevelForward, WaterDrawsThePassBaseImage)
{
    Catalog cat;
    CHECK(MakeCatalog(cat));
    TextureCatalog tex;
    MakeTextures(tex);

    Draw water{};
    CHECK(level_forward::select(cat, tex, 0, kWaterFull, kOtherImage, 0.5f, Kind::Water, water));
    CHECK_EQ(water.geometry.image, kOtherImage);
    Stream s = MakeStream({water});
    CHECK(level_forward::validate(s, cat, tex));
    s.draws[0].geometry.image = static_cast<uint32_t>(tex.names.size());
    CHECK(!level_forward::validate(s, cat, tex));

    Draw sentinel = Sentinel();
    CHECK(!level_forward::select(cat, tex, 0, kVtx, kOtherImage, 0.5f, Kind::Vertex, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kWaterFull, static_cast<uint32_t>(tex.names.size()), 0.5f,
        Kind::Water, sentinel));
    CHECK(!level_forward::select(cat, tex, 0, kEmptyMaterial, kOtherImage, 0.5f, Kind::Water, sentinel));
    CHECK(SameDraw(sentinel, Sentinel()));
}

TEST(LevelForwardPassKind, OnlyWaterTakesItsBaseFromThePass)
{
    CHECK(level_forward::baseFromPass("water_ryaska", "water_ryaska"));
    CHECK(level_forward::baseFromPass("water_studen", "water_studen"));
    CHECK(level_forward::baseFromPass("water_regular", "water_regular"));
    CHECK(!level_forward::baseFromPass("vert", "vert"));
    CHECK(!level_forward::baseFromPass("water_soft", "water_soft"));
    CHECK(!level_forward::baseFromPass(nullptr, nullptr));
}
