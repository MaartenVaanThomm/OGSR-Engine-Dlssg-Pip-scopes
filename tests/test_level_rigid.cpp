#include "mini_test.h"

#include "../ogsr_engine/Include/level_rigid.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

// CPU-only tests for the portable rigid draw stream (ogsr_engine/Include/level_rigid.h):
// modelHash, meshHash, validate, the 46-word receipt/digest and the History
// continuity rules (first frame, consecutive device frames, key changes per
// field (lifetime, bone, mesh), window-only switches with unchanged geometry,
// gaps, non-increasing frames, generation regression, PiP isolation, occlusion
// by an active empty stream, clear and rejected frames). No engine, D3D, device
// or game state involved. Hashes and receipts are recomputed independently here.
// Author: OpenRouter Recursive Flint v1.1 Free (draft)
// Fixes and added history coverage: DeepSeek V4.1 Flash 1017

namespace
{
using level_rigid::Draw;
using level_rigid::History;
using level_rigid::Stream;
using level_rigid::Vertex;

// --- independent FNV-1a 64 / float-bit reference ---

constexpr uint64_t kRefOffsetBasis = 14695981039346656037ULL;
constexpr uint64_t kRefPrime = 1099511628211ULL;

uint64_t RefFnv1a64(const void* data, size_t size)
{
    uint64_t state = kRefOffsetBasis;
    if (size == 0 || data == nullptr)
        return state;
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i)
    {
        state ^= static_cast<uint64_t>(bytes[i]);
        state *= kRefPrime;
    }
    return state;
}

void RefFnv1a64Word(uint64_t& state, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
    {
        state ^= static_cast<uint64_t>((v >> (8 * i)) & 0xFFu);
        state *= kRefPrime;
    }
}

uint64_t RefDigest(const std::vector<uint32_t>& words)
{
    uint64_t state = kRefOffsetBasis;
    for (uint32_t word : words)
        RefFnv1a64Word(state, word);
    return state;
}

uint64_t RefMeshHash(const Draw& d)
{
    uint64_t state = kRefOffsetBasis;
    auto mixFloat = [&state](float v) {
        uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof(bits));
        for (int i = 0; i < 4; ++i)
        {
            state ^= static_cast<uint64_t>((bits >> (8 * i)) & 0xFFu);
            state *= kRefPrime;
        }
    };
    for (const Vertex& v : d.vb)
    {
        for (uint32_t i = 0; i < 3u; ++i)
            mixFloat(v.position[i]);
        for (uint32_t i = 0; i < 3u; ++i)
            mixFloat(v.normal[i]);
    }
    for (const uint16_t index : d.ib)
    {
        for (uint32_t i = 0; i < 2u; ++i)
        {
            state ^= static_cast<uint64_t>((index >> (8 * i)) & 0xFFu);
            state *= kRefPrime;
        }
    }
    return state;
}

uint32_t FloatBits(float v)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

bool SameMatrix(const float a[16], const float b[16])
{
    return std::memcmp(a, b, 16 * sizeof(float)) == 0;
}

void MakeMatrix(float m[16], float x)
{
    for (uint32_t i = 0; i < 16u; ++i)
        m[i] = 0.0f;
    m[0] = x;
    m[15] = 1.0f;
}

void FillVertex(Vertex& v)
{
    v.position[0] = 1.0f;
    v.position[1] = 2.0f;
    v.position[2] = 3.0f;
    v.normal[0] = 0.0f;
    v.normal[1] = 0.0f;
    v.normal[2] = 1.0f;
}

// Builds a draw with the identity fields, count indices below vertices and an
// affine row-major world/previous matrix; mesh is computed last.
Draw MakeDraw(uint32_t object, uint32_t lifetime, const char* model, uint32_t child, uint32_t bone,
              uint32_t first, uint32_t count, uint32_t vertices, float worldX, float prevX, bool history)
{
    Draw d{};
    d.object = object;
    d.lifetime = lifetime;
    d.model = level_rigid::modelHash(model);
    d.child = child;
    d.bone = bone;
    d.first = first;
    d.count = count;
    d.vertices = vertices;
    d.vb.resize(vertices);
    for (uint32_t i = 0; i < vertices; ++i)
        FillVertex(d.vb[i]);
    d.ib.resize(count);
    for (uint32_t i = 0; i < count; ++i)
        d.ib[i] = static_cast<uint16_t>(vertices == 0 ? 0u : (i % vertices));
    MakeMatrix(d.world, worldX);
    MakeMatrix(d.previous, prevX);
    d.history = history;
    d.mesh = level_rigid::meshHash(d);
    return d;
}

