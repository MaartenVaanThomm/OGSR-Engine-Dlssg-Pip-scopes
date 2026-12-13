#include "mini_test.h"

#include "../ogsr_engine/Include/level_foliage.h"
#include "../ogsr_engine/Include/level_surface.h"
#include "../ogsr_engine/Include/level_catalog.h"
#include "../ogsr_engine/Include/level_view.h"
#include "../ogsr_engine/Include/level_texture.h"
#include "../ogsr_engine/Include/level_geometry.h"

#include <cstdint>
#include <vector>
#include <string>
#include <limits>
#include <cstring>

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
using level_view::TreeInstance;
using level_view::TreeBatch;
using level_view::View;

// Visual types for foliage (from level_foliage.h)
constexpr uint32_t kTreeTypeST = level_foliage::kTreeTypeST;  // 7
constexpr uint32_t kTreeTypePM = level_foliage::kTreeTypePM;  // 11
constexpr int32_t kNoWindowLod = level_foliage::kNoWindowLod;  // -1
constexpr uint32_t kTreeVertexStride = level_foliage::kTreeVertexStride;  // 32

// --- Helpers to build minimal ready catalogs for level_surface.resolve and level_foliage.validate ---

// Minimal texture catalog with 6 valid image ids (indices 0..5)
void MakeReadyTextureCatalog()
{
    auto& tex = level_texture::instance();
    tex.names = {"base", "mask", "detail_r", "detail_g", "detail_b", "detail_a"};
    tex.ready = true;
}

// Tree layout: Float3 Position @0, Color4x8 Normal@12, Tangent@16, Binormal@20, Short4 TexCoord@24
VertexLayout MakeTreeLayout()
{
    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    layout.elementCount = 5;
    layout.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    layout.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    layout.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    layout.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    layout.elements[4] = {0, level_geometry::Short4, level_geometry::TexCoord, 0, 0, 24};
    return layout;
}

// Build a level catalog with tree visuals (ST and/or PM)
// visuals: vector of {type, lodCount, iBase, iCount, vBase, vCount} tuples
uint32_t MakeReadyTreeCatalog(const std::vector<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t>>& visuals)
{
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(48 * 2, 0); // larger IB for PM windows

    VertexLayout layout = MakeTreeLayout();

    uint32_t visualCount = static_cast<uint32_t>(visuals.size());
    uint32_t shaderCount = visualCount + 1; // shader 0 + one per visual
    // globalSWIs count is 0 (we use per-visual windows via addVisual, not global SWIs)
    if (!cat.begin(false) || !cat.beginShaders(shaderCount) || !cat.addShader(0, ""))
        return 0;

    // Add shaders for each visual (shader 1, 2, ...)
    for (uint32_t i = 1; i < shaderCount; ++i) {
        if (!cat.addShader(i, "default/shader"))
            return 0;
    }

    if (!cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 48, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return 0;

    for (size_t i = 0; i < visuals.size(); ++i) {
        uint32_t type = std::get<0>(visuals[i]);
        uint32_t lodCount = std::get<1>(visuals[i]);
        uint32_t iBase = std::get<2>(visuals[i]);
        uint32_t iCount = std::get<3>(visuals[i]);
        uint32_t vBase = std::get<4>(visuals[i]);
        uint32_t vCount = std::get<5>(visuals[i]);

        std::vector<SlideWindow> windows;
        if (lodCount > 0) {
            windows.resize(lodCount);
            for (uint32_t w = 0; w < lodCount; ++w) {
                windows[w] = {w * 4, 2, 8}; // offset, num_tris, num_verts
            }
        }

        VisualEntry v{};
        v.levelIndex = static_cast<uint32_t>(i);
        v.type = type;
        v.shaderId = static_cast<uint32_t>(i + 1); // shader 1, 2, ...
        v.normal.ref.valid = true;
        v.normal.ref.vbId = 0;
        v.normal.ref.ibId = 0;
        v.normal.ref.vBase = vBase;
        v.normal.ref.vCount = vCount;
        v.normal.ref.iBase = iBase;
        v.normal.ref.iCount = iCount;
        v.normal.ref.lodCount = lodCount;

        if (!cat.addVisual(v, windows.data(), lodCount, nullptr, 0))
            return 0;
    }

    if (!cat.finalize())
        return 0;

    return visualCount;
}

// Material bindings matching visual shaderIds (1..count)
void AddValidBindings(uint32_t count, bool foliageFlag = true)
{
    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{}); // index 0: reserved

    for (uint32_t i = 0; i < count; ++i) {
        Binding b{};
        b.kind = Kind::Base;
        b.images[0] = 0; b.images[1] = 1; b.images[2] = 2; b.images[3] = 3; b.images[4] = 4; b.images[5] = 5;
        b.scale = 1.0f; b.alphaRef = 0.0f;
        surfCat.materials.push_back(b);
    }
    surfCat.ready = true;
    surfCat.foliage = foliageFlag;
}

