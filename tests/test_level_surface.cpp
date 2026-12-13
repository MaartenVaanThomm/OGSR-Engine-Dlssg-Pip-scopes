#include "mini_test.h"

#include "../ogsr_engine/Include/level_surface.h"
#include "../ogsr_engine/Include/level_catalog.h"
#include "../ogsr_engine/Include/level_view.h"
#include "../ogsr_engine/Include/level_texture.h"
#include "../ogsr_engine/Include/level_geometry.h"

#include <cstdint>
#include <vector>
#include <string>

namespace
{
using level_catalog::Catalog;
using level_catalog::VisualEntry;
using level_catalog::SlideWindow;
using level_catalog::VertexBufferMeta;
using level_geometry::Element;
using level_geometry::VertexLayout;
using level_geometry::GeometryRef;
using level_surface::Binding;
using level_surface::Kind;
using level_view::Draw;

// --- Helpers to build a minimal ready catalog for level_surface.resolve ---

// Minimal texture catalog with 6 valid image ids (indices 0..5)
void MakeReadyTextureCatalog()
{
    auto& tex = level_texture::instance();
    tex.names = {"base", "mask", "detail_r", "detail_g", "detail_b", "detail_a"};
    tex.ready = true;
}

// Minimal level catalog with one valid visual and one normal VB/IB
// Uses the global level_catalog::instance()
void MakeReadyLevelCatalog(uint32_t vbId = 0, uint32_t ibId = 0)
{
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    // Vertex layout: Float3 Position @0, Color4x8 Normal@12, Tangent@16, Binormal@20, Short2 TexCoord@24
    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, vbId, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, ibId, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
    v.shaderId = 1; // material index 1 (shader 0 is reserved/empty)
    v.normal.ref.valid = true;
    v.normal.ref.vbId = vbId;
    v.normal.ref.ibId = ibId;
    v.normal.ref.vBase = 0;
    v.normal.ref.vCount = 8;
    v.normal.ref.iBase = 0;
    v.normal.ref.iCount = 12;
    v.normal.ref.lodCount = 0;

    cat.addVisual(v, nullptr, 0, nullptr, 0);
    cat.finalize();
}

// Material binding with all six texture ids valid (indices 0..5)
void AddValidBinding(Kind kind = Kind::Base)
{
    auto& surfCat = level_surface::instance();
    Binding b{};
    b.kind = kind;
    b.images[0] = 0; // base
    b.images[1] = 1; // mask
    b.images[2] = 2; // detail R
    b.images[3] = 3; // detail G
    b.images[4] = 4; // detail B
    b.images[5] = 5; // detail A
    b.scale = 1.0f;
    b.alphaRef = 0.0f;
    if (kind == Kind::Cutout)
        b.alphaRef = 0.5f;

    // materials vector is indexed by shader id (material id)
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{}); // index 0: reserved, never used
    surfCat.materials.push_back(b);         // index 1: our test material
    surfCat.ready = true;
}

// A valid draw that should resolve with the above setup
Draw MakeValidDraw(uint32_t material = 1, uint32_t vb = 0, uint32_t ib = 0, uint32_t visual = 0, uint32_t stride = 32)
{
    Draw d{};
    d.ordinal = 0;
    d.visual = visual;
    d.material = material;
    d.vb = vb;
    d.ib = ib;
    d.stride = stride;
    d.baseVertex = 0;
    d.vertexCount = 8;
    d.firstIndex = 0;
    d.indexCount = 12;
    return d;
}

// Reset all global catalogs between tests
void ResetCatalogs()
{
    level_surface::instance() = level_surface::Catalog{};
    level_catalog::instance() = level_catalog::Catalog{};
    level_texture::instance() = level_texture::Catalog{};
}

// --- Tests ---

TEST(LevelSurface, ResolveSuccessUVOffset24)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding(Kind::Base);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(level_surface::resolve(d, out, uvOffset));
    CHECK(out != nullptr);
    CHECK_EQ(uvOffset, 24u);
    CHECK_EQ(static_cast<uint32_t>(out->kind), static_cast<uint32_t>(Kind::Base));
}