Stream MakeStream(uint32_t generation, std::vector<Draw> draws, bool active)
{
    Stream s;
    s.active = active;
    s.generation = generation;
    s.draws = std::move(draws);
    return s;
}

// Independent 46-word receipt layout: ordinal, object, lifetime, modelLo,
// modelHi, child, bone, meshLo, meshHi, first, count, vertices, history,
// generation, world[16], previous[16] float bits.
std::vector<uint32_t> ExpectedReceipt(const Stream& s)
{
    std::vector<uint32_t> words;
    uint32_t ordinal = 0;
    for (const Draw& d : s.draws)
    {
        words.push_back(ordinal);
        ++ordinal;
        words.push_back(d.object);
        words.push_back(d.lifetime);
        words.push_back(static_cast<uint32_t>(d.model & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(d.model >> 32));
        words.push_back(d.child);
        words.push_back(d.bone);
        words.push_back(static_cast<uint32_t>(d.mesh & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(d.mesh >> 32));
        words.push_back(d.first);
        words.push_back(d.count);
        words.push_back(d.vertices);
        words.push_back(d.history ? 1u : 0u);
        words.push_back(s.generation);
        for (uint32_t i = 0; i < 16u; ++i)
            words.push_back(FloatBits(d.world[i]));
        for (uint32_t i = 0; i < 16u; ++i)
            words.push_back(FloatBits(d.previous[i]));
    }
    return words;
}

// A tweaked base draw must fail validate (one bad range/data rule each).
template <class Tweak>
void ExpectInvalidDraw(Tweak tweak)
{
    Draw d = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    tweak(d);
    Stream s = MakeStream(1, {d}, true);
    CHECK(!level_rigid::validate(s));
}

TEST(LevelRigid, ModelHashRules)
{
    CHECK_EQ(level_rigid::modelHash(nullptr), 0ull);
    CHECK_EQ(level_rigid::modelHash(""), 0ull);
    CHECK_EQ(level_rigid::modelHash("mat"), RefFnv1a64("mat", 3));
    CHECK_EQ(level_rigid::modelHash("a:b"), RefFnv1a64("a:b", 3));
    CHECK_EQ(level_rigid::modelHash("ab"), RefFnv1a64("ab", 2));
    CHECK(level_rigid::modelHash("ab") != level_rigid::modelHash("abc"));
}

TEST(LevelRigid, MeshHashMatchesIndependentFnv)
{
    Draw d = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 2, 1.0f, 1.0f, false);
    CHECK_EQ(level_rigid::meshHash(d), RefMeshHash(d));
    CHECK_EQ(d.mesh, RefMeshHash(d));
    // Buffers beyond the selected window are hashed too.
    Draw e = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    e.vb.resize(2);
    e.ib.resize(5);
    e.mesh = level_rigid::meshHash(e);
    CHECK_EQ(level_rigid::meshHash(e), RefMeshHash(e));
    Draw empty{};
    CHECK_EQ(level_rigid::meshHash(empty), kRefOffsetBasis);
}

TEST(LevelRigid, ValidateStreamActiveAndInactive)
{
    Stream s{};
    CHECK(level_rigid::validate(s));
    Stream inactiveGen{};
    inactiveGen.generation = 1;
    CHECK(!level_rigid::validate(inactiveGen));
    Stream inactiveDraws{};
    inactiveDraws.draws.push_back(MakeDraw(1, 1, "mat", 0, 0, 0, 3, 1, 1.0f, 1.0f, false));
    CHECK(!level_rigid::validate(inactiveDraws));
    Stream activeEmpty{};
    activeEmpty.active = true;
    activeEmpty.generation = 1;
    CHECK(level_rigid::validate(activeEmpty));
    Stream activeGen0{};
    activeGen0.active = true;
    CHECK(!level_rigid::validate(activeGen0));
    Stream activeGood{};
    activeGood.active = true;
    activeGood.generation = 1;
    activeGood.draws.push_back(MakeDraw(1, 1, "mat", 0, 0, 0, 3, 1, 1.0f, 1.0f, false));
    CHECK(level_rigid::validate(activeGood));
}

TEST(LevelRigid, ValidateDrawRangeRules)
{
    ExpectInvalidDraw([](Draw& d) { d.object = 65535u; });
    ExpectInvalidDraw([](Draw& d) { d.child = 65535u; });
    ExpectInvalidDraw([](Draw& d) { d.bone = 65535u; });
    ExpectInvalidDraw([](Draw& d) { d.lifetime = 0u; });
    ExpectInvalidDraw([](Draw& d) { d.model = 0ull; });
    ExpectInvalidDraw([](Draw& d) { d.mesh = d.mesh + 1ull; });
    ExpectInvalidDraw([](Draw& d) { d.vertices = 0u; });
    ExpectInvalidDraw([](Draw& d) { d.vertices = static_cast<uint32_t>(d.vb.size()) + 1u; });
    ExpectInvalidDraw([](Draw& d) { d.count = 0u; });
    ExpectInvalidDraw([](Draw& d) { d.count = 2u; });
    ExpectInvalidDraw([](Draw& d) { d.first = 1u; });
    ExpectInvalidDraw([](Draw& d) { d.ib[0] = static_cast<uint16_t>(d.vertices); d.mesh = level_rigid::meshHash(d); });
    Draw d = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s = MakeStream(1, {d}, true);
    CHECK(level_rigid::validate(s));
}

TEST(LevelRigid, ValidateVertexDataRules)
{
    Draw d = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    d.vb[0].position[0] = std::numeric_limits<float>::quiet_NaN();
    d.mesh = level_rigid::meshHash(d);
    Stream s = MakeStream(1, {d}, true);
    CHECK(!level_rigid::validate(s));
    Draw e = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    e.vb[0].normal[1] = std::numeric_limits<float>::infinity();
    e.mesh = level_rigid::meshHash(e);
    Stream s2 = MakeStream(1, {e}, true);
    CHECK(!level_rigid::validate(s2));
}

TEST(LevelRigid, ValidateMatrixRules)
{
    Draw d = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    d.world[0] = std::numeric_limits<float>::quiet_NaN();
    Stream s = MakeStream(1, {d}, true);
    CHECK(!level_rigid::validate(s));
    Draw e = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    e.world[3] = 1.0f;
    Stream s2 = MakeStream(1, {e}, true);
    CHECK(!level_rigid::validate(s2));
    Draw f = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    f.world[15] = 0.0f;
    Stream s3 = MakeStream(1, {f}, true);
    CHECK(!level_rigid::validate(s3));
    Draw g = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    g.previous[0] = std::numeric_limits<float>::infinity();
    Stream s4 = MakeStream(1, {g}, true);
    CHECK(!level_rigid::validate(s4));
    Draw h = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    h.previous[5] = 5.0f;
    Stream s5 = MakeStream(1, {h}, true);
    CHECK(!level_rigid::validate(s5));
    // history=true allows previous != world (still finite and affine)
    Draw k = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 5.0f, true);
    Stream s6 = MakeStream(1, {k}, true);
    CHECK(level_rigid::validate(s6));
}