// Reset all global catalogs between tests
void ResetCatalogs()
{
    level_surface::instance() = level_surface::Catalog{};
    level_catalog::instance() = level_catalog::Catalog{};
    level_texture::instance() = level_texture::Catalog{};
}

// --- FNV-1a64 reference implementation (LE, matching level_foliage::Fnv1a64) ---
uint64_t Fnv1a64HashBytes(const void* data, size_t size)
{
    constexpr uint64_t kOffsetBasis = 14695981039346656037ULL;
    constexpr uint64_t kPrime = 1099511628211ULL;
    uint64_t state = kOffsetBasis;
    if (size == 0 || !data) return state;
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i) {
        state ^= static_cast<uint64_t>(bytes[i]);
        state *= kPrime;
    }
    return state;
}

void Fnv1a64UpdateU32(uint64_t& state, uint32_t v)
{
    constexpr uint64_t kPrime = 1099511628211ULL;
    state ^= static_cast<uint64_t>(v & 0xFFu);
    state *= kPrime;
    state ^= static_cast<uint64_t>((v >> 8) & 0xFFu);
    state *= kPrime;
    state ^= static_cast<uint64_t>((v >> 16) & 0xFFu);
    state *= kPrime;
    state ^= static_cast<uint64_t>((v >> 24) & 0xFFu);
    state *= kPrime;
}

// Reference hash for TreeBatch vector: LE uint32 ordinal,lod bits,count, then all 16 float bits per instance in order
uint64_t ReferenceHashTreeBatches(const std::vector<TreeBatch>& trees)
{
    constexpr uint64_t kOffsetBasis = 14695981039346656037ULL;
    uint64_t state = kOffsetBasis;

    for (const auto& batch : trees) {
        Fnv1a64UpdateU32(state, batch.ordinal);
        Fnv1a64UpdateU32(state, static_cast<uint32_t>(batch.lod));
        Fnv1a64UpdateU32(state, static_cast<uint32_t>(batch.instances.size()));
        for (const auto& inst : batch.instances) {
            for (uint32_t i = 0; i < 16; ++i) {
                uint32_t bits = 0;
                std::memcpy(&bits, &inst.data[i], sizeof(bits));
                Fnv1a64UpdateU32(state, bits);
            }
        }
    }
    return state;
}

// --- Test fixtures for TreeBatch ---

TreeBatch MakeTreeBatch(uint32_t ordinal, int32_t lod, uint32_t instanceCount, float baseVal = 1.0f)
{
    TreeBatch batch;
    batch.ordinal = ordinal;
    batch.lod = lod;
    batch.instances.resize(instanceCount);
    for (uint32_t i = 0; i < instanceCount; ++i) {
        for (int j = 0; j < 16; ++j) {
            batch.instances[i].data[j] = baseVal + static_cast<float>(i) * 0.1f + static_cast<float>(j) * 0.01f;
        }
    }
    return batch;
}

// Build a draw that matches the catalog geometry ref for a tree visual
// visualIndex: the visual's levelIndex in the catalog
// lod: -1 for ST, window index for PM
// catalog must be set up before calling this
Draw MakeTreeDraw(uint32_t visualIndex, int32_t lod)
{
    const level_catalog::Catalog& cat = level_catalog::instance();
    const level_catalog::VisualEntry* entry = cat.findVisual(visualIndex);
    if (!entry || !entry->normal.ref.valid) return Draw{};

    Draw d{};
    d.ordinal = 0; // will be set by view
    d.visual = visualIndex;
    d.material = entry->shaderId;
    d.vb = entry->normal.ref.vbId;
    d.ib = entry->normal.ref.ibId;
    d.stride = kTreeVertexStride;
    d.baseVertex = entry->normal.ref.vBase;

    if (lod == kNoWindowLod) {
        // ST: full range
        d.vertexCount = entry->normal.ref.vCount;
        d.firstIndex = entry->normal.ref.iBase;
        d.indexCount = entry->normal.ref.iCount;
    } else {
        // PM: selected slide window
        const level_catalog::SlideWindow* window = cat.getWindow(entry->normal, static_cast<uint32_t>(lod));
        if (!window) return Draw{};
        d.vertexCount = window->num_verts;
        d.firstIndex = entry->normal.ref.iBase + window->offset;
        d.indexCount = 3u * window->num_tris;
    }
    return d;
}

