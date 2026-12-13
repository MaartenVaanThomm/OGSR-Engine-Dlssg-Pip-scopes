#include "mini_test.h"

#include "../ogsr_engine/Include/level_live.h"
#include "../ogsr_engine/Layers/xrRenderPC_R4/r4_live_issue.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

// CPU-only tests for the N3 live-view rules in level_live.h: candidate classification
// (selection, exclusions, every error string), identity generation, geometry-range and
// stride cross-checks, the sample-frame list parser, view-header validation, VP word
// formatting and the multi-draw FNV-1a64 digest checked against an independent
// implementation. The M2 progressive helpers get the same treatment: the calcLOD and
// Render-LOD formulas against hand-computed values, the ps_r__LOD_k clamp, window-index
// rounding, slide-window selection over nonzero-iBase meshes and zero-triangle windows,
// the LEVELLOD digest and line format, and the selectProgressive rejection paths.
// The M2 surface cordon gets producer and observer regressions: the known
// leaf_wave tree-layout conflict is excluded after validation, the compatible
// layout and other shaders stay selected, the observer expects no indexed call
// from the cordoned leaf, rejects one with unexpected_indexed_tree_layout, and
// keeps leaf_without_indexed with the LEVELMISSED context for every valid leaf.
// No D3D/device/game state involved.

namespace
{
using level_catalog::Catalog;
using level_geometry::GeometryRef;
using level_live::Candidate;
using level_live::Identity;
using level_live::Outcome;
using level_view::Draw;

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

// Ready non-native catalog. All visuals use static-normal type 0 unless noted:
//   0: healthy draw on vb0/ib0             4: invalid normal ref
//   1: progressive (lodCount 1)            5: zero vertex count
//   2: draws from vb1 (misplaced position) 6: non-normal type 1
//   3: non-default shader "materials\\wall"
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
    v.levelIndex = 6;
    v.type = 1;
    v.normal.ref = MakeRef(0, 0, 0, kVerts, 0, kIndices, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    return cat.finalize();
}

// A candidate that cleanly selects visual 0.
Candidate MakeLiveCandidate()
{
    Candidate in{};
    in.hasBinding = true;
    in.levelStatic = true;
    in.object = 0;
    in.generation = 1;
    in.type = 0;
    in.boundType = 0;
    in.shaderId = 0;
    in.boundShader = 0;
    in.boundNormal = MakeRef(0, 0, 0, kVerts, 0, kIndices, 0);
    in.set = level_geometry::GeomSet::normal;
    in.lodId = -1;
    in.pass = 0;
    in.triangleList = true;
    in.stride = kStride;
    in.baseVertex = 0;
    in.vertexCount = kVerts;
    in.firstIndex = 0;
    in.indexCount = kIndices;
    return in;
}

Outcome RunClassify(const Catalog& cat, const Candidate& in, Identity& identity, Draw& draw,
                    std::string& error)
{
    identity = Identity{};
    draw = Draw{};
    error.clear();
    return level_live::classify(cat, in, identity, draw, error);
}

template <class Tweak>
Outcome RunTweaked(const Catalog& cat, Tweak tweak, Identity& identity, Draw& draw,
                   std::string& error)
{
    Candidate in = MakeLiveCandidate();
    tweak(in);
    return RunClassify(cat, in, identity, draw, error);
}

template <class Tweak>
void ExpectTweakedError(const Catalog& cat, Tweak tweak, const char* expectedError,
                        Identity& identity, Draw& draw, std::string& error)
{
    const Outcome outcome = RunTweaked(cat, tweak, identity, draw, error);
    CHECK(outcome == Outcome::Error);
    CHECK_EQ(error, expectedError);
}

template <class Tweak>
void ExpectTweakedExcluded(const Catalog& cat, Tweak tweak, Identity& identity, Draw& draw,
                           std::string& error)
{
    const Outcome outcome = RunTweaked(cat, tweak, identity, draw, error);
    CHECK(outcome == Outcome::Excluded);
    CHECK(error.empty());
}

// Independent FNV-1a64 over the same per-draw field sequence as level_live::hashDraws,
// written from the spec so the header cannot share a bug with the check.
uint64_t RefHashDraws(const Draw* draws, size_t count)
{
    uint64_t h = 14695981039346656037ULL;
    auto u32 = [&h](uint32_t v) {
        for (int s = 0; s < 4; ++s) {
            h ^= static_cast<uint64_t>((v >> (8 * s)) & 0xFFu);
            h *= 1099511628211ULL;
        }
    };
    if (!draws)
        return h;
    for (size_t i = 0; i < count; ++i) {
        u32(draws[i].ordinal);
        u32(draws[i].visual);
        u32(draws[i].material);
        u32(draws[i].vb);
        u32(draws[i].ib);
        u32(draws[i].stride);
        u32(draws[i].baseVertex);
        u32(draws[i].vertexCount);
        u32(draws[i].firstIndex);
        u32(draws[i].indexCount);
    }
    return h;
}

TEST(LevelLive, ClassifySelectsAndBuildsIdentity)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Candidate in = MakeLiveCandidate();
    in.generation = 7;
    Identity identity{};
    Draw draw{};
    std::string error;
    CHECK(RunClassify(cat, in, identity, draw, error) == Outcome::Selected);
    CHECK(error.empty());

    CHECK(identity.world == level_live::World::StaticIdentity);
    CHECK_EQ(identity.object, 0u);
    CHECK_EQ(identity.generation, 7u);
    CHECK_EQ(identity.submesh, 0u);
    CHECK_EQ(identity.pass, 0u);
    CHECK(identity.set == level_geometry::GeomSet::normal);

    CHECK_EQ(draw.visual, 0u);
    CHECK_EQ(draw.material, 0u);
    CHECK_EQ(draw.vb, 0u);
    CHECK_EQ(draw.ib, 0u);
    CHECK_EQ(draw.stride, kStride);
    CHECK_EQ(draw.baseVertex, 0u);
    CHECK_EQ(draw.vertexCount, kVerts);
    CHECK_EQ(draw.firstIndex, 0u);
    CHECK_EQ(draw.indexCount, kIndices);
}

TEST(LevelLive, ClassifyMissingBinding)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Identity identity{};
    Draw draw{};
    std::string error;
    // No binding on a level-static visual is an error...
    ExpectTweakedError(cat, [](Candidate& c) { c.hasBinding = false; c.levelStatic = true; },
                       "unmapped_level_visual", identity, draw, error);
    // ...but on a non-level visual it is a plain exclusion.
    ExpectTweakedExcluded(cat, [](Candidate& c) { c.hasBinding = false; c.levelStatic = false; },
                          identity, draw, error);
}

TEST(LevelLive, ClassifyExclusions)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Identity identity{};
    Draw draw{};
    std::string error;
    ExpectTweakedExcluded(cat, [](Candidate& c) { c.type = 1; c.boundType = 1; }, identity, draw, error);
    ExpectTweakedExcluded(cat, [](Candidate& c) { c.set = level_geometry::GeomSet::alternate; }, identity, draw, error);
    ExpectTweakedExcluded(cat, [](Candidate& c) { c.lodId = 0; }, identity, draw, error);
    ExpectTweakedExcluded(cat, [](Candidate& c) { c.pass = 2; }, identity, draw, error);
    // Visual 3 uses the non-default shader "materials\\wall".
    ExpectTweakedExcluded(cat,
                          [](Candidate& c) {
                              c.object = 3;
                              c.shaderId = 1;
                              c.boundShader = 1;
                          },
                          identity, draw, error);
}

TEST(LevelLive, ClassifyPreCatalogErrors)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Identity identity{};
    Draw draw{};
    std::string error;
    ExpectTweakedError(cat, [](Candidate& c) { c.generation = 0; }, "invalid_generation", identity, draw, error);
    ExpectTweakedError(cat, [](Candidate& c) { c.boundType = 1; }, "visual_meta_mismatch", identity, draw, error);
    ExpectTweakedError(cat, [](Candidate& c) { c.boundShader = 1; }, "visual_meta_mismatch", identity, draw, error);
    ExpectTweakedError(cat, [](Candidate& c) { c.object = 99; }, "visual_not_in_catalog", identity, draw, error);
    // Visual 6 has type 1 in the catalog while the candidate claims type 0.
    ExpectTweakedError(cat, [](Candidate& c) { c.object = 6; }, "visual_meta_mismatch", identity, draw, error);

    // An unfinished catalog is an error, not an exclusion.
    Catalog unready;
    CHECK(RunClassify(unready, MakeLiveCandidate(), identity, draw, error) == Outcome::Error);
    CHECK_EQ(error, "catalog_not_ready");
}

