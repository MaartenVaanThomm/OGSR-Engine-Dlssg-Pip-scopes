#include "mini_test.h"

#include "../ogsr_engine/Include/level_view.h"

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

// CPU-only tests for the per-view draw selection in level_view.h: the positive path,
// every exclusion counter, every error string, record/inv/catalog range cross-checks,
// buffer extent guards and view-header validation. No D3D/device/game state involved.

namespace
{
using level_catalog::Catalog;
using level_geometry::GeometryRef;
using level_view::CandidateInput;
using level_view::Draw;
using level_view::ExclusionCounts;
using level_view::SelectOutcome;

constexpr uint32_t kStride = 20;
constexpr uint32_t kVerts = 8;
constexpr uint32_t kIndices = 12;

GeometryRef MakeRef(uint32_t vbId, uint32_t ibId, uint32_t vBase, uint32_t vCount,
                    uint32_t iBase, uint32_t iCount, uint32_t lodCount)
{
    GeometryRef r{};
    r.valid = true;
    r.vbId = vbId;
    r.ibId = ibId;
    r.vBase = vBase;
    r.vCount = vCount;
    r.iBase = iBase;
    r.iCount = iCount;
    r.lodCount = lodCount;
    return r;
}

// Healthy layout: Position f3 at 0, TexCoord f2 at 12.
level_geometry::VertexLayout MakeLayout(uint32_t verts, uint32_t stride)
{
    level_geometry::VertexLayout l{};
    l.stride = stride;
    l.vertexCount = verts;
    l.elementCount = 2;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    l.elements[1] = {0, level_geometry::Float2, level_geometry::TexCoord, 1, 0, 12};
    return l;
}

// vb1 layout: the Position element sits at offset 12, not stream 0 / offset 0.
level_geometry::VertexLayout MakeOffsetPosLayout(uint32_t verts, uint32_t stride)
{
    level_geometry::VertexLayout l = MakeLayout(verts, stride);
    l.elements[0].offset = 12;
    l.elements[1].offset = 24;
    return l;
}

// Ready non-native catalog. All visuals use static-normal type 0:
//   0: healthy draw on vb0/ib0             3: non-default shader "materials\\wall"
//   1: progressive (lodCount 1)            4: invalid normal ref
//   2: draws from vb1 (misplaced position) 5: zero vertex count
bool MakeReadyCatalog(Catalog& cat)
{
    const std::vector<unsigned char> vb0(kVerts * kStride, 0);
    const std::vector<unsigned char> vb1(4 * 32, 0);
    const std::vector<unsigned char> ib0(kIndices * 2, 0);

    if (!cat.begin(false) || !cat.beginShaders(2) ||
        !cat.addShader(0, "default/zone") || !cat.addShader(1, "materials\\wall") ||
        !cat.beginVertexBuffers(false, 2) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, MakeLayout(kVerts, kStride), vb0.data(),
                             static_cast<uint32_t>(vb0.size()), false, 0) ||
        !cat.addVertexBuffer(false, 1, MakeOffsetPosLayout(4, 32), vb1.data(),
                             static_cast<uint32_t>(vb1.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, kIndices, ib0.data(),
                            static_cast<uint32_t>(ib0.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return false;

    level_catalog::VisualEntry v{};
    v.type = 0;
    const level_catalog::SlideWindow w1[1] = {{0, 2, 8}};

    v.levelIndex = 0;
    v.normal.ref = MakeRef(0, 0, 0, kVerts, 0, kIndices, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 1;
    v.normal.ref = MakeRef(0, 0, 0, kVerts, 0, kIndices, 1);
    if (!cat.addVisual(v, w1, 1, nullptr, 0))
        return false;
    v.levelIndex = 2;
    v.normal.ref = MakeRef(1, 0, 0, 4, 0, kIndices, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 3;
    v.shaderId = 1;
    v.normal.ref = MakeRef(0, 0, 0, kVerts, 0, kIndices, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 4;
    v.shaderId = 0;
    v.normal.ref = GeometryRef{};
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 5;
    v.normal.ref = MakeRef(0, 0, 0, 0, 0, 6, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    return cat.finalize();
}

// A candidate that cleanly selects visual 0.
CandidateInput MakeStaticCandidate(uint32_t ordinal = 0)
{
    CandidateInput in{};
    in.ordinal = ordinal;
    in.hasCaptureRecord = true;
    in.visualMatches = true;
    in.hasVisualMeta = true;
    in.visualMeta.levelIndex = 0;
    in.visualMeta.type = 0;
    in.visualMeta.shaderId = 0;
    in.visualMeta.normal = MakeRef(0, 0, 0, kVerts, 0, kIndices, 0);
    in.selection.valid = true;
    in.selection.set = level_geometry::GeomSet::normal;
    in.selection.lodId = -1;
    in.stride = kStride;
    in.triangleList = true;
    in.indexCount = kIndices;
    in.invIndexCount = kIndices;
    return in;
}

// Runs one selection; draw and error are reset, stats accumulate across calls.
SelectOutcome RunSelect(const Catalog& cat, const CandidateInput& in, Draw& draw,
                        ExclusionCounts& stats, std::string& error)
{
    draw = {};
    error.clear();
    return level_view::selectStaticDraw(cat, in, draw, stats, error);
}

// Tweaks a copy of the clean candidate, then runs one selection.
template <class Tweak>
SelectOutcome RunTweaked(const Catalog& cat, Tweak tweak, Draw& draw, ExclusionCounts& stats,
                         std::string& error)
{
    CandidateInput in = MakeStaticCandidate();
    tweak(in);
    return RunSelect(cat, in, draw, stats, error);
}

template <class Tweak>
void ExpectTweakedError(const Catalog& cat, Tweak tweak, const char* expectedError, Draw& draw,
                        ExclusionCounts& stats, std::string& error)
{
    const SelectOutcome outcome = RunTweaked(cat, tweak, draw, stats, error);
    CHECK(outcome == SelectOutcome::Error);
    CHECK_EQ(error, expectedError);
}

template <class Tweak>
void ExpectTweakedExcluded(const Catalog& cat, Tweak tweak, Draw& draw, ExclusionCounts& stats,
                           std::string& error)
{
    const SelectOutcome outcome = RunTweaked(cat, tweak, draw, stats, error);
    CHECK(outcome == SelectOutcome::Excluded);
    CHECK(error.empty());
}

level_view::View MakeGoodView()
{
    level_view::View v{};
    v.width = 1280;
    v.height = 720;
    v.directory = L"levels\\l01";
    for (float& f : v.viewProjection)
        f = 1.0f;
    return v;
}

TEST(LevelView, SelectExactRangeAndOrdinal)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Draw draw{};
    ExclusionCounts stats{};
    std::string error;
    CHECK(RunSelect(cat, MakeStaticCandidate(42), draw, stats, error) == SelectOutcome::Selected);
    CHECK(error.empty());
    CHECK_EQ(draw.ordinal, 42u);
    CHECK_EQ(draw.visual, 0u);
    CHECK_EQ(draw.material, 0u);
    CHECK_EQ(draw.vb, 0u);
    CHECK_EQ(draw.ib, 0u);
    CHECK_EQ(draw.stride, kStride);
    CHECK_EQ(draw.baseVertex, 0u);
    CHECK_EQ(draw.vertexCount, kVerts);
    CHECK_EQ(draw.firstIndex, 0u);
    CHECK_EQ(draw.indexCount, kIndices);
    CHECK_EQ(stats.total, 1u);
    CHECK_EQ(stats.selected, 1u);
}

TEST(LevelView, SkippedCandidatesPreserveOrdinal)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Draw draw{};
    ExclusionCounts stats{};
    std::string error;
    // Three skips for mixed reasons, then a later candidate selects with its own ordinal.
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.hasCaptureRecord = false; c.ordinal = 1; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.visualMeta.type = 4; c.ordinal = 2; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.selection.lodId = 1; c.ordinal = 3; }, draw, stats, error);
    CHECK(RunSelect(cat, MakeStaticCandidate(9), draw, stats, error) == SelectOutcome::Selected);
    CHECK_EQ(draw.ordinal, 9u);
    CHECK_EQ(stats.total, 4u);
    CHECK_EQ(stats.selected, 1u);
    CHECK_EQ(stats.captureReason, 1u);
    CHECK_EQ(stats.nonNormalType, 1u);
    CHECK_EQ(stats.progressiveLod, 1u);
    CHECK(error.empty());
}

TEST(LevelView, ExclusionCounters)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Draw draw{};
    ExclusionCounts stats{};
    std::string error;
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.hasCaptureRecord = false; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.hasVisualMeta = false; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.visualMeta.levelIndex = level_geometry::unknown; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.visualMeta.type = 1; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.selection.set = level_geometry::GeomSet::alternate; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.selection.valid = false; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.selection.lodId = 0; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.recordPassIndex = 2; c.invPassIndex = 2; }, draw, stats, error);
    ExpectTweakedExcluded(cat, [](CandidateInput& c) { c.visualMeta.levelIndex = 3; c.visualMeta.shaderId = 1; }, draw, stats, error);

    CHECK_EQ(stats.total, 9u);
    CHECK_EQ(stats.selected, 0u);
    CHECK_EQ(stats.captureReason, 1u);
    CHECK_EQ(stats.notInLevel, 2u);
    CHECK_EQ(stats.nonNormalType, 1u);
    CHECK_EQ(stats.nonNormalSet, 2u);
    CHECK_EQ(stats.progressiveLod, 1u);
    CHECK_EQ(stats.nonZeroPass, 1u);
    CHECK_EQ(stats.nonDefaultShader, 1u);
    CHECK(error.empty());
}

TEST(LevelView, ErrorWrongVisualMetaPassAndTopology)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Draw draw{};
    ExclusionCounts stats{};
    std::string error;
    ExpectTweakedError(cat, [](CandidateInput& c) { c.visualMatches = false; }, "visual_mismatch", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.visualMeta.levelIndex = 99; }, "visual_not_in_catalog", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.visualMeta.shaderId = 5; }, "visual_meta_mismatch", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.recordPassIndex = 1; }, "pass_index_mismatch", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.triangleList = false; }, "unsupported_topology", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.indexCount = c.invIndexCount = 0; }, "invalid_triangle_index_count", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.indexCount = c.invIndexCount = 2; }, "invalid_triangle_index_count", draw, stats, error);
    CHECK_EQ(stats.total, 7u);
    CHECK_EQ(stats.selected, 0u);
}