TEST(LevelRigid, ValidateDuplicateKeyRules)
{
    Draw a = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    // same (object,lifetime,model,child), different bone: still a duplicate
    // tuple and must be rejected (bone is not part of the tuple)
    Draw b = MakeDraw(1, 2, "mat", 3, 5, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s = MakeStream(1, {a, b}, true);
    CHECK(!level_rigid::validate(s));
    // different model: allowed
    Draw c = MakeDraw(1, 2, "mat2", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s2 = MakeStream(1, {a, c}, true);
    CHECK(level_rigid::validate(s2));
    // different child: allowed
    Draw d = MakeDraw(1, 2, "mat", 9, 4, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s3 = MakeStream(1, {a, d}, true);
    CHECK(level_rigid::validate(s3));
    // true duplicate: same object,lifetime,model,child
    Draw e = MakeDraw(1, 2, "mat", 3, 4, 0, 3, 1, 9.0f, 9.0f, false);
    Stream s4 = MakeStream(1, {a, e}, true);
    CHECK(!level_rigid::validate(s4));
}

TEST(LevelRigid, ValidateMaxDraws)
{
    std::vector<Draw> draws;
    for (uint32_t i = 0; i < 4096u; ++i)
        draws.push_back(MakeDraw(i, 1, "mat", i, 0, 0, 3, 1, 1.0f, 1.0f, false));
    Stream s = MakeStream(1, draws, true);
    CHECK(level_rigid::validate(s));
    std::vector<Draw> big;
    for (uint32_t i = 0; i < 4097u; ++i)
        big.push_back(MakeDraw(i, 1, "mat", i, 0, 0, 3, 1, 1.0f, 1.0f, false));
    Stream sbig = MakeStream(1, big, true);
    CHECK(!level_rigid::validate(sbig));
}

TEST(LevelRigid, ReceiptLayout46WordsPerDraw)
{
    Draw d0 = MakeDraw(7, 9, "mat", 4, 5, 0, 3, 2, 1.0f, 1.0f, false);
    Draw d1 = MakeDraw(8, 10, "mat2", 6, 7, 0, 3, 2, 2.0f, 3.0f, true);
    Stream s = MakeStream(4, {d0, d1}, true);
    CHECK(level_rigid::validate(s));
    const std::vector<uint32_t> rec = level_rigid::receipt(s);
    const std::vector<uint32_t> exp = ExpectedReceipt(s);
    CHECK_EQ(rec.size(), exp.size());
    CHECK_EQ(exp.size(), static_cast<size_t>(2u * 46u));
    for (size_t i = 0; i < exp.size(); ++i)
        CHECK_EQ(rec[i], exp[i]);
    // First row: ordinal, object, lifetime, modelLo/Hi, child, bone, meshLo/Hi,
    // first, count, vertices, history, generation, world[16], previous[16].
    CHECK_EQ(rec[0], 0u);
    CHECK_EQ(rec[1], 7u);
    CHECK_EQ(rec[2], 9u);
    CHECK_EQ(rec[5], 4u);
    CHECK_EQ(rec[6], 5u);
    CHECK_EQ(rec[9], 0u);
    CHECK_EQ(rec[10], 3u);
    CHECK_EQ(rec[11], 2u);
    CHECK_EQ(rec[12], 0u);
    CHECK_EQ(rec[13], 4u);
    CHECK_EQ(rec[14], FloatBits(d0.world[0]));
    CHECK_EQ(rec[45], FloatBits(d0.previous[15]));
    // Second row: ordinal 1, history 1 (previous differs from world).
    CHECK_EQ(rec[46], 1u);
    CHECK_EQ(rec[58], 1u);
}

TEST(LevelRigid, ReceiptDigestMatchesIndependentFnv)
{
    Draw d0 = MakeDraw(7, 9, "mat", 4, 5, 0, 3, 2, 1.0f, 1.0f, false);
    Stream s = MakeStream(4, {d0}, true);
    const std::vector<uint32_t> rec = level_rigid::receipt(s);
    CHECK_EQ(level_rigid::digest(s), RefDigest(rec));
    const std::vector<uint32_t> exp = ExpectedReceipt(s);
    CHECK_EQ(level_rigid::digest(s), RefDigest(exp));
    Stream empty = MakeStream(9, {}, true);
    CHECK_EQ(level_rigid::digest(empty), kRefOffsetBasis);
    CHECK_EQ(level_rigid::receipt(empty).size(), 0u);
}

TEST(LevelRigid, HistoryFirstFramePreviousEqualsWorld)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    CHECK(!s1.draws[0].history);
    CHECK(SameMatrix(s1.draws[0].previous, s1.draws[0].world));
}

TEST(LevelRigid, HistoryContinuityReusesPreviousWorld)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    Draw d2 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, d1.world));
}

