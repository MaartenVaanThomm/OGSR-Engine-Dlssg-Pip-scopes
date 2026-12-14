// N4.2 reduced static surface selection.
// N4.3 canonical tree layout and ST/PM selection tests by Amazon Ergo 1.0
// (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0; amazon-bedrock).
//
// Amazon Ergo 1.0 (Bedrock US), model ID us.amazon.ergo-1.0,
// provider amazon-bedrock, December 2026.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock).

#include "mini_test.h"

#include "../ogsr_engine/Include/level_reader_catalog.h"
#include "../ogsr_engine/Include/vk_surface_draws.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace
{

level_reader::Element elem(uint16_t offset, uint8_t type, uint8_t usage)
{
    level_reader::Element e{};
    e.stream = 0;
    e.offset = offset;
    e.type = type;
    e.method = 0;
    e.usage = usage;
    e.usageIndex = 0;
    return e;
}

level_reader::VertexBuffer makeSurfaceVb(uint32_t uvOffset)
{
    level_reader::VertexBuffer vb;
    vb.stride = 32;
    vb.vertexCount = 16;
    vb.elements = {
        elem(0, 2, 0),  // Float3 POSITION0
        elem(12, 4, 3), // Color4x8 NORMAL0
        elem(16, 4, 6), // Color4x8 TANGENT0
        elem(20, 4, 7), // Color4x8 BINORMAL0
    };
    if (uvOffset == 24)
    {
        vb.elements.push_back(elem(24, 6, 5)); // Short2 TEXCOORD0 at 24
        vb.elements.push_back(elem(28, 6, 5)); // Short2 TEXCOORD1 at 28
        vb.elements.back().usageIndex = 1;
    }
    else
    {
        vb.elements.push_back(elem(24, 4, 10)); // Color4x8 COLOR0 padding
        vb.elements.push_back(elem(28, 6, 5));  // Short2 TEXCOORD0 at 28
    }
    vb.bytes.assign(static_cast<size_t>(vb.vertexCount) * vb.stride, 0x5Au);
    return vb;
}

level_reader::VertexBuffer makeTreeVb()
{
    level_reader::VertexBuffer vb;
    vb.stride = 32;
    vb.vertexCount = 16;
    vb.elements = {
        elem(0, 2, 0),  // Float3 POSITION0
        elem(12, 4, 3), // Color4x8 NORMAL0
        elem(16, 4, 6), // Color4x8 TANGENT0
        elem(20, 4, 7), // Color4x8 BINORMAL0
        elem(24, 7, 5), // Short4 TEXCOORD0 at 24
    };
    vb.bytes.assign(static_cast<size_t>(vb.vertexCount) * vb.stride, 0x5Au);
    return vb;
}

level_reader::VertexBuffer makeUnsupportedVb()
{
    level_reader::VertexBuffer vb;
    vb.stride = 28;
    vb.vertexCount = 16;
    vb.elements = {
        elem(0, 2, 0),
        elem(12, 4, 3),
        elem(16, 4, 6),
        elem(20, 4, 7),
        elem(24, 4, 10),
    };
    vb.bytes.assign(static_cast<size_t>(vb.vertexCount) * vb.stride, 0x5Au);
    return vb;
}

level_reader::GeometryRef geom(uint32_t vb, uint32_t ib, uint32_t vBase, uint32_t vCount,
                               uint32_t iBase, uint32_t iCount)
{
    level_reader::GeometryRef ref{};
    ref.valid = true;
    ref.vbId = vb;
    ref.ibId = ib;
    ref.vBase = vBase;
    ref.vCount = vCount;
    ref.iBase = iBase;
    ref.iCount = iCount;
    return ref;
}

level_reader::Visual visual(uint32_t id, uint32_t type, uint32_t shader)
{
    level_reader::Visual v{};
    v.id = id;
    v.type = type;
    v.shaderId = shader;
    return v;
}

struct Fixture
{
    level_reader::Level level;

    Fixture()
    {
        level.shaders = {
            {std::string(), std::string(), std::string()},
            {"default/tex", "default", "tex"},
            {"def_shaders\\def_vertex/tex", "def_shaders\\def_vertex", "tex"},
            {"def_shaders\\def_aref_noblend/tex", "def_shaders\\def_aref_noblend", "tex"},
            {"materials\\wall/tex", "materials\\wall", "tex"},
        };
        level.normalVbs = {makeSurfaceVb(24), makeSurfaceVb(28), makeUnsupportedVb()};
        level_reader::IndexBuffer ib;
        ib.indexCount = 36;
        ib.indices.resize(ib.indexCount);
        for (uint32_t i = 0; i < ib.indexCount; ++i)
            ib.indices[i] = static_cast<uint16_t>(i % 16u);
        level.normalIbs = {ib};

        level_reader::Visual v0 = visual(0, level_reader::kTypeNormal, 1);
        v0.normal.ref = geom(0, 0, 0, 16, 0, 12);
        level.visuals.push_back(v0);

        level_reader::Visual v1 = visual(1, level_reader::kTypeProgressive, 2);
        v1.normal.ref = geom(1, 0, 0, 16, 12, 12);
        v1.normal.windows = {{0, 2, 4}, {4, 2, 4}};
        v1.normal.swiSource = level_reader::SwiSource::Inline;
        level.visuals.push_back(v1);

        level_reader::Visual v2 = visual(2, level_reader::kTypeNormal, 3);
        v2.normal.ref = geom(0, 0, 0, 16, 24, 12);
        level.visuals.push_back(v2);

        level_reader::Visual v3 = visual(3, level_reader::kTypeNormal, 4);
        v3.normal.ref = geom(0, 0, 0, 16, 0, 12);
        level.visuals.push_back(v3);

        level_reader::Visual v4 = visual(4, level_reader::kTypeTreeSt, 1);
        v4.normal.ref = geom(0, 0, 0, 16, 0, 12);
        level.visuals.push_back(v4);

        level_reader::Visual v5 = visual(5, level_reader::kTypeProgressive, 1);
        v5.normal.ref = geom(0, 0, 0, 16, 0, 12);
        level.visuals.push_back(v5);

        level_reader::Visual v6 = visual(6, level_reader::kTypeNormal, 1);
        v6.normal.ref = geom(2, 0, 0, 16, 0, 12);
        level.visuals.push_back(v6);

        level_reader::Visual v7 = visual(7, level_reader::kTypeHierarchy, 0);
        level.visuals.push_back(v7);
    }
};

struct CatalogScope
{
    CatalogScope()
    {
        level_catalog::instance().clear();
        level_texture::instance() = level_texture::Catalog{};
        level_surface::instance() = level_surface::Catalog{};
    }
    ~CatalogScope()
    {
        level_catalog::instance().clear();
        level_texture::instance() = level_texture::Catalog{};
        level_surface::instance() = level_surface::Catalog{};
    }
};

void bindMaterials()
{
    auto& textures = level_texture::instance();
    textures.ready = true;
    textures.names = {"tex"};
    textures.materials.assign(5, level_texture::Material{});

    auto& surfaces = level_surface::instance();
    surfaces.ready = true;
    surfaces.foliage = false;
    surfaces.materials.assign(5, level_surface::Binding{});
    for (uint32_t id = 1; id < surfaces.materials.size(); ++id)
    {
        level_surface::Binding& b = surfaces.materials[id];
        b.kind = id == 1 ? level_surface::Kind::Terrain
                : id == 2 ? level_surface::Kind::Base
                : id == 3 ? level_surface::Kind::Cutout
                          : level_surface::Kind::Diagnostic;
        for (uint32_t slot = 0; slot < 6; ++slot)
            b.images[slot] = 0;
        b.scale = 1.f;
        b.alphaRef = 0.f;
    }
    for (uint32_t slot = 0; slot < 6; ++slot)
        surfaces.materials[0].images[slot] = 0xFFFFFFFFu;
}

bool prepare(Fixture& fixture)
{
    std::string error;
    if (!level_reader_catalog::populate(fixture.level, false, level_catalog::instance(), error))
        return false;
    bindMaterials();
    return true;
}

} // namespace