TEST(LevelView, ErrorGeometryRefAndLodPaths)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Draw draw{};
    ExclusionCounts stats{};
    std::string error;
    // Catalog visual 4 owns an invalid normal ref; the candidate mirrors it.
    ExpectTweakedError(cat, [](CandidateInput& c) { c.visualMeta.levelIndex = 4; c.visualMeta.normal = GeometryRef{}; },
                       "invalid_normal_geometry_ref", draw, stats, error);
    // Candidate metadata disagrees with the catalog entry on the index range.
    ExpectTweakedError(cat, [](CandidateInput& c) { c.visualMeta.normal.iCount = 6; },
                       "normal_geometry_ref_mismatch", draw, stats, error);
    // Progressive catalog visual 1 selected as non-progressive.
    ExpectTweakedError(cat, [](CandidateInput& c) { c.visualMeta.levelIndex = 1; c.visualMeta.normal = MakeRef(0, 0, 0, kVerts, 0, kIndices, 1); },
                       "unexpected_lod_count_on_non_lod", draw, stats, error);
    // lodId below -1 escapes the progressive exclusion but not the final identity check.
    ExpectTweakedError(cat, [](CandidateInput& c) { c.selection.lodId = -2; },
                       "invalid_non_lod_id", draw, stats, error);
    CHECK_EQ(stats.total, 4u);
    CHECK_EQ(stats.selected, 0u);
}

