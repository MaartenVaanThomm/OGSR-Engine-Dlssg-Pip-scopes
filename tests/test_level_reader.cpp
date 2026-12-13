// CPU tests for ogsr_engine/Include/level_reader.h (N1: level data without a graphics device).
//
// Author: Claude Sonnet 5.5 (claude-sonnet-5-5, Claude Code), 13 December 2026.
//
// Everything is a synthetic fixture built here; no level asset, public or private, is used.
// Set LEVEL_READER_FIXTURE_DIR to an existing, empty directory to also write the clean fixture's
// four source files and a matching two-cycle log, so the independent Python validator
// (tools/renderer_research/level_catalog/check_level_probe.py) can cross-check them. Files are
// created exclusively; the test never replaces or truncates an existing file.

#include "mini_test.h"

#include "../ogsr_engine/Include/level_reader.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;
using level_reader::Level;

void put32(Bytes& b, uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void put16(Bytes& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>(v));
    b.push_back(static_cast<uint8_t>(v >> 8));
}
void putf(Bytes& b, float f) {
    uint32_t w;
    std::memcpy(&w, &f, 4);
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

struct Win { uint32_t off; uint16_t tris, verts; };
Bytes swiData(const std::vector<Win>& w) {
    Bytes b;
    for (int i = 0; i < 4; ++i) put32(b, 0); // reserved
    put32(b, static_cast<uint32_t>(w.size()));
    for (const Win& x : w) { put32(b, x.off); put16(b, x.tris); put16(b, x.verts); }
    return b;
}
Bytes gcontainer(uint32_t vb, uint32_t vBase, uint32_t vCount, uint32_t ib, uint32_t iBase, uint32_t iCount) {
    Bytes b;
    for (uint32_t v : {vb, vBase, vCount, ib, iBase, iCount}) put32(b, v);
    return b;
}

struct Decl { uint8_t type, usage; };
Bytes declBytes(const std::vector<Decl>& d, bool breakOffset = false) {
    Bytes b;
    uint16_t off = 0;
    static const uint8_t sz[18] = {4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8, 0};
    for (const Decl& e : d) {
        put16(b, 0);
        put16(b, static_cast<uint16_t>(off + (breakOffset ? 4 : 0)));
        b.push_back(e.type); b.push_back(0); b.push_back(e.usage); b.push_back(0);
        off = static_cast<uint16_t>(off + sz[e.type]);
    }
    put16(b, 0xFF); put16(b, 0); b.push_back(17); b.push_back(0); b.push_back(0); b.push_back(0); // D3DDECL_END
    return b;
}

struct VisSpec {
    uint32_t type = 0, shader = 1;
    std::vector<uint32_t> children;
    bool hasChildren = false;
    bool embeddedChildren = false; // adds an OGF_CHILDREN chunk (no stable level IDs)
    bool hasG = false;
    uint32_t g[6] = {0, 0, 0, 0, 0, 0};
    bool inlineSwi = false;
    std::vector<Win> swi;
    int swiId = -1;
    bool fast = false;
    uint32_t fg[6] = {0, 0, 0, 0, 0, 0};
    bool fastInlineSwi = false;
    std::vector<Win> fastSwi;
    uint8_t version = 4;
    float box[10] = {-1, -2, -3, 1, 2, 3, 0.5f, 0.25f, 0.125f, 4.0f};
};

struct Fixture {
    std::vector<std::string> shaders = {"", "default/tex_a", "def_shaders\\def_vertex/tex_b,tex_c"};
    // normal geometry
    std::vector<Decl> decl = {{2, 0}, {1, 5}}; // FLOAT3 position, FLOAT2 texcoord -> stride 20
    uint32_t vertCount = 6;
    std::vector<uint16_t> indices = {0, 1, 2, 2, 1, 3, 3, 4, 5, 0, 4, 5};
    std::vector<std::vector<Win>> swis = {{{0, 2, 4}, {0, 1, 3}}};
    // alternate geometry
    std::vector<Decl> xdecl = {{2, 0}};
    uint32_t xvertCount = 4;
    std::vector<uint16_t> xindices = {0, 1, 2, 2, 1, 3};
    std::vector<VisSpec> visuals;
    struct Sec { uint32_t root; std::vector<uint16_t> portals; };
    std::vector<Sec> sectors;
    struct Port { uint16_t front, back; uint32_t n; float v[6][3]; };
    std::vector<Port> portals;
    uint16_t xrlc = 14;
    bool breakDecl = false;
    bool omitPortalsChunk = false;
    bool omitSectorPortalList = false;

    Fixture() {
        VisSpec v0; // plain mesh with alternate path
        v0.type = 0; v0.shader = 1; v0.hasG = true;
        const uint32_t g0[6] = {0, 0, 6, 0, 0, 12}; std::memcpy(v0.g, g0, sizeof(g0));
        v0.fast = true;
        const uint32_t f0[6] = {0, 0, 4, 0, 0, 6}; std::memcpy(v0.fg, f0, sizeof(f0));
        VisSpec v1; // progressive mesh, inline windows incl. a zero-triangle one
        v1.type = 2; v1.shader = 2; v1.hasG = true; v1.inlineSwi = true;
        const uint32_t g1[6] = {0, 0, 6, 0, 0, 12}; std::memcpy(v1.g, g1, sizeof(g1));
        v1.swi = {{0, 4, 6}, {0, 2, 4}, {0, 0, 3}};
        VisSpec v2; // progressive tree, global window item
        v2.type = 11; v2.shader = 1; v2.hasG = true; v2.swiId = 0;
        const uint32_t g2[6] = {0, 0, 6, 0, 0, 12}; std::memcpy(v2.g, g2, sizeof(g2));
        VisSpec v3; // hierarchy
        v3.type = 1; v3.shader = 0; v3.hasChildren = true; v3.children = {0, 1, 2};
        VisSpec v4; // billboard LOD, no container geometry; LOD derives from the hierarchy visual
        v4.type = 6; v4.shader = 2; v4.hasChildren = true; v4.children = {0};
        visuals = {v0, v1, v2, v3, v4};
        sectors = {{3, {0}}, {4, {0}}};
        Port p{}; p.front = 0; p.back = 1; p.n = 4;
        const float quad[4][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
        std::memcpy(p.v, quad, sizeof(quad));
        portals = {p};
    }

    Bytes geomFile(bool alt, bool withSwis, uint32_t extraTrailVb = 0) const {
        Bytes vb;
        put32(vb, 1);
        const auto& d = alt ? xdecl : decl;
        append(vb, declBytes(d, breakDecl && !alt));
        const uint32_t vc = alt ? xvertCount : vertCount;
        uint32_t stride = 0;
        static const uint8_t sz[18] = {4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8, 0};
        for (const Decl& e : d) stride += sz[e.type];
        put32(vb, vc);
        for (uint32_t i = 0; i < vc * stride; ++i) vb.push_back(static_cast<uint8_t>(i * 37 + (alt ? 5 : 1)));
        for (uint32_t i = 0; i < extraTrailVb; ++i) vb.push_back(0);
        Bytes ib;
        put32(ib, 1);
        const auto& ix = alt ? xindices : indices;
        put32(ib, static_cast<uint32_t>(ix.size()));
        for (uint16_t v : ix) put16(ib, v);
        Bytes f = chunk(level_reader::kFsLVb, vb);
        append(f, chunk(level_reader::kFsLIb, ib));
        if (withSwis) {
            Bytes s;
            put32(s, static_cast<uint32_t>(swis.size()));
            for (const auto& item : swis) append(s, swiData(item));
            append(f, chunk(level_reader::kFsLSwis, s));
        }
        return f;
    }

    static Bytes visualBytes(const VisSpec& v) {
        Bytes h;
        h.push_back(v.version); h.push_back(static_cast<uint8_t>(v.type));
        put16(h, static_cast<uint16_t>(v.shader));
        for (float f : v.box) putf(h, f);
        Bytes z = chunk(level_reader::kOgfHeader, h);
        if (v.hasChildren) {
            Bytes c;
            put32(c, static_cast<uint32_t>(v.children.size()));
            for (uint32_t id : v.children) put32(c, id);
            append(z, chunk(level_reader::kOgfChildrenL, c));
        }
        if (v.embeddedChildren) append(z, chunk(level_reader::kOgfChildren, Bytes()));
        if (v.hasG) {
            append(z, chunk(level_reader::kOgfGContainer, gcontainer(v.g[0], v.g[1], v.g[2], v.g[3], v.g[4], v.g[5])));
            if (v.inlineSwi) append(z, chunk(level_reader::kOgfSwiData, swiData(v.swi)));
            if (v.swiId >= 0) { Bytes s; put32(s, static_cast<uint32_t>(v.swiId)); append(z, chunk(level_reader::kOgfSwiContainer, s)); }
        }
        if (v.fast) {
            Bytes f = chunk(level_reader::kOgfGContainer, gcontainer(v.fg[0], v.fg[1], v.fg[2], v.fg[3], v.fg[4], v.fg[5]));
            if (v.fastInlineSwi) append(f, chunk(level_reader::kOgfSwiData, swiData(v.fastSwi)));
            append(z, chunk(level_reader::kOgfFastPath, f));
        }
        return z;
    }

    Bytes levelFile() const {
        Bytes hdr;
        put16(hdr, xrlc); put16(hdr, 1);
        Bytes sh;
        put32(sh, static_cast<uint32_t>(shaders.size()));
        for (const std::string& s : shaders) { sh.insert(sh.end(), s.begin(), s.end()); sh.push_back(0); }
        Bytes vis;
        for (size_t i = 0; i < visuals.size(); ++i) append(vis, chunk(static_cast<uint32_t>(i), visualBytes(visuals[i])));
        Bytes por;
        for (const Port& p : portals) {
            put16(por, p.front); put16(por, p.back);
            for (int k = 0; k < 6; ++k) for (int c = 0; c < 3; ++c) putf(por, p.v[k][c]);
            put32(por, p.n);
        }
        Bytes sec;
        for (size_t i = 0; i < sectors.size(); ++i) {
            Bytes s;
            Bytes pl;
            for (uint16_t id : sectors[i].portals) put16(pl, id);
            if (!omitSectorPortalList) append(s, chunk(level_reader::kFsPPortals, pl));
            Bytes r; put32(r, sectors[i].root);
            append(s, chunk(level_reader::kFsPRoot, r));
            append(sec, chunk(static_cast<uint32_t>(i), s));
        }
        Bytes f = chunk(level_reader::kFsLHeader, hdr);
        append(f, chunk(level_reader::kFsLShaders, sh));
        append(f, chunk(level_reader::kFsLVisuals, vis));
        if (!omitPortalsChunk) append(f, chunk(level_reader::kFsLPortals, por));
        append(f, chunk(level_reader::kFsLSectors, sec));
        return f;
    }
};

struct Files { Bytes level, geom, geomx; };
Files build(const Fixture& f) { return {f.levelFile(), f.geomFile(false, true), f.geomFile(true, false)}; }

bool decodeFx(const Fixture& f, Level& L, std::string& err) {
    const Files x = build(f);
    return level_reader::decode(x.level, x.geom, x.geomx, L, err);
}
// Decode must fail and name `needle` in the message.
bool rejects(const Fixture& f, const char* needle) {
    Level L;
    std::string err;
    if (decodeFx(f, L, err)) { std::printf("      expected rejection containing '%s'\n", needle); return false; }
    if (err.find(needle) == std::string::npos) { std::printf("      message '%s' lacks '%s'\n", err.c_str(), needle); return false; }
    return L.empty();
}
Bytes makeCform(uint32_t ver, uint32_t verts, uint32_t faces, bool badTri = false, uint32_t trailing = 0) {
    Bytes b;
    put32(b, ver); put32(b, verts); put32(b, faces);
    for (float f : {-1.f, -1.f, -1.f, 1.f, 1.f, 1.f}) putf(b, f);
    for (uint32_t i = 0; i < verts; ++i) { putf(b, float(i)); putf(b, 0.f); putf(b, 1.f); }
    for (uint32_t i = 0; i < faces; ++i) {
        put32(b, i % verts); put32(b, (i + 1) % verts); put32(b, badTri ? verts : (i + 2) % verts); put32(b, 0);
    }
    for (uint32_t i = 0; i < trailing; ++i) b.push_back(0);
    return b;
}
} // namespace

TEST(LevelReader, Sha256Vectors) {
    CHECK_EQ(level_reader::Sha256::of("", 0), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK_EQ(level_reader::Sha256::of("abc", 3), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    const std::string two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    CHECK_EQ(level_reader::Sha256::of(two.data(), two.size()), std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    // Streaming across block boundaries equals one shot.
    Bytes big(1000);
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<uint8_t>(i * 7);
    level_reader::Sha256 s;
    for (size_t i = 0; i < big.size(); i += 37) s.update(big.data() + i, (std::min<size_t>)(37, big.size() - i));
    CHECK_EQ(s.finish(), level_reader::Sha256::of(big.data(), big.size()));
}

TEST(LevelReader, Fnv1aKnownValues) {
    CHECK_EQ(level_reader::hex16(level_reader::Fnv1a64::of("", 0)), std::string("cbf29ce484222325"));
    CHECK_EQ(level_reader::hex16(level_reader::Fnv1a64::of("a", 1)), std::string("af63dc4c8601ec8c"));
    CHECK_EQ(level_reader::hex16(level_reader::Fnv1a64::of("foobar", 6)), std::string("85944171f73967e8"));
}

TEST(LevelReader, DecodesCleanFixture) {
    Fixture fx;
    Level L;
    std::string err;
    CHECK(decodeFx(fx, L, err));
    CHECK_EQ(err, std::string());
    CHECK_EQ(L.shaders.size(), size_t(3));
    CHECK_EQ(L.shaders[1].engine, std::string("default"));
    CHECK_EQ(L.shaders[1].textures, std::string("tex_a"));
    CHECK_EQ(L.shaders[2].engine, std::string("def_shaders\\def_vertex"));
    CHECK_EQ(L.shaders[2].textures, std::string("tex_b,tex_c"));
    CHECK_EQ(L.visuals.size(), size_t(5));
    CHECK_EQ(L.normalVbs.size(), size_t(1));
    CHECK_EQ(L.normalVbs[0].stride, 20u);
    CHECK_EQ(L.normalVbs[0].bytes.size(), size_t(120));
    CHECK_EQ(L.normalIbs[0].indices.size(), size_t(12));
    CHECK_EQ(L.normalIbs[0].indices[8], uint16_t(5));
    CHECK_EQ(L.alternateVbs[0].stride, 12u);
    CHECK_EQ(L.globalSwis.size(), size_t(1));
    CHECK_EQ(L.visuals[0].alternate.ref.valid, true);
    CHECK_EQ(L.visuals[1].normal.windows.size(), size_t(3));
    CHECK_EQ(L.visuals[1].normal.swiSource == level_reader::SwiSource::Inline, true);
    CHECK_EQ(L.visuals[2].normal.swiSource == level_reader::SwiSource::Global, true);
    CHECK_EQ(L.visuals[2].normal.windows.size(), size_t(2));
    CHECK_EQ(L.visuals[3].children.size(), size_t(3));
    CHECK_EQ(L.visuals[4].normal.ref.valid, false);
    CHECK_EQ(L.sectors.size(), size_t(2));
    CHECK_EQ(L.portals.size(), size_t(1));
    CHECK_EQ(L.portals[0].vertexCount, 4u);
    CHECK_EQ(L.normalCount, 3u);       // visuals 0, 1, 2
    CHECK_EQ(L.alternateCount, 1u);
    CHECK_EQ(L.windowRefCount, 5u);    // 3 + 2
    CHECK_EQ(L.zeroTriWindows, 1u);    // the preserved empty window
    CHECK_EQ(L.childLinkCount, 4u);   // visual 3 -> 0,1,2 and LOD visual 4 -> 0
    CHECK_EQ(L.warnings, 0u);
    CHECK_EQ(L.xrlcVersion, 14u);
    std::string e2;
    CHECK(level_reader::verify_retained(L, e2));
}

TEST(LevelReader, LevelcatRecordsMatchGrammar) {
    Fixture fx;
    Level L;
    std::string err;
    CHECK(decodeFx(fx, L, err));
    const std::vector<std::string> r = level_reader::levelcat_records(L);
    CHECK_EQ(r.size(), size_t(1 + 2 + 2 + 1)); // begin, nv ni, xv xi, ready
    CHECK_EQ(r[0], std::string("LEVELCAT begin native=0"));
    CHECK(r[1].rfind("LEVELCAT buffer n v 0 6 20 ", 0) == 0);
    CHECK(r[1].substr(r[1].size() - 2) == " -");
    CHECK(r[2].rfind("LEVELCAT buffer n i 0 12 2 - ", 0) == 0);
    CHECK(r[3].rfind("LEVELCAT buffer x v 0 4 12 ", 0) == 0);
    CHECK(r[4].rfind("LEVELCAT buffer x i 0 6 2 - ", 0) == 0);
    CHECK(r[5].rfind("LEVELCAT ready shaders=3 visuals=5 normal=3 alternate=1 windows=5 materials=", 0) == 0);
    CHECK_EQ(std::string(level_reader::levelcat_unload()), std::string("LEVELCAT unload"));
}

TEST(LevelReader, GeometryDigestFollowsContract) {
    // Recompute the geometry digest by hand from the fixture definition (the contract order).
    Fixture fx;
    Level L;
    std::string err;
    CHECK(decodeFx(fx, L, err));
    level_reader::Fnv1a64 h;
    auto set = [&](bool valid, const uint32_t* g, const std::vector<Win>& w) {
        h.u32(valid ? 1u : 0u);
        if (!valid) return;
        for (int i = 0; i < 6; ++i) h.u32(g[i]);
        h.u32(static_cast<uint32_t>(w.size()));
        for (const Win& x : w) { h.u32(x.off); h.u32(x.tris); h.u32(x.verts); }
    };
    const std::vector<Win> none;
    for (uint32_t i = 0; i < fx.visuals.size(); ++i) {
        const VisSpec& v = fx.visuals[i];
        h.u32(i); h.u32(v.type); h.u32(v.shader);
        const std::vector<Win>& nw = v.inlineSwi ? v.swi : (v.swiId >= 0 ? fx.swis[0] : none);
        set(v.hasG, v.g, nw);
        set(v.fast, v.fg, v.fastSwi);
    }
    CHECK_EQ(L.geometryHash, h.state);
    // Materials: ordered strings including the NUL and the reserved empty entry.
    level_reader::Fnv1a64 m;
    for (const std::string& s : fx.shaders) { m.bytes(s.data(), s.size()); m.byte(0); }
    CHECK_EQ(L.materialsHash, m.state);
}

TEST(LevelReader, VkgraphFollowsContractB) {
    Fixture fx;
    Level L;
    std::string err;
    CHECK(decodeFx(fx, L, err));
    // Hand-built word stream, contract B: visual count; per visual id, type, shader, 10 raw float
    // words, child count and ids; sector count, per sector id/root/portal count/ids; portal
    // count, per portal id/front/back/active vertex count and xyz words.
    std::vector<uint32_t> w;
    auto fw = [&](float f) { uint32_t x; std::memcpy(&x, &f, 4); w.push_back(x); };
    w.push_back(5);
    for (uint32_t i = 0; i < 5; ++i) {
        const VisSpec& v = fx.visuals[i];
        w.push_back(i); w.push_back(v.type); w.push_back(v.shader);
        for (float f : v.box) fw(f);
        w.push_back(static_cast<uint32_t>(v.children.size()));
        for (uint32_t c : v.children) w.push_back(c);
    }
    w.push_back(2);
    for (uint32_t i = 0; i < 2; ++i) { w.push_back(i); w.push_back(fx.sectors[i].root); w.push_back(1); w.push_back(0); }
    w.push_back(1);
    w.push_back(0); w.push_back(0); w.push_back(1); w.push_back(4);
    for (int k = 0; k < 4; ++k) for (int c = 0; c < 3; ++c) fw(fx.portals[0].v[k][c]);
    level_reader::Fnv1a64 h;
    for (uint32_t x : w) h.u32(x);
    CHECK_EQ(L.graphHash, h.state);
    CHECK_EQ(level_reader::vkgraph_line(L), std::string("VKGRAPH visuals=5 children=4 sectors=2 portals=1 graph=") + level_reader::hex16(h.state));
}

TEST(LevelReader, GraphDigestSeesSectorAndPortalChanges) {
    Fixture a, b;
    b.sectors[1].root = 0; // a different, valid root visual
    Level la, lb;
    std::string e;
    CHECK(decodeFx(a, la, e));
    CHECK(decodeFx(b, lb, e));
    CHECK(la.graphHash != lb.graphHash);
    CHECK_EQ(la.geometryHash, lb.geometryHash); // geometry untouched
    Fixture c;
    c.portals[0].v[1][0] = 2.0f;
    Level lc;
    CHECK(decodeFx(c, lc, e));
    CHECK(la.graphHash != lc.graphHash);
    // Only active vertices count: a changed unused slot leaves the digest alone.
    Fixture d;
    d.portals[0].n = 4;
    d.portals[0].v[5][2] = 99.0f;
    Level ld;
    CHECK(decodeFx(d, ld, e));
    CHECK_EQ(la.graphHash, ld.graphHash);
}

TEST(LevelReader, OwnsItsBytesAfterSourcesAreGone) {
    Fixture fx;
    Files f = build(fx);
    Level L;
    std::string err;
    CHECK(level_reader::decode(f.level, f.geom, f.geomx, L, err));
    // Destroy and poison every source, as after closing the engine readers.
    for (Bytes* b : {&f.level, &f.geom, &f.geomx}) { std::fill(b->begin(), b->end(), uint8_t(0xEE)); Bytes().swap(*b); }
    std::string e2;
    CHECK(level_reader::verify_retained(L, e2));
    CHECK_EQ(e2, std::string());
    // And the check is real: damaging a retained byte is caught.
    L.normalVbs[0].bytes[3] ^= 0x40;
    CHECK(!level_reader::verify_retained(L, e2));
}

TEST(LevelReader, RepeatedDecodesAgree) {
    Fixture fx;
    Level a, b;
    std::string e;
    CHECK(decodeFx(fx, a, e));
    CHECK(decodeFx(fx, b, e));
    CHECK_EQ(level_reader::compare_levels(a, b), std::string());
    Fixture fy;
    fy.indices[11] = 3;
    Level c;
    CHECK(decodeFx(fy, c, e));
    CHECK(level_reader::compare_levels(a, c) != std::string());
}

TEST(LevelReader, SourceDigestsRecorded) {
    Fixture fx;
    const Files f = build(fx);
    Level L;
    std::string e;
    CHECK(level_reader::decode(f.level, f.geom, f.geomx, L, e));
    CHECK_EQ(L.sources[0].length, uint64_t(f.level.size()));
    CHECK_EQ(L.sources[1].sha256, level_reader::Sha256::of(f.geom.data(), f.geom.size()));
    CHECK_EQ(L.sources[2].fnv, level_reader::Fnv1a64::of(f.geomx.data(), f.geomx.size()));
}

// ----- Negative fixtures: ranges and references -------------------------------------------

TEST(LevelReader, RejectsBadStrideAndDecl) {
    Fixture a; a.breakDecl = true;
    CHECK(rejects(a, "non-contiguous decl offset"));
    Fixture b; b.decl = {{17, 0}}; // D3DDECLTYPE_UNUSED is not an element type
    CHECK(rejects(b, "unknown decl type"));
    Fixture c; c.decl = {{2, 14}};  // usage beyond D3DDECLUSAGE_SAMPLE
    CHECK(rejects(c, "unknown decl usage"));
    Fixture d; d.decl.clear();
    CHECK(rejects(d, "empty vb decl"));
    Fixture e; e.decl.assign(33, Decl{0, 0});
    CHECK(rejects(e, "exceeds maxElements"));
}

TEST(LevelReader, RejectsOutOfRangeIndicesAndRanges) {
    Fixture a; a.indices[5] = 6; // index >= vCount 6
    CHECK(rejects(a, "index >= vCount"));
    Fixture b; b.visuals[0].g[2] = 7; // vBase+vCount > vertex count
    CHECK(rejects(b, "vertex range out of bounds"));
    Fixture c; c.visuals[0].g[4] = 1; // iBase+iCount > index count
    CHECK(rejects(c, "index range out of bounds"));
    Fixture d; d.visuals[0].g[0] = 1; // vb id
    CHECK(rejects(d, "buffer id out of range"));
    Fixture e; e.visuals[0].g[3] = 1; // ib id
    CHECK(rejects(e, "buffer id out of range"));
    Fixture f; f.visuals[0].fg[0] = 1; // alternate vb id
    CHECK(rejects(f, "alternate buffer id out of range"));
    Fixture g; g.visuals[0].fg[5] = 7; // alternate iCount past the buffer
    CHECK(rejects(g, "alternate index range out of bounds"));
    Fixture h; h.visuals[1].swi[0] = {0, 5, 6}; // window span 15 > iCount 12
    CHECK(rejects(h, "span exceeds visual iCount"));
    Fixture i; i.visuals[1].swi[0] = {0, 4, 7}; // nvert 7 > vCount 6
    CHECK(rejects(i, "nvert 7"));
    Fixture j; j.visuals[1].swi[1] = {0, 2, 3}; // indices up to 3 but only 3 verts
    CHECK(rejects(j, "window 1 index >= nvert"));
    Fixture k; k.swis[0][0] = {10, 2, 4}; // global window offset+span 16 > 12
    CHECK(rejects(k, "span exceeds visual iCount"));
}

TEST(LevelReader, RejectsBadReferences) {
    Fixture a; a.visuals[0].shader = 3; // shader table has 3 entries
    CHECK(rejects(a, "shaderId 3"));
    Fixture b; b.visuals[2].swiId = 1;
    CHECK(rejects(b, "SWI id 1 out of range"));
    Fixture c; c.visuals[1].swiId = 0; // inline and global at once
    CHECK(rejects(c, "both SWIDATA and SWICONTAINER"));
    Fixture d; d.visuals[3].children = {0, 9};
    CHECK(rejects(d, "child id 9 out of range"));
    Fixture e; e.visuals[3].children = {3};
    CHECK(rejects(e, "references itself"));
    Fixture f; f.visuals[1].type = 1; f.visuals[1].hasChildren = true; f.visuals[1].children = {3}; // 1 -> 3 -> 1
    f.visuals[3].children = {1};
    CHECK(rejects(f, "hierarchy cycle"));
    Fixture g; g.visuals[0].type = 1; g.visuals[0].hasChildren = true; g.visuals[0].children = {2}; // forward link, no cycle
    CHECK(rejects(g, "forward link"));
    Fixture h; h.visuals[3].hasChildren = false;
    CHECK(rejects(h, "hierarchy without CHILDREN_L"));
    Fixture h2; h2.visuals[4].hasChildren = false; // LOD is a hierarchy visual too
    CHECK(rejects(h2, "LOD without CHILDREN_L"));
    Fixture h3; h3.visuals[3].children = {0, 1, 0};
    CHECK(rejects(h3, "duplicate child reference"));
    Fixture h4; h4.visuals[0].embeddedChildren = true;
    CHECK(rejects(h4, "embedded OGF_CHILDREN"));
    Fixture h5; h5.visuals[0].box[0] = 5.0f; // box min x above max x
    CHECK(rejects(h5, "inverted bounding box"));
    Fixture h6; h6.visuals[0].box[9] = -0.5f;
    CHECK(rejects(h6, "negative bounding radius"));
    Fixture i; i.visuals[0].fast = true; i.visuals[0].hasG = false;
    CHECK(rejects(i, "FASTPATH without GCONTAINER"));
    Fixture j; j.visuals[1].inlineSwi = false;
    CHECK(rejects(j, "progressive mesh without SWIDATA"));
    Fixture k; k.visuals[2].swiId = -1;
    CHECK(rejects(k, "progressive tree without SWICONTAINER"));
    Fixture l; l.visuals[0].type = 13;
    CHECK(rejects(l, "invalid visual type"));
    Fixture m; m.visuals[0].version = 3;
    CHECK(rejects(m, "format version"));
}

TEST(LevelReader, AcceptsSharedChildInDag) {
    Fixture fx; // visual 3 and a second parent (visual 4 turned hierarchy) both name child 0
    fx.visuals[4].type = 1; fx.visuals[4].hasChildren = true; fx.visuals[4].children = {0, 3};
    Level L;
    std::string e;
    CHECK(decodeFx(fx, L, e));
    CHECK_EQ(L.childLinkCount, 5u);
}

TEST(LevelReader, RejectsBadSectorsAndPortals) {
    Fixture a; a.sectors[0].root = 5;
    CHECK(rejects(a, "root 5 out of range"));
    Fixture b; b.sectors[0].portals = {1};
    CHECK(rejects(b, "portal id 1 out of range"));
    Fixture c; c.portals[0].back = 2;
    CHECK(rejects(c, "sector link"));
    Fixture d; d.portals[0].n = 7;
    CHECK(rejects(d, "active vertex count 7"));
    Fixture d2; d2.portals[0].n = 2;
    CHECK(rejects(d2, "active vertex count 2"));
    Fixture d3; d3.portals[0].n = 0;
    CHECK(rejects(d3, "active vertex count 0"));
    Fixture d4; d4.portals[0].back = 0;
    CHECK(rejects(d4, "identical"));
    Fixture d5; d5.sectors[1].portals.clear();
    CHECK(rejects(d5, "missing from back sector 1"));
    Fixture d6; d6.sectors[0].portals.clear();
    CHECK(rejects(d6, "missing from front sector 0"));
    Fixture d7; d7.sectors.push_back({4, {0}}); // third sector lists a portal that does not touch it
    CHECK(rejects(d7, "not incident"));
    Fixture d8; d8.sectors[0].portals = {0, 0};
    CHECK(rejects(d8, "duplicate portal reference"));
    Fixture d9; d9.omitPortalsChunk = true;
    CHECK(rejects(d9, "missing portals chunk"));
    Fixture d10; d10.omitSectorPortalList = true;
    CHECK(rejects(d10, "missing portal list"));
    Fixture e; e.portals[0].v[0][1] = std::numeric_limits<float>::infinity();
    CHECK(rejects(e, "non-finite vertex"));
    Fixture f; f.sectors.clear();
    CHECK(rejects(f, "no sectors"));
    Fixture g; g.visuals[0].box[2] = std::numeric_limits<float>::quiet_NaN();
    CHECK(rejects(g, "non-finite bounds"));
}

TEST(LevelReader, WarnsButAcceptsEngineTolerated) {
    Fixture fx;
    fx.visuals[0].g[5] = 11; // index count not divisible by 3: the engine tolerates it
    Level L;
    std::string e;
    CHECK(decodeFx(fx, L, e));
    CHECK_EQ(L.warnings, 1u);
    CHECK_EQ(L.warningSamples.size(), size_t(1));
}

TEST(LevelReader, PassSummaryComparison) {
    Fixture fx;
    const Files f = build(fx);
    Level a, b;
    std::string e;
    CHECK(level_reader::decode(f.level, f.geom, f.geomx, a, e));
    CHECK(level_reader::decode(f.level, f.geom, f.geomx, b, e));
    const Bytes cf = makeCform(4, 4, 2);
    level_reader::CformInfo ca, cb;
    CHECK(level_reader::decode_cform(cf, ca, e));
    CHECK(level_reader::decode_cform(cf, cb, e));
    level_reader::SourceDigest d[4];
    const Bytes* src[4] = {&f.level, &f.geom, &f.geomx, &cf};
    for (int i = 0; i < 4; ++i) d[i] = level_reader::detail::digest_source(*src[i]);
    const level_reader::PassSummary sa = level_reader::summarize(a, ca, d);
    CHECK_EQ(sa.markers.size() >= 2, true);
    CHECK_EQ(level_reader::compare_summaries(sa, level_reader::summarize(b, cb, d)), std::string());
    // The summary is self-contained: it outlives the Level.
    level_reader::PassSummary kept = sa;
    a = Level();
    CHECK_EQ(level_reader::compare_summaries(kept, level_reader::summarize(b, cb, d)), std::string());
    // Each field it carries is compared.
    for (int i = 0; i < 4; ++i) {
        level_reader::SourceDigest dd[4] = {d[0], d[1], d[2], d[3]};
        dd[i].sha256[0] = dd[i].sha256[0] == '0' ? '1' : '0';
        CHECK(level_reader::compare_summaries(kept, level_reader::summarize(b, cb, dd)).find("identity differs") != std::string::npos);
    }
    level_reader::PassSummary m = kept; m.retainedBytes += 1;
    CHECK(!level_reader::compare_summaries(kept, m).empty());
    m = kept; m.warnings += 1;
    CHECK(!level_reader::compare_summaries(kept, m).empty());
    m = kept; m.markers.back() += "x";
    CHECK(!level_reader::compare_summaries(kept, m).empty());
    m = kept; m.graphLine += "x";
    CHECK(!level_reader::compare_summaries(kept, m).empty());
    m = kept; m.geometryHash ^= 1;
    CHECK(!level_reader::compare_summaries(kept, m).empty());
    m = kept; m.cformStructure ^= 1;
    CHECK(!level_reader::compare_summaries(kept, m).empty());
    m = kept; m.typeCounts[3] += 1;
    CHECK(!level_reader::compare_summaries(kept, m).empty());
}

TEST(LevelReader, RejectsBadContainers) {
    Fixture a; a.xrlc = 13;
    CHECK(rejects(a, "unsupported XRLC version"));
    Fixture b; b.shaders[1] = "noslash";
    CHECK(rejects(b, "no '/'"));
    {
        Fixture f; Files x = build(f); Level L; std::string e;
        x.geom.push_back(0); // stray trailing byte: truncated chunk header
        CHECK(!level_reader::decode(x.level, x.geom, x.geomx, L, e));
        CHECK(e.find("truncated chunk header") != std::string::npos);
    }
    {
        Fixture f; Files x = build(f); Level L; std::string e;
        x.level[3] |= 0x80; // compress mark on the first top-level chunk id
        CHECK(!level_reader::decode(x.level, x.geom, x.geomx, L, e));
        CHECK(e.find("compressed chunk") != std::string::npos);
    }
    {
        Fixture f; Level L; std::string e;
        Files x = build(f);
        append(x.level, chunk(level_reader::kFsLHeader, Bytes(4, 0))); // duplicate header chunk
        CHECK(!level_reader::decode(x.level, x.geom, x.geomx, L, e));
        CHECK(e.find("duplicate chunk") != std::string::npos);
    }
    {
        Fixture f; f.breakDecl = false; Level L; std::string e;
        Files x = build(f);
        x.geomx = f.geomFile(true, false, 3); // trailing bytes inside the VB chunk
        CHECK(!level_reader::decode(x.level, x.geom, x.geomx, L, e));
        CHECK(e.find("level.geomx") != std::string::npos);
    }
    {
        Level L; std::string e;
        CHECK(!level_reader::decode(Bytes(), Bytes(), Bytes(), L, e));
        CHECK(!e.empty());
    }
}

TEST(LevelReader, HugeCountsFailWithoutAllocating) {
    Fixture f;
    Files x = build(f);
    // VB count 0xFFFFFFFF in a tiny chunk, IB count likewise.
    Bytes vb; put32(vb, 0xFFFFFFFFu);
    Bytes ib; put32(ib, 0xFFFFFFFFu);
    Bytes g = chunk(level_reader::kFsLVb, vb);
    append(g, chunk(level_reader::kFsLIb, ib));
    Level L; std::string e;
    CHECK(!level_reader::decode(x.level, g, x.geomx, L, e));
    CHECK(e.find("exceeds chunk") != std::string::npos);
    Bytes sh; put32(sh, 0xFFFFFFFFu);
    Bytes lv = chunk(level_reader::kFsLHeader, Bytes{14, 0, 1, 0});
    append(lv, chunk(level_reader::kFsLShaders, sh));
    append(lv, chunk(level_reader::kFsLVisuals, Bytes()));
    CHECK(!level_reader::decode(lv, x.geom, x.geomx, L, e));
    CHECK(e.find("shader count") != std::string::npos);
}

TEST(LevelReader, TruncationAndCorruptionNeverThrowOrLeak) {
    Fixture f;
    const Files base = build(f);
    int decoded = 0, rejected = 0;
    auto run = [&](const Files& x) {
        Level L; std::string e;
        const bool ok = level_reader::decode(x.level, x.geom, x.geomx, L, e);
        if (ok) { ++decoded; std::string e2; CHECK(level_reader::verify_retained(L, e2)); }
        else { ++rejected; CHECK(L.empty()); CHECK(!e.empty()); }
    };
    // Every prefix of every file.
    for (size_t n = 0; n < base.level.size(); ++n) { Files x = base; x.level.resize(n); run(x); }
    for (size_t n = 0; n < base.geom.size(); ++n) { Files x = base; x.geom.resize(n); run(x); }
    for (size_t n = 0; n < base.geomx.size(); ++n) { Files x = base; x.geomx.resize(n); run(x); }
    // Every single byte forced to a few hostile values.
    for (int which = 0; which < 3; ++which) {
        const Bytes& src = which == 0 ? base.level : which == 1 ? base.geom : base.geomx;
        for (size_t i = 0; i < src.size(); ++i)
            for (uint8_t v : {uint8_t(0x00), uint8_t(0xFF), uint8_t(0x7F), uint8_t(0x80)}) {
                Files x = base;
                Bytes& d = which == 0 ? x.level : which == 1 ? x.geom : x.geomx;
                if (d[i] == v) continue;
                d[i] = v;
                run(x);
            }
    }
    CHECK(rejected > 0);
    CHECK(decoded > 0); // harmless mutations (vertex payload bytes) still decode
}

TEST(LevelReader, CommandLineGuards) {
    namespace cli = level_reader::cli;
    CHECK(cli::hasFlag("-vk_level_probe l01_escape", "-vk_level_probe"));
    CHECK(!cli::hasFlag("-vk_level_probe_dump", "-vk_level_probe")); // whole tokens only
    CHECK(cli::hasFlag("-nodlssg -vk_level_probe_dump", "-vk_level_probe_dump"));
    CHECK(!cli::hasFlag("x-vk_level_probe", "-vk_level_probe"));
    CHECK_EQ(cli::argAfter("-vk_level_probe  l01_escape -nodlssg", "-vk_level_probe"), std::string("l01_escape"));
    CHECK_EQ(cli::argAfter("-vk_level_probe	k00_marsh", "-vk_level_probe"), std::string("k00_marsh"));
    CHECK_EQ(cli::argAfter("-vk_level_probe -vk_level_probe_dump", "-vk_level_probe"), std::string()); // value missing
    CHECK_EQ(cli::argAfter("-vk_level_probe", "-vk_level_probe"), std::string());
    CHECK(cli::validName("l01_escape"));
    CHECK(cli::validName("Y04-pole"));
    CHECK(!cli::validName(""));
    CHECK(!cli::validName(".."));
    CHECK(!cli::validName("a/b"));
    CHECK(!cli::validName("a\b"));
    CHECK(!cli::validName("c:x"));
    CHECK(!cli::validName("a.b"));
    CHECK(!cli::validName("\"x\""));
    CHECK(!cli::validName(std::string(64, 'a')));
    CHECK(cli::validName(std::string(63, 'a')));
    const char* which = nullptr;
    CHECK(cli::conflictingSwitch("-vk_level_probe l01_escape -start server(x)", &which));
    CHECK_EQ(std::string(which), std::string("-start"));
    CHECK(cli::conflictingSwitch("-r5_native -vk_level_probe l01_escape", &which));
    CHECK_EQ(std::string(which), std::string("-r5_native"));
    CHECK(cli::conflictingSwitch("-vk_level_probe l01_escape -renderer_r5_vk", &which));
    CHECK(cli::conflictingSwitch("-vk_level_probe l01_escape -r5_yard", &which));
    CHECK(!cli::conflictingSwitch("-vk_level_probe l01_escape -vk_level_probe_dump -nodlssg", &which));
    CHECK(!cli::conflictingSwitch("-vk_level_probe l01_r4", &which)); // a name containing a switch is not the switch
}

// ----- cform ---------------------------------------------------------------------------------


TEST(LevelReader, CformDecode) {
    level_reader::CformInfo c;
    std::string e;
    CHECK(level_reader::decode_cform(makeCform(4, 5, 3), c, e));
    CHECK(c.present);
    CHECK_EQ(c.vertexCount, 5u);
    CHECK_EQ(c.faceCount, 3u);
    CHECK(c.structureHash != 0);
    CHECK(level_reader::decode_cform(makeCform(4, 5, 3, false, 7), c, e));
    CHECK_EQ(c.trailingBytes, 7u);
    CHECK(!level_reader::decode_cform(makeCform(3, 5, 3), c, e));
    CHECK(!c.present);
    CHECK(!level_reader::decode_cform(makeCform(4, 5, 3, true), c, e));
    CHECK(e.find("vertex id") != std::string::npos);
    Bytes t = makeCform(4, 5, 3);
    t.resize(t.size() - 1);
    CHECK(!level_reader::decode_cform(t, c, e));
    CHECK(!level_reader::decode_cform(Bytes(10, 0), c, e));
}

// ----- Optional: write the clean fixture for the independent Python validator -----------------

namespace {
// Exclusive create: fails if the file exists. Never truncates or replaces anything.
bool writeNew(const std::string& path, const void* data, size_t n) {
    std::FILE* f = nullptr;
#ifdef _MSC_VER
    if (fopen_s(&f, path.c_str(), "wbx") != 0) f = nullptr;
#else
    f = std::fopen(path.c_str(), "wbx");
#endif
    if (!f) return false;
    const bool ok = (n == 0 || std::fwrite(data, 1, n, f) == n);
    return (std::fclose(f) == 0) && ok;
}
} // namespace

TEST(LevelReader, WriteFixtureForPythonCrossCheck) {
    std::string dirStr;
#ifdef _MSC_VER
    char* env = nullptr;
    size_t envLen = 0;
    if (_dupenv_s(&env, &envLen, "LEVEL_READER_FIXTURE_DIR") == 0 && env) { dirStr = env; std::free(env); }
#else
    if (const char* env = std::getenv("LEVEL_READER_FIXTURE_DIR")) dirStr = env;
#endif
    if (dirStr.empty()) return; // opt in
    Fixture fx;
    const Files f = build(fx);
    Level L;
    std::string e;
    CHECK(level_reader::decode(f.level, f.geom, f.geomx, L, e));
    const Bytes cf = makeCform(4, 4, 2);
    // Two complete cycles, as the engine adapter logs them.
    std::string log;
    for (int cycle = 0; cycle < 2; ++cycle) {
        for (const std::string& r : level_reader::levelcat_records(L)) log += r + "\n";
        log += level_reader::vkgraph_line(L) + "\n";
        log += std::string(level_reader::levelcat_unload()) + "\n";
    }
    // All files are new: an existing file makes the test fail instead of being replaced.
    CHECK(writeNew(dirStr + "/level", f.level.data(), f.level.size()));
    CHECK(writeNew(dirStr + "/level.geom", f.geom.data(), f.geom.size()));
    CHECK(writeNew(dirStr + "/level.geomx", f.geomx.data(), f.geomx.size()));
    CHECK(writeNew(dirStr + "/level.cform", cf.data(), cf.size()));
    CHECK(writeNew(dirStr + "/engine.log", log.data(), log.size()));
}
