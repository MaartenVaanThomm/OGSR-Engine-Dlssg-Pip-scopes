// CPU-only synthetic tests for ogsr_engine/Include/vk_tree_instances.h (N4 M3).
//
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
//
// Every fixture is a synthetic level built in memory. No private game input, graphics device,
// GPU, WARP, benchmark, window focus or installed asset is used. The expected tree payload is
// computed independently from the FTreeVisual.cpp:79-123 layout and operation order.

#include "mini_test.h"

#include "../ogsr_engine/Include/vk_tree_instances.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;
using level_reader::Level;
using level_view::TreeInstance;

constexpr size_t kTreeDef2Bytes = 104;
constexpr uint32_t kOgfTreeDef2 = 12;

void put16(Bytes& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v));
    b.push_back(static_cast<uint8_t>(v >> 8));
}
void put32(Bytes& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void putf(Bytes& b, float f) {
    uint32_t w;
    std::memcpy(&w, &f, sizeof(w));
    put32(b, w);
}
void append(Bytes& b, const Bytes& x) { b.insert(b.end(), x.begin(), x.end()); }
Bytes chunk(uint32_t id, const Bytes& payload) {
    Bytes b;
    put32(b, id);
    put32(b, static_cast<uint32_t>(payload.size()));
    append(b, payload);
    return b;
}

struct VisSpec {
    uint32_t type = 0;
    uint32_t shader = 1;
    bool hasG = false;
    uint32_t g[6] = {0, 0, 0, 0, 0, 0};
    int swiId = -1;
    uint32_t treeDefs = 0;
    size_t treeDefBytes = kTreeDef2Bytes;
    float tree[26] = {};
};

void defaultTree(VisSpec& v) {
    for (float& f : v.tree) f = 0.0f;
    v.tree[0] = v.tree[5] = v.tree[10] = v.tree[15] = 1.0f; // identity Fmatrix
    v.tree[19] = 1.0f;                                     // c_scale.hemi
    v.tree[24] = 0.5f;                                     // c_bias.hemi
}

Bytes gcontainer(const uint32_t g[6]) {
    Bytes b;
    for (int i = 0; i < 6; ++i) put32(b, g[i]);
    return b;
}

Bytes treeDefBytes(const VisSpec& v) {
    Bytes b;
    for (float f : v.tree) putf(b, f);
    if (b.size() > v.treeDefBytes)
        b.resize(v.treeDefBytes);
    else
        while (b.size() < v.treeDefBytes) b.push_back(0);
    return b;
}

Bytes visualBytes(const VisSpec& v) {
    Bytes h;
    h.push_back(4); // xrOGF_FormatVersion
    h.push_back(static_cast<uint8_t>(v.type));
    put16(h, static_cast<uint16_t>(v.shader));
    for (const float f : {-1.f, -2.f, -3.f, 1.f, 2.f, 3.f, 0.5f, 0.25f, 0.125f, 4.f}) putf(h, f);
    Bytes z = chunk(level_reader::kOgfHeader, h);
    if (v.hasG) {
        append(z, chunk(level_reader::kOgfGContainer, gcontainer(v.g)));
        if (v.swiId >= 0) {
            Bytes s;
            put32(s, static_cast<uint32_t>(v.swiId));
            append(z, chunk(level_reader::kOgfSwiContainer, s));
        }
    }
    for (uint32_t i = 0; i < v.treeDefs; ++i) append(z, chunk(kOgfTreeDef2, treeDefBytes(v)));
    return z;
}

struct Fixture {
    std::vector<std::string> shaders = {"", "flora\\trunk_wave/tex"};
    std::vector<VisSpec> visuals;
    std::vector<uint32_t> ids; // empty: chunk id = visual index
    bool omitVisuals = false;

    Fixture() {
        VisSpec plain{};
        plain.type = 0;
        plain.hasG = true;
        const uint32_t g[6] = {0, 0, 3, 0, 0, 3};
        for (int i = 0; i < 6; ++i) plain.g[i] = g[i];
        VisSpec st{};
        st.type = 7;
        st.hasG = true;
        for (int i = 0; i < 6; ++i) st.g[i] = g[i];
        defaultTree(st);
        st.treeDefs = 1;
        VisSpec pm = st;
        pm.type = 11;
        pm.swiId = 0;
        VisSpec empty{};
        empty.type = 0;
        visuals = {plain, st, pm, empty};
    }

    Bytes geomFile(bool withSwis) const {
        Bytes vb;
        put32(vb, 1); // one vertex buffer
        // one FLOAT3 POSITION element, then the D3DDECL_END sentinel
        put16(vb, 0); put16(vb, 0); vb.push_back(2); vb.push_back(0); vb.push_back(0); vb.push_back(0);
        put16(vb, 0xFF); put16(vb, 0); vb.push_back(17); vb.push_back(0); vb.push_back(0); vb.push_back(0);
        put32(vb, 3); // three 12-byte vertices
        for (uint32_t i = 0; i < 36; ++i) vb.push_back(static_cast<uint8_t>(i * 7 + 1));
        Bytes ib;
        put32(ib, 1); // one index buffer
        put32(ib, 3);
        put16(ib, 0); put16(ib, 1); put16(ib, 2);
        Bytes f = chunk(level_reader::kFsLVb, vb);
        append(f, chunk(level_reader::kFsLIb, ib));
        if (withSwis) {
            Bytes s;
            put32(s, 1);          // one global slide-window item
            for (int i = 0; i < 4; ++i) put32(s, 0); // reserved
            put32(s, 1);          // one window
            put32(s, 0);          // offset
            put16(s, 1);          // triangles
            put16(s, 3);          // vertices
            append(f, chunk(level_reader::kFsLSwis, s));
        }
        return f;
    }

    Bytes levelFile() const {
        Bytes hdr;
        put16(hdr, 14); // XRCL_PRODUCTION_VERSION
        put16(hdr, 1);
        Bytes sh;
        put32(sh, static_cast<uint32_t>(shaders.size()));
        for (const std::string& s : shaders) {
            sh.insert(sh.end(), s.begin(), s.end());
            sh.push_back(0);
        }
        Bytes vis;
        for (size_t i = 0; i < visuals.size(); ++i) {
            const uint32_t id = ids.empty() ? static_cast<uint32_t>(i) : ids[i];
            append(vis, chunk(id, visualBytes(visuals[i])));
        }
        Bytes sec;
        append(sec, chunk(level_reader::kFsPPortals, Bytes())); // empty portal list
        Bytes root;
        put32(root, 0);
        append(sec, chunk(level_reader::kFsPRoot, root));
        Bytes sectors = chunk(0, sec);
        Bytes f = chunk(level_reader::kFsLHeader, hdr);
        append(f, chunk(level_reader::kFsLShaders, sh));
        if (!omitVisuals) append(f, chunk(level_reader::kFsLVisuals, vis));
        append(f, chunk(level_reader::kFsLPortals, Bytes()));
        append(f, chunk(level_reader::kFsLSectors, sectors));
        return f;
    }

    Bytes geom() const { return geomFile(true); }
    Bytes geomx() const { return geomFile(false); }
};

bool decodeFx(const Fixture& fx, Level& L, std::string& err) {
    const Bytes level = fx.levelFile();
    const Bytes geom = fx.geom();
    const Bytes geomx = fx.geomx();
    return level_reader::decode(level, geom, geomx, L, err);
}

bool allZero(const TreeInstance& t) {
    for (const float f : t.data)
        if (f != 0.0f) return false;
    return true;
}

bool decodeTrees(const Fixture& fx, const Level& L, std::vector<TreeInstance>& out, std::string& err) {
    const Bytes level = fx.levelFile();
    return vk_trees::decode(level, L, out, err);
}

} // namespace