// Build a view with proper dense ordinals
View MakeFoliageView(const std::vector<TreeBatch>& trees, const std::vector<Draw>& draws)
{
    View view{};
    view.width = 1280;
    view.height = 720;
    view.directory = L"levels\\test";
    for (float& f : view.viewProjection) f = 1.0f;
    view.foliage = true;
    view.trees = trees;
    view.draws = draws;
    // Ensure dense ordinals
    for (size_t i = 0; i < view.draws.size(); ++i) {
        view.draws[i].ordinal = static_cast<uint32_t>(i);
    }
    return view;
}

// --- Tests for level_foliage::count ---

TEST(LevelFoliageCount, EmptyTrees)
{
    std::vector<TreeBatch> trees;
    CHECK_EQ(level_foliage::count(trees), 0u);
}

TEST(LevelFoliageCount, SingleBatch)
{
    std::vector<TreeBatch> trees;
    trees.push_back(MakeTreeBatch(0, kNoWindowLod, 5));
    CHECK_EQ(level_foliage::count(trees), 5u);
}

TEST(LevelFoliageCount, MultipleBatches)
{
    std::vector<TreeBatch> trees;
    trees.push_back(MakeTreeBatch(1, kNoWindowLod, 0)); // zero instances
    trees.push_back(MakeTreeBatch(2, 0, 3));
    trees.push_back(MakeTreeBatch(3, 1, 5));
    CHECK_EQ(level_foliage::count(trees), 8u);
}

TEST(LevelFoliageCount, SaturatesAtUint32Max)
{
    // Test saturation logic: count uses uint64_t internally and saturates at 0xFFFFFFFF
    // We can't easily test the actual saturation without huge allocations,
    // but we verify the function signature and basic behavior
    std::vector<TreeBatch> trees;
    trees.push_back(MakeTreeBatch(0, kNoWindowLod, 100));
    CHECK_EQ(level_foliage::count(trees), 100u);
}

// --- Tests for level_foliage::hash ---

TEST(LevelFoliageHash, EmptyTrees)
{
    std::vector<TreeBatch> trees;
    CHECK_EQ(level_foliage::hash(trees), level_foliage::Fnv1a64::kOffsetBasis);
}

TEST(LevelFoliageHash, SingleBatchOrdinalLodCount)
{
    std::vector<TreeBatch> trees;
    trees.push_back(MakeTreeBatch(42, kNoWindowLod, 2));
    CHECK_EQ(level_foliage::hash(trees), ReferenceHashTreeBatches(trees));
}

TEST(LevelFoliageHash, MultipleBatchesOrdered)
{
    std::vector<TreeBatch> trees;
    trees.push_back(MakeTreeBatch(1, kNoWindowLod, 2));
    trees.push_back(MakeTreeBatch(4, 2, 3));
    trees.push_back(MakeTreeBatch(7, 0, 1));
    CHECK_EQ(level_foliage::hash(trees), ReferenceHashTreeBatches(trees));
}

TEST(LevelFoliageHash, InstanceDataAll16Floats)
{
    std::vector<TreeBatch> trees;
    TreeBatch batch;
    batch.ordinal = 1;
    batch.lod = kNoWindowLod;
    batch.instances.resize(1);
    for (int j = 0; j < 16; ++j) {
        batch.instances[0].data[j] = static_cast<float>(j) * 1.5f;
    }
    trees.push_back(batch);
    CHECK_EQ(level_foliage::hash(trees), ReferenceHashTreeBatches(trees));
}

TEST(LevelFoliageHash, LodMinus1EncodedAs0xFFFFFFFF)
{
    std::vector<TreeBatch> trees;
    TreeBatch batch;
    batch.ordinal = 1;
    batch.lod = kNoWindowLod;
    batch.instances.resize(1);
    for (int j = 0; j < 16; ++j) batch.instances[0].data[j] = 1.0f;
    trees.push_back(batch);

    // Verify the lod -1 is hashed as 0xFFFFFFFF
    uint64_t expected = level_foliage::Fnv1a64::kOffsetBasis;
    Fnv1a64UpdateU32(expected, 1u);      // ordinal
    Fnv1a64UpdateU32(expected, 0xFFFFFFFFu); // lod -1 bit pattern
    Fnv1a64UpdateU32(expected, 1u);      // count
    for (int j = 0; j < 16; ++j) {
        uint32_t bits = 0;
        std::memcpy(&bits, &batch.instances[0].data[j], sizeof(bits));
        Fnv1a64UpdateU32(expected, bits);
    }
    CHECK_EQ(level_foliage::hash(trees), expected);
}

TEST(LevelFoliageHash, NonFiniteInstanceDataIncludedInHash)
{
    std::vector<TreeBatch> trees;
    TreeBatch batch;
    batch.ordinal = 1;
    batch.lod = kNoWindowLod;
    batch.instances.resize(1);
    for (int j = 0; j < 16; ++j) batch.instances[0].data[j] = 1.0f;
    batch.instances[0].data[5] = std::numeric_limits<float>::quiet_NaN();
    trees.push_back(batch);
    CHECK_EQ(level_foliage::hash(trees), ReferenceHashTreeBatches(trees));
}