TEST(LevelView, ErrorRangeMismatches)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Draw draw{};
    ExclusionCounts stats{};
    std::string error;
    // Record vs invocation disagree on one range field each.
    ExpectTweakedError(cat, [](CandidateInput& c) { c.baseVertex = 1; }, "record_inv_range_mismatch", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.firstIndex = 3; }, "record_inv_range_mismatch", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.indexCount = 9; }, "record_inv_range_mismatch", draw, stats, error);
    // Both sides agree with each other but not with the catalog entry's range.
    ExpectTweakedError(cat, [](CandidateInput& c) { c.baseVertex = c.invBaseVertex = 4; }, "draw_range_mismatch_catalog_ref", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.firstIndex = c.invFirstIndex = 6; }, "draw_range_mismatch_catalog_ref", draw, stats, error);
    ExpectTweakedError(cat, [](CandidateInput& c) { c.indexCount = c.invIndexCount = 9; }, "draw_range_mismatch_catalog_ref", draw, stats, error);
    CHECK_EQ(stats.total, 6u);
    CHECK_EQ(stats.selected, 0u);
}

TEST(LevelView, ErrorStrideLayoutAndUnreadyCatalog)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Draw draw{};
    ExclusionCounts stats{};
    std::string error;
    ExpectTweakedError(cat, [](CandidateInput& c) { c.stride = 24; }, "vb_stride_mismatch", draw, stats, error);
    // Visual 2 draws from the vertex buffer whose position is not stream0/offset0.
    ExpectTweakedError(cat, [](CandidateInput& c) { c.visualMeta.levelIndex = 2; c.visualMeta.normal = MakeRef(1, 0, 0, 4, 0, kIndices, 0); c.stride = 32; },
                       "vb_missing_f3_pos0_stream0_offset0", draw, stats, error);
    CHECK_EQ(stats.total, 2u);
    CHECK_EQ(stats.selected, 0u);

    // An unfinished catalog is an error, not an exclusion, and the output stays clean.
    stats = {};
    Catalog unready;
    Draw untouched{};
    CHECK(RunSelect(unready, MakeStaticCandidate(7), untouched, stats, error) == SelectOutcome::Error);
    CHECK_EQ(error, "catalog_not_ready");
    CHECK_EQ(stats.total, 1u);
    CHECK_EQ(stats.selected, 0u);
    CHECK_EQ(untouched.ordinal, 0u);
}

