// CPU-only tests for ogsr_engine/Include/vk_static_draws.h (Vulkan N3.1).
//
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 13 December 2026.
// AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
//
// All fixtures are synthetic levels built in memory. No private game input, graphics
// device, GPU, WARP, benchmark, window focus, or installed asset is used.

#include "mini_test.h"

#include "../ogsr_engine/Include/vk_static_draws.h"

#include <cstdint>
#include <string>
#include <vector>

namespace {

using level_reader::Level;
using level_reader::Visual;
using vk_static::Selection;

level_reader::Element elem(uint16_t offset, uint8_t type, uint8_t usage) {
    level_reader::Element e{};
    e.stream = 0;
    e.offset = offset;
    e.type = type;
    e.method = 0;
    e.usage = usage;
    e.usageIndex = 0;
    return e;
}

level_reader::VertexBuffer makeVb(bool positionAtZero) {
    level_reader::VertexBuffer vb;
    vb.stride = 20;
    vb.vertexCount = 16;
    if (positionAtZero) {
        vb.elements = {elem(0, 2, 0), elem(12, 1, 5)}; // FLOAT3 POSITION, FLOAT2 TEXCOORD
    } else {
        vb.elements = {elem(0, 1, 5), elem(8, 2, 0)}; // valid layout, position at byte 8
    }
    vb.bytes.assign(static_cast<size_t>(vb.vertexCount) * vb.stride, 0x5Au);
    return vb;
}

level_reader::Shader shader(const std::string& raw, const std::string& engine) {
    level_reader::Shader s;
    s.raw = raw;
    s.engine = engine;
    const size_t slash = raw.find('/');
    s.textures = slash == std::string::npos ? std::string() : raw.substr(slash + 1);
    return s;
}

level_reader::GeometryRef geom(uint32_t vb, uint32_t ib, uint32_t vBase, uint32_t vCount,
                               uint32_t iBase, uint32_t iCount) {
    level_reader::GeometryRef r{};
    r.valid = true;
    r.vbId = vb;
    r.ibId = ib;
    r.vBase = vBase;
    r.vCount = vCount;
    r.iBase = iBase;
    r.iCount = iCount;
    return r;
}

Visual visual(uint32_t id, uint32_t type, uint32_t shaderId) {
    Visual v{};
    v.id = id;
    v.type = type;
    v.shaderId = shaderId;
    return v;
}

// Nineteen source visuals:
//   0 default base, 1 Cordon terrain, 2 def_vertex base  -> selected
//   3 hierarchy, 4 LOD                                  -> structural
//   5..18                                               -> unsupported
struct Fixture {
    Level L;