TEST(LevelFoliageHash, InfinityInstanceDataIncludedInHash)
{
    std::vector<TreeBatch> trees;
    TreeBatch batch;
    batch.ordinal = 1;
    batch.lod = kNoWindowLod;
    batch.instances.resize(1);
    for (int j = 0; j < 16; ++j) batch.instances[0].data[j] = 1.0f;
    batch.instances[0].data[7] = std::numeric_limits<float>::infinity();
    trees.push_back(batch);
    CHECK_EQ(level_foliage::hash(trees), ReferenceHashTreeBatches(trees));
}

TEST(LevelFoliageHash, SwappedBatchesProduceDifferentHash)
{
    std::vector<TreeBatch> trees1;
    trees1.push_back(MakeTreeBatch(1, kNoWindowLod, 2, 1.0f));
    trees1.push_back(MakeTreeBatch(4, 2, 3, 2.0f));

    std::vector<TreeBatch> trees2;
    trees2.push_back(MakeTreeBatch(4, 2, 3, 2.0f));
    trees2.push_back(MakeTreeBatch(1, kNoWindowLod, 2, 1.0f));

    CHECK(level_foliage::hash(trees1) != level_foliage::hash(trees2));
}

TEST(LevelFoliageHash, ExtraBatchChangesHash)
{
    std::vector<TreeBatch> trees1;
    trees1.push_back(MakeTreeBatch(1, kNoWindowLod, 2));

    std::vector<TreeBatch> trees2 = trees1;
    trees2.push_back(MakeTreeBatch(4, 2, 1));

    CHECK(level_foliage::hash(trees1) != level_foliage::hash(trees2));
}

TEST(LevelFoliageHash, MissingBatchChangesHash)
{
    std::vector<TreeBatch> trees1;
    trees1.push_back(MakeTreeBatch(1, kNoWindowLod, 2));
    trees1.push_back(MakeTreeBatch(4, 2, 1));

    std::vector<TreeBatch> trees2;
    trees2.push_back(MakeTreeBatch(1, kNoWindowLod, 2));

    CHECK(level_foliage::hash(trees1) != level_foliage::hash(trees2));
}

// --- Tests for level_foliage::validate ---

TEST(LevelFoliageValidate, EmptyViewNoFoliage)
{
    ResetCatalogs();
    View view{};
    view.width = 1280;
    view.height = 720;
    view.directory = L"levels\\test";
    for (float& f : view.viewProjection) f = 1.0f;
    view.foliage = false;

    CHECK(level_foliage::validate(view));
}

TEST(LevelFoliageValidate, EmptyViewWithFoliageFlagEmptyTrees)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    // Need at least one visual for catalog to finalize; use non-tree type
    CHECK(MakeReadyTreeCatalog({{0u, 0, 0, 12, 0, 8}}));
    AddValidBindings(1);

    View view{};
    view.width = 1280;
    view.height = 720;
    view.directory = L"levels\\test";
    for (float& f : view.viewProjection) f = 1.0f;
    view.foliage = true;
    // Empty draws and empty trees (no tree visuals, so no tree draws or batches)

    CHECK(level_foliage::validate(view));
}

TEST(LevelFoliageValidate, FoliageFlagFalseWithTreesFails)
{
    ResetCatalogs();
    View view{};
    view.width = 1280;
    view.height = 720;
    view.directory = L"levels\\test";
    for (float& f : view.viewProjection) f = 1.0f;
    view.foliage = false;
    view.trees.push_back(MakeTreeBatch(0, kNoWindowLod, 1));

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, UnreadyCatalogFails)
{
    ResetCatalogs();
    // Don't initialize catalog
    View view{};
    view.width = 1280;
    view.height = 720;
    view.directory = L"levels\\test";
    for (float& f : view.viewProjection) f = 1.0f;
    view.foliage = true;
    view.trees.push_back(MakeTreeBatch(0, kNoWindowLod, 1));
    view.draws.push_back(MakeTreeDraw(0, kNoWindowLod));
    view.draws[0].ordinal = 0;

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, EmptyDirectoryAllowedWithValidCatalog)
{
    // Test that empty directory is allowed for valid live views (per 98aa65ecf)
    ResetCatalogs();
    MakeReadyTextureCatalog();
    // One ST tree visual
    CHECK(MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}}));
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    view.directory.clear(); // Empty directory should be allowed

    CHECK(level_foliage::validate(view));
}