TEST(LevelLive, ClassifyPostSelectionErrors)
{
    Catalog cat;
    CHECK(MakeReadyCatalog(cat));

    Identity identity{};
    Draw draw{};
    std::string error;
    ExpectTweakedError(cat, [](Candidate& c) { c.lodId = -2; }, "invalid_non_lod_id", identity, draw, error);
    ExpectTweakedError(cat, [](Candidate& c) { c.triangleList = false; }, "unsupported_topology", identity, draw, error);
    ExpectTweakedError(cat, [](Candidate& c) { c.indexCount = 0; }, "invalid_triangle_index_count", identity, draw, error);
    ExpectTweakedError(cat, [](Candidate& c) { c.indexCount = 2; }, "invalid_triangle_index_count", identity, draw, error);
    // Visual 4 owns an invalid normal ref; the candidate mirrors it.
    ExpectTweakedError(cat,
                       [](Candidate& c) { c.object = 4; c.boundNormal = GeometryRef{}; },
                       "invalid_normal_geometry_ref", identity, draw, error);
    // Binding disagrees with the catalog entry on the index range.
    ExpectTweakedError(cat, [](Candidate& c) { c.boundNormal.iCount = 6; }, "normal_geometry_ref_mismatch",
                       identity, draw, error);
    // Candidate range disagrees with its own binding.
    ExpectTweakedError(cat, [](Candidate& c) { c.baseVertex = 1; }, "live_range_mismatch_binding", identity, draw, error);
    ExpectTweakedError(cat, [](Candidate& c) { c.vertexCount = 4; }, "live_range_mismatch_binding", identity, draw, error);
    ExpectTweakedError(cat, [](Candidate& c) { c.firstIndex = 3; }, "live_range_mismatch_binding", identity, draw, error);
    ExpectTweakedError(cat, [](Candidate& c) { c.indexCount = 6; }, "live_range_mismatch_binding", identity, draw, error);
    // Progressive catalog visual 1 selected as non-progressive.
    ExpectTweakedError(cat,
                       [](Candidate& c) {
                           c.object = 1;
                           c.boundNormal = MakeRef(0, 0, 0, kVerts, 0, kIndices, 1);
                       },
                       "unexpected_lod_count_on_non_lod", identity, draw, error);
    // Visual 5 has a zero vertex count.
    ExpectTweakedError(cat,
                       [](Candidate& c) {
                           c.object = 5;
                           c.boundNormal = MakeRef(0, 0, 0, 0, 0, 6, 0);
                           c.vertexCount = 0;
                           c.indexCount = 6;
                       },
                       "incomplete_geometry_ids_or_verts", identity, draw, error);
}

TEST(LevelLive, ClassifyStrideAndBufferErrors)
{
    Identity identity{};
    Draw draw{};
    std::string error;

    {
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        ExpectTweakedError(cat, [](Candidate& c) { c.stride = 24; }, "vb_stride_mismatch", identity, draw, error);
    }
    {
        // The catalog VB claims a stride below the 12-byte minimum.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        cat.normalVBs[0].layout.stride = 8;
        ExpectTweakedError(cat, [](Candidate& c) { c.stride = 8; }, "vb_stride_mismatch", identity, draw, error);
    }
    {
        // Visual 2 draws from the vertex buffer whose position is not stream0/offset0.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        ExpectTweakedError(cat,
                           [](Candidate& c) {
                               c.object = 2;
                               c.boundNormal = MakeRef(1, 0, 0, 4, 0, kIndices, 0);
                               c.stride = 32;
                               c.vertexCount = 4;
                           },
                           "vb_missing_f3_pos0_stream0_offset0", identity, draw, error);
    }
    {
        // VB missing from the catalog entirely.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        cat.normalVBs.clear();
        ExpectTweakedError(cat, [](Candidate&) {}, "vb_not_in_catalog", identity, draw, error);
    }
    {
        // IB missing from the catalog entirely.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        cat.normalIBs.clear();
        ExpectTweakedError(cat, [](Candidate&) {}, "ib_not_in_catalog", identity, draw, error);
    }
    {
        // Shader table emptied after finalize.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        cat.shaders.clear();
        ExpectTweakedError(cat, [](Candidate&) {}, "shader_not_in_catalog", identity, draw, error);
    }
    {
        // Container metadata lying about its vertex extent.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        cat.normalVBs[0].layout.vertexCount = 4;
        ExpectTweakedError(cat, [](Candidate&) {}, "vb_vertex_bounds_exceeded", identity, draw, error);
    }
    {
        // Container metadata lying about its index extent.
        Catalog cat;
        CHECK(MakeReadyCatalog(cat));
        cat.normalIBs[0].indexCount = 9;
        ExpectTweakedError(cat, [](Candidate&) {}, "ib_index_bounds_exceeded", identity, draw, error);
    }
}

TEST(LevelLive, ParseSampleFramesBoundaries)
{
    uint32_t out[level_live::kMaxSampleFrames];
    uint32_t count = 0;
    std::string error;

    CHECK(level_live::parseSampleFrames("0", out, 16, count, error));
    CHECK_EQ(count, 1u);
    CHECK_EQ(out[0], 0u);
    CHECK(error.empty());

    CHECK(level_live::parseSampleFrames("4294967294", out, 16, count, error));
    CHECK_EQ(count, 1u);
    CHECK_EQ(out[0], 4294967294u);

    // Exactly kMaxSampleFrames entries fit.
    CHECK(level_live::parseSampleFrames("0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15", out, 16, count, error));
    CHECK_EQ(count, level_live::kMaxSampleFrames);
    CHECK_EQ(out[15], 15u);

    // The 17th entry exceeds the capacity.
    CHECK(!level_live::parseSampleFrames("0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16", out, 16, count, error));
    CHECK_EQ(error, "invalid_level_live_frames");
}

TEST(LevelLive, ParseSampleFramesMalformedAndOverflow)
{
    uint32_t out[level_live::kMaxSampleFrames];
    uint32_t count = 0;
    std::string error;

    const char* bad[] = {
        "",            // empty
        "1,",          // trailing comma
        ",1",          // leading comma
        "1,,2",        // empty element
        "1, 2",        // space
        "1;2",         // wrong separator
        "01",          // leading zero
        "0,02",        // leading zero later
        "1,1",         // duplicate
        "4294967295",  // kUnavailablePlay is reserved
        "4294967296",  // one past UINT32_MAX
        "99999999999999999999", // far overflow
        "-1",          // sign
        "1a",          // trailing junk
    };
    for (const char* text : bad) {
        count = 123;
        CHECK(!level_live::parseSampleFrames(text, out, 16, count, error));
        CHECK_EQ(error, "invalid_level_live_frames");
    }

    CHECK(!level_live::parseSampleFrames(nullptr, out, 16, count, error));
    CHECK(!level_live::parseSampleFrames("1", nullptr, 16, count, error));
    CHECK(!level_live::parseSampleFrames("1", out, 0, count, error));

    // Valid multi-element list keeps order.
    CHECK(level_live::parseSampleFrames("5,0,42", out, 16, count, error));
    CHECK_EQ(count, 3u);
    CHECK_EQ(out[0], 5u);
    CHECK_EQ(out[1], 0u);
    CHECK_EQ(out[2], 42u);
}

TEST(LevelLive, ContainsFrame)
{
    const uint32_t frames[3] = {5, 0, 42};
    CHECK(level_live::containsFrame(frames, 3, 0u));
    CHECK(level_live::containsFrame(frames, 3, 42u));
    CHECK(!level_live::containsFrame(frames, 3, 1u));
    CHECK(!level_live::containsFrame(frames, 0, 5u));
    CHECK(!level_live::containsFrame(nullptr, 3, 5u));
}

level_view::View MakeGoodLiveView()
{
    level_view::View v{};
    v.width = 1280;
    v.height = 720;
    v.directory = L"levels\\l01";
    for (float& f : v.viewProjection)
        f = 1.0f;
    return v;
}

TEST(LevelLive, ValidateLiveHeaderPaths)
{
    std::string error;
    CHECK(level_live::validateLiveHeader(MakeGoodLiveView(), true, error));
    CHECK(error.empty());

    {
        level_view::View v = MakeGoodLiveView();
        v.directory.clear();
        CHECK(level_live::validateLiveHeader(v, false, error));
    }
    {
        level_view::View v = MakeGoodLiveView();
        v.width = 0;
        CHECK(!level_live::validateLiveHeader(v, false, error));
        CHECK_EQ(error, "non_positive_dimensions");
    }
    {
        level_view::View v = MakeGoodLiveView();
        v.height = 0;
        CHECK(!level_live::validateLiveHeader(v, false, error));
        CHECK_EQ(error, "non_positive_dimensions");
    }
    {
        level_view::View v = MakeGoodLiveView();
        v.width = level_view::kMaxRenderWidth + 1;
        CHECK(!level_live::validateLiveHeader(v, false, error));
        CHECK_EQ(error, "dimensions_exceed_limit");
    }
    {
        level_view::View v = MakeGoodLiveView();
        v.height = level_view::kMaxRenderHeight + 1;
        CHECK(!level_live::validateLiveHeader(v, false, error));
        CHECK_EQ(error, "dimensions_exceed_limit");
    }
    {
        level_view::View v = MakeGoodLiveView();
        v.width = level_view::kMaxRenderWidth; // exactly at the limit stays legal
        v.height = level_view::kMaxRenderHeight;
        CHECK(level_live::validateLiveHeader(v, true, error));
    }
    {
        level_view::View v = MakeGoodLiveView();
        v.viewProjection[3] = std::numeric_limits<float>::quiet_NaN();
        CHECK(!level_live::validateLiveHeader(v, true, error));
        CHECK_EQ(error, "non_finite_view_projection");
    }
    {
        level_view::View v = MakeGoodLiveView();
        v.viewProjection[15] = std::numeric_limits<float>::infinity();
        CHECK(!level_live::validateLiveHeader(v, true, error));
        CHECK_EQ(error, "non_finite_view_projection");
    }
    {
        // Sampled view must carry a directory.
        level_view::View v = MakeGoodLiveView();
        v.directory.clear();
        CHECK(!level_live::validateLiveHeader(v, true, error));
        CHECK_EQ(error, "empty_sample_directory");
    }
    {
        // Un-sampled view must not carry one.
        level_view::View v = MakeGoodLiveView();
        CHECK(!level_live::validateLiveHeader(v, false, error));
        CHECK_EQ(error, "unexpected_sample_directory");
    }
}