TEST(LevelView, ErrorIncompleteAndExtentBounds)
{
    Draw draw{};
    ExclusionCounts stats{};
    std::string error;

    {
        // Visual 5 has a zero vertex count; the completeness guard catches it.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        stats = {};
        ExpectTweakedError(cat, [](CandidateInput& c) { c.visualMeta.levelIndex = 5; c.visualMeta.normal = MakeRef(0, 0, 0, 0, 0, 6, 0); },
                           "incomplete_geometry_ids_or_verts", draw, stats, error);
        CHECK_EQ(stats.total, 1u);
    }
    {
        // Container metadata lying about its vertex extent: the defensive re-check fires.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        stats = {};
        cat.normalVBs[0].layout.vertexCount = 4;
        ExpectTweakedError(cat, [](CandidateInput&) {}, "vb_vertex_bounds_exceeded", draw, stats, error);
        CHECK_EQ(stats.total, 1u);
    }
    {
        // Container metadata lying about its index extent.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        stats = {};
        cat.normalIBs[0].indexCount = 9;
        ExpectTweakedError(cat, [](CandidateInput&) {}, "ib_index_bounds_exceeded", draw, stats, error);
        CHECK_EQ(stats.total, 1u);
    }
}

TEST(LevelView, HasPositionFloat3Stream0Offset0Matrix)
{
    const level_geometry::VertexLayout good = MakeLayout(4, kStride);
    CHECK(level_view::hasPositionFloat3Stream0Offset0(good));

    level_geometry::VertexLayout truncated = good;
    truncated.truncated = true;
    CHECK(!level_view::hasPositionFloat3Stream0Offset0(truncated));

    level_geometry::VertexLayout tooMany = good;
    tooMany.elementCount = level_geometry::maxElements + 1;
    CHECK(!level_view::hasPositionFloat3Stream0Offset0(tooMany));

    level_geometry::VertexLayout empty{};
    CHECK(!level_view::hasPositionFloat3Stream0Offset0(empty));

    level_geometry::VertexLayout wrongStream = good;
    wrongStream.elements[0].stream = 1;
    CHECK(!level_view::hasPositionFloat3Stream0Offset0(wrongStream));

    level_geometry::VertexLayout wrongOffset = good;
    wrongOffset.elements[0].offset = 12;
    CHECK(!level_view::hasPositionFloat3Stream0Offset0(wrongOffset));

    level_geometry::VertexLayout wrongType = good;
    wrongType.elements[0].type = level_geometry::Float2;
    CHECK(!level_view::hasPositionFloat3Stream0Offset0(wrongType));

    level_geometry::VertexLayout wrongUsage = good;
    wrongUsage.elements[0].usage = level_geometry::Normal;
    CHECK(!level_view::hasPositionFloat3Stream0Offset0(wrongUsage));

    level_geometry::VertexLayout wrongUsageIndex = good;
    wrongUsageIndex.elements[0].usageIndex = 1;
    CHECK(!level_view::hasPositionFloat3Stream0Offset0(wrongUsageIndex));

    level_geometry::VertexLayout wrongMethod = good;
    wrongMethod.elements[0].method = 1;
    CHECK(!level_view::hasPositionFloat3Stream0Offset0(wrongMethod));

    // Position matches wherever it sits, not only as the first element.
    level_geometry::VertexLayout secondSlot = good;
    secondSlot.elements[0] = {0, level_geometry::Float2, level_geometry::TexCoord, 1, 0, 12};
    secondSlot.elements[1] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    CHECK(level_view::hasPositionFloat3Stream0Offset0(secondSlot));
}