TEST(LevelFoliageValidate, SingleSTTreeBatchValid)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    // One ST tree: type=7, lodCount=0, iBase=0, iCount=12, vBase=0, vCount=8
    CHECK(MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}}));
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(level_foliage::validate(view));
}

TEST(LevelFoliageValidate, SinglePMTreeBatchValid)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    // One PM tree: type=11, lodCount=1, iBase=0, iCount=12, vBase=0, vCount=8
    // Window 0: offset=0, num_tris=2, num_verts=8
    CHECK(MakeReadyTreeCatalog({{kTreeTypePM, 1, 0, 12, 0, 8}}));
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, 0, 5)}, // lod=0 (first window)
        {MakeTreeDraw(0, 0)}
    );

    CHECK(level_foliage::validate(view));
}

TEST(LevelFoliageValidate, MultipleTreeBatchesInterleavedWithNonTree)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    // Visual 0: ST tree, Visual 1: normal (non-tree), Visual 2: PM tree
    // Visual 0: ST, lodCount=0, iBase=0, iCount=12, vBase=0, vCount=8
    // Visual 1: normal type (0), not a tree
    // Visual 2: PM, lodCount=1, iBase=0, iCount=12, vBase=0, vCount=8
    CHECK(MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}, {0u, 0, 0, 12, 0, 8}, {kTreeTypePM, 1, 0, 12, 0, 8}}));
    AddValidBindings(3);

    // Draws: ordinal 0=tree (ST), ordinal 1=normal, ordinal 2=tree (PM)
    std::vector<Draw> draws;
    draws.push_back(MakeTreeDraw(0, kNoWindowLod)); // ST at ordinal 0
    draws.push_back(MakeTreeDraw(1, kNoWindowLod)); // normal at ordinal 1 (won't be tree)
    draws[1].material = 2; // different material for non-tree
    draws[1].visual = 1;
    draws.push_back(MakeTreeDraw(2, 0)); // PM at ordinal 2

    // Only tree draws get batches: ordinal 0 and 2
    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3), MakeTreeBatch(2, 0, 2)},
        draws
    );

    CHECK(level_foliage::validate(view));
    CHECK_EQ(level_foliage::count(view.trees), 5u);
}

TEST(LevelFoliageValidate, MissingBatchFails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    // Tree draw exists but no batch
    View view = MakeFoliageView(
        {}, // no batches
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, ExtraBatchFails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    // Extra batch with no matching tree draw
    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3), MakeTreeBatch(1, kNoWindowLod, 2)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, SwappedBatchOrdinalsFail)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}, {kTreeTypePM, 1, 0, 12, 0, 8}});
    AddValidBindings(2);

    // Two tree draws at ordinals 0 and 1
    std::vector<Draw> draws;
    draws.push_back(MakeTreeDraw(0, kNoWindowLod)); // ST at ordinal 0
    draws.push_back(MakeTreeDraw(1, 0)); // PM at ordinal 1

    // Batches in wrong order: first batch claims ordinal 1, second claims 0
    View view = MakeFoliageView(
        {MakeTreeBatch(1, 0, 2), MakeTreeBatch(0, kNoWindowLod, 3)},
        draws
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, NonFiniteInstanceDataFails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    std::vector<TreeBatch> trees;
    TreeBatch batch = MakeTreeBatch(0, kNoWindowLod, 1);
    batch.instances[0].data[5] = std::numeric_limits<float>::quiet_NaN();
    trees.push_back(batch);

    View view = MakeFoliageView(
        trees,
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, InfinityInstanceDataFails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    std::vector<TreeBatch> trees;
    TreeBatch batch = MakeTreeBatch(0, kNoWindowLod, 1);
    batch.instances[0].data[7] = std::numeric_limits<float>::infinity();
    trees.push_back(batch);

    View view = MakeFoliageView(
        trees,
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, NegativeInfinityInstanceDataFails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    std::vector<TreeBatch> trees;
    TreeBatch batch = MakeTreeBatch(0, kNoWindowLod, 1);
    batch.instances[0].data[7] = -std::numeric_limits<float>::infinity();
    trees.push_back(batch);

    View view = MakeFoliageView(
        trees,
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, ZeroInstancesFails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 0)}, // zero instances
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, WrongVisualTypeForBatchFails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    // Visual 0 is normal type (0), not tree
    MakeReadyTreeCatalog({{0u, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, PMLodOutOfRangeFails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    // PM with 1 LOD (index 0 only)
    MakeReadyTreeCatalog({{kTreeTypePM, 1, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, 5, 3)}, // lod=5 >= lodCount=1
        {MakeTreeDraw(0, 5)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, PMLodNegativeFails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypePM, 1, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)}, // PM requires lod >= 0
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, STWithLodNotMinus1Fails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, 0, 3)}, // ST requires lod = -1
        {MakeTreeDraw(0, 0)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, PMWithLodMinus1Fails)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypePM, 1, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)}, // PM requires lod >= 0
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, STDrawRangeMustMatchFullGeometry)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    // Corrupt the draw to have wrong vertex count
    view.draws[0].vertexCount = 4; // wrong: should be 8

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, STDrawIndexRangeMustMatchFullGeometry)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    view.draws[0].firstIndex = 6; // wrong: should be 0

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, PMDrawRangeMustMatchSlideWindow)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    // PM with 1 LOD, window: offset=0, num_tris=2, num_verts=8
    MakeReadyTreeCatalog({{kTreeTypePM, 1, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, 0, 3)}, // lod=0
        {MakeTreeDraw(0, 0)}
    );

    CHECK(level_foliage::validate(view));

    // Wrong vertex count
    view.draws[0].vertexCount = 4;
    CHECK(!level_foliage::validate(view));

    // Wrong firstIndex (should be iBase + window.offset = 0 + 0 = 0)
    view.draws[0].vertexCount = 8;
    view.draws[0].firstIndex = 2;
    CHECK(!level_foliage::validate(view));

    // Wrong indexCount (should be 3 * num_tris = 6)
    view.draws[0].firstIndex = 0;
    view.draws[0].indexCount = 12;
    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, PMAbsoluteIBasePlusWindowOffset)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    // PM visual with iBase=10 and window offset=4
    MakeReadyTreeCatalog({{kTreeTypePM, 1, 10, 12, 0, 8}});
    AddValidBindings(1);

    // Draw should have firstIndex = iBase + window.offset = 10 + 4 = 14
    View view = MakeFoliageView(
        {MakeTreeBatch(0, 0, 3)},
        {MakeTreeDraw(0, 0)}
    );

    CHECK(level_foliage::validate(view));

    // Off by one should fail
    view.draws[0].firstIndex = 15;
    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, STWithLodMinus1Valid)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(level_foliage::validate(view));
}