TEST(LevelLive, AppendVpWords)
{
    float vp[16];
    for (int i = 0; i < 16; ++i)
        vp[i] = 1.0f; // 0x3f800000
    vp[15] = 2.0f;    // 0x40000000

    std::string out;
    level_live::appendVp(out, vp);
    std::string expected;
    for (int i = 0; i < 16; ++i) {
        if (i != 0)
            expected.push_back(' ');
        expected += (i == 15) ? "40000000" : "3f800000";
    }
    CHECK_EQ(out, expected);

    // Null VP renders as sixteen zero words.
    std::string zeros;
    level_live::appendVp(zeros, nullptr);
    CHECK_EQ(zeros, "00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000 "
                    "00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000");
}

TEST(LevelLive, HashDrawsMatchesIndependentFnvAndOrderMatters)
{
    Draw draws[3]{};
    draws[0] = {1, 10, 2, 0, 0, 20, 0, 8, 0, 12};
    draws[1] = {2, 11, 2, 0, 0, 20, 4, 8, 6, 6};
    draws[2] = {3, 12, 3, 1, 0, 32, 0, 4, 0, 12};

    const uint64_t digest = level_live::hashDraws(draws, 3);
    CHECK_EQ(digest, RefHashDraws(draws, 3));
    CHECK(digest != 14695981039346656037ULL); // nonempty input leaves the offset basis

    // Swapping two draws changes the digest and still matches the independent hash.
    Draw swapped[3] = {draws[2], draws[1], draws[0]};
    const uint64_t swappedDigest = level_live::hashDraws(swapped, 3);
    CHECK(swappedDigest != digest);
    CHECK_EQ(swappedDigest, RefHashDraws(swapped, 3));

    // Null and empty inputs both reduce to the FNV offset basis.
    CHECK_EQ(level_live::hashDraws(nullptr, 5), 14695981039346656037ULL);
    CHECK_EQ(level_live::hashDraws(draws, 0), 14695981039346656037ULL);
}

TEST(LevelLive, FormatViewLineLayout)
{
    Draw draws[2]{};
    draws[0] = {0, 10, 2, 0, 0, 20, 0, 8, 0, 12};
    draws[1] = {1, 11, 2, 0, 0, 20, 4, 8, 6, 6};

    float vp[16];
    for (int i = 0; i < 16; ++i)
        vp[i] = 1.0f;

    const std::string line = level_live::formatViewLine(3, 7, true, -1, 2, 1280, 720, draws, 2, vp);

    char digestBuf[17];
    level_catalog::Fnv1a64::formatHex(RefHashDraws(draws, 2), digestBuf, sizeof(digestBuf));

    std::string expected = "LEVELIVE view 3 7 pip -1 2 1280 720 2 ";
    expected += digestBuf;
    expected += " 3f800000 3f800000 3f800000 3f800000 3f800000 3f800000 3f800000 3f800000 "
                "3f800000 3f800000 3f800000 3f800000 3f800000 3f800000 3f800000 3f800000";
    CHECK_EQ(line, expected);

    // Main (non-pip) view with zero draws and no VP.
    const std::string empty = level_live::formatViewLine(0, 1, false, 0, 1, 64, 64, nullptr, 0, nullptr);
    CHECK_EQ(empty, "LEVELIVE view 0 1 main 0 1 64 64 0 cbf29ce484222325 "
                    "00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000 "
                    "00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000");
}

// --- M2 progressive helpers -------------------------------------------------

// Independent FNV-1a64 over the six-word little-endian row sequence hashed by
// level_live::hashProgressive, written from the spec so the header cannot share a
// bug with the check.
uint64_t RefHashProgressive(const level_live::ProgressiveDraw* draws, size_t count)
{
    uint64_t h = 14695981039346656037ULL;
    auto u32 = [&h](uint32_t v) {
        for (int s = 0; s < 4; ++s) {
            h ^= static_cast<uint64_t>((v >> (8 * s)) & 0xFFu);
            h *= 1099511628211ULL;
        }
    };
    if (!draws)
        return h;
    for (size_t i = 0; i < count; ++i) {
        u32(draws[i].visual);
        u32(draws[i].material);
        u32(draws[i].vb);
        u32(draws[i].ib);
        u32(draws[i].startIndex);
        u32(draws[i].indexCount);
    }
    return h;
}

constexpr uint32_t kProgStride = 20;
constexpr uint32_t kProgVerts = 16;
constexpr uint32_t kProgIndices = 36;