TEST(LevelRigid, HistoryKeyChangeResetsPrevious)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    // same object/lifetime, changed child -> different key
    Draw d2 = MakeDraw(1, 10, "mat", 9, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(!s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, s2.draws[0].world));
}

TEST(LevelRigid, HistoryLifetimeChangeResetsPrevious)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    // only lifetime changes -> different key, previous does not carry over
    Draw d2 = MakeDraw(1, 11, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(!s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, s2.draws[0].world));
}

TEST(LevelRigid, HistoryBoneChangeResetsPrevious)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    // only bone changes -> different key, previous does not carry over
    Draw d2 = MakeDraw(1, 10, "mat", 2, 4, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(!s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, s2.draws[0].world));
}

TEST(LevelRigid, HistoryMeshChangeResetsPrevious)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 2, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    // same object/lifetime/model/child/bone, vertex data moved and the mesh
    // re-hashed -> different mesh key, previous does not carry over
    Draw d2 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 2, 2.0f, 2.0f, false);
    d2.vb[1].position[1] = 7.0f;
    d2.mesh = level_rigid::meshHash(d2);
    CHECK(d2.mesh != d1.mesh);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(!s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, s2.draws[0].world));
}

TEST(LevelRigid, HistoryWindowSwitchWithUnchangedGeometryKeepsContinuity)
{
    level_rigid::History h;
    // One whole-geometry mesh, three selected windows. The window is not part
    // of the key, so a progressive switch keeps the previous world.
    Draw base = MakeDraw(1, 10, "mat", 2, 3, 0, 6, 6, 1.0f, 1.0f, false);
    Draw d1 = base;
    d1.first = 0;
    d1.count = 3;
    Draw d2 = base;
    d2.first = 0;
    d2.count = 6;
    MakeMatrix(d2.world, 2.0f);
    MakeMatrix(d2.previous, 2.0f);
    Draw d3 = base;
    d3.first = 3;
    d3.count = 3;
    MakeMatrix(d3.world, 3.0f);
    MakeMatrix(d3.previous, 3.0f);

    CHECK_EQ(d1.mesh, d2.mesh);
    CHECK_EQ(d1.mesh, d3.mesh);

    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    CHECK(!s1.draws[0].history);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, d1.world));
    Stream s3 = MakeStream(5, {d3}, true);
    CHECK(h.resolve(s3, false, 102));
    CHECK(s3.draws[0].history);
    CHECK(SameMatrix(s3.draws[0].previous, d2.world));
}