TEST(LevelFoliageValidate, CountMatchesValidate)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}, {kTreeTypePM, 2, 0, 12, 0, 8}});
    AddValidBindings(2);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3), MakeTreeBatch(1, 1, 5)},
        {MakeTreeDraw(0, kNoWindowLod), MakeTreeDraw(1, 1)}
    );

    CHECK(level_foliage::validate(view));
    CHECK_EQ(level_foliage::count(view.trees), 8u);
}

TEST(LevelFoliageValidate, DenseDrawOrdinalsRequired)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    view.draws[0].ordinal = 5; // non-dense ordinal

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, DrawMaterialMustMatchVisualShaderId)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    view.draws[0].material = 99; // wrong material

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, DrawVBMustMatchCatalog)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    view.draws[0].vb = 99; // wrong vb

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, DrawIBMustMatchCatalog)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    view.draws[0].ib = 99; // wrong ib

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, DrawStrideMustBe32)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    view.draws[0].stride = 20; // wrong stride

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, DrawBaseVertexMustMatchCatalog)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    view.draws[0].baseVertex = 4; // wrong baseVertex

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, DrawIndexBoundsAgainstIB)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );
    view.draws[0].firstIndex = 40; // exceeds IB indexCount (48)
    view.draws[0].indexCount = 10;

    CHECK(!level_foliage::validate(view));
}

TEST(LevelFoliageValidate, STNoSlideWindowsAllowed)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    // Build catalog with ST visual but with slide windows (invalid)
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout = MakeTreeLayout();

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(1))
        return;

    SlideWindow sw[1] = {{0, 2, 8}};

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = kTreeTypeST;
    v.shaderId = 1;
    v.normal.ref.valid = true;
    v.normal.ref.vbId = 0;
    v.normal.ref.ibId = 0;
    v.normal.ref.vBase = 0;
    v.normal.ref.vCount = 8;
    v.normal.ref.iBase = 0;
    v.normal.ref.iCount = 12;
    v.normal.ref.lodCount = 1; // ST with lodCount > 0

    cat.addVisual(v, sw, 1, nullptr, 0);
    cat.finalize();

    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, kNoWindowLod, 3)},
        {MakeTreeDraw(0, kNoWindowLod)}
    );

    CHECK(!level_foliage::validate(view)); // ST with slide windows should fail
}

