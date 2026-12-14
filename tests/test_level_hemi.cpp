// Tests for the level_hemi hemisphere input seam (ogsr_engine/Include/level_hemi.h).
// Builds real synthetic catalogs through the level_catalog/level_texture/
// level_surface public APIs and exercises the lightmap trigger (exact 'lmap'
// prefix on the third texture slot), the UV1 layout requirements, the
// tree/terrain/vertex classification and the fail-closed paths.
// Author: GLM 5.3 Flash (Z.ai, T3 Code)

#include "mini_test.h"

#include "../ogsr_engine/Include/level_catalog.h"
#include "../ogsr_engine/Include/level_geometry.h"
#include "../ogsr_engine/Include/level_hemi.h"
#include "../ogsr_engine/Include/level_surface.h"
#include "../ogsr_engine/Include/level_texture.h"
#include "../ogsr_engine/Include/level_view.h"

#include <cstdint>
#include <string>
#include <vector>

namespace
{
using level_geometry::Color4x8;
using level_geometry::ElementUsage;
using level_geometry::ElementType;
using level_geometry::Float3;
using level_geometry::Short2;
using level_geometry::Short4;
using level_geometry::TexCoord;
using level_geometry::VertexLayout;
using level_hemi::Binding;
using level_hemi::Source;
using level_surface::Kind;
using level_view::Draw;

// Synthetic name table: ids 0..4 in this order.
constexpr uint32_t kBase = 0;
constexpr uint32_t kMask = 1;
constexpr uint32_t kLmap = 2;
constexpr uint32_t kBark = 4;

void ResetCatalogs()
{
    level_surface::instance() = level_surface::Catalog{};
    level_catalog::instance() = level_catalog::Catalog{};
    level_texture::instance() = level_texture::Catalog{};
}

uint32_t AddElement(VertexLayout& layout, ElementType type, ElementUsage usage, uint8_t usageIndex, uint16_t offset)
{
    const uint32_t index = layout.elementCount++;
    layout.elements[index] = {0, type, usage, usageIndex, 0, offset};
    return index;
}

// Static 32-byte layout: position, packed basis, UV0 Short2 at uv0Offset.
VertexLayout StaticLayout(uint16_t uv0Offset = 24)
{
    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    AddElement(layout, ElementType::Float3, ElementUsage::Position, 0, 0);
    AddElement(layout, ElementType::Color4x8, ElementUsage::Normal, 0, 12);
    AddElement(layout, ElementType::Color4x8, ElementUsage::Tangent, 0, 16);
    AddElement(layout, ElementType::Color4x8, ElementUsage::Binormal, 0, 20);
    AddElement(layout, ElementType::Short2, ElementUsage::TexCoord, 0, uv0Offset);
    return layout;
}

// Static layout plus one UV1 element.
VertexLayout LightmapLayout(ElementType uv1Type = ElementType::Short2, uint16_t uv1Offset = 28)
{
    VertexLayout layout = StaticLayout();
    AddElement(layout, uv1Type, ElementUsage::TexCoord, 1, uv1Offset);
    return layout;
}

VertexLayout LightmapLayoutWithSecondUv1(ElementType uv1Type = ElementType::Short2, uint16_t uv1Offset = 28)
{
    VertexLayout layout = LightmapLayout(uv1Type, uv1Offset);
    AddElement(layout, ElementType::Short2, ElementUsage::TexCoord, 1, 28);
    return layout;
}

// Foliage tree layout: Short4 TEXCOORD0 at 24.
VertexLayout TreeLayout()
{
    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    AddElement(layout, ElementType::Float3, ElementUsage::Position, 0, 0);
    AddElement(layout, ElementType::Color4x8, ElementUsage::Normal, 0, 12);
    AddElement(layout, ElementType::Color4x8, ElementUsage::Tangent, 0, 16);
    AddElement(layout, ElementType::Color4x8, ElementUsage::Binormal, 0, 20);
    AddElement(layout, ElementType::Short4, ElementUsage::TexCoord, 0, 24);
    return layout;
}

// Texture catalog with the given names and one texture id list per shader id
// (shader 0 stays empty like the real loader).
void MakeTextureCatalog(
    const std::vector<std::string>& names,
    const std::vector<std::vector<uint32_t>>& shaderSlots)
{
    auto& tex = level_texture::instance();
    tex = level_texture::Catalog{};
    tex.names = names;
    tex.materials.reserve(shaderSlots.size());
    for (const std::vector<uint32_t>& slots : shaderSlots) {
        level_texture::Material material{};
        material.family = "default";
        material.textures = slots;
        tex.materials.push_back(std::move(material));
    }
    tex.ready = true;
}

// Level catalog with one normal-set VB/IB and one visual of the given type
// bound to shader id 1, covering the full 8-vertex / 12-index range.
void MakeLevelCatalog(const VertexLayout& layout, uint32_t visualType)
{
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") ||
        !cat.addShader(1, "default/zone") || !cat.beginVertexBuffers(false, 1) ||
        !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    level_catalog::VisualEntry v{};
    v.levelIndex = 0;
    v.type = visualType;
    v.shaderId = 1;
    v.normal.ref.valid = true;
    v.normal.ref.vbId = 0;
    v.normal.ref.ibId = 0;
    v.normal.ref.vBase = 0;
    v.normal.ref.vCount = 8;
    v.normal.ref.iBase = 0;
    v.normal.ref.iCount = 12;
    v.normal.ref.lodCount = 0;
    cat.addVisual(v, nullptr, 0, nullptr, 0);
    cat.finalize();
}

// Surface catalog with shader id 1 bound to `kind`, all six image slots valid
// (base image 0 everywhere; only images[0] is read by the seam).
void MakeSurfaceCatalog(Kind kind, uint32_t baseImage = kBase)
{
    auto& surf = level_surface::instance();
    surf = level_surface::Catalog{};
    level_surface::Binding b{};
    b.kind = kind;
    for (uint32_t i = 0; i < 6; ++i)
        b.images[i] = baseImage;
    b.scale = 1.0f;
    b.alphaRef = kind == Kind::Cutout ? 0.5f : 0.0f;
    surf.materials.push_back(level_surface::Binding{});
    surf.materials.push_back(b);
    surf.ready = true;
}

// Full scene: names/slots for the texture catalog, one visual of visualType
// with `layout`, surface binding of `kind`, optional foliage mode.
void SetupScene(
    const std::vector<std::string>& names,
    const std::vector<std::vector<uint32_t>>& shaderSlots,
    const VertexLayout& layout,
    uint32_t visualType,
    Kind kind,
    bool foliage = false,
    uint32_t baseImage = kBase)
{
    ResetCatalogs();
    MakeTextureCatalog(names, shaderSlots);
    MakeLevelCatalog(layout, visualType);
    MakeSurfaceCatalog(kind, baseImage);
    level_surface::instance().foliage = foliage;
}

// The standard lightmapped scene: names base/mask/lmap, third slot id 2.
void SetupLightmapScene(Kind kind = Kind::Base)
{
    SetupScene({"base", "mask", "lmap"}, {{}, {kBase, kMask, kLmap}}, LightmapLayout(), 0, kind);
}

// The standard plain scene: two texture slots, no UV1.
void SetupPlainScene(Kind kind = Kind::Base, uint16_t uv0Offset = 24)
{
    SetupScene({"base", "mask"}, {{}, {kBase, kMask}}, StaticLayout(uv0Offset), 0, kind);
}

Draw MakeDraw()
{
    Draw d{};
    d.ordinal = 0;
    d.visual = 0;
    d.material = 1;
    d.vb = 0;
    d.ib = 0;
    d.stride = 32;
    d.baseVertex = 0;
    d.vertexCount = 8;
    d.firstIndex = 0;
    d.indexCount = 12;
    return d;
}

uint32_t AsUint(Source source)
{
    return static_cast<uint32_t>(source);
}

// --- Lightmap path ---

TEST(LevelHemi, LightmapResolvesThirdSlotImage)
{
    SetupLightmapScene();
    Binding out{};
    CHECK(level_hemi::resolve(MakeDraw(), out));
    CHECK_EQ(AsUint(out.source), AsUint(Source::Lightmap));
    CHECK_EQ(out.image, kLmap);
}

TEST(LevelHemi, LightmapImageIsThirdSlotIdWhateverItIs)
{
    SetupScene({"base", "mask", "detail", "noise", "lmap2"},
        {{}, {kBase, kMask, 4}}, LightmapLayout(), 0, Kind::Base);
    Binding out{};
    CHECK(level_hemi::resolve(MakeDraw(), out));
    CHECK_EQ(AsUint(out.source), AsUint(Source::Lightmap));
    CHECK_EQ(out.image, 4u);
}

TEST(LevelHemi, LightmapPrefixIsExactAndCaseSensitive)
{
    struct Case { const char* name; bool lightmapped; };
    const Case cases[] = {
        {"lmap", true},
        {"lmap01", true},
        {"lmapxyz", true},
        {"Lmap", false},
        {"LMAP", false},
        {"lma", false},
        {"mapx", false},
    };
    for (const Case& c : cases) {
        // Third slot is image id 2; its name carries the case under test.
        SetupScene({"slot0", "slot1", c.name}, {{}, {0u, 1u, 2u}}, LightmapLayout(), 0, Kind::Base);
        Binding out{};
        CHECK(level_hemi::resolve(MakeDraw(), out));
        CHECK_EQ(AsUint(out.source), AsUint(c.lightmapped ? Source::Lightmap : Source::Vertex));
        if (c.lightmapped)
            CHECK_EQ(out.image, 2u);
        else
            CHECK_EQ(out.image, 0u);
    }
}

TEST(LevelHemi, BadThirdSlotIdFailsClosed)
{
    SetupScene({"base", "mask", "lmap"}, {{}, {kBase, kMask, 9}}, LightmapLayout(), 0, Kind::Base);
    Binding out{};
    out.source = Source::Tree;
    out.image = 99u;
    CHECK(!level_hemi::resolve(MakeDraw(), out));
    CHECK_EQ(AsUint(out.source), AsUint(Source::Tree));
    CHECK_EQ(out.image, 99u);
}

TEST(LevelHemi, TextureCatalogMissingMaterialFailsClosed)
{
    // Surface catalog knows shader 1, texture catalog stops at shader 0.
    ResetCatalogs();
    MakeTextureCatalog({"base", "mask", "lmap"}, {{}});
    MakeLevelCatalog(LightmapLayout(), 0);
    MakeSurfaceCatalog(Kind::Base);
    Binding out{};
    CHECK(!level_hemi::resolve(MakeDraw(), out));
}

TEST(LevelHemi, LightmapMissingUv1FailsClosed)
{
    SetupScene({"base", "mask", "lmap"}, {{}, {kBase, kMask, kLmap}}, StaticLayout(), 0, Kind::Base);
    Binding out{};
    CHECK(!level_hemi::resolve(MakeDraw(), out));
}

TEST(LevelHemi, LightmapDuplicateUv1FailsClosed)
{
    SetupScene({"base", "mask", "lmap"}, {{}, {kBase, kMask, kLmap}},
        LightmapLayoutWithSecondUv1(), 0, Kind::Base);
    Binding out{};
    CHECK(!level_hemi::resolve(MakeDraw(), out));
}

TEST(LevelHemi, LightmapConflictingUv1TypeFailsClosed)
{
    SetupScene({"base", "mask", "lmap"}, {{}, {kBase, kMask, kLmap}},
        LightmapLayout(ElementType::Short4, 28), 0, Kind::Base);
    Binding out{};
    CHECK(!level_hemi::resolve(MakeDraw(), out));
}

TEST(LevelHemi, LightmapConflictingUv1OffsetFailsClosed)
{
    SetupScene({"base", "mask", "lmap"}, {{}, {kBase, kMask, kLmap}},
        LightmapLayout(ElementType::Short2, 24), 0, Kind::Base);
    Binding out{};
    CHECK(!level_hemi::resolve(MakeDraw(), out));
}

TEST(LevelHemi, LightmapUv0At28FailsClosed)
{
    // UV0 sits at 28 and UV1 at 28: level_surface::resolve accepts UV0@28,
    // but a lightmapped draw demands UV0 at byte 24.
    ResetCatalogs();
    MakeTextureCatalog({"base", "mask", "lmap"}, {{}, {kBase, kMask, kLmap}});
    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    AddElement(layout, ElementType::Float3, ElementUsage::Position, 0, 0);
    AddElement(layout, ElementType::Color4x8, ElementUsage::Normal, 0, 12);
    AddElement(layout, ElementType::Color4x8, ElementUsage::Tangent, 0, 16);
    AddElement(layout, ElementType::Color4x8, ElementUsage::Binormal, 0, 20);
    AddElement(layout, ElementType::Short2, ElementUsage::TexCoord, 0, 28); // UV0 at 28
    AddElement(layout, ElementType::Short2, ElementUsage::TexCoord, 1, 28); // UV1 at 28
    MakeLevelCatalog(layout, 0);
    MakeSurfaceCatalog(Kind::Base);
    Binding out{};
    CHECK(!level_hemi::resolve(MakeDraw(), out));
}

TEST(LevelHemi, LightmapTreeConflictFailsClosed)
{
    for (const uint32_t type : {level_surface::kTreeTypeST, level_surface::kTreeTypePM}) {
        SetupScene({"base", "mask", "lmap"}, {{}, {kBase, kMask, kLmap}}, TreeLayout(),
            type, Kind::Base, true);
        Binding out{};
        CHECK(!level_hemi::resolve(MakeDraw(), out));
    }
}

TEST(LevelHemi, LightmapTerrainConflictFailsClosed)
{
    SetupLightmapScene(Kind::Terrain);
    Binding out{};
    CHECK(!level_hemi::resolve(MakeDraw(), out));
}

// --- Non-lightmapped classification ---

TEST(LevelHemi, LayoutAloneNeverLightmaps)
{
    // Evidence control: non-lightmapped draws carry the same UV0@24/UV1@28
    // layout; without the 'lmap' third slot they must stay non-lightmapped.
    SetupScene({"base", "mask", "detail"}, {{}, {kBase, kMask, 2u}},
        LightmapLayout(), 0, Kind::Base);
    Binding out{};
    CHECK(level_hemi::resolve(MakeDraw(), out));
    CHECK_EQ(AsUint(out.source), AsUint(Source::Vertex));
    CHECK_EQ(out.image, kBase);
}

TEST(LevelHemi, ThirdSlotPresentButNotLmapIsVertex)
{
    SetupScene({"base", "mask", "detail"}, {{}, {kBase, kMask, 2u}},
        StaticLayout(), 0, Kind::Base);
    Binding out{};
    CHECK(level_hemi::resolve(MakeDraw(), out));
    CHECK_EQ(AsUint(out.source), AsUint(Source::Vertex));
    CHECK_EQ(out.image, kBase);
}

TEST(LevelHemi, OnlyTwoSlotsIsVertex)
{
    SetupPlainScene();
    Binding out{};
    CHECK(level_hemi::resolve(MakeDraw(), out));
    CHECK_EQ(AsUint(out.source), AsUint(Source::Vertex));
    CHECK_EQ(out.image, kBase);
}

TEST(LevelHemi, CutoutIsVertex)
{
    SetupPlainScene(Kind::Cutout);
    Binding out{};
    CHECK(level_hemi::resolve(MakeDraw(), out));
    CHECK_EQ(AsUint(out.source), AsUint(Source::Vertex));
    CHECK_EQ(out.image, kBase);
}

TEST(LevelHemi, TerrainIsTerrain)
{
    SetupPlainScene(Kind::Terrain);
    Binding out{};
    CHECK(level_hemi::resolve(MakeDraw(), out));
    CHECK_EQ(AsUint(out.source), AsUint(Source::Terrain));
    CHECK_EQ(out.image, kBase);
}

TEST(LevelHemi, TerrainAtUv0Offset28IsTerrain)
{
    SetupPlainScene(Kind::Terrain, 28);
    Binding out{};
    CHECK(level_hemi::resolve(MakeDraw(), out));
    CHECK_EQ(AsUint(out.source), AsUint(Source::Terrain));
    CHECK_EQ(out.image, kBase);
}

TEST(LevelHemi, TreesResolveAsTree)
{
    for (const uint32_t type : {level_surface::kTreeTypeST, level_surface::kTreeTypePM}) {
        SetupScene({"base", "mask", "detail", "noise", "bark"}, {{}, {kBase, kBark}},
            TreeLayout(), type, Kind::Base, true);
        Binding out{};
        CHECK(level_hemi::resolve(MakeDraw(), out));
        CHECK_EQ(AsUint(out.source), AsUint(Source::Tree));
        CHECK_EQ(out.image, kBase);
    }
}

// --- level_surface::resolve rejections propagate ---

TEST(LevelHemi, SurfaceResolveFailuresPropagate)
{
    struct Variant { uint32_t material; uint32_t baseImage; uint32_t stride; };
    const Variant variants[] = {
        {0u, kBase, 32u},            // reserved shader 0
        {1u, 0xFFFFFFFFu, 32u},      // bad base image id
        {1u, kBase, 16u},            // stride mismatch
    };
    for (const Variant& v : variants) {
        SetupPlainScene();
        Binding out{};
        Draw d = MakeDraw();
        d.material = v.material;
        d.stride = v.stride;
        if (v.baseImage != kBase) {
            level_surface::instance().materials[1].images[0] = v.baseImage;
            level_surface::instance().materials[1].images[1] = v.baseImage;
        }
        CHECK(!level_hemi::resolve(d, out));
    }
}

TEST(LevelHemi, UnreadyTextureCatalogFails)
{
    SetupPlainScene();
    level_texture::instance().ready = false;
    Binding out{};
    CHECK(!level_hemi::resolve(MakeDraw(), out));
}

TEST(LevelHemi, UnreadySurfaceCatalogFails)
{
    SetupPlainScene();
    level_surface::instance().ready = false;
    Binding out{};
    CHECK(!level_hemi::resolve(MakeDraw(), out));
}
} // namespace