TEST(VkSurface, SelectsNormalAndProgressiveStaticDrawsIncludingCutouts)
{
    CatalogScope scope;
    Fixture fixture;
    CHECK(prepare(fixture));

    std::vector<uint32_t> uv;
    std::string error = "stale";
    CHECK(vk_surface::normalUvOffsets(fixture.level, uv, error));
    CHECK(error.empty());
    CHECK_EQ(uv.size(), 3u);
    CHECK_EQ(uv[0], 24u);
    CHECK_EQ(uv[1], 28u);
    CHECK_EQ(uv[2], 0u);

    vk_surface::Selection selection;
    CHECK(vk_surface::select(fixture.level, selection, error));
    CHECK(error.empty());
    CHECK_EQ(selection.entries.size(), 4u);
    CHECK_EQ(selection.terrain, 1u);
    CHECK_EQ(selection.buildings, 1u);
    CHECK_EQ(selection.cutouts, 1u);
    CHECK_EQ(selection.diagnostic, 1u);
    CHECK_EQ(selection.structural, 1u);
    CHECK_EQ(selection.unsupported, 3u); // tree, empty progressive, unsupported layout

    CHECK_EQ(selection.entries[0].draw.visual, 0u);
    CHECK_EQ(selection.entries[0].draw.ordinal, 0u);
    CHECK(selection.entries[0].windows.empty());
    CHECK_EQ(selection.entries[1].draw.visual, 1u);
    CHECK_EQ(selection.entries[1].draw.ordinal, 1u);
    CHECK_EQ(selection.entries[1].draw.vb, 1u);
    CHECK_EQ(selection.entries[1].windows.size(), 2u);
    CHECK_EQ(selection.entries[1].windows[1].offset, 4u);
    CHECK_EQ(selection.entries[1].windows[1].vertices, 4u);
    CHECK_EQ(selection.entries[1].windows[1].triangles, 2u);
    CHECK_EQ(selection.entries[2].draw.visual, 2u);
    CHECK_EQ(selection.entries[3].draw.visual, 3u);

    const level_surface::Binding* binding = nullptr;
    uint32_t resolvedUv = 0;
    CHECK(level_surface::resolve(selection.entries[1].draw, binding, resolvedUv));
    CHECK(binding != nullptr);
    CHECK_EQ(resolvedUv, 28u);
    CHECK(binding->kind == level_surface::Kind::Base);
}