// Progressive-only catalog, all visuals type 2 unless noted:
//   0: four slide windows {0,6,16} {18,4,12} {30,2,8} {36,0,0} on vb0/ib0
//   1: two windows {0,3,12} {9,1,4} on a mesh with vBase 4 / iBase 12
//   2: lodCount 0 (type 2 without windows)
//   3: invalid normal ref
//   4: zero vertex count with one degenerate window {0,1,0}
//   5: type 0, not progressive
bool MakeProgressiveCatalog(Catalog& cat)
{
    const std::vector<unsigned char> vb0(kProgVerts * kProgStride, 0);
    const std::vector<unsigned char> ib0(kProgIndices * 2, 0);

    if (!cat.begin(false) || !cat.beginShaders(1) || !cat.addShader(0, "default/zone") ||
        !cat.beginVertexBuffers(false, 1) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, MakeLayout(kProgVerts, kProgStride), vb0.data(),
                             static_cast<uint32_t>(vb0.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, kProgIndices, ib0.data(),
                            static_cast<uint32_t>(ib0.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return false;

    const level_catalog::SlideWindow fourWins[4] = {{0, 6, 16}, {18, 4, 12}, {30, 2, 8}, {36, 0, 0}};
    const level_catalog::SlideWindow twoWins[2] = {{0, 3, 12}, {9, 1, 4}};
    const level_catalog::SlideWindow degenerate[1] = {{0, 1, 0}};

    level_catalog::VisualEntry v{};
    v.type = level_live::kProgressiveType;

    v.levelIndex = 0;
    v.normal.ref = MakeRef(0, 0, 0, kProgVerts, 0, kProgIndices, 4);
    if (!cat.addVisual(v, fourWins, 4, nullptr, 0))
        return false;
    v.levelIndex = 1;
    v.normal.ref = MakeRef(0, 0, 4, 12, 12, 12, 2);
    if (!cat.addVisual(v, twoWins, 2, nullptr, 0))
        return false;
    v.levelIndex = 2;
    v.normal.ref = MakeRef(0, 0, 0, 4, 0, 3, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 3;
    v.normal.ref = GeometryRef{};
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    v.levelIndex = 4;
    v.normal.ref = MakeRef(0, 0, 0, 0, 0, 3, 1);
    if (!cat.addVisual(v, degenerate, 1, nullptr, 0))
        return false;
    v.levelIndex = 5;
    v.type = level_view::kStaticNormalType;
    v.normal.ref = MakeRef(0, 0, 0, 4, 0, 3, 0);
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;

    return cat.finalize();
}

// Healthy full-detail query for the given progressive catalog visual.
level_live::ProgressiveQuery MakeProgressiveQuery(uint32_t object)
{
    GeometryRef ref;
    switch (object) {
    case 0: ref = MakeRef(0, 0, 0, kProgVerts, 0, kProgIndices, 4); break;
    case 1: ref = MakeRef(0, 0, 4, 12, 12, 12, 2); break;
    case 2: ref = MakeRef(0, 0, 0, 4, 0, 3, 0); break;
    case 3: ref = GeometryRef{}; break;
    case 4: ref = MakeRef(0, 0, 0, 0, 0, 3, 1); break;
    default: ref = MakeRef(0, 0, 0, 4, 0, 3, 0); break;
    }

    level_live::ProgressiveQuery in{};
    in.ssa = 100.f; // lod 1 at the default thresholds below: window 0
    in.glodStart = 100.f;
    in.glodEnd = 0.f;
    in.lodK = 1.f;
    in.hasBinding = true;
    in.object = object;
    in.generation = 5;
    in.type = level_live::kProgressiveType;
    in.boundType = level_live::kProgressiveType;
    in.boundNormal = ref;
    in.hasMesh = true;
    in.stride = kProgStride;
    in.baseVertex = ref.vBase;
    in.indexBase = ref.iBase;
    return in;
}

template <class Tweak>
void ExpectProgressiveError(const Catalog& cat, uint32_t object, Tweak tweak,
                            const char* expectedError, level_live::ProgressiveDraw& draw,
                            std::string& error)
{
    level_live::ProgressiveQuery in = MakeProgressiveQuery(object);
    tweak(in);
    error.clear();
    CHECK(!level_live::selectProgressive(cat, in, draw, error));
    CHECK_EQ(error, expectedError);
}

TEST(LevelLive, LodFromScreenAreaKnownValues)
{
    // Hand-computed sqrt(clamp((ssa - end) / (start - end), 0.01, 1)) values.
    CHECK_NEAR(level_live::lodFromScreenArea(100.f, 100.f, 0.f), 1.0, 1e-6);
    CHECK_NEAR(level_live::lodFromScreenArea(150.f, 100.f, 0.f), 1.0, 1e-6);      // above start saturates
    CHECK_NEAR(level_live::lodFromScreenArea(0.f, 100.f, 0.f), 0.1, 1e-6);        // at end: floor clamp
    CHECK_NEAR(level_live::lodFromScreenArea(-50.f, 100.f, 0.f), 0.1, 1e-6);      // below end clamps too
    CHECK_NEAR(level_live::lodFromScreenArea(1.f, 100.f, 0.f), 0.1, 1e-6);        // ratio exactly 0.01
    CHECK_NEAR(level_live::lodFromScreenArea(1.001f, 100.f, 0.f), 0.10005, 1e-6); // just above the floor
    CHECK_NEAR(level_live::lodFromScreenArea(50.f, 100.f, 0.f), 0.707106781186548, 1e-6);
    CHECK_NEAR(level_live::lodFromScreenArea(25.f, 100.f, 0.f), 0.5, 1e-6);

    // A different threshold pair {start 25, end 1}.
    CHECK_NEAR(level_live::lodFromScreenArea(26.f, 25.f, 1.f), 1.0, 1e-6);
    CHECK_NEAR(level_live::lodFromScreenArea(13.f, 25.f, 1.f), 0.707106781186548, 1e-6); // ratio 0.5
    CHECK_NEAR(level_live::lodFromScreenArea(4.f, 25.f, 1.f), 0.353553390593, 1e-6);     // sqrt(0.125)
    CHECK_NEAR(level_live::lodFromScreenArea(2.f, 25.f, 1.f), 0.204124145232, 1e-6);     // sqrt(1/24)
    CHECK_NEAR(level_live::lodFromScreenArea(1.005f, 25.f, 1.f), 0.1, 1e-6); // ratio 5e-4 -> floor

    // Fractional thresholds.
    CHECK_NEAR(level_live::lodFromScreenArea(0.375f, 0.5f, 0.25f), 0.707106781186548, 1e-6);

    // start == end == ssa is 0/0: the NaN survives the std::clamp-shaped clamp.
    CHECK(std::isnan(level_live::lodFromScreenArea(5.f, 5.f, 5.f)));
}

TEST(LevelLive, ProgressiveRenderLodClamp)
{
    // clamp(1 - (1 - lod) * lodK, 0.01, 1) against hand-computed values.
    CHECK_NEAR(level_live::progressiveRenderLod(1.f, 1.f), 1.0, 1e-6);
    CHECK_NEAR(level_live::progressiveRenderLod(0.f, 1.f), 0.01, 1e-6);   // low clamp
    CHECK_NEAR(level_live::progressiveRenderLod(0.25f, 1.f), 0.25, 1e-6);
    CHECK_NEAR(level_live::progressiveRenderLod(0.25f, 2.f), 0.01, 1e-6); // negative -> clamped
    CHECK_NEAR(level_live::progressiveRenderLod(0.25f, 0.5f), 0.625, 1e-6);
    CHECK_NEAR(level_live::progressiveRenderLod(0.5f, 1.25f), 0.375, 1e-6);
    CHECK_NEAR(level_live::progressiveRenderLod(0.5f, 3.f), 0.01, 1e-6);  // strong k saturates low
    CHECK_NEAR(level_live::progressiveRenderLod(0.5f, 0.25f), 0.875, 1e-6);
    CHECK_NEAR(level_live::progressiveRenderLod(0.f, 0.f), 1.0, 1e-6);    // k = 0 keeps full detail
    CHECK_NEAR(level_live::progressiveRenderLod(0.f, -1.f), 1.0, 1e-6);   // k < 0 pushes above 1
}

TEST(LevelLive, ProgressiveWindowIndexRounding)
{
    uint32_t lodId = 99;
    std::string error;

    // No windows: fail with a reset index.
    CHECK(!level_live::progressiveWindowIndex(0.5f, 0, lodId, error));
    CHECK_EQ(error, "progressive_without_windows");
    CHECK_EQ(lodId, 0u);

    // One window: every lod resolves to index 0.
    CHECK(level_live::progressiveWindowIndex(0.f, 1, lodId, error));
    CHECK_EQ(lodId, 0u);
    CHECK(level_live::progressiveWindowIndex(1.f, 1, lodId, error));
    CHECK_EQ(lodId, 0u);

    // Five windows: floor((1 - lod) * 4 + 0.5), hand-computed.
    const struct
    {
        float lod;
        uint32_t idx;
    } rows[] = {
        {1.0f, 0}, {0.9f, 0}, {0.8f, 1}, {0.7f, 1}, {0.6f, 2},
        {0.5f, 2}, {0.4f, 2}, {0.3f, 3}, {0.1f, 4}, {0.0f, 4},
    };
    for (const auto& row : rows) {
        CHECK(level_live::progressiveWindowIndex(row.lod, 5, lodId, error));
        CHECK_EQ(lodId, row.idx);
    }

    // Exact midpoint with two windows: floor(0.5 + 0.5) = 1.
    CHECK(level_live::progressiveWindowIndex(0.5f, 2, lodId, error));
    CHECK_EQ(lodId, 1u);

    // Inputs outside [0, 1] clamp before the index math.
    CHECK(level_live::progressiveWindowIndex(1.5f, 4, lodId, error));
    CHECK_EQ(lodId, 0u);
    CHECK(level_live::progressiveWindowIndex(-0.5f, 4, lodId, error));
    CHECK_EQ(lodId, 3u);

    // NaN cannot be floored into a valid index.
    CHECK(!level_live::progressiveWindowIndex(std::numeric_limits<float>::quiet_NaN(), 4, lodId, error));
    CHECK_EQ(error, "lod_out_of_range");
}

TEST(LevelLive, SelectProgressiveChoosesWindows)
{
    Catalog cat;
    CHECK(MakeProgressiveCatalog(cat));

    level_live::ProgressiveDraw draw{};
    std::string error;

    // Full screen area picks window 0 of visual 0.
    CHECK(level_live::selectProgressive(cat, MakeProgressiveQuery(0), draw, error));
    CHECK(error.empty());
    CHECK_EQ(draw.visual, 0u);
    CHECK_EQ(draw.material, 0u);
    CHECK_EQ(draw.vb, 0u);
    CHECK_EQ(draw.ib, 0u);
    CHECK_EQ(draw.startIndex, 0u);
    CHECK_EQ(draw.indexCount, 18u);

    // Half-way screen area lands exactly on window 2: offset 30, two triangles.
    {
        level_live::ProgressiveQuery in = MakeProgressiveQuery(0);
        in.ssa = 25.f; // lod 0.5 -> renderLod 0.5 -> floor(1.5 + 0.5) = 2
        CHECK(level_live::selectProgressive(cat, in, draw, error));
        CHECK_EQ(draw.startIndex, 30u);
        CHECK_EQ(draw.indexCount, 6u);
    }
    // Just past the halfway point the window index drops back to 1.
    {
        level_live::ProgressiveQuery in = MakeProgressiveQuery(0);
        in.ssa = 26.f; // lod 0.5099... -> renderLod < 0.5 -> floor(<1.5 + 0.5) = 1
        CHECK(level_live::selectProgressive(cat, in, draw, error));
        CHECK_EQ(draw.startIndex, 18u);
        CHECK_EQ(draw.indexCount, 12u);
    }
    // Fading out picks the last, zero-triangle window: kept in the draw.
    {
        level_live::ProgressiveQuery in = MakeProgressiveQuery(0);
        in.ssa = 0.f; // lod 0.1 -> renderLod 0.1 -> floor(2.7 + 0.5) = 3
        CHECK(level_live::selectProgressive(cat, in, draw, error));
        CHECK_EQ(draw.startIndex, 36u);
        CHECK_EQ(draw.indexCount, 0u);
    }
    // ps_r__LOD_k above 1 saturates at the low clamp: window 3 again.
    {
        level_live::ProgressiveQuery in = MakeProgressiveQuery(0);
        in.ssa = 25.f;
        in.lodK = 10.f; // renderLod 1 - 0.5*10 -> clamp 0.01 -> floor(2.97 + 0.5) = 3
        CHECK(level_live::selectProgressive(cat, in, draw, error));
        CHECK_EQ(draw.startIndex, 36u);
        CHECK_EQ(draw.indexCount, 0u);
    }
    // ps_r__LOD_k below 1 holds detail back: window 2 moves down to 1.
    {
        level_live::ProgressiveQuery in = MakeProgressiveQuery(0);
        in.ssa = 25.f;
        in.lodK = 0.5f; // renderLod 0.75 -> floor(0.75 + 0.5) = 1
        CHECK(level_live::selectProgressive(cat, in, draw, error));
        CHECK_EQ(draw.startIndex, 18u);
        CHECK_EQ(draw.indexCount, 12u);
    }

    // A mesh with a nonzero iBase: startIndex = iBase + window offset.
    {
        level_live::ProgressiveQuery in = MakeProgressiveQuery(1);
        CHECK(level_live::selectProgressive(cat, in, draw, error));
        CHECK_EQ(draw.startIndex, 12u); // iBase 12 + window offset 0
        CHECK_EQ(draw.indexCount, 9u);
    }
    {
        level_live::ProgressiveQuery in = MakeProgressiveQuery(1);
        in.ssa = 16.f; // lod 0.4 -> renderLod 0.4 -> floor(0.6 + 0.5) = 1
        CHECK(level_live::selectProgressive(cat, in, draw, error));
        CHECK_EQ(draw.startIndex, 21u); // iBase 12 + window offset 9
        CHECK_EQ(draw.indexCount, 3u);
    }
}

TEST(LevelLive, SelectProgressiveRejections)
{
    Catalog cat;
    CHECK(MakeProgressiveCatalog(cat));

    level_live::ProgressiveDraw draw{};
    std::string error;

    // Query-level rejections.
    ExpectProgressiveError(cat, 0, [](level_live::ProgressiveQuery& q) { q.type = 0; q.boundType = 0; },
                           "not_progressive", draw, error);
    ExpectProgressiveError(cat, 0, [](level_live::ProgressiveQuery& q) { q.hasBinding = false; },
                           "visual_not_in_map", draw, error);
    ExpectProgressiveError(cat, 0, [](level_live::ProgressiveQuery& q) { q.generation = 0; },
                           "invalid_generation", draw, error);
    ExpectProgressiveError(cat, 0, [](level_live::ProgressiveQuery& q) { q.boundType = 1; },
                           "visual_meta_mismatch", draw, error);
    ExpectProgressiveError(cat, 0, [](level_live::ProgressiveQuery& q) { q.boundShader = 1; },
                           "visual_meta_mismatch", draw, error);
    ExpectProgressiveError(cat, 0, [](level_live::ProgressiveQuery& q) { q.hasMesh = false; },
                           "progressive_missing_geom", draw, error);
    ExpectProgressiveError(cat, 99, [](level_live::ProgressiveQuery&) {},
                           "visual_not_in_catalog", draw, error);
    // Catalog visual 5 is type 0 while the query claims type 2.
    ExpectProgressiveError(cat, 5, [](level_live::ProgressiveQuery&) {},
                           "visual_meta_mismatch", draw, error);
    {
        // An unfinished catalog is an error, not a skip.
        Catalog unready;
        ExpectProgressiveError(unready, 0, [](level_live::ProgressiveQuery&) {},
                               "catalog_not_ready", draw, error);
    }

    // Catalog geometry rejections.
    ExpectProgressiveError(cat, 2, [](level_live::ProgressiveQuery&) {},
                           "progressive_without_windows", draw, error);
    ExpectProgressiveError(cat, 3, [](level_live::ProgressiveQuery&) {},
                           "invalid_normal_geometry_ref", draw, error);
    ExpectProgressiveError(cat, 0, [](level_live::ProgressiveQuery& q) { q.boundNormal.iBase = 6; },
                           "normal_geometry_ref_mismatch", draw, error);
    ExpectProgressiveError(cat, 4, [](level_live::ProgressiveQuery&) {},
                           "incomplete_geometry_ids_or_verts", draw, error);
    ExpectProgressiveError(cat, 0, [](level_live::ProgressiveQuery& q) { q.baseVertex = 1; },
                           "base_vertex_mismatch", draw, error);
    // Query index base disagrees with the mesh iBase of visual 1 (12).
    ExpectProgressiveError(cat, 1, [](level_live::ProgressiveQuery& q) { q.indexBase = 0; },
                           "index_base_mismatch", draw, error);
    // A NaN screen-area ratio (start == end == ssa) cannot map to a window.
    ExpectProgressiveError(cat, 0,
                           [](level_live::ProgressiveQuery& q) { q.ssa = 5.f; q.glodStart = 5.f; q.glodEnd = 5.f; },
                           "lod_out_of_range", draw, error);

    // Buffer tables missing or lying about their extents mirror the classify checks.
    {
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.shaders.clear();
        ExpectProgressiveError(broken, 0, [](level_live::ProgressiveQuery&) {},
                               "shader_not_in_catalog", draw, error);
    }
    {
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.normalVBs.clear();
        ExpectProgressiveError(broken, 0, [](level_live::ProgressiveQuery&) {},
                               "vb_not_in_catalog", draw, error);
    }
    {
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.normalIBs.clear();
        ExpectProgressiveError(broken, 0, [](level_live::ProgressiveQuery&) {},
                               "ib_not_in_catalog", draw, error);
    }
    ExpectProgressiveError(cat, 0, [](level_live::ProgressiveQuery& q) { q.stride = 24; },
                           "vb_stride_mismatch", draw, error);
    {
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.normalVBs[0].layout.vertexCount = 8;
        ExpectProgressiveError(broken, 0, [](level_live::ProgressiveQuery&) {},
                               "vb_vertex_bounds_exceeded", draw, error);
    }
    {
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.normalVBs[0].layout.elements[0].offset = 12;
        ExpectProgressiveError(broken, 0, [](level_live::ProgressiveQuery&) {},
                               "vb_missing_f3_pos0_stream0_offset0", draw, error);
    }
    {
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.normalIBs[0].indexCount = 12;
        ExpectProgressiveError(broken, 0, [](level_live::ProgressiveQuery&) {},
                               "ib_index_bounds_exceeded", draw, error);
    }

    // Slide-window table rejections.
    {
        // Windows wiped after finalize: the reference survives but has no rows.
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.windows.clear();
        ExpectProgressiveError(broken, 0, [](level_live::ProgressiveQuery&) {},
                               "windows_missing", draw, error);
    }
    {
        // Window count disagreeing with the reference lodCount.
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.visuals[0].normal.windowCount = 3;
        ExpectProgressiveError(broken, 0, [](level_live::ProgressiveQuery&) {},
                               "lod_count_mismatch", draw, error);
    }
    {
        // Window offset pushed past 32 bits together with the mesh iBase.
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.windows[4].offset = 0xFFFFFFF4u; // visual 1, window 0
        ExpectProgressiveError(broken, 1, [](level_live::ProgressiveQuery&) {},
                               "window_offset_overflow", draw, error);
    }

    // Every failed selection leaves the output draw cleared.
    CHECK_EQ(draw.visual, 0u);
    CHECK_EQ(draw.startIndex, 0u);
    CHECK_EQ(draw.indexCount, 0u);
}

TEST(LevelLive, SelectProgressiveAbsoluteIndexBounds)
{
    // N3 review follow-up 1: the IB bound must use the widened absolute end
    // iBase + window.offset + 3*num_tris, not only the relative window.
    // Visual 1 sits at iBase 12 on ib0 (36 indices) with windows
    // {0,3,12} and {9,1,4}; a catalog corrupted after finalize can keep the
    // relative window inside a shrunken IB while the base pushes the absolute
    // end outside it.
    level_live::ProgressiveDraw draw{};
    std::string error;

    // Relative fits, absolute fails: the IB claims 15 indices. Window 0 ends
    // at 0 + 9 relative (inside 15) but at 12 + 0 + 9 = 21 absolute (outside).
    {
        Catalog broken;
        CHECK(MakeProgressiveCatalog(broken));
        broken.normalIBs[0].indexCount = 15;
        level_live::ProgressiveQuery in = MakeProgressiveQuery(1);
        error.clear();
        CHECK(!level_live::selectProgressive(broken, in, draw, error));
        CHECK_EQ(error, "ib_index_bounds_exceeded");
    }

    // Boundary success: the IB claims exactly 24 indices. Window 1 ends at
    // 12 + 9 + 3*1 = 24 absolute; the bound is inclusive, so the draw is
    // still selected.
    {
        Catalog cat;
        CHECK(MakeProgressiveCatalog(cat));
        cat.normalIBs[0].indexCount = 24;
        level_live::ProgressiveQuery in = MakeProgressiveQuery(1);
        in.ssa = 16.f; // lod 0.4 -> renderLod 0.4 -> floor(0.6 + 0.5) = window 1
        CHECK(level_live::selectProgressive(cat, in, draw, error));
        CHECK(error.empty());
        CHECK_EQ(draw.startIndex, 21u);
        CHECK_EQ(draw.indexCount, 3u);
    }

    // The intact catalog (36 indices) keeps the nonzero-base mesh selectable:
    // the absolute check only rejects what the relative check cannot see.
    {
        Catalog cat;
        CHECK(MakeProgressiveCatalog(cat));
        CHECK(level_live::selectProgressive(cat, MakeProgressiveQuery(1), draw, error));
        CHECK(error.empty());
        CHECK_EQ(draw.startIndex, 12u);
        CHECK_EQ(draw.indexCount, 9u);
    }
}

TEST(LevelLive, HashProgressiveMatchesIndependentFnv)
{
    level_live::ProgressiveDraw draws[3] = {
        {7, 0, 3, 1, 12, 9},
        {8, 1, 3, 1, 21, 3},
        {9, 0, 3, 1, 36, 0}, // zero-count row stays in the sequence
    };

    const uint64_t digest = level_live::hashProgressive(draws, 3);
    CHECK_EQ(digest, RefHashProgressive(draws, 3));
    CHECK(digest != 14695981039346656037ULL); // nonempty input leaves the offset basis

    // Order matters and still matches the independent hash.
    level_live::ProgressiveDraw reordered[3] = {draws[2], draws[0], draws[1]};
    const uint64_t reorderedDigest = level_live::hashProgressive(reordered, 3);
    CHECK(reorderedDigest != digest);
    CHECK_EQ(reorderedDigest, RefHashProgressive(reordered, 3));

    // Dropping the zero-count row changes the digest: empty rows still hash.
    const uint64_t two = level_live::hashProgressive(draws, 2);
    CHECK_EQ(two, RefHashProgressive(draws, 2));
    CHECK(two != digest);

    // Field changes propagate: same rows, different startIndex.
    level_live::ProgressiveDraw shifted[3] = {draws[0], draws[1], {9, 0, 3, 1, 37, 0}};
    CHECK(level_live::hashProgressive(shifted, 3) != digest);

    // Null and empty inputs reduce to the FNV offset basis.
    CHECK_EQ(level_live::hashProgressive(nullptr, 2), 14695981039346656037ULL);
    CHECK_EQ(level_live::hashProgressive(draws, 0), 14695981039346656037ULL);

    // The single-row helper matches the batch hash of one draw.
    level_catalog::Fnv1a64 single;
    level_live::hashProgressiveDraw(single, draws[1]);
    CHECK_EQ(single.state, level_live::hashProgressive(draws + 1, 1));
}

TEST(LevelLive, FormatLodLineLayout)
{
    level_live::ProgressiveDraw draws[2] = {{3, 0, 1, 0, 12, 9}, {4, 0, 1, 0, 21, 3}};
    const uint64_t digest = level_live::hashProgressive(draws, 2);

    char digestBuf[17];
    level_catalog::Fnv1a64::formatHex(RefHashProgressive(draws, 2), digestBuf, sizeof(digestBuf));

    std::string expected = "LEVELLOD 2 pip 1 ";
    expected += digestBuf;
    CHECK_EQ(level_live::formatLodLine(2, true, 1, digest), expected);

    std::string expectedMain = "LEVELLOD 0 main 42 ";
    expectedMain += digestBuf;
    CHECK_EQ(level_live::formatLodLine(0, false, 42, digest), expectedMain);
}

// --- M2 surface cordon: tree-family leaf_wave layout conflict ----------------

constexpr uint32_t kLeafStride = 32;   // pos f3 @0, nrm f3 @12, COLOR0 c4x8 @24, Short2 TEXCOORD0 @28
constexpr uint32_t kCompatStride = 44; // the known layout plus COLOR1..3 at 32..43
constexpr uint32_t kLeafVerts = 16;
constexpr uint32_t kNoUvStride = 28;   // pos f3 @0, nrm f3 @12, COLOR0 c4x8 @24, no UV marker

// The known 32-byte leaf_wave static layout; withInstanceColors adds the three
// per-instance tree rows that make the v_tree signature satisfiable.
level_geometry::VertexLayout MakeLeafLayout(uint32_t verts, uint32_t stride, bool withInstanceColors)
{
    level_geometry::VertexLayout l{};
    l.stride = stride;
    l.vertexCount = verts;
    l.elementCount = 4;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    l.elements[1] = {0, level_geometry::Float3, level_geometry::Normal, 0, 0, 12};
    l.elements[2] = {0, level_geometry::Color4x8, level_geometry::Color, 0, 0, 24};
    l.elements[3] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 28};
    if (withInstanceColors) {
        l.elements[4] = {0, level_geometry::Color4x8, level_geometry::Color, 1, 0, 32};
        l.elements[5] = {0, level_geometry::Color4x8, level_geometry::Color, 2, 0, 36};
        l.elements[6] = {0, level_geometry::Color4x8, level_geometry::Color, 3, 0, 40};
        l.elementCount = 7;
    }
    return l;
}

// The same block without the Short2 UV marker: structurally not the known
// conflict layout, so leaf_wave visuals on it stay in the surface selection.
level_geometry::VertexLayout MakeColorOnlyLayout(uint32_t verts)
{
    level_geometry::VertexLayout l = MakeLeafLayout(verts, kNoUvStride, false);
    l.elementCount = 3;
    return l;
}

// Cordon catalog. Shaders:
//   0: "default/zone"         2: "flora\leaf_wave" (prefix boundary, no slash)
//   1: "flora\leaf_wave/0"    3: "flora\Leaf_Wave/0" (wrong case)
// Vertex buffers:
//   0: healthy default/ layout       2: the known layout plus COLOR1..3
//   1: the known 32-byte layout      3: COLOR0 only, no UV marker
// Visuals (type 0 unless noted):
//   0: shader 0 vb0 (control)                       4: shader 2 vb1 (prefix boundary)
//   1: shader 1 vb1 (the cordoned conflict)         5: shader 3 vb1 (wrong case)
//   2: shader 1 vb2 (compatible layout)             6: type 2 shader 1 vb1 (progressive)
//   3: shader 0 vb1 (default/ on the known layout)  7: shader 1 vb1 again
//   8: shader 1 vb3 (layout markers missing)
bool MakeCordonCatalog(Catalog& cat)
{
    const std::vector<unsigned char> vb0(kVerts * kStride, 0);
    const std::vector<unsigned char> vb1(kLeafVerts * kLeafStride, 0);
    const std::vector<unsigned char> vb2(kLeafVerts * kCompatStride, 0);
    const std::vector<unsigned char> vb3(kLeafVerts * kNoUvStride, 0);
    const std::vector<unsigned char> ib0(kIndices * 2, 0);

    if (!cat.begin(false) || !cat.beginShaders(4) ||
        !cat.addShader(0, "default/zone") ||
        !cat.addShader(1, "flora\\leaf_wave/0") ||
        !cat.addShader(2, "flora\\leaf_wave") ||
        !cat.addShader(3, "flora\\Leaf_Wave/0") ||
        !cat.beginVertexBuffers(false, 4) || !cat.beginVertexBuffers(true, 0) ||
        !cat.addVertexBuffer(false, 0, MakeLayout(kVerts, kStride), vb0.data(),
                             static_cast<uint32_t>(vb0.size()), false, 0) ||
        !cat.addVertexBuffer(false, 1, MakeLeafLayout(kLeafVerts, kLeafStride, false), vb1.data(),
                             static_cast<uint32_t>(vb1.size()), false, 0) ||
        !cat.addVertexBuffer(false, 2, MakeLeafLayout(kLeafVerts, kCompatStride, true), vb2.data(),
                             static_cast<uint32_t>(vb2.size()), false, 0) ||
        !cat.addVertexBuffer(false, 3, MakeColorOnlyLayout(kLeafVerts), vb3.data(),
                             static_cast<uint32_t>(vb3.size()), false, 0) ||
        !cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, 0) ||
        !cat.addIndexBuffer(false, 0, kIndices, ib0.data(),
                            static_cast<uint32_t>(ib0.size()), false, 0) ||
        !cat.beginGlobalSWIs(0))
        return false;

    const level_catalog::SlideWindow w6[1] = {{0, 2, 8}};

    level_catalog::VisualEntry v{};
    const auto add = [&](uint32_t index, uint32_t type, uint32_t shader, const GeometryRef& ref,
                         const level_catalog::SlideWindow* wins = nullptr, uint32_t winCount = 0) {
        v.levelIndex = index;
        v.type = type;
        v.shaderId = shader;
        v.normal.ref = ref;
        return cat.addVisual(v, wins, winCount, nullptr, 0);
    };

    if (!add(0, 0, 0, MakeRef(0, 0, 0, kVerts, 0, kIndices, 0)))
        return false;
    if (!add(1, 0, 1, MakeRef(1, 0, 0, 8, 0, kIndices, 0)))
        return false;
    if (!add(2, 0, 1, MakeRef(2, 0, 0, 8, 0, kIndices, 0)))
        return false;
    if (!add(3, 0, 0, MakeRef(1, 0, 0, 8, 0, kIndices, 0)))
        return false;
    if (!add(4, 0, 2, MakeRef(1, 0, 0, 8, 0, kIndices, 0)))
        return false;
    if (!add(5, 0, 3, MakeRef(1, 0, 0, 8, 0, kIndices, 0)))
        return false;
    if (!add(6, level_live::kProgressiveType, 1, MakeRef(1, 0, 0, 8, 0, 6, 1), w6, 1))
        return false;
    if (!add(7, 0, 1, MakeRef(1, 0, 0, 8, 0, kIndices, 0)))
        return false;
    if (!add(8, 0, 1, MakeRef(3, 0, 0, 8, 0, kIndices, 0)))
        return false;

    return cat.finalize();
}

// A candidate that cleanly selects the given type 0 visual of the cordon catalog.
Candidate MakeCordonCandidate(uint32_t object, uint32_t shaderId, const GeometryRef& ref,
                              uint32_t stride, uint32_t vertexCount)
{
    Candidate in{};
    in.hasBinding = true;
    in.levelStatic = true;
    in.object = object;
    in.generation = 1;
    in.type = 0;
    in.boundType = 0;
    in.shaderId = shaderId;
    in.boundShader = shaderId;
    in.boundNormal = ref;
    in.set = level_geometry::GeomSet::normal;
    in.lodId = -1;
    in.pass = 0;
    in.triangleList = true;
    in.stride = stride;
    in.baseVertex = ref.vBase;
    in.vertexCount = vertexCount;
    in.firstIndex = ref.iBase;
    in.indexCount = kIndices;
    return in;
}

Outcome RunSurfaceClassify(const Catalog& cat, const Candidate& in, Identity& identity, Draw& draw,
                           std::string& error)
{
    identity = Identity{};
    draw = Draw{};
    error.clear();
    return level_live::classify(cat, in, identity, draw, error, true);
}

TEST(LevelLive, SurfaceCordonExcludesOnlyKnownTreeLayout)
{
    Catalog cat;
    CHECK(MakeCordonCatalog(cat));

    Identity identity;
    Draw draw;
    std::string error;

    // Visuals 1 and 7: the exact conflict, independent of the visual id.
    for (uint32_t object : {1u, 7u}) {
        const Candidate in = MakeCordonCandidate(object, 1, MakeRef(1, 0, 0, 8, 0, kIndices, 0),
                                                 kLeafStride, 8);
        CHECK(RunSurfaceClassify(cat, in, identity, draw, error) == Outcome::Excluded);
        CHECK(error.empty());
    }

    // The same layout with the instance colors present stays selected.
    {
        const Candidate in = MakeCordonCandidate(2, 1, MakeRef(2, 0, 0, 8, 0, kIndices, 0),
                                                 kCompatStride, 8);
        CHECK(RunSurfaceClassify(cat, in, identity, draw, error) == Outcome::Selected);
        CHECK(error.empty());
        CHECK_EQ(draw.material, 1u);
        CHECK_EQ(draw.vb, 2u);
        CHECK_EQ(draw.stride, kCompatStride);
        CHECK_EQ(draw.vertexCount, 8u);
        CHECK_EQ(draw.indexCount, kIndices);
    }

    // The prefix must match exactly: no trailing slash and wrong case both fall
    // through to the unchanged selection.
    {
        const Candidate in = MakeCordonCandidate(4, 2, MakeRef(1, 0, 0, 8, 0, kIndices, 0),
                                                 kLeafStride, 8);
        CHECK(RunSurfaceClassify(cat, in, identity, draw, error) == Outcome::Selected);
        CHECK(error.empty());
    }
    {
        const Candidate in = MakeCordonCandidate(5, 3, MakeRef(1, 0, 0, 8, 0, kIndices, 0),
                                                 kLeafStride, 8);
        CHECK(RunSurfaceClassify(cat, in, identity, draw, error) == Outcome::Selected);
        CHECK(error.empty());
    }

    // Another shader on the same colorless layout stays selected.
    {
        const Candidate in = MakeCordonCandidate(3, 0, MakeRef(1, 0, 0, 8, 0, kIndices, 0),
                                                 kLeafStride, 8);
        CHECK(RunSurfaceClassify(cat, in, identity, draw, error) == Outcome::Selected);
        CHECK(error.empty());
    }

    // The layout markers decide: without the Short2 UV element it is not the
    // known conflict and the leaf_wave visual stays selected.
    {
        const Candidate in = MakeCordonCandidate(8, 1, MakeRef(3, 0, 0, 8, 0, kIndices, 0),
                                                 kNoUvStride, 8);
        CHECK(RunSurfaceClassify(cat, in, identity, draw, error) == Outcome::Selected);
        CHECK(error.empty());
    }
}

TEST(LevelLive, SurfaceCordonRunsAfterValidation)
{
    Catalog cat;
    CHECK(MakeCordonCatalog(cat));

    Identity identity;
    Draw draw;
    std::string error;

    // The exclusion happens after the usual checks, so a cordoned visual with
    // malformed data keeps its honest error instead of a silent exclusion.
    {
        Candidate in = MakeCordonCandidate(1, 1, MakeRef(1, 0, 0, 8, 0, kIndices, 0),
                                           kLeafStride, 8);
        in.indexCount = 4; // not a multiple of three
        CHECK(RunSurfaceClassify(cat, in, identity, draw, error) == Outcome::Error);
        CHECK_EQ(error, "invalid_triangle_index_count");
    }
    {
        Candidate in = MakeCordonCandidate(1, 1, MakeRef(1, 0, 0, 8, 0, kIndices, 0),
                                           kLeafStride, 8);
        in.stride = 40;
        CHECK(RunSurfaceClassify(cat, in, identity, draw, error) == Outcome::Error);
        CHECK_EQ(error, "vb_stride_mismatch");
    }
    {
        Catalog broken;
        CHECK(MakeCordonCatalog(broken));
        broken.normalIBs[0].indexCount = 9;
        const Candidate in = MakeCordonCandidate(1, 1, MakeRef(1, 0, 0, 8, 0, kIndices, 0),
                                                 kLeafStride, 8);
        CHECK(RunSurfaceClassify(broken, in, identity, draw, error) == Outcome::Error);
        CHECK_EQ(error, "ib_index_bounds_exceeded");
    }
}

TEST(LevelLive, SurfaceCordonKeepsProgressiveAndN3)
{
    Catalog cat;
    CHECK(MakeCordonCatalog(cat));

    // A progressive leaf_wave visual stays selectable in surface mode.
    level_live::ProgressiveQuery in{};
    in.ssa = 100.f; // lod 1: window 0
    in.glodStart = 100.f;
    in.glodEnd = 0.f;
    in.lodK = 1.f;
    in.hasBinding = true;
    in.object = 6;
    in.generation = 5;
    in.type = level_live::kProgressiveType;
    in.boundType = level_live::kProgressiveType;
    in.shaderId = 1;
    in.boundShader = 1;
    in.boundNormal = MakeRef(1, 0, 0, 8, 0, 6, 1);
    in.hasMesh = true;
    in.stride = kLeafStride;
    in.baseVertex = 0;
    in.indexBase = 0;

    level_live::ProgressiveDraw chosen{};
    std::string error;
    CHECK(level_live::selectProgressive(cat, in, chosen, error, true));
    CHECK(error.empty());
    CHECK_EQ(chosen.visual, 6u);
    CHECK_EQ(chosen.material, 1u);
    CHECK_EQ(chosen.vb, 1u);
    CHECK_EQ(chosen.startIndex, 0u);
    CHECK_EQ(chosen.indexCount, 6u);
    CHECK_EQ(chosen.numVerts, 8u);

    // N3 mode (no surface flag) is unchanged: leaf_wave stays excluded by the
    // default/ gate, the control visual stays selected.
    Identity identity;
    Draw draw;
    {
        const Candidate excluded = MakeCordonCandidate(1, 1, MakeRef(1, 0, 0, 8, 0, kIndices, 0),
                                                       kLeafStride, 8);
        CHECK(level_live::classify(cat, excluded, identity, draw, error, false) == Outcome::Excluded);
        CHECK(error.empty());
    }
    {
        const Candidate control = MakeCordonCandidate(0, 0, MakeRef(0, 0, 0, kVerts, 0, kIndices, 0),
                                                      kStride, kVerts);
        CHECK(level_live::classify(cat, control, identity, draw, error, false) == Outcome::Selected);
        CHECK(error.empty());
    }
}

// --- M2 surface cordon: independent observer ---------------------------------

// The observer reads the level_catalog singleton; build it fresh and clear it
// around every case.
struct SingletonCatalogGuard
{
    Catalog& cat = level_catalog::instance();
    SingletonCatalogGuard() { cat.clear(); }
    ~SingletonCatalogGuard() { cat.clear(); }
};

unsigned char g_visualToken0, g_visualToken1, g_visualToken2, g_visualToken3, g_visualToken7;
unsigned char g_vbToken;
unsigned char g_ibToken;

class CordonEvidence : public r4live::Evidence
{
public:
    bool normalVbMatches(uint32_t id, const void* ptr) const override
    {
        return (id == 0 || id == 1 || id == 2 || id == 3) && ptr == &g_vbToken;
    }
    bool normalIbMatches(uint32_t id, const void* ptr) const override
    {
        return id == 0 && ptr == &g_ibToken;
    }
};

void ExpectReason(const r4live::Report& r, const char* expected)
{
    CHECK(r.reason != nullptr);
    if (r.reason)
        CHECK(std::strcmp(r.reason, expected) == 0);
}

// One leaf that issues one indexed call, like the hooked R4 leaf flow.
void DriveLeaf(r4live::Observer& obs, const void* visual, const void* vb, const void* ib,
               unsigned stride, unsigned baseV, unsigned startI, unsigned indexCount)
{
    obs.leaf(visual, 0, true);
    obs.indexed(vb, ib, stride, 4, baseV, startI, indexCount, false);
    obs.submitted();
    obs.endLeaf();
}

TEST(LevelLive, ObserverSurfaceTreeCordonExpectsNoIndexedCall)
{
    SingletonCatalogGuard guard;
    CHECK(MakeCordonCatalog(guard.cat));

    r4live::Observer obs;
    CordonEvidence evidence;
    obs.setEvidence(&evidence);
    obs.setEnabled(true);
    obs.setSurface(true);
    obs.addVisual(&g_visualToken0, 0);
    obs.addVisual(&g_visualToken1, 1);
    obs.addVisual(&g_visualToken3, 3);
    obs.addVisual(&g_visualToken7, 7);

    // Mixed graph: a healthy default/ leaf and a default/ leaf on the same
    // colorless layout draw normally; the cordoned leaf ends without any
    // indexed call and without failing the graph.
    obs.beginFrame(3, false);
    obs.graph(false);
    DriveLeaf(obs, &g_visualToken0, &g_vbToken, &g_ibToken, kStride, 0, 0, kIndices);
    DriveLeaf(obs, &g_visualToken3, &g_vbToken, &g_ibToken, kLeafStride, 0, 0, kIndices);
    obs.leaf(&g_visualToken1, 0, true);
    obs.submitted();
    obs.endLeaf();
    const r4live::Report mixed = obs.endGraph();
    CHECK(mixed.valid);
    CHECK(!mixed.error);
    CHECK(mixed.reason == nullptr);
    CHECK_EQ(mixed.selected, 2u);
    CHECK_EQ(mixed.missed.valid, false);
    CHECK(mixed.digest != 14695981039346656037ULL);

    // The second cordoned visual in its own graph: the same clean outcome.
    obs.beginFrame(4, false);
    obs.graph(false);
    obs.leaf(&g_visualToken7, 0, true);
    obs.submitted();
    obs.endLeaf();
    const r4live::Report alone = obs.endGraph();
    CHECK(alone.valid);
    CHECK(!alone.error);
    CHECK_EQ(alone.selected, 0u);
    CHECK_EQ(alone.missed.valid, false);
}

TEST(LevelLive, ObserverSurfaceTreeCordonRejectsIndexedCall)
{
    SingletonCatalogGuard guard;
    CHECK(MakeCordonCatalog(guard.cat));

    r4live::Observer obs;
    CordonEvidence evidence;
    obs.setEvidence(&evidence);
    obs.setEnabled(true);
    obs.setSurface(true);
    obs.addVisual(&g_visualToken1, 1);

    obs.beginFrame(5, false);
    obs.graph(false);
    obs.leaf(&g_visualToken1, 0, true);
    obs.indexed(&g_vbToken, &g_ibToken, kLeafStride, 4, 0, 0, kIndices, false);
    obs.submitted();
    obs.endLeaf();
    const r4live::Report r = obs.endGraph();
    CHECK(r.valid);
    CHECK(r.error);
    ExpectReason(r, "unexpected_indexed_tree_layout");
    CHECK_EQ(r.selected, 0u);
    CHECK_EQ(r.digest, 14695981039346656037ULL);
    CHECK_EQ(r.missed.valid, false);
}

TEST(LevelLive, ObserverSurfaceValidLeafStillFailsWithoutIndexed)
{
    SingletonCatalogGuard guard;
    CHECK(MakeCordonCatalog(guard.cat));

    r4live::Observer obs;
    CordonEvidence evidence;
    obs.setEvidence(&evidence);
    obs.setEnabled(true);
    obs.setSurface(true);
    obs.addVisual(&g_visualToken0, 0);

    // A selected leaf that ends without a call still fails, with the
    // LEVELMISSED context intact.
    obs.beginFrame(6, false);
    obs.graph(false);
    obs.leaf(&g_visualToken0, 0, true);
    obs.submitted();
    obs.endLeaf();
    const r4live::Report r = obs.endGraph();
    CHECK(r.valid);
    CHECK(r.error);
    ExpectReason(r, "leaf_without_indexed");
    CHECK_EQ(r.missed.valid, true);
    CHECK_EQ(r.missed.visual, 0u);
    CHECK_EQ(r.missed.type, 0u);
    CHECK_EQ(r.missed.shader, 0u);
    CHECK_EQ(r.missed.vb, 0u);
    CHECK_EQ(r.missed.ib, 0u);
    CHECK_EQ(r.missed.base, 0u);
    CHECK_EQ(r.missed.first, 0u);
    CHECK_EQ(r.missed.count, kIndices);
}

TEST(LevelLive, ObserverSurfaceCompatibleTreeLeafKeepsMissingCallFailure)
{
    SingletonCatalogGuard guard;
    CHECK(MakeCordonCatalog(guard.cat));

    r4live::Observer obs;
    CordonEvidence evidence;
    obs.setEvidence(&evidence);
    obs.setEnabled(true);
    obs.setSurface(true);
    obs.addVisual(&g_visualToken2, 2);

    // A leaf_wave visual with a compatible layout is a normal selected leaf:
    // ending without a call still fails it.
    obs.beginFrame(7, false);
    obs.graph(false);
    obs.leaf(&g_visualToken2, 0, true);
    obs.submitted();
    obs.endLeaf();
    const r4live::Report missing = obs.endGraph();
    CHECK(missing.valid);
    CHECK(missing.error);
    ExpectReason(missing, "leaf_without_indexed");
    CHECK_EQ(missing.missed.valid, true);
    CHECK_EQ(missing.missed.visual, 2u);
    CHECK_EQ(missing.missed.shader, 1u);
    CHECK_EQ(missing.missed.vb, 2u);

    // With the call it verifies and joins the selected digest.
    obs.beginFrame(8, false);
    obs.graph(false);
    DriveLeaf(obs, &g_visualToken2, &g_vbToken, &g_ibToken, kCompatStride, 0, 0, kIndices);
    const r4live::Report drawn = obs.endGraph();
    CHECK(drawn.valid);
    CHECK(!drawn.error);
    CHECK_EQ(drawn.selected, 1u);
    CHECK_EQ(drawn.missed.valid, false);
    CHECK(drawn.digest != 14695981039346656037ULL);
}

TEST(LevelLive, ObserverN3ModeKeepsLeafWaveExcluded)
{
    SingletonCatalogGuard guard;
    CHECK(MakeCordonCatalog(guard.cat));

    r4live::Observer obs;
    CordonEvidence evidence;
    obs.setEvidence(&evidence);
    obs.setEnabled(true);
    obs.addVisual(&g_visualToken1, 1);

    // Without surface mode the cordon does not apply: the leaf_wave leaf is
    // excluded by the default/ gate exactly as before, silently with or
    // without an indexed call.
    obs.beginFrame(9, false);
    obs.graph(false);
    obs.leaf(&g_visualToken1, 0, true);
    obs.submitted();
    obs.endLeaf();
    const r4live::Report quiet = obs.endGraph();
    CHECK(quiet.valid);
    CHECK(!quiet.error);
    CHECK_EQ(quiet.selected, 0u);
    CHECK_EQ(quiet.missed.valid, false);

    obs.beginFrame(10, false);
    obs.graph(false);
    obs.leaf(&g_visualToken1, 0, true);
    obs.indexed(&g_vbToken, &g_ibToken, kLeafStride, 4, 0, 0, kIndices, false);
    obs.submitted();
    obs.endLeaf();
    const r4live::Report ignored = obs.endGraph();
    CHECK(ignored.valid);
    CHECK(!ignored.error);
    CHECK_EQ(ignored.selected, 0u);
    CHECK_EQ(ignored.missed.valid, false);
}

} // namespace