TEST(LevelSurface, ResolveSuccessUVOffset28)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    // Build catalog with TexCoord at offset 28
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 28}; // offset 28

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding(Kind::Base);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(level_surface::resolve(d, out, uvOffset));
    CHECK(out != nullptr);
    CHECK_EQ(uvOffset, 28u);
}

TEST(LevelSurface, ResolveAllKinds)
{
    for (uint32_t k = 0; k <= static_cast<uint32_t>(Kind::Cutout); ++k)
    {
        ResetCatalogs();
        MakeReadyTextureCatalog();
        MakeReadyLevelCatalog();
        AddValidBinding(static_cast<Kind>(k));

        const Binding* out = nullptr;
        uint32_t uvOffset = 0;
        Draw d = MakeValidDraw();
        CHECK(level_surface::resolve(d, out, uvOffset));
        CHECK(out != nullptr);
        CHECK_EQ(static_cast<uint32_t>(out->kind), k);
    }
}

TEST(LevelSurface, ResolveValidSixTextureIds)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(level_surface::resolve(d, out, uvOffset));
    CHECK(out != nullptr);
    // Verify all six texture ids are valid (0..5)
    for (uint32_t i = 0; i < 6; ++i)
        CHECK(out->images[i] < 6);
}

TEST(LevelSurface, ResolveMissingSurfaceCatalogReady)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    // Unready surface catalog
    level_surface::instance().ready = false;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveMissingTextureCatalogReady)
{
    ResetCatalogs();
    // Texture catalog not ready
    level_texture::instance().ready = false;

    MakeReadyLevelCatalog();
    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveMissingLevelCatalogReady)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    // Unready level catalog
    level_catalog::instance().ready = false;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveMaterialZero)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw(0); // material 0 is reserved

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveMaterialOutOfBounds)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw(99); // material index beyond vector size

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveInvalidKind)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();

    // Add binding with invalid kind ( > Cutout )
    Binding b{};
    b.kind = static_cast<Kind>(99);
    b.images[0] = 0; b.images[1] = 1; b.images[2] = 2; b.images[3] = 3; b.images[4] = 4; b.images[5] = 5;
    b.scale = 1.0f; b.alphaRef = 0.0f;

    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{}); // index 0
    surfCat.materials.push_back(b);         // index 1
    surfCat.ready = true;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveInvalidScale)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();

    Binding b{};
    b.kind = Kind::Base;
    b.images[0] = 0; b.images[1] = 1; b.images[2] = 2; b.images[3] = 3; b.images[4] = 4; b.images[5] = 5;
    b.scale = -1.0f; // invalid: must be > 0 and finite
    b.alphaRef = 0.0f;

    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{});
    surfCat.materials.push_back(b);
    surfCat.ready = true;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveInvalidAlphaRef)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();

    Binding b{};
    b.kind = Kind::Cutout;
    b.images[0] = 0; b.images[1] = 1; b.images[2] = 2; b.images[3] = 3; b.images[4] = 4; b.images[5] = 5;
    b.scale = 1.0f;
    b.alphaRef = 1.5f; // invalid: must be in [0, 1]

    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{});
    surfCat.materials.push_back(b);
    surfCat.ready = true;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveAlphaRefNegative)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();

    Binding b{};
    b.kind = Kind::Cutout;
    b.images[0] = 0; b.images[1] = 1; b.images[2] = 2; b.images[3] = 3; b.images[4] = 4; b.images[5] = 5;
    b.scale = 1.0f;
    b.alphaRef = -0.1f; // invalid: must be >= 0

    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{});
    surfCat.materials.push_back(b);
    surfCat.ready = true;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveAlphaRefNaN)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();

    Binding b{};
    b.kind = Kind::Cutout;
    b.images[0] = 0; b.images[1] = 1; b.images[2] = 2; b.images[3] = 3; b.images[4] = 4; b.images[5] = 5;
    b.scale = 1.0f;
    b.alphaRef = std::numeric_limits<float>::quiet_NaN(); // invalid: must be finite

    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{});
    surfCat.materials.push_back(b);
    surfCat.ready = true;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveScaleNaN)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();

    Binding b{};
    b.kind = Kind::Base;
    b.images[0] = 0; b.images[1] = 1; b.images[2] = 2; b.images[3] = 3; b.images[4] = 4; b.images[5] = 5;
    b.scale = std::numeric_limits<float>::quiet_NaN(); // invalid: must be finite
    b.alphaRef = 0.0f;

    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{});
    surfCat.materials.push_back(b);
    surfCat.ready = true;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveScaleInfinity)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();

    Binding b{};
    b.kind = Kind::Base;
    b.images[0] = 0; b.images[1] = 1; b.images[2] = 2; b.images[3] = 3; b.images[4] = 4; b.images[5] = 5;
    b.scale = std::numeric_limits<float>::infinity(); // invalid: must be finite
    b.alphaRef = 0.0f;

    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{});
    surfCat.materials.push_back(b);
    surfCat.ready = true;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveTextureIdOutOfBounds)
{
    ResetCatalogs();
    MakeReadyTextureCatalog(); // 6 textures (indices 0..5)
    MakeReadyLevelCatalog();

    Binding b{};
    b.kind = Kind::Base;
    b.images[0] = 0; b.images[1] = 1; b.images[2] = 2; b.images[3] = 3; b.images[4] = 4; b.images[5] = 99; // invalid
    b.scale = 1.0f; b.alphaRef = 0.0f;

    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{});
    surfCat.materials.push_back(b);
    surfCat.ready = true;

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveVisualNotFound)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw(1, 0, 0, 99); // visual index 99 doesn't exist

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveShaderIdMismatch)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw(2); // material 2, but visual has shaderId 1

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveBadVBIBIds)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw(1, 99, 99); // vb/ib ids don't match visual's ref

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveWrongStride)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw(1, 0, 0, 0, 20); // stride 20, but VB layout stride is 32

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveVBStrideNot32)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    // Build catalog with VB stride != 32
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 20, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 20;
    layout.vertexCount = 8;
    layout.elementCount = 2;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Float2, level_geometry::TexCoord, 0, 0, 12};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw(1, 0, 0, 0, 20);

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveMissingPosition)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    // Layout missing Position element
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 4;
    layout.elements[0] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[3] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolvePositionWrongOffset)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    // Position at offset 12 instead of 0
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 12}; // wrong offset
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 0};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolvePositionWrongType)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    // Position as Float4 instead of Float3
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float4, level_geometry::Position, 0, 0, 0}; // wrong type
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolvePositionWrongStream)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    // Position on stream 1 instead of 0
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {1, level_geometry::Float3, level_geometry::Position, 0, 0, 0}; // wrong stream
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveMissingNormal)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 4;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[3] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveNormalWrongOffset)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 8}; // wrong offset (should be 12)
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveNormalWrongType)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Float3, level_geometry::Normal, 0, 0, 12}; // wrong type (should be Color4x8)
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveMissingTangent)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 4;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[3] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveMissingBinormal)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 4;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveMissingTexCoord)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 4;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveTexCoordWrongOffset)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 12}; // wrong offset (not 24 or 28)

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveTexCoordWrongType)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Float2, level_geometry::TexCoord, 0, 0, 24}; // wrong type (should be Short2)

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveTexCoordWrongUsage)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::Normal, 0, 0, 24}; // wrong usage (should be TexCoord)

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveTexCoordWrongUsageIndex)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 1, 0, 24}; // wrong usageIndex (should be 0)

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveTexCoordWrongMethod)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 1, 24}; // wrong method (should be 0)

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveDuplicateTexCoord)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 6;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};
    layout.elements[5] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 28}; // duplicate eligible TEXCOORD0

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveInvalidVBMeta)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    // Remove VB from catalog
    level_catalog::instance().normalVBs.clear();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveTruncatedLayout)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = level_geometry::maxElements + 1; // truncated
    layout.truncated = true;

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveElementCountExceedsMax)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = level_geometry::maxElements + 1; // exceeds maxElements

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0;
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

    AddValidBinding();

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurface, ResolveLifecycle_CatalogNotReadyThenReady)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyLevelCatalog();
    AddValidBinding();

    // First: not ready
    level_surface::instance().ready = false;
    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeValidDraw();
    CHECK(!level_surface::resolve(d, out, uvOffset));

    // Then: ready
    level_surface::instance().ready = true;
    CHECK(level_surface::resolve(d, out, uvOffset));
    CHECK(out != nullptr);
    CHECK_EQ(uvOffset, 24u);
}

} // namespace