TEST(VkSurface, RejectsProgressiveWindowsOutsideTheWidenedAbsoluteIndexRange)
{
    CatalogScope scope;
    Fixture fixture;
    CHECK(prepare(fixture));
    // Keep the N1 visual and relative windows legal, then make the catalog's
    // independent IB container view shorter than the widened absolute window
    // end (iBase + offset + 3*numTris). This is the guard the runtime observer
    // repeats against the actual R4/VK container size.
    level_catalog::instance().normalIBs[0].indexCount = 28;
    fixture.level.visuals[1].normal.ref.iBase = 20;
    fixture.level.visuals[1].normal.ref.iCount = 12;

    vk_surface::Selection selection;
    std::string error;
    CHECK(!vk_surface::select(fixture.level, selection, error));
    CHECK(selection.entries.empty());
    CHECK(error.find("widened absolute progressive index range") != std::string::npos);
}

TEST(VkSurface, NormalVisualWithSlideWindowsKeepsItsFullRange)
{
    CatalogScope scope;
    Fixture fixture;
    level_reader::Visual v = visual(8, level_reader::kTypeNormal, 1);
    v.normal.ref = geom(0, 0, 0, 16, 0, 12);
    v.normal.windows = {{0, 2, 4}};
    v.normal.swiSource = level_reader::SwiSource::Inline;
    fixture.level.visuals.push_back(v);
    CHECK(prepare(fixture));

    vk_surface::Selection selection;
    std::string error;
    CHECK(vk_surface::select(fixture.level, selection, error));
    bool found = false;
    for (const auto& entry : selection.entries)
    {
        if (entry.draw.visual != 8u) continue;
        found = true;
        CHECK_EQ(entry.draw.firstIndex, 0u);
        CHECK_EQ(entry.draw.indexCount, 12u);
        CHECK(entry.windows.empty());
    }
    CHECK(found);
}