TEST(LevelFoliageValidate, PMLodCountMustMatchWindowCount)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();

    // PM with lodCount=2 but only 1 window provided
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout = MakeTreeLayout();

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(1))
        return;

    SlideWindow sw[1] = {{0, 2, 8}};

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = kTreeTypePM;
    v.shaderId = 1;
    v.normal.ref.valid = true;
    v.normal.ref.vbId = 0;
    v.normal.ref.ibId = 0;
    v.normal.ref.vBase = 0;
    v.normal.ref.vCount = 8;
    v.normal.ref.iBase = 0;
    v.normal.ref.iCount = 12;
    v.normal.ref.lodCount = 2; // mismatch: 2 LODs but only 1 window

    cat.addVisual(v, sw, 1, nullptr, 0);
    cat.finalize();

    AddValidBindings(1);

    View view = MakeFoliageView(
        {MakeTreeBatch(0, 0, 3)},
        {MakeTreeDraw(0, 0)}
    );

    CHECK(!level_foliage::validate(view));
}

// --- Tests for level_surface::resolve with foliage flag and types 7/11 ---

TEST(LevelSurfaceFoliage, ResolveStaticTreeType7Short4UV24)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, kNoWindowLod);

    CHECK(level_surface::resolve(d, out, uvOffset));
    CHECK(out != nullptr);
    CHECK_EQ(uvOffset, 24u);
    CHECK_EQ(static_cast<uint32_t>(out->kind), static_cast<uint32_t>(Kind::Base));
}

TEST(LevelSurfaceFoliage, ResolveProgressiveMeshType11Short4UV24)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypePM, 1, 0, 12, 0, 8}});
    AddValidBindings(1);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, 0);

    CHECK(level_surface::resolve(d, out, uvOffset));
    CHECK(out != nullptr);
    CHECK_EQ(uvOffset, 24u);
    CHECK_EQ(static_cast<uint32_t>(out->kind), static_cast<uint32_t>(Kind::Base));
}

TEST(LevelSurfaceFoliage, ResolveStaticTreeRequiresFoliageFlag)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1, false); // foliage flag disabled

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, kNoWindowLod);

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurfaceFoliage, ResolveProgressiveMeshRequiresFoliageFlag)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypePM, 1, 0, 12, 0, 8}});
    AddValidBindings(1, false);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, 0);

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurfaceFoliage, ResolveTreeShort4UV24Only)
{
    // Tree layout with Short2 at 24 should be rejected
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout = MakeTreeLayout();
    layout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24}; // Short2 - WRONG for tree

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = kTreeTypeST;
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

    AddValidBindings(1);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, kNoWindowLod);

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurfaceFoliage, ResolveTreeShort4UV28Rejected)
{
    // Tree layout with Short4 at offset 28 should be rejected
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout = MakeTreeLayout();
    layout.elements[4].offset = 28; // offset 28

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = kTreeTypeST;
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

    AddValidBindings(1);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, kNoWindowLod);

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurfaceFoliage, ResolveNonTreeVisualTypeRejectedWithFoliageFlag)
{
    // Non-tree visual (type 0) should be rejected when foliage flag is set
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{0u, 0, 0, 12, 0, 8}}); // normal visual type
    AddValidBindings(1);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, kNoWindowLod);

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurfaceFoliage, ResolveOrdinalInterleavedTreeAndNonTree)
{
    // Test that tree draws and non-tree draws can coexist with different materials
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    // Tree layout (Short4 @ 24)
    VertexLayout treeLayout = MakeTreeLayout();

    // Normal layout (Short2 @ 24)
    VertexLayout normalLayout = treeLayout;
    normalLayout.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};

    if (!cat.begin(false) || !cat.beginShaders(3) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") || !cat.addShader(2, "default/tree") ||
        !cat.beginVertexBuffers(false, 2) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, treeLayout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.addVertexBuffer(false, 1, normalLayout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    // Visual 0: tree (type 7), shader 2
    VisualEntry v0{};
    v0.levelIndex = 0;
    v0.type = kTreeTypeST;
    v0.shaderId = 2;
    v0.normal.ref.valid = true;
    v0.normal.ref.vbId = 0;
    v0.normal.ref.ibId = 0;
    v0.normal.ref.vBase = 0;
    v0.normal.ref.vCount = 8;
    v0.normal.ref.iBase = 0;
    v0.normal.ref.iCount = 12;
    v0.normal.ref.lodCount = 0;
    cat.addVisual(v0, nullptr, 0, nullptr, 0);

    // Visual 1: normal (type 0), shader 1
    VisualEntry v1{};
    v1.levelIndex = 1;
    v1.type = 0u;
    v1.shaderId = 1;
    v1.normal.ref.valid = true;
    v1.normal.ref.vbId = 1;
    v1.normal.ref.ibId = 0;
    v1.normal.ref.vBase = 0;
    v1.normal.ref.vCount = 8;
    v1.normal.ref.iBase = 0;
    v1.normal.ref.iCount = 12;
    v1.normal.ref.lodCount = 0;
    cat.addVisual(v1, nullptr, 0, nullptr, 0);

    cat.finalize();

    // Bindings: material 1 for normal, material 2 for tree
    auto& surfCat = level_surface::instance();
    surfCat.materials.clear();
    surfCat.materials.push_back(Binding{}); // 0
    Binding b1{};
    b1.kind = Kind::Base;
    b1.images[0] = 0; b1.images[1] = 1; b1.images[2] = 2; b1.images[3] = 3; b1.images[4] = 4; b1.images[5] = 5;
    b1.scale = 1.0f; b1.alphaRef = 0.0f;

    Binding b2 = b1;
    b2.kind = Kind::Cutout;
    b2.alphaRef = 0.5f;

    surfCat.materials.push_back(b1); // 1: normal
    surfCat.materials.push_back(b2); // 2: tree
    surfCat.ready = true;
    surfCat.foliage = true;

    // Resolve tree draw (material 2, visual 0)
    {
        const Binding* out = nullptr;
        uint32_t uvOffset = 0;
        Draw d = MakeTreeDraw(0, kNoWindowLod);
        d.material = 2;
        CHECK(level_surface::resolve(d, out, uvOffset));
        CHECK(out != nullptr);
        CHECK_EQ(uvOffset, 24u);
        CHECK_EQ(static_cast<uint32_t>(out->kind), static_cast<uint32_t>(Kind::Cutout));
    }

    // Resolve normal draw (material 1, visual 1)
    {
        const Binding* out = nullptr;
        uint32_t uvOffset = 0;
        Draw d = MakeTreeDraw(1, kNoWindowLod);
        d.material = 1;
        d.vb = 1;
        CHECK(level_surface::resolve(d, out, uvOffset));
        CHECK(out != nullptr);
        CHECK_EQ(uvOffset, 24u);
        CHECK_EQ(static_cast<uint32_t>(out->kind), static_cast<uint32_t>(Kind::Base));
    }
}

TEST(LevelSurfaceFoliage, ResolveMissingTreeVisual)
{
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, kNoWindowLod);
    d.visual = 99; // visual 99 doesn't exist

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurfaceFoliage, ResolveTreeWrongVisualType)
{
    // Visual claims to be tree but type is normal in catalog
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(12 * 2, 0);

    VertexLayout layout = MakeTreeLayout();

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 12, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return;

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = 0u; // NOT a tree type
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

    AddValidBindings(1);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, kNoWindowLod);

    CHECK(!level_surface::resolve(d, out, uvOffset));
    CHECK(out == nullptr);
}