TEST(LevelRigid, HistoryGapResetsContinuity)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    // frame 102: frame 101 is missing -> not consecutive
    Draw d2 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(h.resolve(s2, false, 102));
    CHECK(!s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, s2.draws[0].world));
}

TEST(LevelRigid, HistoryNonIncreasingFrameRejected)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    Draw d2 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(!h.resolve(s2, false, 100));
    CHECK(!s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, s2.draws[0].world));
    // the rejected frame did not advance: frame 101 is still consecutive to 100
    Draw d3 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 3.0f, 3.0f, false);
    Stream s3 = MakeStream(5, {d3}, true);
    CHECK(h.resolve(s3, false, 101));
    CHECK(s3.draws[0].history);
    CHECK(SameMatrix(s3.draws[0].previous, d1.world));
}

TEST(LevelRigid, HistoryGenerationRegressionRejected)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    Draw d2 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(4, {d2}, true);
    CHECK(!h.resolve(s2, false, 101));
    CHECK(!s2.draws[0].history);
    // a new generation is accepted but is not continuous
    Draw d3 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 3.0f, 3.0f, false);
    Stream s3 = MakeStream(6, {d3}, true);
    CHECK(h.resolve(s3, false, 100));
    CHECK(!s3.draws[0].history);
    CHECK(SameMatrix(s3.draws[0].previous, s3.draws[0].world));
}

TEST(LevelRigid, HistoryPipViewsIndependent)
{
    level_rigid::History h;
    Draw a = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream sa = MakeStream(5, {a}, true);
    CHECK(h.resolve(sa, false, 100));
    Draw b = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream sb = MakeStream(5, {b}, true);
    CHECK(h.resolve(sb, false, 101));
    CHECK(sb.draws[0].history);
    CHECK(SameMatrix(sb.draws[0].previous, a.world));
    // pip has its own frames: 100 then 101 consecutive
    Draw pa = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 5.0f, 5.0f, false);
    Stream spa = MakeStream(5, {pa}, true);
    CHECK(h.resolve(spa, true, 100));
    CHECK(!spa.draws[0].history);
    Draw pb = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 6.0f, 6.0f, false);
    Stream spb = MakeStream(5, {pb}, true);
    CHECK(h.resolve(spb, true, 101));
    CHECK(spb.draws[0].history);
    CHECK(SameMatrix(spb.draws[0].previous, pa.world));
}