TEST(VkSurface, ZeroTriangleProgressiveWindowIsRegisteredButNotDrawn)
{
    CatalogScope scope;
    Fixture fixture;
    level_reader::Visual v = visual(8, level_reader::kTypeProgressive, 2);
    v.normal.ref = geom(1, 0, 0, 16, 0, 0);
    v.normal.windows = {{0, 0, 0}};
    v.normal.swiSource = level_reader::SwiSource::Inline;
    fixture.level.visuals.push_back(v);
    CHECK(prepare(fixture));

    vk_surface::Selection selection;
    std::string error;
    CHECK(vk_surface::select(fixture.level, selection, error));
    CHECK(error.empty());
    bool found = false;
    for (const auto& entry : selection.entries)
    {
        if (entry.draw.visual != 8u) continue;
        found = true;
        CHECK_EQ(entry.windows.size(), 1u);
        CHECK_EQ(entry.windows[0].triangles, 0u);
        CHECK_EQ(entry.draw.indexCount, 0u);
    }
    CHECK(found);
}

TEST(VkSurface, CanonicalLayoutsAcceptBothCordonTailsAndRejectOthers)
{
    Fixture fixture;
    const level_geometry::VertexLayout uv24 =
        level_reader_catalog::detail::makeLayout(fixture.level.normalVbs[0]);
    const level_geometry::VertexLayout uv28 =
        level_reader_catalog::detail::makeLayout(fixture.level.normalVbs[1]);
    CHECK_EQ(vk_surface::canonicalUvOffset(uv24), 24u);
    CHECK_EQ(vk_surface::canonicalUvOffset(uv28), 28u);

    level_geometry::VertexLayout extra = uv28;
    extra.elementCount = 7;
    CHECK_EQ(vk_surface::canonicalUvOffset(extra), 0u);

    level_geometry::VertexLayout tree = uv24;
    tree.elements[4].type = level_geometry::Short4;
    CHECK_EQ(vk_surface::canonicalUvOffset(tree), 0u);

    level_geometry::VertexLayout wrongOrder = uv28;
    std::swap(wrongOrder.elements[4], wrongOrder.elements[5]);
    CHECK_EQ(vk_surface::canonicalUvOffset(wrongOrder), 0u);

    const level_geometry::VertexLayout treeLayout =
        level_reader_catalog::detail::makeLayout(makeTreeVb());
    CHECK(vk_surface::canonicalTreeLayout(treeLayout));
    CHECK_EQ(vk_surface::canonicalUvOffset(treeLayout), 0u);
    level_geometry::VertexLayout treeShort2 = treeLayout;
    treeShort2.elements[4].type = level_geometry::Short2;
    CHECK(!vk_surface::canonicalTreeLayout(treeShort2));
    CHECK(!vk_surface::canonicalTreeLayout(tree)); // six-element static tail
}

TEST(VkSurface, RejectsCatalogWindowMismatch)
{
    CatalogScope scope;
    Fixture fixture;
    CHECK(prepare(fixture));
    fixture.level.visuals[1].normal.windows[1].numVerts = 5;

    vk_surface::Selection selection;
    std::string error;
    CHECK(!vk_surface::select(fixture.level, selection, error));
    CHECK(selection.entries.empty());
    CHECK(error.find("catalog window") != std::string::npos);
}