TEST(VkTreeInstances, DecodesDenseStAndPm) {
    Fixture fx;
    Level L;
    std::string err;
    CHECK(decodeFx(fx, L, err));
    CHECK_EQ(L.visuals.size(), size_t(4));
    CHECK_EQ(L.visuals[1].type, level_reader::kTypeTreeSt);
    CHECK_EQ(L.visuals[2].type, level_reader::kTypeTreePm);

    std::vector<TreeInstance> out(9); // must be replaced, not appended
    CHECK(decodeTrees(fx, L, out, err));
    CHECK_EQ(err, std::string());
    CHECK_EQ(out.size(), L.visuals.size());
    CHECK(allZero(out[0]));
    CHECK(allZero(out[3]));
    CHECK(!allZero(out[1]));
    CHECK(!allZero(out[2]));
}

TEST(VkTreeInstances, MapsMatrixColumnsAndScaleBiasOrder) {
    Fixture fx;
    for (int i = 0; i < 26; ++i) fx.visuals[1].tree[i] = static_cast<float>(i) + 0.25f;
    fx.visuals[2].tree[19] = 0.75f;
    fx.visuals[2].tree[24] = 1.25f;
    Level L;
    std::string err;
    CHECK(decodeFx(fx, L, err));
    std::vector<TreeInstance> out;
    CHECK(decodeTrees(fx, L, out, err));

    const float* t = fx.visuals[1].tree;
    const float expected[12] = {t[0], t[4], t[8], t[12], t[1], t[5], t[9], t[13], t[2], t[6], t[10], t[14]};
    for (size_t k = 0; k < 12; ++k) CHECK_EQ(out[1].data[k], expected[k]);
    const float scale = 1.f / (32768.f / 16.f);
    CHECK_EQ(out[1].data[12], scale);
    CHECK_EQ(out[1].data[13], scale);

    // Same statements as FTreeVisual.cpp:100-110: halve, then multiply by 1.5 * 1.3333.
    const float s = 1.5f * 1.3333f;
    float expectedScale = 0.75f;
    expectedScale *= .5f;
    expectedScale *= s;
    float expectedBias = 1.25f;
    expectedBias *= .5f;
    expectedBias *= s;
    CHECK_EQ(out[2].data[14], expectedScale);
    CHECK_EQ(out[2].data[15], expectedBias);
}

