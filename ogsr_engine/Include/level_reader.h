#pragma once
// Portable CPU reader for packed X-Ray level data (N1: level data without a graphics device).
//
// Author: Claude Sonnet 5.5 (claude-sonnet-5-5, Claude Code), 13 December 2026.
//
// Self-contained: C++ standard library only. No engine, D3D, DXGI or Vulkan header, no global
// state, no engine filesystem. The caller hands over the raw bytes of `level`, `level.geom` and
// `level.geomx` (and optionally `level.cform`); decode() copies everything it keeps, so the
// source buffers may be freed or overwritten as soon as the call returns (verify_retained()
// proves this). decode() never lets an exception escape: every malformed input ends in `false`
// plus a message. (The engine builds without C++ exceptions; see the note inside decode().)
//
// Provenance and credits (original authors preserved):
//  - Fnv1a64 and the digest grammar (materials, geometry, layout, buffers): ogsr_engine/Include/
//    level_catalog.h, Gemini 4 Hydrogen (Medium) with GLM-5.3 Flash (DX12 pin ad9dcf4b0).
//  - File grammar, strict chunk, declaration, SWI and range checks, and the LEVELCAT marker
//    grammar: tools/renderer_research/level_catalog/level_catalog.py, mistral-large-4-0 and
//    Gemini 4 Hydrogen (Medium) (DX12 pin ad9dcf4b0). The marker text produced here follows it
//    exactly (R4 mode: native=0, verified hash '-').
//  - Chunk and field layout from this tree: xr_3da/xrLevel.h, xr_3da/Fmesh.h,
//    Layers/xrRender/{FVisual,FProgressive,FHierrarhyVisual,FTreeVisual}.cpp and
//    Layers/xrRenderPC_R4/r4_loader.cpp (LoadBuffers, LoadVisuals, LoadSectors, LoadSWIs).
//  - docs/renderer/N2_GEOMETRY.md (GPT-6.3 Astra, Codex) for the identity rules.
//
// Identity rules: a visual's ID is its chunk index inside the level visuals chunk; a buffer ID is
// its container index inside level.geom (normal) or level.geomx (alternate). Vertex and index
// offsets inside visuals are element counts; indices are unsigned 16-bit, relative to the
// visual's vertex base. A zero-triangle window keeps its ordinal.

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <limits>
#include <string>
#include <vector>

namespace level_reader {

constexpr uint32_t kNone = 0xFFFFFFFFu;

// Chunk ids (xr_3da/xrLevel.h fsL_Chunks, fsESectorChunks; xr_3da/Fmesh.h OGF_Chuncks).
constexpr uint32_t kFsLHeader = 1;
constexpr uint32_t kFsLShaders = 2;
constexpr uint32_t kFsLVisuals = 3;
constexpr uint32_t kFsLPortals = 4;
constexpr uint32_t kFsLSectors = 8;
constexpr uint32_t kFsLVb = 9;
constexpr uint32_t kFsLIb = 10;
constexpr uint32_t kFsLSwis = 11;
constexpr uint32_t kFsPPortals = 1;
constexpr uint32_t kFsPRoot = 2;
constexpr uint32_t kOgfHeader = 1;
constexpr uint32_t kOgfSwiData = 6;
constexpr uint32_t kOgfChildren = 9; // embedded children: no stable level IDs, rejected
constexpr uint32_t kOgfChildrenL = 10;
constexpr uint32_t kOgfSwiContainer = 20;
constexpr uint32_t kOgfGContainer = 21;
constexpr uint32_t kOgfFastPath = 22;

constexpr uint32_t kCompressMark = 0x80000000u; // CFS_CompressMark
constexpr uint32_t kXrlcVersion = 14;           // XRCL_PRODUCTION_VERSION
constexpr uint32_t kCformVersion = 4;           // CFORM_CURRENT_VERSION
constexpr uint32_t kOgfFormatVersion = 4;       // xrOGF_FormatVersion
constexpr size_t kOgfHeaderSize = 44;           // ogf_header: 4 + bbox 24 + sphere 16
constexpr size_t kPortalRecordSize = 80;        // u16 front, u16 back, Fvector[6], u32 count
constexpr uint32_t kMaxPortalVertices = 6;
constexpr size_t kCformHeaderSize = 36;         // hdrCFORM: 3 x u32 + Fbox
constexpr size_t kCformTriSize = 16;            // CDB::TRI
constexpr uint32_t kMaxDeclElements = 32;       // level_geometry::maxElements

// Visual types (Fmesh.h MT_*). Level geometry only ever carries 0,1,2,6,7,11 (and fluid 12).
constexpr uint32_t kTypeMax = 12;
constexpr uint32_t kTypeNormal = 0, kTypeHierarchy = 1, kTypeProgressive = 2, kTypeLod = 6,
                   kTypeTreeSt = 7, kTypeTreePm = 11;

// ---------------------------------------------------------------------------------------------
// Digests
// ---------------------------------------------------------------------------------------------

// FNV-1a 64: offset 14695981039346656037, prime 1099511628211 (level_catalog.h grammar).
struct Fnv1a64 {
    static constexpr uint64_t kOffsetBasis = 14695981039346656037ULL;
    static constexpr uint64_t kPrime = 1099511628211ULL;
    uint64_t state = kOffsetBasis;

    void byte(uint8_t b) {
        state ^= static_cast<uint64_t>(b);
        state *= kPrime;
    }
    void bytes(const void* data, size_t size) {
        if (!size || !data) return;
        const uint8_t* p = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i) {
            state ^= static_cast<uint64_t>(p[i]);
            state *= kPrime;
        }
    }
    // Little-endian uint32, the scalar form of every structured digest.
    void u32(uint32_t v) {
        byte(static_cast<uint8_t>(v & 0xFFu));
        byte(static_cast<uint8_t>((v >> 8) & 0xFFu));
        byte(static_cast<uint8_t>((v >> 16) & 0xFFu));
        byte(static_cast<uint8_t>((v >> 24) & 0xFFu));
    }
    // Raw float words: the IEEE-754 bit pattern as a little-endian u32.
    void f32(float f) {
        uint32_t w;
        std::memcpy(&w, &f, sizeof(w));
        u32(w);
    }
    static uint64_t of(const void* data, size_t size) {
        Fnv1a64 h;
        h.bytes(data, size);
        return h.state;
    }
};

inline std::string hex16(uint64_t v) {
    char b[17];
    std::snprintf(b, sizeof(b), "%016llx", static_cast<unsigned long long>(v));
    return std::string(b);
}

// SHA-256 (FIPS 180-4), streaming.
struct Sha256 {
    uint32_t h[8];
    uint8_t buf[64];
    size_t fill = 0;
    uint64_t total = 0;