TEST(LevelRigid, HistoryOcclusionEmptyStreamResetsContinuity)
{
    level_rigid::History h;
    Draw a = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {a}, true);
    CHECK(h.resolve(s1, false, 100));
    // main frame 101: active stream with zero draws (occlusion)
    Stream sEmpty = MakeStream(5, {}, true);
    CHECK(h.resolve(sEmpty, false, 101));
    // main frame 102: same key as frame 100, but the empty frame broke continuity
    Draw b = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {b}, true);
    CHECK(h.resolve(s2, false, 102));
    CHECK(!s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, s2.draws[0].world));
    // pip is unaffected: its frames 100 and 101 are consecutive with the same key
    Draw pa = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 5.0f, 5.0f, false);
    Stream spa = MakeStream(5, {pa}, true);
    CHECK(h.resolve(spa, true, 100));
    Draw pb = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 6.0f, 6.0f, false);
    Stream spb = MakeStream(5, {pb}, true);
    CHECK(h.resolve(spb, true, 101));
    CHECK(spb.draws[0].history);
    CHECK(SameMatrix(spb.draws[0].previous, pa.world));
}

TEST(LevelRigid, HistoryClearDropsContinuity)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    Draw d2 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, d1.world));
    h.clear();
    Draw d3 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 3.0f, 3.0f, false);
    Stream s3 = MakeStream(5, {d3}, true);
    CHECK(h.resolve(s3, false, 102));
    CHECK(!s3.draws[0].history);
    CHECK(SameMatrix(s3.draws[0].previous, s3.draws[0].world));
}

TEST(LevelRigid, HistoryRejectedFrameDoesNotAdvance)
{
    level_rigid::History h;
    Draw d1 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {d1}, true);
    CHECK(h.resolve(s1, false, 100));
    // invalid frame: mesh mismatch
    Draw bad = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    bad.mesh = bad.mesh + 1ull;
    Stream sbad = MakeStream(5, {bad}, true);
    CHECK(!h.resolve(sbad, false, 101));
    CHECK(!sbad.draws[0].history);
    CHECK(SameMatrix(sbad.draws[0].previous, sbad.draws[0].world));
    // inactive stream
    Stream sinactive{};
    CHECK(!h.resolve(sinactive, false, 101));
    // the rejected frames did not advance: frame 101 is still consecutive to 100
    Draw d2 = MakeDraw(1, 10, "mat", 2, 3, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {d2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, d1.world));
}

TEST(LevelRigid, HistoryReorderedDraws)
{
    level_rigid::History h;
    Draw a1 = MakeDraw(1, 1, "m1", 0, 0, 0, 3, 1, 1.0f, 1.0f, false);
    Draw b1 = MakeDraw(2, 1, "m2", 0, 0, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s1 = MakeStream(5, {a1, b1}, true);
    CHECK(h.resolve(s1, false, 100));
    // same keys, reordered
    Draw b2 = MakeDraw(2, 1, "m2", 0, 0, 0, 3, 1, 3.0f, 3.0f, false);
    Draw a2 = MakeDraw(1, 1, "m1", 0, 0, 0, 3, 1, 4.0f, 4.0f, false);
    Stream s2 = MakeStream(5, {b2, a2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, b1.world));
    CHECK(s2.draws[1].history);
    CHECK(SameMatrix(s2.draws[1].previous, a1.world));
}

TEST(LevelRigid, RecycledGameplayIdsAreDistinctKeys)
{
    level_rigid::History h;
    Draw a1 = MakeDraw(1, 2, "m1", 3, 4, 0, 3, 1, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5, {a1}, true);
    CHECK(h.resolve(s1, false, 100));
    // recycled object/lifetime, different model -> different key
    Draw a2 = MakeDraw(1, 2, "m2", 3, 4, 0, 3, 1, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5, {a2}, true);
    CHECK(h.resolve(s2, false, 101));
    CHECK(!s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, s2.draws[0].world));
    // both keys coexist in one stream (duplicate tuple is object,lifetime,model,child)
    Stream s3 = MakeStream(5, {a1, a2}, true);
    CHECK(level_rigid::validate(s3));
}
} // namespace