    Fixture() {
        L.shaders = {
            shader("", ""),
            shader("default/tex_a", "default"),
            shader("levels\\l01_escape_grass/tex_ground", "levels\\l01_escape_grass"),
            shader("def_shaders\\def_vertex/tex_b,tex_c", "def_shaders\\def_vertex"),
            shader("def_shaders\\def_aref_noblend/tex_cut", "def_shaders\\def_aref_noblend"),
            shader("flora\\leaf_wave/tex_leaf", "flora\\leaf_wave"),
            shader("flora\\trunk_wave/tex_trunk", "flora\\trunk_wave"),
            shader("def_shaders\\def_objects_lod/tex_lod", "def_shaders\\def_objects_lod"),
            shader("levels\\l02_other_terrain/tex_ground", "levels\\l02_other_terrain"),
            shader("materials\\wall/tex_wall", "materials\\wall"),
        };
        L.normalVbs = {makeVb(true), makeVb(false)};
        level_reader::IndexBuffer ib;
        ib.indexCount = 18;
        const uint16_t indices[18] = {0, 1, 2, 2, 1, 3, 3, 4, 5, 0, 4, 5, 0, 1, 2, 0, 1, 2};
        ib.indices.assign(indices, indices + 18);
        L.normalIbs = {ib};

        Visual v0 = visual(0, level_reader::kTypeNormal, 1);
        v0.normal.ref = geom(0, 0, 2, 6, 3, 6);
        L.visuals.push_back(v0);

        Visual v1 = visual(1, level_reader::kTypeNormal, 2);
        v1.normal.ref = geom(0, 0, 0, 8, 0, 12);
        L.visuals.push_back(v1);

        Visual v2 = visual(2, level_reader::kTypeNormal, 3);
        v2.normal.ref = geom(0, 0, 4, 4, 12, 6);
        L.visuals.push_back(v2);

        Visual v3 = visual(3, level_reader::kTypeHierarchy, 0);
        v3.children = {0, 1};
        L.visuals.push_back(v3);

        Visual v4 = visual(4, level_reader::kTypeLod, 0);
        v4.children = {0};
        L.visuals.push_back(v4);

        Visual v5 = visual(5, level_reader::kTypeProgressive, 1);
        v5.normal.ref = geom(0, 0, 0, 8, 0, 12);
        v5.normal.windows = {{0, 2, 4}};
        v5.normal.swiSource = level_reader::SwiSource::Inline;
        L.visuals.push_back(v5);

        for (uint32_t id = 6; id <= 11; ++id) {
            Visual v = visual(id, level_reader::kTypeNormal, id - 2);
            v.normal.ref = geom(0, 0, 0, 8, 0, 12);
            L.visuals.push_back(v);
        }
        // id 6..11 use shaders 4..9: cutout, leaf, trunk, LOD-object, other-level
        // terrain and a diagnostic wall material respectively.

        Visual v12 = visual(12, 7, 1); // MT_TREE_ST
        v12.normal.ref = geom(0, 0, 0, 8, 0, 12);
        L.visuals.push_back(v12);

        Visual v13 = visual(13, 11, 1); // MT_TREE_PM
        v13.normal.ref = geom(0, 0, 0, 8, 0, 12);
        L.visuals.push_back(v13);

        Visual v14 = visual(14, level_reader::kTypeNormal, 1); // no normal geometry
        L.visuals.push_back(v14);

        Visual v15 = visual(15, level_reader::kTypeNormal, 2); // valid VB without POSITION0
        v15.normal.ref = geom(1, 0, 0, 8, 0, 12);
        L.visuals.push_back(v15);

        Visual v16 = visual(16, level_reader::kTypeNormal, 1); // type 0 with slide windows
        v16.normal.ref = geom(0, 0, 0, 8, 0, 12);
        v16.normal.windows = {{0, 2, 4}};
        v16.normal.swiSource = level_reader::SwiSource::Inline;
        L.visuals.push_back(v16);

        Visual v17 = visual(17, 3, 1); // skeleton-anim: unsupported type
        L.visuals.push_back(v17);

        Visual v18 = visual(18, level_reader::kTypeNormal, 1); // alternate path only
        v18.alternate.ref = geom(0, 0, 0, 8, 0, 12);
        L.visuals.push_back(v18);
    }
};

bool sameRef(const level_reader::GeometryRef& a, const level_reader::GeometryRef& b) {
    return a.valid == b.valid && a.vbId == b.vbId && a.ibId == b.ibId && a.vBase == b.vBase &&
           a.vCount == b.vCount && a.iBase == b.iBase && a.iCount == b.iCount;
}

bool sameSet(const level_reader::GeometrySet& a, const level_reader::GeometrySet& b) {
    if (!sameRef(a.ref, b.ref) || a.swiSource != b.swiSource || a.swiId != b.swiId ||
        a.windows.size() != b.windows.size()) {
        return false;
    }
    for (size_t i = 0; i < a.windows.size(); ++i) {
        if (a.windows[i].offset != b.windows[i].offset || a.windows[i].numTris != b.windows[i].numTris ||
            a.windows[i].numVerts != b.windows[i].numVerts) {
            return false;
        }
    }
    return true;
}

bool sameLevel(const Level& a, const Level& b) {
    if (a.visuals.size() != b.visuals.size() || a.shaders.size() != b.shaders.size() ||
        a.normalVbs.size() != b.normalVbs.size() || a.normalIbs.size() != b.normalIbs.size()) {
        return false;
    }
    for (size_t i = 0; i < a.shaders.size(); ++i) {
        if (a.shaders[i].raw != b.shaders[i].raw || a.shaders[i].engine != b.shaders[i].engine ||
            a.shaders[i].textures != b.shaders[i].textures) {
            return false;
        }
    }
    for (size_t i = 0; i < a.normalVbs.size(); ++i) {
        const level_reader::VertexBuffer& x = a.normalVbs[i];
        const level_reader::VertexBuffer& y = b.normalVbs[i];
        if (x.stride != y.stride || x.vertexCount != y.vertexCount || x.bytes != y.bytes ||
            x.elements.size() != y.elements.size()) {
            return false;
        }
        for (size_t k = 0; k < x.elements.size(); ++k) {
            const level_reader::Element& p = x.elements[k];
            const level_reader::Element& q = y.elements[k];
            if (p.stream != q.stream || p.offset != q.offset || p.type != q.type || p.method != q.method ||
                p.usage != q.usage || p.usageIndex != q.usageIndex) {
                return false;
            }
        }
    }
    for (size_t i = 0; i < a.normalIbs.size(); ++i) {
        if (a.normalIbs[i].indexCount != b.normalIbs[i].indexCount ||
            a.normalIbs[i].indices != b.normalIbs[i].indices) {
            return false;
        }
    }
    for (size_t i = 0; i < a.visuals.size(); ++i) {
        const Visual& x = a.visuals[i];
        const Visual& y = b.visuals[i];
        if (x.id != y.id || x.type != y.type || x.shaderId != y.shaderId || x.children != y.children ||
            !sameSet(x.normal, y.normal) || !sameSet(x.alternate, y.alternate)) {
            return false;
        }
    }
    return true;
}

template <class Tweak>
void expectReject(Tweak tweak, const char* needle = nullptr) {
    Fixture f;
    tweak(f.L);
    Selection out;
    out.draws.push_back(level_view::Draw{});
    out.terrain = out.buildings = out.structural = out.unsupported = 99;
    std::string error = "stale";
    CHECK(!vk_static::select(f.L, out, error));
    CHECK(out.draws.empty());
    CHECK_EQ(out.terrain, 0u);
    CHECK_EQ(out.buildings, 0u);
    CHECK_EQ(out.structural, 0u);
    CHECK_EQ(out.unsupported, 0u);
    CHECK(!error.empty());
    if (needle) CHECK(error.find(needle) != std::string::npos);
}

TEST(VkStaticDraws, SelectsOpaqueStaticInSourceOrderAndAccountsEveryVisual) {
    Fixture f;
    const Level before = f.L;
    Selection out;
    std::string error = "stale";
    CHECK(vk_static::select(f.L, out, error));
    CHECK(error.empty());

    CHECK_EQ(out.draws.size(), 3u);
    CHECK_EQ(out.terrain, 1u);
    CHECK_EQ(out.buildings, 2u);
    CHECK_EQ(out.structural, 2u);
    CHECK_EQ(out.unsupported, 14u);
    CHECK_EQ(out.terrain + out.buildings + out.structural + out.unsupported,
             static_cast<uint32_t>(f.L.visuals.size()));

    CHECK_EQ(out.draws[0].ordinal, 0u);
    CHECK_EQ(out.draws[0].visual, 0u);
    CHECK_EQ(out.draws[0].material, 1u);
    CHECK_EQ(out.draws[0].vb, 0u);
    CHECK_EQ(out.draws[0].ib, 0u);
    CHECK_EQ(out.draws[0].stride, 20u);
    CHECK_EQ(out.draws[0].baseVertex, 2u);
    CHECK_EQ(out.draws[0].vertexCount, 6u);
    CHECK_EQ(out.draws[0].firstIndex, 3u);
    CHECK_EQ(out.draws[0].indexCount, 6u);

    CHECK_EQ(out.draws[1].ordinal, 1u);
    CHECK_EQ(out.draws[1].visual, 1u);
    CHECK_EQ(out.draws[1].material, 2u);
    CHECK_EQ(out.draws[1].baseVertex, 0u);
    CHECK_EQ(out.draws[1].vertexCount, 8u);
    CHECK_EQ(out.draws[1].firstIndex, 0u);
    CHECK_EQ(out.draws[1].indexCount, 12u);

    CHECK_EQ(out.draws[2].ordinal, 2u);
    CHECK_EQ(out.draws[2].visual, 2u);
    CHECK_EQ(out.draws[2].material, 3u);
    CHECK_EQ(out.draws[2].baseVertex, 4u);
    CHECK_EQ(out.draws[2].vertexCount, 4u);
    CHECK_EQ(out.draws[2].firstIndex, 12u);
    CHECK_EQ(out.draws[2].indexCount, 6u);

    CHECK(sameLevel(before, f.L)); // selection does not mutate the decoded level
}

TEST(VkStaticDraws, SkippedVisualsKeepSourceOrderAndOrdinalsDense) {
    Fixture f;
    f.L.visuals[1].shaderId = 4; // Cordon terrain visual becomes cutout: unsupported
    Selection out;
    std::string error;
    CHECK(vk_static::select(f.L, out, error));
    CHECK(error.empty());
    CHECK_EQ(out.draws.size(), 2u);
    CHECK_EQ(out.draws[0].visual, 0u);
    CHECK_EQ(out.draws[0].ordinal, 0u);
    CHECK_EQ(out.draws[1].visual, 2u);
    CHECK_EQ(out.draws[1].ordinal, 1u);
    CHECK_EQ(out.terrain, 0u);
    CHECK_EQ(out.buildings, 2u);
    CHECK_EQ(out.unsupported, 15u);
}

TEST(VkStaticDraws, ValidButIncompatibleLayoutsAreUnsupportedNotFatal) {
    Fixture f;
    f.L.visuals[1].normal.ref.vbId = 1; // Cordon terrain on a valid non-POSITION0 layout
    Selection out;
    std::string error;
    CHECK(vk_static::select(f.L, out, error));
    CHECK(error.empty());
    CHECK_EQ(out.draws.size(), 2u);
    CHECK_EQ(out.terrain, 0u);
    CHECK_EQ(out.buildings, 2u);
    CHECK_EQ(out.unsupported, 15u);
    CHECK_EQ(out.terrain + out.buildings + out.structural + out.unsupported,
             static_cast<uint32_t>(f.L.visuals.size()));
}

TEST(VkStaticDraws, EmptyLevelFailsClosed) {
    Level empty;
    Selection out;
    out.unsupported = 3;
    std::string error;
    CHECK(!vk_static::select(empty, out, error));
    CHECK(out.draws.empty());
    CHECK_EQ(out.unsupported, 0u);
    CHECK(!error.empty());
}

TEST(VkStaticDraws, RejectsVisualIdentityAndMaterialIds) {
    expectReject([](Level& L) { L.visuals[1].id = 99; }, "source position");
    expectReject([](Level& L) { L.visuals[1].type = level_reader::kTypeMax + 1u; }, "invalid visual type");
    expectReject([](Level& L) { L.visuals[1].shaderId = 999; }, "shader id");
}

TEST(VkStaticDraws, RejectsBufferIdsAndRanges) {
    expectReject([](Level& L) { L.visuals[0].normal.ref.vbId = 9; }, "vertex buffer id");
    expectReject([](Level& L) { L.visuals[0].normal.ref.ibId = 9; }, "index buffer id");
    expectReject([](Level& L) { L.visuals[0].normal.ref.vBase = 12; }, "vertex range");
    expectReject([](Level& L) { L.visuals[0].normal.ref.vBase = 0xFFFFFFFFu; }, "vertex range");
    expectReject([](Level& L) { L.visuals[0].normal.ref.iBase = 17; }, "index range");
    expectReject([](Level& L) { L.visuals[0].normal.ref.iBase = 0xFFFFFFFEu; }, "index range");
    expectReject([](Level& L) { L.visuals[0].normal.ref.vCount = 0; }, "zero vertex count");
    expectReject([](Level& L) { L.visuals[0].normal.ref.iCount = 0; }, "triangle list");
    expectReject([](Level& L) { L.visuals[0].normal.ref.iCount = 5; }, "triangle list");
}

TEST(VkStaticDraws, RejectsLocalIndexOutsideVisualRange) {
    // Visual 0 draws indices [3, 9), and its local indices must be < vCount == 6.
    expectReject([](Level& L) { L.normalIbs[0].indices[4] = 6; }, "local index");
}

TEST(VkStaticDraws, RejectsInconsistentBuffersAndLayouts) {
    expectReject([](Level& L) { L.normalVbs[0].bytes.pop_back(); }, "vertex buffer size");
    expectReject([](Level& L) { L.normalIbs[0].indexCount = 19; }, "index buffer size");
    expectReject([](Level& L) { L.normalVbs[0].elements.resize(level_geometry::maxElements + 1u); },
                 "element count");
    expectReject([](Level& L) { L.normalVbs[0].elements[1].offset = 13; }, "non-contiguous");
    expectReject([](Level& L) { L.normalVbs[0].elements[0].type = 17; }, "unknown vertex element");
    expectReject([](Level& L) { L.normalVbs[0].elements[0].usage = 14; }, "unknown vertex element");
    expectReject([](Level& L) { L.normalVbs[0].elements[0].stream = 1; }, "stream or method");
    expectReject([](Level& L) { L.normalVbs[0].stride = 24; }, "stride");
}

TEST(VkStaticDraws, LateFailureClearsWholeOutput) {
    Fixture f;
    f.L.visuals[2].normal.ref.ibId = 7; // corrupt the last selected visual
    Selection out;
    out.draws.reserve(3);
    std::string error;
    CHECK(!vk_static::select(f.L, out, error));
    CHECK(out.draws.empty());
    CHECK_EQ(out.terrain, 0u);
    CHECK_EQ(out.buildings, 0u);
    CHECK_EQ(out.structural, 0u);
    CHECK_EQ(out.unsupported, 0u);
    CHECK(error.find("visual 2") != std::string::npos);
}

} // namespace