    Sha256() {
        static const uint32_t init[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                         0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
        std::memcpy(h, init, sizeof(h));
        std::memset(buf, 0, sizeof(buf));
    }
    static uint32_t rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32u - n)); }
    void block(const uint8_t* p) {
        static const uint32_t k[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (static_cast<uint32_t>(p[i * 4]) << 24) | (static_cast<uint32_t>(p[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(p[i * 4 + 2]) << 8) | static_cast<uint32_t>(p[i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ (~e & g);
            const uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    void update(const void* data, size_t n) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        total += n;
        if (fill) {
            const size_t take = (std::min)(n, sizeof(buf) - fill);
            std::memcpy(buf + fill, p, take);
            fill += take; p += take; n -= take;
            if (fill == sizeof(buf)) { block(buf); fill = 0; }
        }
        while (n >= 64) { block(p); p += 64; n -= 64; }
        if (n) { std::memcpy(buf, p, n); fill = n; }
    }
    std::string finish() {
        const uint64_t bits = total * 8ULL;
        const uint8_t one = 0x80;
        update(&one, 1);
        const uint8_t zero = 0;
        while (fill != 56) update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
        update(len, 8);
        char out[65];
        for (int i = 0; i < 8; ++i) std::snprintf(out + i * 8, 9, "%08x", h[i]);
        return std::string(out);
    }
    static std::string of(const void* data, size_t n) {
        Sha256 s;
        s.update(data, n);
        return s.finish();
    }
};

// ---------------------------------------------------------------------------------------------
// Decoded data model (all owned)
// ---------------------------------------------------------------------------------------------

struct SourceDigest {
    uint64_t length = 0;
    uint64_t fnv = 0;
    std::string sha256;
};

// Raw D3D9 declaration element (D3DVERTEXELEMENT9): the on-disk values, not renumbered.
struct Element {
    uint16_t stream = 0, offset = 0;
    uint8_t type = 0, method = 0, usage = 0, usageIndex = 0;
};

struct VertexBuffer {
    std::vector<Element> elements; // sentinel excluded
    uint32_t stride = 0;
    uint32_t vertexCount = 0;
    std::vector<uint8_t> bytes;    // vertexCount * stride, owned
    uint64_t layoutHash = 0;
    uint64_t srcHash = 0;          // FNV of `bytes` at decode time
};

struct IndexBuffer {
    uint32_t indexCount = 0;
    std::vector<uint16_t> indices; // actual 16-bit indices, owned
    uint64_t srcHash = 0;          // FNV of the little-endian byte image at decode time
};

struct SlideWindow {
    uint32_t offset = 0;   // first index, relative to the visual's index base
    uint16_t numTris = 0;
    uint16_t numVerts = 0;
};

struct GeometryRef {
    bool valid = false;
    uint32_t vbId = kNone, ibId = kNone;
    uint32_t vBase = 0, vCount = 0, iBase = 0, iCount = 0; // element counts
};

enum class SwiSource : uint8_t { None, Inline, Global };

struct GeometrySet {
    GeometryRef ref;
    SwiSource swiSource = SwiSource::None;
    uint32_t swiId = kNone;           // global SWI table index when swiSource == Global
    std::vector<SlideWindow> windows; // resolved copy (inline or global); count = lodCount
};

struct Visual {
    uint32_t id = kNone; // chunk index
    uint32_t type = 0;
    uint32_t shaderId = 0;
    float boxMin[3] = {0, 0, 0}, boxMax[3] = {0, 0, 0};
    float sphereCenter[3] = {0, 0, 0};
    float sphereRadius = 0;
    std::vector<uint32_t> children; // visual IDs, file order (OGF_CHILDREN_L)
    GeometrySet normal;
    GeometrySet alternate;
};

struct Shader {
    std::string raw;      // "engine_shader/texture_list"; empty = reserved entry
    std::string engine;   // text before the first '/'
    std::string textures; // text after it
};

struct Sector {
    uint32_t root = kNone;
    std::vector<uint16_t> portals;
};

struct Portal {
    uint16_t front = 0, back = 0;
    uint32_t vertexCount = 0; // active vertices (<= 6)
    float vertices[kMaxPortalVertices][3] = {};
};

struct CformInfo {
    bool present = false;
    uint32_t version = 0, vertexCount = 0, faceCount = 0;
    uint32_t trailingBytes = 0;
    float aabb[6] = {0, 0, 0, 0, 0, 0};
    uint64_t structureHash = 0; // FNV over version, counts, aabb words and every triangle's vertex ids
};

struct Level {
    uint32_t xrlcVersion = 0, xrlcQuality = 0;
    SourceDigest sources[3]; // level, level.geom, level.geomx
    std::vector<Shader> shaders;
    std::vector<VertexBuffer> normalVbs, alternateVbs;
    std::vector<IndexBuffer> normalIbs, alternateIbs;
    std::vector<std::vector<SlideWindow>> globalSwis; // from level.geom
    std::vector<Visual> visuals;
    std::vector<Sector> sectors;
    std::vector<Portal> portals;
    CformInfo cform;

    // Digests (computed at decode time; recomputable from the retained data).
    uint64_t materialsHash = 0;
    uint64_t geometryHash = 0;
    uint64_t graphHash = 0;
    uint32_t normalCount = 0, alternateCount = 0, windowRefCount = 0, zeroTriWindows = 0;
    uint32_t childLinkCount = 0;
    uint32_t typeCounts[kTypeMax + 1] = {};
    // Visuals with no container geometry, or of types with no draw path in a level
    // (skeleton, particle). They keep their identity; draws of them are unsupported.
    uint32_t visualsWithoutGeometry = 0;
    uint32_t unsupportedTypeVisuals = 0;
    // Non-fatal oddities the engine tolerates (index counts not divisible by 3).
    uint32_t warnings = 0;
    std::vector<std::string> warningSamples; // first few, for the log
    uint64_t retainedBytes = 0;

    bool empty() const { return visuals.empty(); }
};

// ---------------------------------------------------------------------------------------------
// Internals
// ---------------------------------------------------------------------------------------------
namespace detail {

struct Span {
    const uint8_t* p = nullptr;
    size_t n = 0;
};
struct Chunk {
    uint32_t id = 0;
    Span data;
};

inline uint16_t ld16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
inline uint32_t ld32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
inline float ldf(const uint8_t* p) {
    const uint32_t w = ld32(p);
    float f;
    std::memcpy(&f, &w, sizeof(f));
    return f;
}

inline bool fail(std::string& err, const char* fmt, ...) {
    char buf[320];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    err = buf;
    return false;
}

// Strict top-level chunk walk: no compressed chunk, no truncated header or payload, no trailing
// bytes. (The engine tolerates a last chunk that overstates its size; shipped levels do not.)
inline bool parse_chunks(Span buf, std::vector<Chunk>& out, std::string& err, const char* what) {
    out.clear();
    size_t i = 0;
    while (i < buf.n) {
        if (buf.n - i < 8) return fail(err, "%s: truncated chunk header at %zu", what, i);
        const uint32_t id = ld32(buf.p + i);
        const uint32_t size = ld32(buf.p + i + 4);
        if (id & kCompressMark) return fail(err, "%s: compressed chunk %u at %zu is unsupported", what, id, i);
        if (static_cast<uint64_t>(size) > buf.n - i - 8)
            return fail(err, "%s: truncated chunk %u at %zu (size %u)", what, id, i, size);
        out.push_back({id, {buf.p + i + 8, size}});
        i += 8 + static_cast<size_t>(size);
    }
    return true;
}

inline bool ids_unique(const std::vector<Chunk>& c, uint32_t& dup) {
    if (c.size() < 2) return true;
    std::vector<uint32_t> ids;
    ids.reserve(c.size());
    for (const Chunk& k : c) ids.push_back(k.id);
    std::sort(ids.begin(), ids.end());
    const auto it = std::adjacent_find(ids.begin(), ids.end());
    if (it == ids.end()) return true;
    dup = *it;
    return false;
}

inline const Chunk* find(const std::vector<Chunk>& c, uint32_t id) {
    for (const Chunk& k : c)
        if (k.id == id) return &k;
    return nullptr;
}

inline bool parse_unique(Span buf, std::vector<Chunk>& out, std::string& err, const char* what) {
    if (!parse_chunks(buf, out, err, what)) return false;
    uint32_t dup = 0;
    if (!ids_unique(out, dup)) return fail(err, "%s: duplicate chunk %u", what, dup);
    return true;
}

// D3DDECLTYPE sizes for 0..16 (FLOAT1..FLOAT16_4); 17 is D3DDECLTYPE_UNUSED.
inline uint32_t type_size(uint8_t t) {
    static const uint8_t sz[17] = {4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8};
    return t < 17 ? sz[t] : 0;
}
constexpr uint32_t kUsageCount = 14; // D3DDECLUSAGE 0..13

// Layout hash over the portable numbering (type and usage shifted by +1; sentinel excluded).
inline uint64_t layout_hash(const std::vector<Element>& e) {
    Fnv1a64 h;
    for (const Element& x : e) {
        h.u32(x.stream);
        h.u32(static_cast<uint32_t>(x.type) + 1u);
        h.u32(static_cast<uint32_t>(x.usage) + 1u);
        h.u32(x.usageIndex);
        h.u32(x.method);
        h.u32(x.offset);
    }
    return h.state;
}

inline uint64_t index_hash(const std::vector<uint16_t>& idx) {
    Fnv1a64 h;
    for (uint16_t v : idx) {
        h.byte(static_cast<uint8_t>(v & 0xFFu));
        h.byte(static_cast<uint8_t>(v >> 8));
    }
    return h.state;
}

// One compact D3DVERTEXELEMENT9 array: stream 0, default method, contiguous offsets, known
// type and usage, a proper D3DDECL_END sentinel, at least one and at most 32 elements.
inline bool parse_decl(Span vb, size_t off, std::vector<Element>& elems, uint32_t& stride, size_t& consumed,
                       std::string& err) {
    elems.clear();
    stride = 0;
    for (uint32_t k = 0; k <= kMaxDeclElements; ++k) {
        const size_t at = off + static_cast<size_t>(k) * 8;
        if (at + 8 > vb.n) return fail(err, "vb decl runs past chunk end without sentinel");
        const uint8_t* q = vb.p + at;
        Element e;
        e.stream = ld16(q);
        e.offset = ld16(q + 2);
        e.type = q[4];
        e.method = q[5];
        e.usage = q[6];
        e.usageIndex = q[7];
        if (e.stream == 0xFF) {
            if (e.offset != 0 || e.type != 17 || e.method != 0 || e.usage != 0 || e.usageIndex != 0)
                return fail(err, "malformed vb decl sentinel");
            if (elems.empty()) return fail(err, "empty vb decl");
            consumed = (static_cast<size_t>(k) + 1) * 8;
            return true;
        }
        if (k == kMaxDeclElements) return fail(err, "vb decl exceeds maxElements");
        if (e.stream != 0) return fail(err, "unsupported decl stream %u", unsigned(e.stream));
        if (e.method != 0) return fail(err, "unsupported decl method %u", unsigned(e.method));
        if (e.type >= 17) return fail(err, "unknown decl type %u", unsigned(e.type));
        if (e.usage >= kUsageCount) return fail(err, "unknown decl usage %u", unsigned(e.usage));
        if (e.offset != stride) return fail(err, "non-contiguous decl offset %u != %u", unsigned(e.offset), stride);
        elems.push_back(e);
        stride += type_size(e.type);
    }
    return fail(err, "vb decl has no sentinel element");
}

// level.geom / level.geomx. `swis` is filled only when the file carries an SWIS chunk.
inline bool parse_geom(Span file, const char* name, std::vector<VertexBuffer>& vbs, std::vector<IndexBuffer>& ibs,
                       std::vector<std::vector<SlideWindow>>& swis, bool& hasSwis, std::string& err) {
    std::vector<Chunk> top;
    if (!parse_unique(file, top, err, name)) return false;
    const Chunk* vbc = find(top, kFsLVb);
    const Chunk* ibc = find(top, kFsLIb);
    if (!vbc || !ibc) return fail(err, "%s: missing VB or IB chunk", name);

    // Vertex buffers
    {
        const Span s = vbc->data;
        if (s.n < 4) return fail(err, "%s: truncated VB count", name);
        const uint32_t count = ld32(s.p);
        if (static_cast<uint64_t>(count) * 12ULL > s.n - 4) return fail(err, "%s: VB count %u exceeds chunk", name, count);
        vbs.reserve(count);
        size_t i = 4;
        for (uint32_t id = 0; id < count; ++id) {
            VertexBuffer vb;
            size_t used = 0;
            std::string derr;
            if (i + 12 > s.n) return fail(err, "%s: truncated VB %u", name, id);
            if (!parse_decl(s, i, vb.elements, vb.stride, used, derr)) return fail(err, "%s: VB %u: %s", name, id, derr.c_str());
            i += used;
            if (i + 4 > s.n) return fail(err, "%s: truncated VB %u", name, id);
            vb.vertexCount = ld32(s.p + i);
            i += 4;
            const uint64_t nbytes = static_cast<uint64_t>(vb.vertexCount) * vb.stride;
            if (nbytes > s.n - i) return fail(err, "%s: truncated VB %u data", name, id);
            vb.bytes.assign(s.p + i, s.p + i + static_cast<size_t>(nbytes));
            vb.srcHash = Fnv1a64::of(vb.bytes.data(), vb.bytes.size());
            vb.layoutHash = layout_hash(vb.elements);
            i += static_cast<size_t>(nbytes);
            vbs.push_back(static_cast<VertexBuffer&&>(vb));
        }
        if (i != s.n) return fail(err, "%s: trailing bytes in VB chunk", name);
    }
    // Index buffers
    {
        const Span s = ibc->data;
        if (s.n < 4) return fail(err, "%s: truncated IB count", name);
        const uint32_t count = ld32(s.p);
        if (static_cast<uint64_t>(count) * 4ULL > s.n - 4) return fail(err, "%s: IB count %u exceeds chunk", name, count);
        ibs.reserve(count);
        size_t i = 4;
        for (uint32_t id = 0; id < count; ++id) {
            if (i + 4 > s.n) return fail(err, "%s: truncated IB %u", name, id);
            IndexBuffer ib;
            ib.indexCount = ld32(s.p + i);
            i += 4;
            const uint64_t nbytes = static_cast<uint64_t>(ib.indexCount) * 2ULL;
            if (nbytes > s.n - i) return fail(err, "%s: truncated IB %u data", name, id);
            ib.srcHash = Fnv1a64::of(s.p + i, static_cast<size_t>(nbytes));
            ib.indices.resize(ib.indexCount);
            for (uint32_t k = 0; k < ib.indexCount; ++k) ib.indices[k] = ld16(s.p + i + static_cast<size_t>(k) * 2);
            i += static_cast<size_t>(nbytes);
            ibs.push_back(static_cast<IndexBuffer&&>(ib));
        }
        if (i != s.n) return fail(err, "%s: trailing bytes in IB chunk", name);
    }
    // Global slide-window items
    hasSwis = false;
    swis.clear();
    if (const Chunk* sc = find(top, kFsLSwis)) {
        hasSwis = true;
        const Span s = sc->data;
        if (s.n < 4) return fail(err, "%s: truncated SWIS count", name);
        const uint32_t count = ld32(s.p);
        if (static_cast<uint64_t>(count) * 20ULL > s.n - 4) return fail(err, "%s: SWIS count %u exceeds chunk", name, count);
        swis.reserve(count);
        size_t i = 4;
        for (uint32_t id = 0; id < count; ++id) {
            if (i + 20 > s.n) return fail(err, "%s: truncated SWI header", name);
            const uint32_t n = ld32(s.p + i + 16); // 16 reserved bytes, then the count
            i += 20;
            if (static_cast<uint64_t>(n) * 8ULL > s.n - i) return fail(err, "%s: truncated SWI windows", name);
            std::vector<SlideWindow> w(n);
            for (uint32_t k = 0; k < n; ++k) {
                const uint8_t* q = s.p + i + static_cast<size_t>(k) * 8;
                w[k].offset = ld32(q);
                w[k].numTris = ld16(q + 4);
                w[k].numVerts = ld16(q + 6);
            }
            i += static_cast<size_t>(n) * 8;
            swis.push_back(static_cast<std::vector<SlideWindow>&&>(w));
        }
        if (i != s.n) return fail(err, "%s: trailing bytes in SWIS chunk", name);
    }
    return true;
}

inline bool finite3(const float* f) { return std::isfinite(f[0]) && std::isfinite(f[1]) && std::isfinite(f[2]); }

inline void note_warning(Level& L, const char* fmt, ...) {
    ++L.warnings;
    if (L.warningSamples.size() >= 8) return;
    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    L.warningSamples.push_back(buf);
}

// One geometry container: either the normal set (inside the visual) or the alternate set
// (inside OGF_FASTPATH). `container` holds the sibling chunks of OGF_GCONTAINER.
inline bool parse_set(const std::vector<Chunk>& container, uint32_t visualId, const char* which,
                      const std::vector<std::vector<SlideWindow>>& swis, bool hasSwis, GeometrySet& out,
                      std::string& err) {
    const Chunk* g = find(container, kOgfGContainer);
    const Chunk* swiData = find(container, kOgfSwiData);
    const Chunk* swiCont = find(container, kOgfSwiContainer);
    if (swiData && swiCont) return fail(err, "visual %u: both SWIDATA and SWICONTAINER in %s", visualId, which);
    if (!g) {
        if (swiData || swiCont) return fail(err, "visual %u: SWI chunk without GCONTAINER in %s", visualId, which);
        return true; // leaves the set invalid
    }
    if (g->data.n != 24) return fail(err, "visual %u: bad GCONTAINER length %zu in %s", visualId, g->data.n, which);
    out.ref.valid = true;
    out.ref.vbId = ld32(g->data.p);
    out.ref.vBase = ld32(g->data.p + 4);
    out.ref.vCount = ld32(g->data.p + 8);
    out.ref.ibId = ld32(g->data.p + 12);
    out.ref.iBase = ld32(g->data.p + 16);
    out.ref.iCount = ld32(g->data.p + 20);
    if (swiData) {
        const Span s = swiData->data;
        if (s.n < 20) return fail(err, "visual %u: short SWIDATA in %s", visualId, which);
        const uint32_t n = ld32(s.p + 16);
        if (static_cast<uint64_t>(s.n) != 20ULL + static_cast<uint64_t>(n) * 8ULL)
            return fail(err, "visual %u: bad SWIDATA length in %s", visualId, which);
        out.swiSource = SwiSource::Inline;
        out.windows.resize(n);
        for (uint32_t k = 0; k < n; ++k) {
            const uint8_t* q = s.p + 20 + static_cast<size_t>(k) * 8;
            out.windows[k].offset = ld32(q);
            out.windows[k].numTris = ld16(q + 4);
            out.windows[k].numVerts = ld16(q + 6);
        }
    } else if (swiCont) {
        if (swiCont->data.n != 4) return fail(err, "visual %u: bad SWICONTAINER length %zu in %s", visualId, swiCont->data.n, which);
        const uint32_t id = ld32(swiCont->data.p);
        if (!hasSwis || id >= swis.size()) return fail(err, "visual %u: SWI id %u out of range in %s", visualId, id, which);
        out.swiSource = SwiSource::Global;
        out.swiId = id;
        out.windows = swis[id];
    }
    return true;
}

inline bool parse_visual(Span entry, uint32_t id, uint32_t shaderCount, const std::vector<std::vector<SlideWindow>>& swis,
                         bool hasSwis, Visual& v, std::string& err) {
    std::vector<Chunk> z;
    std::string cerr;
    if (!parse_unique(entry, z, cerr, "visual")) return fail(err, "visual %u: %s", id, cerr.c_str());
    const Chunk* h = find(z, kOgfHeader);
    if (!h) return fail(err, "visual %u: missing header", id);
    if (h->data.n != kOgfHeaderSize) return fail(err, "visual %u: header length %zu != %zu", id, h->data.n, kOgfHeaderSize);
    const uint8_t* q = h->data.p;
    if (q[0] != kOgfFormatVersion) return fail(err, "visual %u: format version %u", id, unsigned(q[0]));
    v.id = id;
    v.type = q[1];
    if (v.type > kTypeMax) return fail(err, "visual %u: invalid visual type %u", id, v.type);
    v.shaderId = ld16(q + 2);
    if (v.shaderId >= shaderCount) return fail(err, "visual %u: shaderId %u >= shader count %u", id, v.shaderId, shaderCount);
    for (int k = 0; k < 3; ++k) {
        v.boxMin[k] = ldf(q + 4 + 4 * k);
        v.boxMax[k] = ldf(q + 16 + 4 * k);
        v.sphereCenter[k] = ldf(q + 28 + 4 * k);
    }
    v.sphereRadius = ldf(q + 40);
    if (!finite3(v.boxMin) || !finite3(v.boxMax) || !finite3(v.sphereCenter) || !std::isfinite(v.sphereRadius))
        return fail(err, "visual %u: non-finite bounds", id);
    if (v.boxMin[0] > v.boxMax[0] || v.boxMin[1] > v.boxMax[1] || v.boxMin[2] > v.boxMax[2]) return fail(err, "visual %u: inverted bounding box", id);
    if (v.sphereRadius < 0) return fail(err, "visual %u: negative bounding radius", id);
    if (find(z, kOgfChildren)) return fail(err, "visual %u: embedded OGF_CHILDREN has no stable level IDs", id);

    // Hierarchy links: u32 count, then that many visual IDs.
    if (const Chunk* c = find(z, kOgfChildrenL)) {
        if (c->data.n < 4) return fail(err, "visual %u: short CHILDREN_L", id);
        const uint32_t n = ld32(c->data.p);
        if (static_cast<uint64_t>(c->data.n) != 4ULL + static_cast<uint64_t>(n) * 4ULL)
            return fail(err, "visual %u: bad CHILDREN_L length", id);
        v.children.resize(n);
        for (uint32_t k = 0; k < n; ++k) v.children[k] = ld32(c->data.p + 4 + static_cast<size_t>(k) * 4);
        std::vector<uint32_t> sorted = v.children;
        std::sort(sorted.begin(), sorted.end());
        if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end()) return fail(err, "visual %u: duplicate child reference", id);
    } else if (v.type == kTypeHierarchy || v.type == kTypeLod) {
        return fail(err, "visual %u: %s without CHILDREN_L", id, v.type == kTypeLod ? "LOD" : "hierarchy");
    }

    if (!parse_set(z, id, "normal", swis, hasSwis, v.normal, err)) return false;
    if (const Chunk* f = find(z, kOgfFastPath)) {
        if (!v.normal.ref.valid) return fail(err, "visual %u: FASTPATH without GCONTAINER", id);
        std::vector<Chunk> sub;
        if (!parse_unique(f->data, sub, cerr, "fastpath")) return fail(err, "visual %u: %s", id, cerr.c_str());
        if (!find(sub, kOgfGContainer)) return fail(err, "visual %u: FASTPATH without its own GCONTAINER", id);
        if (!parse_set(sub, id, "alternate", swis, hasSwis, v.alternate, err)) return false;
    }

    // Engine load paths that dereference a missing chunk.
    if (v.type == kTypeProgressive && v.normal.swiSource != SwiSource::Inline)
        return fail(err, "visual %u: progressive mesh without SWIDATA", id);
    if ((v.type == kTypeTreeSt || v.type == kTypeTreePm) && !v.normal.ref.valid)
        return fail(err, "visual %u: tree without GCONTAINER", id);
    if (v.type == kTypeTreePm && v.normal.swiSource != SwiSource::Global)
        return fail(err, "visual %u: progressive tree without SWICONTAINER", id);
    return true;
}

// Bounds and index checks of one resolved set against its containers.
inline bool check_set(const Visual& v, const GeometrySet& s, const char* which, const std::vector<VertexBuffer>& vbs,
                      const std::vector<IndexBuffer>& ibs, std::string& err) {
    if (!s.ref.valid) return true;
    const GeometryRef& r = s.ref;
    if (r.vbId >= vbs.size() || r.ibId >= ibs.size()) return fail(err, "visual %u: %s buffer id out of range", v.id, which);
    const VertexBuffer& vb = vbs[r.vbId];
    const IndexBuffer& ib = ibs[r.ibId];
    if (static_cast<uint64_t>(r.vBase) + r.vCount > vb.vertexCount) return fail(err, "visual %u: %s vertex range out of bounds", v.id, which);
    if (static_cast<uint64_t>(r.iBase) + r.iCount > ib.indexCount) return fail(err, "visual %u: %s index range out of bounds", v.id, which);
    const uint16_t* base = ib.indices.data() + r.iBase;
    if (r.iCount > 0) {
        uint16_t mx = 0;
        for (uint32_t k = 0; k < r.iCount; ++k) mx = base[k] > mx ? base[k] : mx;
        if (mx >= r.vCount) return fail(err, "visual %u: %s index >= vCount", v.id, which);
    }
    for (size_t w = 0; w < s.windows.size(); ++w) {
        const SlideWindow& sw = s.windows[w];
        const uint64_t span = static_cast<uint64_t>(sw.numTris) * 3ULL;
        if (static_cast<uint64_t>(sw.offset) + span > r.iCount)
            return fail(err, "visual %u: %s window %zu span exceeds visual iCount", v.id, which, w);
        if (sw.numVerts > r.vCount) return fail(err, "visual %u: %s window %zu nvert %u > vCount %u", v.id, which, w, unsigned(sw.numVerts), r.vCount);
        if (span) {
            uint16_t mx = 0;
            const uint16_t* seg = base + sw.offset;
            for (uint64_t k = 0; k < span; ++k) mx = seg[k] > mx ? seg[k] : mx;
            if (mx >= sw.numVerts) return fail(err, "visual %u: %s window %zu index >= nvert", v.id, which, w);
        }
    }
    return true;
}

// Hierarchy references: bounds, self reference, cycles (iterative three-colour DFS), and the
// engine's load order (a link must name an already loaded, lower-numbered visual).
inline bool check_hierarchy(const std::vector<Visual>& vis, std::string& err) {
    const size_t n = vis.size();
    for (const Visual& v : vis)
        for (uint32_t c : v.children) {
            if (c >= n) return fail(err, "visual %u: child id %u out of range (%zu visuals)", v.id, c, n);
            if (c == v.id) return fail(err, "visual %u: references itself", v.id);
        }
    std::vector<uint8_t> color(n, 0); // 0 new, 1 on stack, 2 done
    struct Frame { uint32_t node; size_t next; };
    std::vector<Frame> stack;
    for (uint32_t root = 0; root < n; ++root) {
        if (color[root]) continue;
        stack.push_back({root, 0});
        color[root] = 1;
        while (!stack.empty()) {
            Frame& f = stack.back();
            const std::vector<uint32_t>& ch = vis[f.node].children;
            if (f.next < ch.size()) {
                const uint32_t c = ch[f.next++];
                if (color[c] == 1) return fail(err, "hierarchy cycle through visual %u -> %u", f.node, c);
                if (color[c] == 0) {
                    color[c] = 1;
                    stack.push_back({c, 0});
                }
            } else {
                color[f.node] = 2;
                stack.pop_back();
            }
        }
    }
    for (const Visual& v : vis)
        for (uint32_t c : v.children)
            if (c > v.id) return fail(err, "visual %u: forward link to visual %u (engine loads children first)", v.id, c);
    return true;
}

inline void geometry_set_hash(Fnv1a64& h, const GeometrySet& g, uint32_t& setCount, uint32_t& windowRefs, uint32_t& zeroTri) {
    h.u32(g.ref.valid ? 1u : 0u);
    if (!g.ref.valid) return;
    ++setCount;
    h.u32(g.ref.vbId);
    h.u32(g.ref.vBase);
    h.u32(g.ref.vCount);
    h.u32(g.ref.ibId);
    h.u32(g.ref.iBase);
    h.u32(g.ref.iCount);
    h.u32(static_cast<uint32_t>(g.windows.size()));
    windowRefs += static_cast<uint32_t>(g.windows.size());
    for (const SlideWindow& w : g.windows) {
        h.u32(w.offset);
        h.u32(w.numTris);
        h.u32(w.numVerts);
        if (w.numTris == 0) ++zeroTri;
    }
}

// Recompute the LEVELCAT digests and counts from the retained structures.
inline void compute_geometry(Level& L) {
    Fnv1a64 mat;
    for (const Shader& s : L.shaders) {
        mat.bytes(s.raw.data(), s.raw.size());
        mat.byte(0);
    }
    L.materialsHash = mat.state;
    Fnv1a64 geo;
    uint32_t nn = 0, na = 0, wr = 0, zt = 0;
    for (const Visual& v : L.visuals) {
        geo.u32(v.id);
        geo.u32(v.type);
        geo.u32(v.shaderId);
        geometry_set_hash(geo, v.normal, nn, wr, zt);
        geometry_set_hash(geo, v.alternate, na, wr, zt);
    }
    L.geometryHash = geo.state;
    L.normalCount = nn;
    L.alternateCount = na;
    L.windowRefCount = wr;
    L.zeroTriWindows = zt;
}

// VKGRAPH structural digest (contract B): FNV-1a 64 over little-endian u32 words.
inline uint64_t compute_graph(const Level& L) {
    Fnv1a64 h;
    h.u32(static_cast<uint32_t>(L.visuals.size()));
    for (const Visual& v : L.visuals) {
        h.u32(v.id);
        h.u32(v.type);
        h.u32(v.shaderId);
        for (int k = 0; k < 3; ++k) h.f32(v.boxMin[k]);
        for (int k = 0; k < 3; ++k) h.f32(v.boxMax[k]);
        for (int k = 0; k < 3; ++k) h.f32(v.sphereCenter[k]);
        h.f32(v.sphereRadius);
        h.u32(static_cast<uint32_t>(v.children.size()));
        for (uint32_t c : v.children) h.u32(c);
    }
    h.u32(static_cast<uint32_t>(L.sectors.size()));
    for (size_t i = 0; i < L.sectors.size(); ++i) {
        const Sector& s = L.sectors[i];
        h.u32(static_cast<uint32_t>(i));
        h.u32(s.root);
        h.u32(static_cast<uint32_t>(s.portals.size()));
        for (uint16_t p : s.portals) h.u32(p);
    }
    h.u32(static_cast<uint32_t>(L.portals.size()));
    for (size_t i = 0; i < L.portals.size(); ++i) {
        const Portal& p = L.portals[i];
        h.u32(static_cast<uint32_t>(i));
        h.u32(p.front);
        h.u32(p.back);
        h.u32(p.vertexCount);
        for (uint32_t k = 0; k < p.vertexCount; ++k)
            for (int c = 0; c < 3; ++c) h.f32(p.vertices[k][c]);
    }
    return h.state;
}

inline SourceDigest digest_source(const std::vector<uint8_t>& b) {
    SourceDigest d;
    d.length = b.size();
    d.fnv = Fnv1a64::of(b.data(), b.size());
    d.sha256 = Sha256::of(b.data(), b.size());
    return d;
}

inline bool decode_impl(const std::vector<uint8_t>& level, const std::vector<uint8_t>& geom, const std::vector<uint8_t>& geomx,
                        Level& out, std::string& err) {
    if (level.empty() || geom.empty() || geomx.empty()) return fail(err, "empty level source");
    out.sources[0] = digest_source(level);
    out.sources[1] = digest_source(geom);
    out.sources[2] = digest_source(geomx);

    // ---- level.geom / level.geomx
    bool hasSwis = false, hasSwisX = false;
    std::vector<std::vector<SlideWindow>> swisX;
    if (!parse_geom({geom.data(), geom.size()}, "level.geom", out.normalVbs, out.normalIbs, out.globalSwis, hasSwis, err)) return false;
    if (!parse_geom({geomx.data(), geomx.size()}, "level.geomx", out.alternateVbs, out.alternateIbs, swisX, hasSwisX, err)) return false;

    // ---- level
    std::vector<Chunk> top;
    if (!parse_unique({level.data(), level.size()}, top, err, "level")) return false;

    const Chunk* hc = find(top, kFsLHeader);
    if (!hc || hc->data.n != 4) return fail(err, "level: missing or short header chunk");
    out.xrlcVersion = ld16(hc->data.p);
    out.xrlcQuality = ld16(hc->data.p + 2);
    if (out.xrlcVersion != kXrlcVersion) return fail(err, "level: unsupported XRLC version %u (expected %u)", out.xrlcVersion, kXrlcVersion);

    const Chunk* shc = find(top, kFsLShaders);
    const Chunk* vsc = find(top, kFsLVisuals);
    if (!shc || !vsc) return fail(err, "level: missing shaders or visuals chunk");

    // Shaders: u32 count, then that many NUL-terminated strings filling the chunk exactly.
    {
        const Span s = shc->data;
        if (s.n < 4) return fail(err, "level: truncated shaders count");
        const uint32_t count = ld32(s.p);
        if (static_cast<uint64_t>(count) > s.n - 4) return fail(err, "level: shader count %u exceeds chunk", count);
        out.shaders.reserve(count);
        size_t pos = 4;
        for (uint32_t i = 0; i < count; ++i) {
            const uint8_t* z = static_cast<const uint8_t*>(std::memchr(s.p + pos, 0, s.n - pos));
            if (!z) return fail(err, "level: shader count does not match NUL-terminated strings");
            Shader sh;
            sh.raw.assign(reinterpret_cast<const char*>(s.p + pos), static_cast<size_t>(z - (s.p + pos)));
            if (!sh.raw.empty()) {
                const size_t slash = sh.raw.find('/');
                if (slash == std::string::npos) return fail(err, "level: shader %u has no '/' between shader and texture list", i);
                sh.engine = sh.raw.substr(0, slash);
                sh.textures = sh.raw.substr(slash + 1);
            }
            pos = static_cast<size_t>(z - s.p) + 1;
            out.shaders.push_back(static_cast<Shader&&>(sh));
        }
        if (pos != s.n) return fail(err, "level: trailing bytes in shaders chunk");
    }
    const uint32_t shaderCount = static_cast<uint32_t>(out.shaders.size());

    // Visuals
    {
        std::vector<Chunk> vc;
        if (!parse_unique(vsc->data, vc, err, "level visuals")) return false;
        if (vc.empty()) return fail(err, "level: no visuals");
        std::vector<Span> byId(vc.size());
        std::vector<uint8_t> seen(vc.size(), 0);
        for (const Chunk& c : vc) {
            if (c.id >= vc.size()) return fail(err, "level: visual chunk indices not contiguous from 0");
            byId[c.id] = c.data;
            seen[c.id] = 1;
        }
        for (uint8_t sflag : seen)
            if (!sflag) return fail(err, "level: visual chunk indices not contiguous from 0");
        out.visuals.resize(vc.size());
        for (uint32_t i = 0; i < vc.size(); ++i)
            if (!parse_visual(byId[i], i, shaderCount, out.globalSwis, hasSwis, out.visuals[i], err)) return false;
        for (const Visual& v : out.visuals) {
            ++out.typeCounts[v.type];
            out.childLinkCount += static_cast<uint32_t>(v.children.size());
            if (v.type == 3 || v.type == 4 || v.type == 5 || v.type == 8 || v.type == 9 || v.type == 10) ++out.unsupportedTypeVisuals;
            if (!v.normal.ref.valid && !v.alternate.ref.valid && v.type != kTypeHierarchy && v.type != kTypeLod) ++out.visualsWithoutGeometry;
            if (v.normal.ref.valid && v.normal.ref.iCount % 3 != 0) note_warning(out, "visual %u: normal iCount %u not divisible by 3", v.id, v.normal.ref.iCount);
            if (v.alternate.ref.valid && v.alternate.ref.iCount % 3 != 0) note_warning(out, "visual %u: alternate iCount %u not divisible by 3", v.id, v.alternate.ref.iCount);
        }
    }
    for (const Visual& v : out.visuals) {
        if (!check_set(v, v.normal, "normal", out.normalVbs, out.normalIbs, err)) return false;
        if (!check_set(v, v.alternate, "alternate", out.alternateVbs, out.alternateIbs, err)) return false;
    }
    if (!check_hierarchy(out.visuals, err)) return false;

    // Portals (optional): array of 80-byte records.
    {
        const Chunk* pc = find(top, kFsLPortals);
        if (!pc) return fail(err, "level: missing portals chunk");
        if (pc->data.n % kPortalRecordSize != 0) return fail(err, "level: portals chunk size %zu not a multiple of %zu", pc->data.n, kPortalRecordSize);
        const size_t n = pc->data.n / kPortalRecordSize;
        if (n > 0x10000) return fail(err, "level: %zu portals exceed the 16-bit portal id range", n);
        out.portals.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const uint8_t* q = pc->data.p + i * kPortalRecordSize;
            Portal& p = out.portals[i];
            p.front = ld16(q);
            p.back = ld16(q + 2);
            p.vertexCount = ld32(q + 76);
            if (p.vertexCount < 3 || p.vertexCount > kMaxPortalVertices) return fail(err, "portal %zu: active vertex count %u outside 3..%u", i, p.vertexCount, kMaxPortalVertices);
            if (p.front == p.back) return fail(err, "portal %zu: front and back sectors are identical (%u)", i, unsigned(p.front));
            for (uint32_t k = 0; k < kMaxPortalVertices; ++k)
                for (int c = 0; c < 3; ++c) p.vertices[k][c] = ldf(q + 4 + k * 12 + c * 4);
            for (uint32_t k = 0; k < p.vertexCount; ++k)
                if (!finite3(p.vertices[k])) return fail(err, "portal %zu: non-finite vertex %u", i, k);
        }
    }

    // Sectors: sub-chunks 0..n-1, each with an optional u16 portal list and a 4-byte root.
    {
        const Chunk* sc = find(top, kFsLSectors);
        if (!sc) return fail(err, "level: missing sectors chunk");
        std::vector<Chunk> sec;
        if (!parse_unique(sc->data, sec, err, "level sectors")) return false;
        if (sec.empty()) return fail(err, "level: no sectors");
        std::vector<Span> byId(sec.size());
        std::vector<uint8_t> seen(sec.size(), 0);
        for (const Chunk& c : sec) {
            if (c.id >= sec.size()) return fail(err, "level: sector chunk indices not contiguous from 0");
            byId[c.id] = c.data;
            seen[c.id] = 1;
        }
        for (uint8_t sflag : seen)
            if (!sflag) return fail(err, "level: sector chunk indices not contiguous from 0");
        out.sectors.resize(sec.size());
        for (uint32_t i = 0; i < sec.size(); ++i) {
            std::vector<Chunk> sub;
            std::string cerr;
            if (!parse_unique(byId[i], sub, cerr, "sector")) return fail(err, "sector %u: %s", i, cerr.c_str());
            Sector& s = out.sectors[i];
            const Chunk* root = find(sub, kFsPRoot);
            if (!root || root->data.n != 4) return fail(err, "sector %u: missing or bad root chunk", i);
            s.root = ld32(root->data.p);
            if (s.root >= out.visuals.size()) return fail(err, "sector %u: root %u out of range", i, s.root);
            {
                const Chunk* pl = find(sub, kFsPPortals);
                if (!pl) return fail(err, "sector %u: missing portal list", i);
                if (pl->data.n & 1) return fail(err, "sector %u: odd portal list size", i);
                s.portals.resize(pl->data.n / 2);
                for (size_t k = 0; k < s.portals.size(); ++k) {
                    s.portals[k] = ld16(pl->data.p + k * 2);
                    if (s.portals[k] >= out.portals.size()) return fail(err, "sector %u: portal id %u out of range (%zu portals)", i, unsigned(s.portals[k]), out.portals.size());
                }
                std::vector<uint16_t> sorted = s.portals;
                std::sort(sorted.begin(), sorted.end());
                if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end()) return fail(err, "sector %u: duplicate portal reference", i);
            }
        }
        for (size_t i = 0; i < out.portals.size(); ++i) {
            const Portal& p = out.portals[i];
            if (p.front >= out.sectors.size() || p.back >= out.sectors.size())
                return fail(err, "portal %zu: sector link %u/%u out of range (%zu sectors)", i, unsigned(p.front), unsigned(p.back), out.sectors.size());
        }
        // Adjacency must be exact in both directions: every listed portal touches the listing
        // sector, and every portal is listed by both of its sectors.
        std::vector<uint8_t> listed(out.portals.size(), 0); // bit 0: front sector lists it, bit 1: back
        for (size_t i = 0; i < out.sectors.size(); ++i)
            for (uint16_t pid : out.sectors[i].portals) {
                const Portal& p = out.portals[pid];
                if (p.front != i && p.back != i) return fail(err, "sector %zu: portal %u is not incident (endpoints %u, %u)", i, unsigned(pid), unsigned(p.front), unsigned(p.back));
                listed[pid] |= (p.front == i) ? 1 : 2;
            }
        for (size_t i = 0; i < out.portals.size(); ++i) {
            if (!(listed[i] & 1)) return fail(err, "portal %zu: missing from front sector %u portal list", i, unsigned(out.portals[i].front));
            if (!(listed[i] & 2)) return fail(err, "portal %zu: missing from back sector %u portal list", i, unsigned(out.portals[i].back));
        }
    }

    compute_geometry(out);
    out.graphHash = compute_graph(out);

    uint64_t bytes = 0;
    for (const auto* set : {&out.normalVbs, &out.alternateVbs})
        for (const VertexBuffer& b : *set) bytes += b.bytes.size();
    for (const auto* set : {&out.normalIbs, &out.alternateIbs})
        for (const IndexBuffer& b : *set) bytes += static_cast<uint64_t>(b.indices.size()) * 2ULL;
    out.retainedBytes = bytes;
    return true;
}

} // namespace detail

// ---------------------------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------------------------

// Decode the three level files. On failure `out` is cleared and `error` says why. Never throws.
inline bool decode(const std::vector<uint8_t>& level, const std::vector<uint8_t>& geom, const std::vector<uint8_t>& geomx, Level& out,
                   std::string& error) {
    out = Level();
    error.clear();
    bool ok = false;
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    // The engine builds this code without C++ exceptions; there an allocation failure ends in the
    // STL's abort handler instead. Malformed data never reaches either path: every count is
    // checked against the remaining bytes before anything is allocated.
    try {
        ok = detail::decode_impl(level, geom, geomx, out, error);
    } catch (const std::exception& e) {
        ok = detail::fail(error, "decode exception: %s", e.what());
    } catch (...) {
        ok = detail::fail(error, "decode exception");
    }
#else
    ok = detail::decode_impl(level, geom, geomx, out, error);
#endif
    if (!ok) {
        const std::string keep = error;
        out = Level();
        error = keep;
    }
    return ok;
}

// Validate level.cform (separate from the render data): version, counts against the file size,
// finite bounds and every triangle vertex id below the vertex count.
inline bool decode_cform(const std::vector<uint8_t>& file, CformInfo& out, std::string& error) {
    out = CformInfo();
    error.clear();
    {
        if (file.size() < kCformHeaderSize) return detail::fail(error, "cform: file shorter than its header (%zu bytes)", file.size());
        const uint8_t* p = file.data();
        out.version = detail::ld32(p);
        out.vertexCount = detail::ld32(p + 4);
        out.faceCount = detail::ld32(p + 8);
        for (int k = 0; k < 6; ++k) out.aabb[k] = detail::ldf(p + 12 + 4 * k);
        if (out.version != kCformVersion) return detail::fail(error, "cform: version %u (expected %u)", out.version, kCformVersion);
        const uint64_t need = kCformHeaderSize + static_cast<uint64_t>(out.vertexCount) * 12ULL + static_cast<uint64_t>(out.faceCount) * kCformTriSize;
        if (need > file.size()) return detail::fail(error, "cform: counts need %llu bytes, file has %zu", static_cast<unsigned long long>(need), file.size());
        out.trailingBytes = static_cast<uint32_t>((std::min<uint64_t>)(file.size() - need, 0xFFFFFFFFu));
        for (int k = 0; k < 6; ++k)
            if (!std::isfinite(out.aabb[k])) return detail::fail(error, "cform: non-finite bounds");
        Fnv1a64 h;
        h.u32(out.version);
        h.u32(out.vertexCount);
        h.u32(out.faceCount);
        for (int k = 0; k < 6; ++k) h.f32(out.aabb[k]);
        const uint8_t* verts = p + kCformHeaderSize;
        for (uint32_t i = 0; i < out.vertexCount; ++i)
            for (int c = 0; c < 3; ++c)
                if (!std::isfinite(detail::ldf(verts + static_cast<size_t>(i) * 12 + c * 4))) return detail::fail(error, "cform: non-finite vertex %u", i);
        const uint8_t* tris = verts + static_cast<size_t>(out.vertexCount) * 12;
        for (uint32_t i = 0; i < out.faceCount; ++i) {
            const uint8_t* t = tris + static_cast<size_t>(i) * kCformTriSize;
            for (int c = 0; c < 3; ++c) {
                const uint32_t v = detail::ld32(t + 4 * c);
                if (v >= out.vertexCount) return detail::fail(error, "cform: triangle %u vertex id %u >= %u", i, v, out.vertexCount);
                h.u32(v);
            }
        }
        out.structureHash = h.state;
        out.present = true;
        return true;
    }
}

// Proves the Level owns its bytes: recompute every buffer hash and the structural digests from
// the retained data alone. Call after the source buffers are gone.
inline bool verify_retained(const Level& L, std::string& error) {
    error.clear();
    for (int set = 0; set < 2; ++set) {
        const std::vector<VertexBuffer>& vbs = set ? L.alternateVbs : L.normalVbs;
        const std::vector<IndexBuffer>& ibs = set ? L.alternateIbs : L.normalIbs;
        for (size_t i = 0; i < vbs.size(); ++i) {
            const VertexBuffer& b = vbs[i];
            if (b.bytes.size() != static_cast<uint64_t>(b.vertexCount) * b.stride) return detail::fail(error, "%cv %zu: size mismatch", set ? 'x' : 'n', i);
            if (Fnv1a64::of(b.bytes.data(), b.bytes.size()) != b.srcHash) return detail::fail(error, "%cv %zu: retained bytes changed", set ? 'x' : 'n', i);
            if (detail::layout_hash(b.elements) != b.layoutHash) return detail::fail(error, "%cv %zu: layout changed", set ? 'x' : 'n', i);
        }
        for (size_t i = 0; i < ibs.size(); ++i) {
            const IndexBuffer& b = ibs[i];
            if (b.indices.size() != b.indexCount) return detail::fail(error, "%ci %zu: size mismatch", set ? 'x' : 'n', i);
            if (detail::index_hash(b.indices) != b.srcHash) return detail::fail(error, "%ci %zu: retained indices changed", set ? 'x' : 'n', i);
        }
    }
    Level t;
    t.shaders = L.shaders;
    t.visuals = L.visuals;
    t.sectors = L.sectors;
    t.portals = L.portals;
    detail::compute_geometry(t);
    if (t.materialsHash != L.materialsHash || t.geometryHash != L.geometryHash) return detail::fail(error, "retained structures no longer match their digests");
    if (detail::compute_graph(L) != L.graphHash) return detail::fail(error, "retained graph no longer matches its digest");
    return true;
}

// ---------------------------------------------------------------------------------------------
// Command-line helpers for the engine adapter (kept here so they are testable without the engine)
// ---------------------------------------------------------------------------------------------
namespace cli {

// Same token rule as the flag lambda in WinMain: whole token, delimited by blanks or the end.
inline bool hasFlag(const char* cmd, const char* key) {
    const size_t klen = strlen(key);
    for (const char* p = cmd; (p = strstr(p, key)) != nullptr; ++p) {
        const char end = p[klen];
        if ((p == cmd || p[-1] == ' ' || p[-1] == '\t') && (!end || end == ' ' || end == '\t')) return true;
    }
    return false;
}

// The token that follows `key`. Empty when absent or when it looks like another switch.
inline std::string argAfter(const char* cmd, const char* key) {
    const size_t klen = strlen(key);
    for (const char* p = cmd; (p = strstr(p, key)) != nullptr; ++p) {
        const char end = p[klen];
        if (!((p == cmd || p[-1] == ' ' || p[-1] == '\t') && (!end || end == ' ' || end == '\t'))) continue;
        const char* q = p + klen;
        while (*q == ' ' || *q == '\t') ++q;
        const char* e = q;
        while (*e && *e != ' ' && *e != '\t') ++e;
        std::string v(q, e);
        if (!v.empty() && v[0] == '-') return std::string();
        return v;
    }
    return std::string();
}

// A level folder name: letters, digits, '_' and '-' only. No separators, drive, dots or quotes.
inline bool validName(const std::string& n) {
    if (n.empty() || n.size() > 63) return false;
    for (char c : n) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

// Switches that start a game, pick a renderer or enter the yard. The probe never runs with them.
inline bool conflictingSwitch(const char* cmd, const char** which) {
    static const char* const bad[] = {"-start", "-load", "-r4", "-r5", "-r5_native", "-renderer_r5_vk", "-r5_yard", "-level_catalog"};
    for (const char* k : bad)
        if (hasFlag(cmd, k)) {
            *which = k;
            return true;
        }
    return false;
}

} // namespace cli

// ---------------------------------------------------------------------------------------------
// Log records
// ---------------------------------------------------------------------------------------------

// The R4-mode LEVELCAT records exactly as tools/renderer_research/level_catalog/level_catalog.py
// validates them: begin native=0, buffers nv, ni, xv, xi with ascending ids, then ready. The
// closing "LEVELCAT unload" belongs to level unload (see levelcat_unload()).
inline std::vector<std::string> levelcat_records(const Level& L) {
    std::vector<std::string> r;
    char b[256];
    r.push_back("LEVELCAT begin native=0");
    for (int set = 0; set < 2; ++set) {
        const std::vector<VertexBuffer>& vbs = set ? L.alternateVbs : L.normalVbs;
        const std::vector<IndexBuffer>& ibs = set ? L.alternateIbs : L.normalIbs;
        const char c = set ? 'x' : 'n';
        for (size_t i = 0; i < vbs.size(); ++i) {
            const VertexBuffer& v = vbs[i];
            std::snprintf(b, sizeof(b), "LEVELCAT buffer %c v %zu %u %u %s %s -", c, i, v.vertexCount, v.stride, hex16(v.layoutHash).c_str(), hex16(v.srcHash).c_str());
            r.push_back(b);
        }
        for (size_t i = 0; i < ibs.size(); ++i) {
            std::snprintf(b, sizeof(b), "LEVELCAT buffer %c i %zu %u 2 - %s -", c, i, ibs[i].indexCount, hex16(ibs[i].srcHash).c_str());
            r.push_back(b);
        }
    }
    std::snprintf(b, sizeof(b), "LEVELCAT ready shaders=%u visuals=%u normal=%u alternate=%u windows=%u materials=%s geometry=%s",
                  static_cast<unsigned>(L.shaders.size()), static_cast<unsigned>(L.visuals.size()), L.normalCount, L.alternateCount,
                  L.windowRefCount, hex16(L.materialsHash).c_str(), hex16(L.geometryHash).c_str());
    r.push_back(b);
    return r;
}

inline const char* levelcat_unload() { return "LEVELCAT unload"; }

// Contract B: 'VKGRAPH visuals=N children=N sectors=N portals=N graph=hhhhhhhhhhhhhhhh'.
inline std::string vkgraph_line(const Level& L) {
    char b[200];
    std::snprintf(b, sizeof(b), "VKGRAPH visuals=%u children=%u sectors=%u portals=%u graph=%s", static_cast<unsigned>(L.visuals.size()),
                  L.childLinkCount, static_cast<unsigned>(L.sectors.size()), static_cast<unsigned>(L.portals.size()), hex16(L.graphHash).c_str());
    return std::string(b);
}

// Empty when two decodes agree on every digest, count and source identity.
inline std::string compare_levels(const Level& a, const Level& b) {
    for (int i = 0; i < 3; ++i)
        if (a.sources[i].length != b.sources[i].length || a.sources[i].fnv != b.sources[i].fnv || a.sources[i].sha256 != b.sources[i].sha256)
            return std::string("source ") + std::to_string(i) + " identity differs";
    if (a.shaders.size() != b.shaders.size() || a.visuals.size() != b.visuals.size() || a.sectors.size() != b.sectors.size() || a.portals.size() != b.portals.size())
        return "table sizes differ";
    if (levelcat_records(a) != levelcat_records(b)) return "LEVELCAT records differ";
    if (vkgraph_line(a) != vkgraph_line(b)) return "VKGRAPH differs";
    if (a.warnings != b.warnings || a.retainedBytes != b.retainedBytes) return "warning or retained size differs";
    return std::string();
}

// Compact record of one complete load pass: everything the repeat check compares, none of the
// bulk data. The adapter keeps this after releasing the first Level, so unload is real.
struct PassSummary {
    SourceDigest sources[4]; // level, level.geom, level.geomx, level.cform (digests of the bytes read)
    uint64_t retainedBytes = 0;
    uint32_t warnings = 0;
    std::vector<std::string> warningSamples;
    std::vector<std::string> markers; // the LEVELCAT begin..ready records
    std::string graphLine;            // the VKGRAPH line
    uint64_t materialsHash = 0, geometryHash = 0, graphHash = 0;
    uint32_t cformVersion = 0, cformVertices = 0, cformFaces = 0, cformTrailing = 0;
    uint64_t cformStructure = 0;
    uint32_t typeCounts[kTypeMax + 1] = {};
    uint32_t unsupportedTypeVisuals = 0, visualsWithoutGeometry = 0;
};

inline PassSummary summarize(const Level& L, const CformInfo& C, const SourceDigest (&sources)[4]) {
    PassSummary s;
    for (int i = 0; i < 4; ++i) s.sources[i] = sources[i];
    s.retainedBytes = L.retainedBytes;
    s.warnings = L.warnings;
    s.warningSamples = L.warningSamples;
    s.markers = levelcat_records(L);
    s.graphLine = vkgraph_line(L);
    s.materialsHash = L.materialsHash;
    s.geometryHash = L.geometryHash;
    s.graphHash = L.graphHash;
    s.cformVersion = C.version;
    s.cformVertices = C.vertexCount;
    s.cformFaces = C.faceCount;
    s.cformTrailing = C.trailingBytes;
    s.cformStructure = C.structureHash;
    for (uint32_t i = 0; i <= kTypeMax; ++i) s.typeCounts[i] = L.typeCounts[i];
    s.unsupportedTypeVisuals = L.unsupportedTypeVisuals;
    s.visualsWithoutGeometry = L.visualsWithoutGeometry;
    return s;
}

// Empty when two passes agree on all four source digests (length, FNV, SHA-256), retained
// bytes, warnings, every marker string, the graph line, geometry/materials/graph hashes, the
// cform structure and the type census.
inline std::string compare_summaries(const PassSummary& a, const PassSummary& b) {
    static const char* const names[4] = {"level", "level.geom", "level.geomx", "level.cform"};
    for (int i = 0; i < 4; ++i)
        if (a.sources[i].length != b.sources[i].length || a.sources[i].fnv != b.sources[i].fnv || a.sources[i].sha256 != b.sources[i].sha256)
            return std::string("source ") + names[i] + " identity differs";
    if (a.retainedBytes != b.retainedBytes) return "retained bytes differ";
    if (a.warnings != b.warnings || a.warningSamples != b.warningSamples) return "warnings differ";
    if (a.markers != b.markers) return "LEVELCAT records differ";
    if (a.graphLine != b.graphLine) return "VKGRAPH differs";
    if (a.materialsHash != b.materialsHash || a.geometryHash != b.geometryHash || a.graphHash != b.graphHash) return "materials, geometry or graph hash differs";
    if (a.cformVersion != b.cformVersion || a.cformVertices != b.cformVertices || a.cformFaces != b.cformFaces || a.cformTrailing != b.cformTrailing ||
        a.cformStructure != b.cformStructure)
        return "cform differs";
    for (uint32_t i = 0; i <= kTypeMax; ++i)
        if (a.typeCounts[i] != b.typeCounts[i]) return "visual type census differs";
    if (a.unsupportedTypeVisuals != b.unsupportedTypeVisuals || a.visualsWithoutGeometry != b.visualsWithoutGeometry) return "coverage counts differ";
    return std::string();
}

} // namespace level_reader
