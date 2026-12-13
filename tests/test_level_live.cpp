#include "mini_test.h"

#include "../ogsr_engine/Include/level_live.h"

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

// CPU-only tests for the N3 live-view rules in level_live.h: candidate classification
// (selection, exclusions, every error string), identity generation, geometry-range and
// stride cross-checks, the sample-frame list parser, view-header validation, VP word
// formatting and the multi-draw FNV-1a64 digest checked against an independent
// implementation. No D3D/device/game state involved.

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
} // namespace