TEST(VkTreeInstances, NonTreeVisualsHaveDenseZeroEntries) {
    Fixture fx;
    for (VisSpec& v : fx.visuals) {
        v.type = 0;
        v.swiId = -1;
        v.treeDefs = 0;
    }
    Level L;
    std::string err;
    CHECK(decodeFx(fx, L, err));
    std::vector<TreeInstance> out;
    CHECK(decodeTrees(fx, L, out, err));
    CHECK_EQ(out.size(), size_t(4));
    for (const TreeInstance& t : out) CHECK(allZero(t));
}

TEST(VkTreeInstances, RejectsMissingTreeInfoForBothTreeTypes) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    for (const size_t id : {size_t(1), size_t(2)}) {
        Fixture bad = base;
        bad.visuals[id].treeDefs = 0;
        std::vector<TreeInstance> out(3);
        CHECK(!decodeTrees(bad, L, out, err));
        CHECK(out.empty());
        CHECK(!err.empty());
    }
}

TEST(VkTreeInstances, RejectsDuplicateTreeInfo) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    for (const size_t id : {size_t(1), size_t(2)}) {
        Fixture bad = base;
        bad.visuals[id].treeDefs = 2;
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(bad, L, out, err));
        CHECK(out.empty());
    }
}

TEST(VkTreeInstances, RejectsEveryWrongTreeInfoSize) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    for (const size_t size : {size_t(0), size_t(1), size_t(103), size_t(105), size_t(108), size_t(208)}) {
        Fixture bad = base;
        bad.visuals[1].treeDefBytes = size;
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(bad, L, out, err));
        CHECK(out.empty());
    }
}

TEST(VkTreeInstances, RejectsNonFiniteAnyTreeInfoFloat) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    for (size_t i = 0; i < 26; ++i) {
        for (int kind = 0; kind < 2; ++kind) {
            Fixture bad = base;
            bad.visuals[2].tree[i] = kind == 0 ? std::numeric_limits<float>::quiet_NaN()
                                               : std::numeric_limits<float>::infinity();
            std::vector<TreeInstance> out;
            CHECK(!decodeTrees(bad, L, out, err));
            CHECK(out.empty());
        }
    }
}