TEST(LevelView, ValidateViewHeaderPaths)
{
    std::string error;
    CHECK(level_view::validateViewHeader(MakeGoodView(), error));
    CHECK(error.empty());

    {
        level_view::View v = MakeGoodView();
        v.width = 0;
        CHECK(!level_view::validateViewHeader(v, error));
        CHECK_EQ(error, "non_positive_dimensions");
    }
    {
        level_view::View v = MakeGoodView();
        v.height = 0;
        CHECK(!level_view::validateViewHeader(v, error));
        CHECK_EQ(error, "non_positive_dimensions");
    }
    {
        level_view::View v = MakeGoodView();
        v.width = level_view::kMaxRenderWidth + 1;
        CHECK(!level_view::validateViewHeader(v, error));
        CHECK_EQ(error, "dimensions_exceed_limit");
    }
    {
        level_view::View v = MakeGoodView();
        v.height = level_view::kMaxRenderHeight + 1;
        CHECK(!level_view::validateViewHeader(v, error));
        CHECK_EQ(error, "dimensions_exceed_limit");
    }
    {
        level_view::View v = MakeGoodView();
        v.width = level_view::kMaxRenderWidth; // exactly at the limit stays legal
        v.height = level_view::kMaxRenderHeight;
        CHECK(level_view::validateViewHeader(v, error));
    }
    {
        level_view::View v = MakeGoodView();
        v.directory.clear();
        CHECK(!level_view::validateViewHeader(v, error));
        CHECK_EQ(error, "empty_directory");
    }
    {
        level_view::View v = MakeGoodView();
        v.viewProjection[0] = std::numeric_limits<float>::quiet_NaN();
        CHECK(!level_view::validateViewHeader(v, error));
        CHECK_EQ(error, "non_finite_view_projection");
    }
    {
        level_view::View v = MakeGoodView();
        v.viewProjection[15] = std::numeric_limits<float>::infinity();
        CHECK(!level_view::validateViewHeader(v, error));
        CHECK_EQ(error, "non_finite_view_projection");
    }
    {
        level_view::View v = MakeGoodView();
        v.viewProjection[15] = -std::numeric_limits<float>::infinity();
        CHECK(!level_view::validateViewHeader(v, error));
        CHECK_EQ(error, "non_finite_view_projection");
    }
}
} // namespace

namespace {
TEST(LevelView, ScopeViewCarriesSceneEffectsInNativeOnly)
{
    CHECK(level_view::sceneEffectsCapturedForPip(true, true, true, false));
    CHECK(!level_view::sceneEffectsCapturedForPip(false, true, true, false)); // main has its own path
    CHECK(!level_view::sceneEffectsCapturedForPip(true, false, true, false)); // hybrid unchanged
    CHECK(!level_view::sceneEffectsCapturedForPip(true, true, false, false));
    CHECK(!level_view::sceneEffectsCapturedForPip(true, true, true, true));
}

TEST(LevelView, ScopeViewCarriesHeightFogParityInNativeOnly)
{
    CHECK(level_view::parityCapturedForView(true, true, true, false));
    CHECK(level_view::parityCapturedForView(false, false, true, false));
    CHECK(!level_view::parityCapturedForView(true, false, true, false)); // hybrid unchanged
    CHECK(!level_view::parityCapturedForView(true, true, false, false));
    CHECK(!level_view::parityCapturedForView(false, true, true, true));
}
} // namespace