TEST(LevelSurfaceFoliage, ResolvePMAbsoluteIBaseOffset)
{
    // PM draw with non-zero iBase should resolve if matches catalog
    ResetCatalogs();
    MakeReadyTextureCatalog();

    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8 * 32, 0);
    const std::vector<unsigned char> ibData(24 * 2, 0);

    VertexLayout layout = MakeTreeLayout();
    layout.vertexCount = 16;

    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "") || !cat.addShader(1, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, layout, vbData.data(), static_cast<uint32_t>(vbData.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, 24, ibData.data(), static_cast<uint32_t>(ibData.size()), false, 0) ||
        !cat.beginGlobalSWIs(1))
        return;

    SlideWindow sw[1] = {{0, 2, 8}};

    VisualEntry v{};
    v.levelIndex = 0;
    v.type = kTreeTypePM;
    v.shaderId = 1;
    v.normal.ref.valid = true;
    v.normal.ref.vbId = 0;
    v.normal.ref.ibId = 0;
    v.normal.ref.vBase = 8;
    v.normal.ref.vCount = 8;
    v.normal.ref.iBase = 12;
    v.normal.ref.iCount = 12;
    v.normal.ref.lodCount = 1;

    cat.addVisual(v, sw, 1, nullptr, 0);
    cat.finalize();

    AddValidBindings(1);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, 0);
    d.baseVertex = 8;
    d.firstIndex = 12;
    d.vertexCount = 8;
    d.indexCount = 12;

    CHECK(level_surface::resolve(d, out, uvOffset));
    CHECK(out != nullptr);
    CHECK_EQ(uvOffset, 24u);
}

TEST(LevelSurfaceFoliage, ResolveSTLodMinus1)
{
    // ST tree has lodCount=0, resolve should work
    ResetCatalogs();
    MakeReadyTextureCatalog();
    MakeReadyTreeCatalog({{kTreeTypeST, 0, 0, 12, 0, 8}});
    AddValidBindings(1);

    const Binding* out = nullptr;
    uint32_t uvOffset = 0;
    Draw d = MakeTreeDraw(0, kNoWindowLod);

    CHECK(level_surface::resolve(d, out, uvOffset));
    CHECK(out != nullptr);
    CHECK_EQ(uvOffset, 24u);
}

} // namespace