TEST(VkTreeInstances, FiniteLargeValuesStillProduceFiniteOutput) {
    Fixture fx;
    for (float& f : fx.visuals[1].tree) f = std::numeric_limits<float>::max();
    Level L;
    std::string err;
    CHECK(decodeFx(fx, L, err));
    std::vector<TreeInstance> out;
    CHECK(decodeTrees(fx, L, out, err));
    for (const float f : out[1].data) CHECK(std::isfinite(f));
}

TEST(VkTreeInstances, RejectsVisualCountMismatch) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    {
        Fixture extra = base;
        extra.visuals.push_back(base.visuals[3]); // five chunk ids 0..4
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(extra, L, out, err));
        CHECK(out.empty());
    }
    {
        Fixture fewer = base;
        fewer.visuals.pop_back(); // three chunks, retained Level has four
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(fewer, L, out, err));
        CHECK(out.empty());
    }
}

TEST(VkTreeInstances, RejectsVisualIdMismatch) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    {
        Fixture dup = base;
        dup.ids = {0, 1, 2, 2}; // duplicate id 2, missing id 3
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(dup, L, out, err));
        CHECK(out.empty());
    }
    {
        Fixture range = base;
        range.ids = {0, 1, 2, 4}; // id 4 outside the dense 0..3 range
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(range, L, out, err));
        CHECK(out.empty());
    }
    {
        Level changed = L;
        changed.visuals[1].id = 9;
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(base, changed, out, err));
        CHECK(out.empty());
    }
}

TEST(VkTreeInstances, RejectsTypeAndShaderMismatchWithRetainedLevel) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    for (const size_t id : {size_t(0), size_t(1), size_t(2)}) {
        Fixture type = base;
        type.visuals[id].type = id == 0 ? 7u : 0u;
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(type, L, out, err));
        CHECK(out.empty());
    }
    {
        Fixture shader = base;
        shader.visuals[1].shader = 0;
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(shader, L, out, err));
        CHECK(out.empty());
    }
}

TEST(VkTreeInstances, RejectsMalformedLevelContainer) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    {
        const Bytes level;
        std::vector<TreeInstance> out;
        CHECK(!vk_trees::decode(level, L, out, err));
        CHECK(out.empty());
    }
    {
        Fixture missing = base;
        missing.omitVisuals = true;
        std::vector<TreeInstance> out;
        CHECK(!decodeTrees(missing, L, out, err));
        CHECK(out.empty());
    }
    {
        Bytes trailing = base.levelFile();
        trailing.push_back(0);
        std::vector<TreeInstance> out;
        CHECK(!vk_trees::decode(trailing, L, out, err));
        CHECK(out.empty());
    }
    {
        Bytes truncated = base.levelFile();
        truncated.resize(truncated.size() - 1);
        std::vector<TreeInstance> out;
        CHECK(!vk_trees::decode(truncated, L, out, err));
        CHECK(out.empty());
    }
}

TEST(VkTreeInstances, IgnoresTreeChunksOnNonTreeVisuals) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    Fixture odd = base;
    // Deliberately irrelevant, malformed-looking chunks on non-tree visuals: the engine only
    // reads OGF_TREEDEF2 for ST/PM, so the opt-in reader must not invent a restriction here.
    odd.visuals[0].treeDefs = 2;
    odd.visuals[0].treeDefBytes = 7;
    for (float& f : odd.visuals[0].tree) f = std::numeric_limits<float>::quiet_NaN();
    odd.visuals[3].treeDefs = 1;
    odd.visuals[3].treeDefBytes = 0;
    std::vector<TreeInstance> out;
    CHECK(decodeTrees(odd, L, out, err));
    CHECK_EQ(out.size(), size_t(4));
    CHECK(allZero(out[0]));
    CHECK(allZero(out[3]));
}

TEST(VkTreeInstances, FailureClearsPreviouslyNonEmptyOutput) {
    Fixture base;
    Level L;
    std::string err;
    CHECK(decodeFx(base, L, err));
    Fixture bad = base;
    bad.visuals[1].treeDefs = 0;
    std::vector<TreeInstance> out(6, TreeInstance{});
    CHECK(!decodeTrees(bad, L, out, err));
    CHECK(out.empty());
    CHECK(err.find("OGF_TREEDEF2") != std::string::npos);
}