TEST(VkSurface, FoliageRegistersStAndPmWithCanonicalTreeLayout)
{
    CatalogScope scope;
    Fixture fixture;
    fixture.level.normalVbs.push_back(makeTreeVb());
    fixture.level.visuals[4].normal.ref = geom(3, 0, 0, 16, 0, 12);

    level_reader::Visual pm = visual(8, level_reader::kTypeTreePm, 1);
    pm.normal.ref = geom(3, 0, 0, 16, 0, 12);
    pm.normal.windows = {{0, 2, 4}, {4, 2, 4}};
    pm.normal.swiSource = level_reader::SwiSource::Global;
    fixture.level.visuals.push_back(pm);

    CHECK(prepare(fixture));
    level_surface::instance().foliage = true;

    std::vector<uint32_t> uv;
    std::string error;
    CHECK(vk_surface::normalUvOffsets(fixture.level, uv, error));
    CHECK_EQ(uv.size(), 4u);
    CHECK_EQ(uv[3], vk_game::treeLayout);

    vk_surface::Selection selection;
    CHECK(vk_surface::select(fixture.level, selection, error));
    CHECK(error.empty());
    CHECK_EQ(selection.entries.size(), 6u);
    CHECK_EQ(selection.entries[4].draw.visual, 4u);
    CHECK_EQ(selection.entries[4].draw.ordinal, 4u);
    CHECK_EQ(selection.entries[4].draw.stride, 32u);
    CHECK(selection.entries[4].windows.empty());
    CHECK_EQ(selection.entries[5].draw.visual, 8u);
    CHECK_EQ(selection.entries[5].draw.ordinal, 5u);
    CHECK_EQ(selection.entries[5].windows.size(), 2u);
    CHECK_EQ(selection.entries[5].windows[1].offset, 4u);
    CHECK_EQ(selection.entries[5].windows[1].vertices, 4u);
    CHECK_EQ(selection.entries[5].windows[1].triangles, 2u);

    const level_surface::Binding* binding = nullptr;
    uint32_t resolvedUv = 0;
    CHECK(level_surface::resolve(selection.entries[4].draw, binding, resolvedUv));
    CHECK(binding != nullptr);
    CHECK_EQ(resolvedUv, 24u);
}

TEST(VkSurface, FoliageRejectsNonCanonicalTreeLayoutInsteadOfSkipping)
{
    CatalogScope scope;
    Fixture fixture;
    level_reader::VertexBuffer tree = makeTreeVb();
    tree.elements[4].type = 6; // Short2 tail: neither a static nor a tree layout
    fixture.level.normalVbs.push_back(tree);
    fixture.level.visuals[4].normal.ref = geom(3, 0, 0, 16, 0, 12);
    CHECK(prepare(fixture));
    level_surface::instance().foliage = true;

    vk_surface::Selection selection;
    std::string error;
    CHECK(!vk_surface::select(fixture.level, selection, error));
    CHECK(selection.entries.empty());
    CHECK(error.find("canonical Short4") != std::string::npos);
}

TEST(VkSurface, FoliageRejectsPmWindowBeyondTheWidenedAbsoluteIndexRange)
{
    CatalogScope scope;
    Fixture fixture;
    fixture.level.normalVbs.push_back(makeTreeVb());
    fixture.level.visuals[4].normal.ref = geom(3, 0, 0, 16, 0, 12);
    level_reader::Visual pm = visual(8, level_reader::kTypeTreePm, 1);
    pm.normal.ref = geom(3, 0, 0, 16, 0, 12);
    pm.normal.windows = {{4, 2, 4}}; // legal in the catalog, widened below after populate
    pm.normal.swiSource = level_reader::SwiSource::Global;
    fixture.level.visuals.push_back(pm);
    CHECK(prepare(fixture));
    const level_catalog::VisualEntry* entry = level_catalog::instance().findVisual(8);
    CHECK(entry != nullptr);
    level_catalog::instance().windows[entry->normal.windowBegin] = {8, 2, 4};
    fixture.level.visuals[8].normal.windows[0] = {8, 2, 4}; // iBase 0 + 8 + 6 > iCount 12
    level_surface::instance().foliage = true;

    vk_surface::Selection selection;
    std::string error;
    CHECK(!vk_surface::select(fixture.level, selection, error));
    CHECK(selection.entries.empty());
    if (error.find("absolute index range") == std::string::npos)
        std::printf("PM range error: %s\n", error.c_str());
    CHECK(error.find("absolute index range") != std::string::npos);
}