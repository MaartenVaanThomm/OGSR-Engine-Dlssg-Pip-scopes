#include "mini_test.h"

#include "../ogsr_engine/Include/level_rigid.h"
#include "../ogsr_engine/Include/level_skin.h"
#include "../ogsr_engine/Include/level_skin_shader.h"
#include "../ogsr_engine/Include/level_object_velocity_shader.h"

#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <memory>
#include <utility>
#include <vector>

// CPU-only tests for the portable skinned draw stream (ogsr_engine/Include/
// level_skin.h, frozen N6 M2 interface). Covers the whole portable contract
// without an engine, D3D, device, WARP or game state:
//  - layout and the 48-byte vertex row (position/normal/joints/weights),
//  - meshHash over influences, sizes, whole 48-byte VB rows and whole u16 IB
//    (independently assembled payload here),
//  - the producer weight packing: q(w) = float(floor(w*255+0.5))/255, 1W = [1],
//    2W residual first, 3W/4W explicit q(w0..n-2) then the residual last
//    rebuilt by sequential float32 subtraction, negative residuals preserved,
//    missing slots zero,
//  - validate(): 1..4 influences, weight range/sum/residual tolerance, joint
//    range, palette sizes 0/1/128/129 and equal sizes, finite bones, finite
//    affine world/previous, immutable mesh identity (meshHash), duplicate keys,
//    geometry/window bounds, draw limits, no-history bitwise reset rules,
//  - receipt() variable-size rows (15 header + world[16] + previous[16] +
//    current/previous palette 12 words per bone), digest() as one LE FNV stream
//    over issue order, keyDigest() as the independent R4 key projection,
//  - History: consecutive device poses, palette content vs size, mesh/lifetime/
//    model/child/object changes, PiP gaps and independence, generation changes,
//    empty-stream gaps, atomic failure (no mutation, no advance), clear().
// The reference hashes, receipts and key digests are recomputed independently
// of the header in this file.
// Author: DeepSeek V4.1 Flash 1017 (T3 Code)

namespace
{
using level_skin::Bone;
using level_skin::Draw;
using level_skin::History;
using level_skin::Mesh;
using level_skin::Stream;
using level_skin::Vertex;

// --- independent FNV-1a 64 reference over explicit little-endian bytes ---

constexpr uint64_t kRefOffsetBasis = 14695981039346656037ULL;
constexpr uint64_t kRefPrime = 1099511628211ULL;

uint32_t FloatBits(float v)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

struct RefHash
{
    uint64_t state = kRefOffsetBasis;

    void Byte(uint8_t b)
    {
        state ^= static_cast<uint64_t>(b);
        state *= kRefPrime;
    }
    void U16(uint16_t v)
    {
        Byte(static_cast<uint8_t>(v & 0xFFu));
        Byte(static_cast<uint8_t>((v >> 8) & 0xFFu));
    }
    void U32(uint32_t v)
    {
        for (int i = 0; i < 4; ++i)
            Byte(static_cast<uint8_t>((v >> (8 * i)) & 0xFFu));
    }
    void Float(float f) { U32(FloatBits(f)); }
};

uint64_t RefFnvBytes(const std::vector<uint8_t>& bytes)
{
    RefHash h;
    for (uint8_t b : bytes)
        h.Byte(b);
    return h.state;
}

// Whole mesh payload, independently assembled field by field:
// influences, vb size, ib size, then every 48-byte row (position, normal,
// joints as u16 LE, weights) and every u16 index, all little endian.
std::vector<uint8_t> MeshPayload(const Mesh& m)
{
    std::vector<uint8_t> out;
    auto u16 = [&out](uint16_t v) {
        out.push_back(static_cast<uint8_t>(v & 0xFFu));
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    };
    auto u32 = [&out](uint32_t v) {
        for (int i = 0; i < 4; ++i)
            out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFFu));
    };
    auto f32 = [&u32](float f) { u32(FloatBits(f)); };
    u32(m.influences);
    u32(static_cast<uint32_t>(m.vb.size()));
    u32(static_cast<uint32_t>(m.ib.size()));
    for (const Vertex& v : m.vb)
    {
        for (uint32_t i = 0; i < 3u; ++i) f32(v.position[i]);
        for (uint32_t i = 0; i < 3u; ++i) f32(v.normal[i]);
        for (uint32_t i = 0; i < 4u; ++i) u16(v.joints[i]);
        for (uint32_t i = 0; i < 4u; ++i) f32(v.weights[i]);
    }
    for (uint16_t index : m.ib) u16(index);
    return out;
}

uint64_t RefMeshHash(const Mesh& m)
{
    return RefFnvBytes(MeshPayload(m));
}

// --- synthetic mesh/draw builders mirroring the frozen producer packing ---

float Quantize(float w)
{
    return static_cast<float>(std::floor(w * 255.0f + 0.5f)) / 255.0f;
}

// 1W = [1], 2W = [1 - q(w0), q(w0)] (residual first), 3W/4W = q(w0..n-2)
// then the residual rebuilt by subtracting sequentially in float32.
void PackWeights(uint32_t influences, const std::vector<float>& source, float out[4])
{
    for (uint32_t i = 0; i < 4u; ++i) out[i] = 0.0f;
    if (influences == 1u)
    {
        out[0] = 1.0f;
        return;
    }
    if (influences == 2u)
    {
        const float q = Quantize(source[0]);
        out[0] = 1.0f - q;
        out[1] = q;
        return;
    }
    float remaining = 1.0f;
    for (uint32_t i = 0; i + 1u < influences; ++i)
    {
        const float q = Quantize(source[i]);
        out[i] = q;
        remaining -= q;
    }
    out[influences - 1u] = remaining;
}

Vertex MakeVertex(uint32_t influences, const std::vector<float>& source, uint32_t row, uint32_t paletteSize)
{
    Vertex v;
    v.position[0] = static_cast<float>(row) + 1.0f;
    v.position[1] = 2.0f;
    v.position[2] = 3.0f;
    v.normal[2] = 1.0f;
    PackWeights(influences, source, v.weights);
    for (uint32_t i = 0; i < influences; ++i)
    {
        const uint32_t joint = paletteSize == 0u ? 0u : (row + i) % paletteSize;
        v.joints[i] = static_cast<uint16_t>(joint);
    }
    return v;
}

std::shared_ptr<const Mesh> MakeMesh(uint32_t influences, uint32_t rows, uint32_t paletteSize,
                                     const std::vector<float>& source, uint32_t ibSize = 0u)
{
    auto m = std::make_shared<Mesh>();
    m->influences = influences;
    m->vb.resize(rows);
    for (uint32_t i = 0; i < rows; ++i)
        m->vb[i] = MakeVertex(influences, source, i, paletteSize);
    const uint32_t indices = ibSize != 0u ? ibSize : ((rows + 2u) / 3u) * 3u;
    m->ib.resize(indices);
    for (uint32_t i = 0; i < indices; ++i)
        m->ib[i] = static_cast<uint16_t>(rows == 0u ? 0u : i % rows);
    return m;
}

void MakeMatrix(float m[16], float x)
{
    for (uint32_t i = 0; i < 16u; ++i) m[i] = 0.0f;
    m[0] = x;
    m[5] = x;
    m[10] = x;
    m[15] = 1.0f;
}

bool SameMatrix(const float a[16], const float b[16])
{
    return std::memcmp(a, b, 16 * sizeof(float)) == 0;
}

std::vector<Bone> MakePalette(uint32_t size, float translation)
{
    std::vector<Bone> palette(size);
    for (uint32_t b = 0; b < size; ++b)
    {
        Bone& bone = palette[b];
        bone.rows[0] = 1.0f;
        bone.rows[5] = 1.0f;
        bone.rows[10] = 1.0f;
        bone.rows[3] = translation + static_cast<float>(b);
        bone.rows[7] = translation - static_cast<float>(b);
        bone.rows[11] = translation;
    }
    return palette;
}

bool SamePalette(const std::vector<Bone>& a, const std::vector<Bone>& b)
{
    if (a.size() != b.size())
        return false;
    if (a.empty())
        return true;
    return std::memcmp(a.data(), b.data(), a.size() * sizeof(Bone)) == 0;
}

Draw MakeDrawOn(const std::shared_ptr<const Mesh>& mesh, uint32_t object, uint32_t lifetime,
                const char* model, uint32_t child, uint32_t first, uint32_t count,
                uint32_t paletteSize, float worldX, float previousX, bool history)
{
    Draw d;
    d.object = object;
    d.lifetime = lifetime;
    d.model = level_rigid::modelHash(model);
    d.child = child;
    d.first = first;
    d.count = count;
    d.vertices = static_cast<uint32_t>(mesh->vb.size());
    d.geometry = mesh;
    d.palette = MakePalette(paletteSize, worldX);
    d.previousPalette = history ? MakePalette(paletteSize, previousX) : d.palette;
    MakeMatrix(d.world, worldX);
    MakeMatrix(d.previous, history ? previousX : worldX);
    d.history = history;
    d.mesh = level_skin::meshHash(*mesh);
    return d;
}

// Influences `influences`, `vertices` local rows, `count` selected indices.
Draw MakeDraw(uint32_t object, uint32_t lifetime, const char* model, uint32_t child,
              uint32_t first, uint32_t count, uint32_t vertices, uint32_t influences,
              uint32_t paletteSize, float worldX, float previousX, bool history)
{
    const std::vector<float> source(static_cast<size_t>(influences),
                                    1.0f / static_cast<float>(influences));
    const auto mesh = MakeMesh(influences, vertices, paletteSize, source, first + count);
    return MakeDrawOn(mesh, object, lifetime, model, child, first, count, paletteSize,
                      worldX, previousX, history);
}

Draw BaseDraw()
{
    return MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
}

Stream MakeStream(uint32_t generation, std::vector<Draw> draws, bool active = true)
{
    Stream s;
    s.active = active;
    s.generation = generation;
    s.draws = std::move(draws);
    return s;
}

// Resolve one freshly built single-draw view; the stream is a local because
// resolve takes a mutable reference and its outputs are not inspected here.
bool ResolveOne(History& history, uint32_t generation, const Draw& draw, bool pip, uint32_t frame)
{
    Stream s = MakeStream(generation, {draw}, true);
    return history.resolve(s, pip, frame);
}

// Rewrites a mesh behind the const shared_ptr (tampering test and rule
// isolation) and re-hashes the draw, so a failure is a rule failure and not a
// stale mesh identity.
template <class Fn>
void MutateMesh(Draw& d, Fn fn)
{
    // A changed payload is a new published mesh: checks are remembered per object.
    auto m = std::make_shared<Mesh>(*d.geometry);
    fn(*m);
    d.mesh = level_skin::meshHash(*m);
    d.geometry = std::move(m);
}

// The test flag: every mesh check repeats, so in-place tampering is seen.
struct ForceFullMeshCheck {
    ForceFullMeshCheck() { level_mesh_check::forceFull = true; }
    ~ForceFullMeshCheck() { level_mesh_check::forceFull = false; }
};

template <class Fn>
void ExpectInvalidDraw(Fn tweak)
{
    Draw d = BaseDraw();
    tweak(d);
    Stream s = MakeStream(1, {d}, true);
    CHECK(!level_skin::validate(s));
}

// --- independent receipt / digest / key reference ---

void PushPalette(std::vector<uint32_t>& words, const std::vector<Bone>& palette)
{
    for (const Bone& bone : palette)
        for (uint32_t r = 0; r < 12u; ++r)
            words.push_back(FloatBits(bone.rows[r]));
}

// 15 header words (ordinal object lifetime modelLo modelHi child meshLo meshHi
// first count vertices influences boneCount history generation), world[16],
// previous[16], current palette (12 per bone), previous palette (12 per bone).
std::vector<uint32_t> ExpectedReceipt(const Stream& s)
{
    std::vector<uint32_t> words;
    uint32_t ordinal = 0;
    for (const Draw& d : s.draws)
    {
        const uint32_t influences = d.geometry ? d.geometry->influences : 0u;
        words.push_back(ordinal++);
        words.push_back(d.object);
        words.push_back(d.lifetime);
        words.push_back(static_cast<uint32_t>(d.model & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(d.model >> 32));
        words.push_back(d.child);
        words.push_back(static_cast<uint32_t>(d.mesh & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(d.mesh >> 32));
        words.push_back(d.first);
        words.push_back(d.count);
        words.push_back(d.vertices);
        words.push_back(influences);
        words.push_back(static_cast<uint32_t>(d.palette.size()));
        words.push_back(d.history ? 1u : 0u);
        words.push_back(s.generation);
        for (uint32_t i = 0; i < 16u; ++i) words.push_back(FloatBits(d.world[i]));
        for (uint32_t i = 0; i < 16u; ++i) words.push_back(FloatBits(d.previous[i]));
        PushPalette(words, d.palette);
        PushPalette(words, d.previousPalette);
    }
    return words;
}

uint64_t ExpectedDigest(const Stream& s)
{
    RefHash h;
    for (uint32_t word : ExpectedReceipt(s))
        h.U32(word);
    return h.state;
}

// 11 key words (ordinal object lifetime modelLo modelHi child first count
// vertices influences boneCount), world[16], current palette, one stream.
uint64_t ExpectedKeyDigest(const Stream& s)
{
    RefHash h;
    uint32_t ordinal = 0;
    for (const Draw& d : s.draws)
    {
        const uint32_t influences = d.geometry ? d.geometry->influences : 0u;
        h.U32(ordinal++);
        h.U32(d.object);
        h.U32(d.lifetime);
        h.U32(static_cast<uint32_t>(d.model & 0xFFFFFFFFull));
        h.U32(static_cast<uint32_t>(d.model >> 32));
        h.U32(d.child);
        h.U32(d.first);
        h.U32(d.count);
        h.U32(d.vertices);
        h.U32(influences);
        h.U32(static_cast<uint32_t>(d.palette.size()));
        for (uint32_t i = 0; i < 16u; ++i) h.Float(d.world[i]);
        for (const Bone& bone : d.palette)
            for (uint32_t r = 0; r < 12u; ++r)
                h.Float(bone.rows[r]);
    }
    return h.state;
}

TEST(LevelSkin, LayoutMatchesFrozenInterface)
{
    static_assert(sizeof(level_skin::Vertex) == 48, "Vertex is one 48-byte row");
    static_assert(offsetof(level_skin::Vertex, position) == 0, "position at 0");
    static_assert(offsetof(level_skin::Vertex, normal) == 12, "normal at 12");
    static_assert(offsetof(level_skin::Vertex, joints) == 24, "joints at 24");
    static_assert(offsetof(level_skin::Vertex, weights) == 32, "weights at 32");
    static_assert(sizeof(level_skin::Bone) == 48, "Bone is 3 float4 rows");
    static_assert(offsetof(level_skin::Bone, rows) == 0, "Bone rows first");

    const Mesh mesh;
    CHECK_EQ(mesh.influences, 0u);
    CHECK(mesh.vb.empty());
    CHECK(mesh.ib.empty());
    const Draw draw;
    CHECK(draw.geometry == nullptr);
    CHECK(draw.palette.empty());
    CHECK(draw.previousPalette.empty());
    CHECK(!draw.history);
    const Stream stream;
    CHECK(!stream.active);
    CHECK_EQ(stream.generation, 0u);
    CHECK(stream.draws.empty());
}

TEST(LevelSkin, MeshHashIndependentPacking)
{
    const auto m1 = MakeMesh(1u, 1u, 2u, {1.0f});
    CHECK_EQ(level_skin::meshHash(*m1), RefMeshHash(*m1));

    const auto m3 = MakeMesh(3u, 2u, 8u, {0.5f, 0.5f});
    CHECK_EQ(level_skin::meshHash(*m3), RefMeshHash(*m3));

    // An empty mesh still mixes the three size/count words, so its hash is
    // not the bare offset basis.
    const Mesh empty;
    CHECK_EQ(level_skin::meshHash(empty), RefMeshHash(empty));
    CHECK(level_skin::meshHash(empty) != kRefOffsetBasis);

    // Influences, sizes and joints are part of the payload: identical vertices
    // with a different influences/size word hash differently.
    CHECK(level_skin::meshHash(*m1) != level_skin::meshHash(*m3));
    const auto m1b = MakeMesh(1u, 1u, 2u, {1.0f});
    CHECK_EQ(level_skin::meshHash(*m1), level_skin::meshHash(*m1b));

    // Joints are hashed (u16 little endian): change only the joint index.
    std::shared_ptr<const Mesh> jointMesh = MakeMesh(2u, 1u, 4u, {0.5f}, 3u);
    const uint64_t jointsBefore = level_skin::meshHash(*jointMesh);
    Mesh& mutableMesh = *const_cast<Mesh*>(jointMesh.get());
    mutableMesh.vb[0].joints[0] = static_cast<uint16_t>(mutableMesh.vb[0].joints[0] + 1u);
    CHECK(level_skin::meshHash(*jointMesh) != jointsBefore);
    CHECK_EQ(level_skin::meshHash(*jointMesh), RefMeshHash(*jointMesh));
}

TEST(LevelSkin, InfluencesOneToFourAccepted)
{
    for (uint32_t n = 1u; n <= 4u; ++n)
    {
        const std::vector<float> source(static_cast<size_t>(n), 1.0f / static_cast<float>(n));
        const auto mesh = MakeMesh(n, 2u, 4u, source, 3u);
        Draw d = MakeDrawOn(mesh, 1u, 2u, "mat", 3u, 0u, 3u, 4u, 1.0f, 1.0f, false);
        Stream s = MakeStream(7u, {d}, true);
        CHECK(level_skin::validate(s));
        const std::vector<uint32_t> rec = level_skin::receipt(s);
        CHECK_EQ(rec.size(), static_cast<size_t>(47u + 24u * 4u));
        CHECK_EQ(rec[11], n);
        // 1W is exactly one, the others sum to one after packing; the slots
        // beyond the influence count are zero.
        if (n == 1u)
            CHECK_EQ(mesh->vb[0].weights[0], 1.0f);
        double sum = 0.0;
        for (uint32_t k = 0; k < n; ++k)
            sum += static_cast<double>(mesh->vb[0].weights[k]);
        CHECK_NEAR(sum, 1.0, 1e-5);
        for (uint32_t k = n; k < 4u; ++k)
        {
            CHECK_EQ(mesh->vb[0].weights[k], 0.0f);
            CHECK_EQ(mesh->vb[0].joints[k], static_cast<uint16_t>(0));
        }
    }
    // Out-of-contract influence counts are rejected.
    Draw zero = BaseDraw();
    MutateMesh(zero, [](Mesh& m) { m.influences = 0u; });
    CHECK(!level_skin::validate(MakeStream(1u, {zero}, true)));
    Draw five = BaseDraw();
    MutateMesh(five, [](Mesh& m) { m.influences = 5u; });
    CHECK(!level_skin::validate(MakeStream(1u, {five}, true)));
}

TEST(LevelSkin, Residual2WFirst)
{
    // 2W = [1 - q(w), q(w)]: the residual comes first, the quantized source
    // weight second.
    const auto mesh = MakeMesh(2u, 1u, 4u, {0.5f}, 3u);
    const Vertex& v = mesh->vb[0];
    const float q = Quantize(0.5f);
    CHECK_EQ(q, static_cast<float>(128) / 255.0f);
    CHECK_NEAR(v.weights[0], 1.0f - q, 1e-7);
    CHECK_NEAR(v.weights[1], q, 1e-7);
    CHECK(v.weights[0] < v.weights[1]);
    CHECK_EQ(v.weights[2], 0.0f);
    CHECK_EQ(v.weights[3], 0.0f);
    CHECK_NEAR(static_cast<double>(v.weights[0]) + static_cast<double>(v.weights[1]), 1.0, 1e-5);

    Draw d = MakeDrawOn(mesh, 1u, 2u, "mat", 3u, 0u, 3u, 4u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {d}, true)));

    // 0.9 sources quantize high enough that the residual leaves the allowed
    // band; that is a producer error, not something validate may repair.
    const auto bad = MakeMesh(3u, 1u, 4u, {0.9f, 0.9f}, 3u);
    CHECK(bad->vb[0].weights[2] < -1.0f / 255.0f - 1e-5f);
    Draw badDraw = MakeDrawOn(bad, 1u, 2u, "mat", 3u, 0u, 3u, 4u, 1.0f, 1.0f, false);
    CHECK(!level_skin::validate(MakeStream(1u, {badDraw}, true)));
}

TEST(LevelSkin, Residual3WNegativeTwice)
{
    // Two 0.5 source weights on a 3W mesh: q = 128/255 twice, residual
    // 1 - 128/255 - 128/255 = -1/255. Preserved, never repaired.
    const auto mesh = MakeMesh(3u, 2u, 4u, {0.5f, 0.5f}, 6u);
    const float q = 128.0f / 255.0f;
    for (uint32_t row = 0; row < 2u; ++row)
    {
        const Vertex& v = mesh->vb[row];
        CHECK_EQ(v.weights[0], q);
        CHECK_EQ(v.weights[1], q);
        CHECK(v.weights[2] < 0.0f);
        CHECK_NEAR(v.weights[2], -1.0f / 255.0f, 1e-6);
        CHECK_EQ(v.weights[3], 0.0f);
        CHECK_EQ(v.joints[3], static_cast<uint16_t>(0));
    }
    Draw d = MakeDrawOn(mesh, 1u, 2u, "mat", 3u, 0u, 6u, 4u, 1.0f, 1.0f, false);
    Stream s = MakeStream(2u, {d}, true);
    CHECK(level_skin::validate(s));
    CHECK(level_skin::validate(s)); // repeated acceptance, no repair state
    CHECK_EQ(level_skin::receipt(s)[11], 3u);
}

TEST(LevelSkin, Influences4WResidualLast)
{
    const auto mesh = MakeMesh(4u, 1u, 4u, {0.25f, 0.25f, 0.25f}, 3u);
    const Vertex& v = mesh->vb[0];
    CHECK_EQ(v.weights[0], Quantize(0.25f));
    CHECK_EQ(v.weights[1], Quantize(0.25f));
    CHECK_EQ(v.weights[2], Quantize(0.25f));
    const float expected = ((1.0f - Quantize(0.25f)) - Quantize(0.25f)) - Quantize(0.25f);
    CHECK_EQ(v.weights[3], expected);
    CHECK_NEAR(static_cast<double>(v.weights[0]) + static_cast<double>(v.weights[1]) +
                   static_cast<double>(v.weights[2]) + static_cast<double>(v.weights[3]),
               1.0, 1e-5);
    Draw d = MakeDrawOn(mesh, 1u, 2u, "mat", 3u, 0u, 3u, 4u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {d}, true)));
}

TEST(LevelSkin, MissingSlotsMustBeZero)
{
    // Slots beyond the influence count: joint and weight both zero.
    Draw d = BaseDraw();
    MutateMesh(d, [](Mesh& m) { m.vb[0].joints[3] = static_cast<uint16_t>(2); });
    CHECK(!level_skin::validate(MakeStream(1u, {d}, true)));

    Draw e = BaseDraw();
    MutateMesh(e, [](Mesh& m) { m.vb[0].weights[3] = 1e-6f; });
    CHECK(!level_skin::validate(MakeStream(1u, {e}, true)));

    // The accepted 2W row keeps both missing slots exactly zero.
    Draw ok = BaseDraw();
    CHECK_EQ(ok.geometry->vb[0].joints[2], static_cast<uint16_t>(0));
    CHECK_EQ(ok.geometry->vb[0].joints[3], static_cast<uint16_t>(0));
    CHECK_EQ(ok.geometry->vb[0].weights[2], 0.0f);
    CHECK_EQ(ok.geometry->vb[0].weights[3], 0.0f);
}

TEST(LevelSkin, WeightRules)
{
    // Non-finite weight.
    Draw nan = BaseDraw();
    MutateMesh(nan, [](Mesh& m) { m.vb[0].weights[0] = std::numeric_limits<float>::quiet_NaN(); });
    CHECK(!level_skin::validate(MakeStream(1u, {nan}, true)));

    // Stored input weight outside [0, 1].
    Draw high = BaseDraw();
    MutateMesh(high, [](Mesh& m) { m.vb[0].weights[0] = 1.5f; });
    CHECK(!level_skin::validate(MakeStream(1u, {high}, true)));

    Draw negative = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 3u, 4u, 1.0f, 1.0f, false);
    MutateMesh(negative, [](Mesh& m) { m.vb[0].weights[0] = -0.1f; });
    CHECK(!level_skin::validate(MakeStream(1u, {negative}, true)));

    // Sum off by more than 1e-5 (and the residual no longer matches).
    Draw sumOff = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 3u, 4u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {sumOff}, true)));
    MutateMesh(sumOff, [](Mesh& m) { m.vb[0].weights[0] += 5e-5f; });
    CHECK(!level_skin::validate(MakeStream(1u, {sumOff}, true)));

    // Within tolerance stays accepted (5e-6).
    Draw within = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 3u, 4u, 1.0f, 1.0f, false);
    MutateMesh(within, [](Mesh& m) { m.vb[0].weights[0] += 5e-6f; });
    CHECK(level_skin::validate(MakeStream(1u, {within}, true)));

    // Residual below -1/255 - 1e-5 is rejected; exactly -1/255 is accepted.
    Draw negativeResidual = MakeDraw(1u, 2u, "mat", 3u, 0u, 6u, 2u, 3u, 4u, 1.0f, 1.0f, false);
    MutateMesh(negativeResidual, [](Mesh& m) {
        m.vb[0].weights[0] = 128.0f / 255.0f;
        m.vb[0].weights[1] = 128.0f / 255.0f;
        m.vb[0].weights[2] = -1.0f / 255.0f;
    });
    CHECK(level_skin::validate(MakeStream(1u, {negativeResidual}, true)));
    MutateMesh(negativeResidual, [](Mesh& m) { m.vb[0].weights[2] = -2.0f / 255.0f; });
    CHECK(!level_skin::validate(MakeStream(1u, {negativeResidual}, true)));

    // Residual above 1.00001 rejected.
    Draw overResidual = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    MutateMesh(overResidual, [](Mesh& m) {
        m.vb[0].weights[0] = 0.0f;
        m.vb[0].weights[1] = 1.001f;
    });
    CHECK(!level_skin::validate(MakeStream(1u, {overResidual}, true)));
}

TEST(LevelSkin, PaletteSizeRules)
{
    // 0 bones, 129 bones and mismatched palette sizes fail closed; 1 and 128 pass.
    Draw zero = BaseDraw();
    MutateMesh(zero, [](Mesh& m) {
        m.vb[0].joints[0] = 0;
        m.vb[0].joints[1] = 0;
    });
    zero.palette.clear();
    zero.previousPalette.clear();
    CHECK(!level_skin::validate(MakeStream(1u, {zero}, true)));

    Draw one = BaseDraw();
    one.palette = MakePalette(1u, 1.0f);
    one.previousPalette = one.palette;
    // With one bone every referenced joint must be 0.
    MutateMesh(one, [](Mesh& m) {
        for (Vertex& v : m.vb)
            for (uint32_t i = 0; i < 4u; ++i)
                v.joints[i] = 0;
    });
    CHECK(level_skin::validate(MakeStream(1u, {one}, true)));

    Draw full = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 128u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {full}, true)));
    // Joint 127 is the last valid index of a 128-bone palette.
    MutateMesh(full, [](Mesh& m) { m.vb[0].joints[1] = 127; });
    CHECK(level_skin::validate(MakeStream(1u, {full}, true)));

    Draw over = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 129u, 1.0f, 1.0f, false);
    CHECK(!level_skin::validate(MakeStream(1u, {over}, true)));

    Draw mismatched = BaseDraw();
    mismatched.previousPalette = MakePalette(3u, 1.0f);
    CHECK(!level_skin::validate(MakeStream(1u, {mismatched}, true)));

    // Joint index equal to the palette size is out of range.
    Draw jointOut = BaseDraw();
    MutateMesh(jointOut, [](Mesh& m) { m.vb[0].joints[1] = 4; });
    CHECK(!level_skin::validate(MakeStream(1u, {jointOut}, true)));
}

TEST(LevelSkin, BoneRowsFinite)
{
    Draw current = BaseDraw();
    current.palette[0].rows[1] = std::numeric_limits<float>::quiet_NaN();
    current.previousPalette = current.palette;
    CHECK(!level_skin::validate(MakeStream(1u, {current}, true)));

    Draw previous = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 4u, 1.0f, 2.0f, true);
    previous.previousPalette[2].rows[11] = std::numeric_limits<float>::infinity();
    CHECK(!level_skin::validate(MakeStream(1u, {previous}, true)));

    Draw finite = BaseDraw();
    finite.palette[3].rows[7] = -1234.5f;
    finite.previousPalette = finite.palette;
    CHECK(level_skin::validate(MakeStream(1u, {finite}, true)));
}

TEST(LevelSkin, MatrixRules)
{
    Draw worldNaN = BaseDraw();
    worldNaN.world[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!level_skin::validate(MakeStream(1u, {worldNaN}, true)));

    Draw worldColumn = BaseDraw();
    worldColumn.world[3] = 1.0f;
    CHECK(!level_skin::validate(MakeStream(1u, {worldColumn}, true)));

    Draw worldLast = BaseDraw();
    worldLast.world[15] = 0.0f;
    CHECK(!level_skin::validate(MakeStream(1u, {worldLast}, true)));

    Draw previousInf = BaseDraw();
    previousInf.previous[5] = std::numeric_limits<float>::infinity();
    CHECK(!level_skin::validate(MakeStream(1u, {previousInf}, true)));

    Draw previousColumn = BaseDraw();
    previousColumn.previous[11] = 2.0f;
    CHECK(!level_skin::validate(MakeStream(1u, {previousColumn}, true)));

    // history=false requires previous/world and both palettes bitwise equal.
    Draw movedPrevious = BaseDraw();
    MakeMatrix(movedPrevious.previous, 2.0f);
    CHECK(!level_skin::validate(MakeStream(1u, {movedPrevious}, true)));

    Draw movedPalette = BaseDraw();
    movedPalette.previousPalette = MakePalette(4u, 2.0f);
    CHECK(!level_skin::validate(MakeStream(1u, {movedPalette}, true)));

    // history=true allows a different (still finite affine) previous row and
    // a different previous palette.
    Draw historyDraw = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 4u, 1.0f, 5.0f, true);
    CHECK(level_skin::validate(MakeStream(1u, {historyDraw}, true)));
    Draw historyNaN = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 4u, 1.0f, 5.0f, true);
    historyNaN.previous[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!level_skin::validate(MakeStream(1u, {historyNaN}, true)));
}

TEST(LevelSkin, ImmutableMeshTampering)
{
    // Two draws of one local visual share the immutable mesh.
    const auto mesh = MakeMesh(2u, 2u, 4u, {0.5f}, 6u);
    Draw a = MakeDrawOn(mesh, 1u, 2u, "mat", 3u, 0u, 6u, 4u, 1.0f, 1.0f, false);
    Draw b = MakeDrawOn(mesh, 1u, 2u, "mat", 4u, 0u, 3u, 4u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {a, b}, true)));

    // Tampering behind the const pointer is caught by the stored mesh hash
    // for every draw of the payload when the full check is forced.
    const ForceFullMeshCheck force;
    Mesh& runtime = *const_cast<Mesh*>(mesh.get());
    const float original = runtime.vb[1].weights[0];
    runtime.vb[1].weights[0] = 0.25f;
    CHECK(!level_skin::validate(MakeStream(1u, {a}, true)));
    CHECK(!level_skin::validate(MakeStream(1u, {b}, true)));

    // Restoring the original payload restores the identity.
    runtime.vb[1].weights[0] = original;
    CHECK(level_skin::validate(MakeStream(1u, {a, b}, true)));

    // Null geometry cannot be hashed and is rejected.
    Draw nullGeometry = BaseDraw();
    nullGeometry.geometry.reset();
    CHECK(!level_skin::validate(MakeStream(1u, {nullGeometry}, true)));
}

TEST(LevelSkin, DuplicateKeyRules)
{
    Draw a = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    // Same tuple, different palette size: still a duplicate.
    Draw b = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 5u, 1.0f, 1.0f, false);
    CHECK(!level_skin::validate(MakeStream(1u, {a, b}, true)));

    Draw c = MakeDraw(1u, 2u, "mat2", 3u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {a, c}, true)));

    Draw d = MakeDraw(1u, 2u, "mat", 4u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {a, d}, true)));

    Draw e = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 4u, 9.0f, 9.0f, false);
    CHECK(!level_skin::validate(MakeStream(1u, {a, e}, true)));
}

TEST(LevelSkin, GeometryWindowBounds)
{
    // vertices must be 1..65536 and no larger than the mesh row count.
    ExpectInvalidDraw([](Draw& d) { d.vertices = 0u; });
    ExpectInvalidDraw([](Draw& d) { d.vertices = static_cast<uint32_t>(d.geometry->vb.size()) + 1u; });

    // count must be a positive multiple of three that fits the index buffer.
    ExpectInvalidDraw([](Draw& d) { d.count = 0u; });
    ExpectInvalidDraw([](Draw& d) { d.count = 2u; });
    ExpectInvalidDraw([](Draw& d) { d.first = 1u; });

    // Every selected index must be below vertices.
    Draw badIndex = BaseDraw();
    MutateMesh(badIndex, [](Mesh& m) { m.ib[0] = 2; });
    CHECK(!level_skin::validate(MakeStream(1u, {badIndex}, true)));

    // A window inside a larger whole mesh is fine, even with extra rows.
    const auto mesh = MakeMesh(2u, 4u, 4u, {0.5f}, 12u);
    Draw window = MakeDrawOn(mesh, 1u, 2u, "mat", 3u, 3u, 6u, 4u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {window}, true)));
    Draw pastEnd = window;
    pastEnd.first = 6u;
    pastEnd.count = 9u;
    CHECK(!level_skin::validate(MakeStream(1u, {pastEnd}, true)));

    // Row/hash identity covers the whole mesh, not only the selected window:
    // a row outside both windows is still hashed, so mutating it without
    // re-hashing invalidates every draw of that mesh.
    Draw whole = MakeDrawOn(mesh, 1u, 2u, "mat", 3u, 0u, 3u, 4u, 1.0f, 1.0f, false);
    CHECK_EQ(whole.mesh, level_skin::meshHash(*mesh));
    const ForceFullMeshCheck force;
    Mesh& behindWindow = *const_cast<Mesh*>(mesh.get());
    behindWindow.vb[3].position[0] = 42.0f;
    CHECK(!level_skin::validate(MakeStream(1u, {whole}, true)));
    CHECK(!level_skin::validate(MakeStream(1u, {window}, true)));
    behindWindow.vb[3].position[0] = 4.0f; // row 3 => position x = row + 1
    CHECK(level_skin::validate(MakeStream(1u, {whole}, true)));
    CHECK(level_skin::validate(MakeStream(1u, {window}, true)));
}

TEST(LevelSkin, MeshCheckIsBoundToTheMeshObject)
{
    const auto mesh = MakeMesh(2u, 2u, 4u, {0.5f}, 6u);
    Draw draw = MakeDrawOn(mesh, 1u, 2u, "mat", 3u, 0u, 3u, 4u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {draw}, true)));

    // Remembered for this object: an in-place change is not re-checked...
    Mesh& runtime = *const_cast<Mesh*>(mesh.get());
    const float original = runtime.vb[1].weights[0];
    runtime.vb[1].weights[0] = 0.25f;
    CHECK(level_skin::validate(MakeStream(1u, {draw}, true)));
    {
        // ...unless the full check is forced.
        const ForceFullMeshCheck force;
        CHECK(!level_skin::validate(MakeStream(1u, {draw}, true)));
    }
    runtime.vb[1].weights[0] = original;

    // Per draw, on every call: stored hash, range, matrices, joint bound.
    Draw wrongHash = draw;
    wrongHash.mesh += 1u;
    CHECK(!level_skin::validate(MakeStream(1u, {wrongHash}, true)));
    Draw badRange = draw;
    badRange.first = 6u;
    CHECK(!level_skin::validate(MakeStream(1u, {badRange}, true)));
    Draw fewVertices = draw;
    fewVertices.vertices = 1u; // same window, smaller bound: scanned again
    CHECK(!level_skin::validate(MakeStream(1u, {fewVertices}, true)));
    Draw badMatrix = draw;
    badMatrix.world[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!level_skin::validate(MakeStream(1u, {badMatrix}, true)));
    CHECK(level_skin::validate(MakeStream(1u, {draw}, true)));
}

TEST(LevelSkin, NewBadMeshAtAReusedAddressIsRefused)
{
    const auto good = MakeMesh(2u, 3u, 4u, {0.5f}, 3u);
    alignas(Mesh) unsigned char storage[sizeof(Mesh)];
    const auto publish = [&](const Mesh& source) {
        return std::shared_ptr<Mesh>(new (storage) Mesh(source), [](Mesh* m) { m->~Mesh(); });
    };
    const Mesh* address = nullptr;
    uint64_t firstHash = 0;
    {
        auto first = publish(*good);
        address = first.get();
        Draw draw = MakeDrawOn(first, 1u, 2u, "mat", 3u, 0u, 3u, 4u, 1.0f, 1.0f, false);
        CHECK(level_skin::validate(MakeStream(1u, {draw}, true)));
        firstHash = draw.mesh;
    }
    {
        // Another good mesh at the same address, with its own hash.
        Mesh source = *good;
        source.vb[0].position[0] += 1.0f;
        auto next = publish(source);
        CHECK(next.get() == address);
        Draw draw = MakeDrawOn(next, 1u, 2u, "mat", 3u, 0u, 3u, 4u, 1.0f, 1.0f, false);
        CHECK(draw.mesh != firstHash);
        CHECK(level_skin::validate(MakeStream(1u, {draw}, true)));
    }
    for (int bad = 0; bad < 3; ++bad) {
        Mesh source = *good;
        if (bad == 0) source.vb[0].position[0] = std::numeric_limits<float>::infinity(); // bad vertex
        if (bad == 1) source.vb[0].joints[0] = 200u;                                    // bad joint
        if (bad == 2) source.ib[0] = 3u;                                                // bad index
        auto next = publish(source);
        CHECK(next.get() == address);
        Draw draw = MakeDrawOn(next, 1u, 2u, "mat", 3u, 0u, 3u, 4u, 1.0f, 1.0f, false);
        CHECK(!level_skin::validate(MakeStream(1u, {draw}, true)));
        // With the first mesh's hash, a cache keyed by address would accept it.
        draw.mesh = firstHash;
        CHECK(!level_skin::validate(MakeStream(1u, {draw}, true)));
    }
}

TEST(LevelMeshCheck, MeshWithoutOwnerIsCheckedEveryTime)
{
    level_mesh_check::Cache<Mesh, int> cache;
    int calls = 0;
    const auto check = [&](const Mesh&) { return ++calls; };
    Mesh mesh;
    mesh.ib.assign(3u, 0u);
    const std::shared_ptr<const Mesh> unowned(std::shared_ptr<void>(), &mesh);
    CHECK_EQ(cache.result(unowned, check), 1);
    CHECK_EQ(cache.result(unowned, check), 2);
    CHECK(cache.indicesBelow(unowned, 0u, 3u, 1u));
    mesh.ib[0] = 60000u;
    CHECK(!cache.indicesBelow(unowned, 0u, 3u, 1u));
    CHECK_EQ(cache.size(), 0u);
}

TEST(LevelMeshCheck, ExpiredMeshesArePruned)
{
    level_mesh_check::Cache<Mesh, int> cache;
    int calls = 0;
    const auto check = [&](const Mesh&) { return ++calls; };
    const std::shared_ptr<const Mesh> live = std::make_shared<Mesh>();
    CHECK_EQ(cache.result(live, check), 1);
    for (int i = 0; i < 500; ++i) {
        const std::shared_ptr<const Mesh> passing = std::make_shared<Mesh>();
        cache.result(passing, check);
    }
    CHECK(cache.size() <= 65u);
    CHECK_EQ(calls, 501);
    CHECK_EQ(cache.result(live, check), 1); // a live entry survives pruning
    CHECK_EQ(calls, 501);
}

TEST(LevelMeshCheck, WindowSetResetsAtItsLimit)
{
    using Cache = level_mesh_check::Cache<Mesh, int>;
    Cache cache;
    auto mesh = std::make_shared<Mesh>();
    mesh->ib.assign(3u, 0u);
    const std::shared_ptr<const Mesh> published = mesh;
    for (uint32_t v = 1; v <= Cache::kMaxWindows; ++v)
        CHECK(cache.indicesBelow(published, 0u, 3u, v));
    mesh->ib[0] = 60000u; // in place, only to see which windows are scanned again
    CHECK(cache.indicesBelow(published, 0u, 3u, 1u)); // remembered
    mesh->ib[0] = 0u;
    CHECK(cache.indicesBelow(published, 0u, 3u, 50000u)); // full: the set restarts
    mesh->ib[0] = 60000u;
    CHECK(!cache.indicesBelow(published, 0u, 3u, 1u)); // forgotten, scanned, refused
}

TEST(LevelSkin, MaxDrawsAndVertexBounds)
{
    // 65536 rows is the ceiling and is accepted.
    Draw ceiling = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 65536u, 1u, 4u, 1.0f, 1.0f, false);
    CHECK(level_skin::validate(MakeStream(1u, {ceiling}, true)));

    // 65537 rows and a vertices word above the mesh size are rejected.
    Draw overRows = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 65537u, 1u, 4u, 1.0f, 1.0f, false);
    CHECK(!level_skin::validate(MakeStream(1u, {overRows}, true)));

    // 4096 draws accepted, 4097 rejected.
    std::vector<Draw> draws;
    draws.reserve(4096u);
    for (uint32_t i = 0; i < 4096u; ++i)
        draws.push_back(MakeDraw(i, 1u, "mat", i, 0u, 3u, 1u, 1u, 4u, 1.0f, 1.0f, false));
    CHECK(level_skin::validate(MakeStream(1u, draws, true)));
    draws.push_back(MakeDraw(5000u, 1u, "mat", 5000u, 0u, 3u, 1u, 1u, 4u, 1.0f, 1.0f, false));
    CHECK(!level_skin::validate(MakeStream(1u, draws, true)));
}

TEST(LevelSkin, ValidateStreamShape)
{
    const Stream inactive;
    CHECK(level_skin::validate(inactive));

    Stream inactiveGeneration;
    inactiveGeneration.generation = 1u;
    CHECK(!level_skin::validate(inactiveGeneration));

    Stream inactiveDraws;
    inactiveDraws.draws.push_back(BaseDraw());
    CHECK(!level_skin::validate(inactiveDraws));

    Stream activeEmpty;
    activeEmpty.active = true;
    CHECK(!level_skin::validate(activeEmpty)); // generation 0 with active

    Stream activeGood = MakeStream(1u, {BaseDraw()}, true);
    CHECK(level_skin::validate(activeGood));

    Draw objectOut = BaseDraw();
    objectOut.object = 65535u;
    CHECK(!level_skin::validate(MakeStream(1u, {objectOut}, true)));
    Draw childOut = BaseDraw();
    childOut.child = 65535u;
    CHECK(!level_skin::validate(MakeStream(1u, {childOut}, true)));
    Draw zeroLifetime = BaseDraw();
    zeroLifetime.lifetime = 0u;
    CHECK(!level_skin::validate(MakeStream(1u, {zeroLifetime}, true)));
    Draw zeroModel = BaseDraw();
    zeroModel.model = 0ull;
    CHECK(!level_skin::validate(MakeStream(1u, {zeroModel}, true)));
    Draw staleMesh = BaseDraw();
    staleMesh.mesh = staleMesh.mesh + 1ull;
    CHECK(!level_skin::validate(MakeStream(1u, {staleMesh}, true)));
}

TEST(LevelSkin, ReceiptVariableRows)
{
    Draw d0 = MakeDraw(7u, 9u, "mat", 4u, 0u, 3u, 2u, 3u, 2u, 1.0f, 2.0f, true);
    Draw d1 = MakeDraw(8u, 10u, "mat2", 6u, 0u, 3u, 2u, 1u, 1u, 3.0f, 3.0f, false);
    Stream s = MakeStream(4u, {d0, d1}, true);
    CHECK(level_skin::validate(s));

    const std::vector<uint32_t> rec = level_skin::receipt(s);
    const std::vector<uint32_t> exp = ExpectedReceipt(s);
    // Row 0: 47 header/matrix words + 24 palette words (2 bones).
    // Row 1: 47 header/matrix words + 12 palette words (1 bone).
    CHECK_EQ(exp.size(), static_cast<size_t>(95u + 71u));
    CHECK_EQ(rec.size(), exp.size());
    for (size_t i = 0; i < exp.size(); ++i)
        CHECK_EQ(rec[i], exp[i]);

    // Row 0 header: ordinal object lifetime modelLo/Hi child meshLo/Hi first
    // count vertices influences boneCount history generation.
    CHECK_EQ(rec[0], 0u);
    CHECK_EQ(rec[1], 7u);
    CHECK_EQ(rec[2], 9u);
    CHECK_EQ(rec[5], 4u);  // child
    CHECK_EQ(rec[8], 0u);  // first
    CHECK_EQ(rec[9], 3u);  // count
    CHECK_EQ(rec[10], 2u); // vertices
    CHECK_EQ(rec[11], 3u); // influences
    CHECK_EQ(rec[12], 2u); // boneCount
    CHECK_EQ(rec[13], 1u); // history
    CHECK_EQ(rec[14], 4u); // generation
    CHECK_EQ(rec[12], static_cast<uint32_t>(d0.palette.size()));
    CHECK_EQ(rec[15], FloatBits(d0.world[0]));
    CHECK_EQ(rec[46], FloatBits(d0.previous[15]));
    CHECK_EQ(rec[47], FloatBits(d0.palette[0].rows[0]));
    CHECK_EQ(rec[70], FloatBits(d0.palette[1].rows[11]));
    CHECK_EQ(rec[71], FloatBits(d0.previousPalette[0].rows[0]));
    CHECK_EQ(rec[94], FloatBits(d0.previousPalette[1].rows[11]));

    // Row 1 starts right after row 0 with the ordinal and its own sizes.
    CHECK_EQ(rec[95], 1u);  // ordinal
    CHECK_EQ(rec[96], 8u);  // object
    CHECK_EQ(rec[97], 10u); // lifetime
    CHECK_EQ(rec[100], 6u); // child
    CHECK_EQ(rec[103], 0u); // first
    CHECK_EQ(rec[104], 3u); // count
    CHECK_EQ(rec[105], 2u); // vertices
    CHECK_EQ(rec[106], 1u); // influences
    CHECK_EQ(rec[107], 1u); // boneCount
    CHECK_EQ(rec[108], 0u); // history false
    CHECK_EQ(rec[109], 4u); // generation
}

TEST(LevelSkin, DigestAndKeyDigestIndependent)
{
    Draw d0 = MakeDraw(7u, 9u, "mat", 4u, 0u, 3u, 2u, 3u, 2u, 1.0f, 2.0f, true);
    Draw d1 = MakeDraw(8u, 10u, "mat2", 6u, 0u, 6u, 2u, 4u, 3u, 3.0f, 3.0f, false);
    Stream s = MakeStream(4u, {d0, d1}, true);
    CHECK(level_skin::validate(s));

    CHECK_EQ(level_skin::digest(s), ExpectedDigest(s));
    CHECK_EQ(level_skin::keyDigest(s), ExpectedKeyDigest(s));
    CHECK(level_skin::digest(s) != level_skin::keyDigest(s));

    // One continuous stream across both variable-size rows: the key digest is
    // not a sum/xor of per-row hashes.
    Stream single = MakeStream(4u, {d0}, true);
    CHECK_EQ(level_skin::keyDigest(single), ExpectedKeyDigest(single));
    CHECK(level_skin::keyDigest(single) != level_skin::keyDigest(s));

    // Issue order matters.
    Stream swapped = MakeStream(4u, {d1, d0}, true);
    CHECK(level_skin::digest(swapped) != level_skin::digest(s));
    CHECK(level_skin::keyDigest(swapped) != level_skin::keyDigest(s));

    // Empty active view: zero words, offset basis.
    Stream empty = MakeStream(9u, {}, true);
    CHECK(level_skin::receipt(empty).empty());
    CHECK_EQ(level_skin::digest(empty), kRefOffsetBasis);
    CHECK_EQ(level_skin::keyDigest(empty), kRefOffsetBasis);

    Stream inactive;
    CHECK(level_skin::receipt(inactive).empty());
    CHECK_EQ(level_skin::digest(inactive), kRefOffsetBasis);
    CHECK_EQ(level_skin::keyDigest(inactive), kRefOffsetBasis);
}

TEST(LevelSkin, KeyProjectionExcludesPrevious)
{
    // keyDigest covers world and the current palette only; previous world and
    // previous palette belong to digest but not to the R4 key.
    Draw a = MakeDraw(1u, 2u, "mat", 3u, 0u, 3u, 2u, 2u, 4u, 1.0f, 2.0f, true);
    Draw b = a;
    MakeMatrix(b.previous, 3.0f);
    b.previousPalette = MakePalette(4u, 3.0f);
    Stream sa = MakeStream(5u, {a}, true);
    Stream sb = MakeStream(5u, {b}, true);
    CHECK(level_skin::validate(sa));
    CHECK(level_skin::validate(sb));
    CHECK_EQ(level_skin::keyDigest(sa), level_skin::keyDigest(sb));
    CHECK(level_skin::digest(sa) != level_skin::digest(sb));
    CHECK_EQ(level_skin::keyDigest(sa), ExpectedKeyDigest(sa));
}

TEST(LevelSkin, HistoryFirstFrameThenConsecutive)
{
    History h;
    Draw a = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5u, {a}, true);
    CHECK(h.resolve(s1, false, 100u));
    CHECK(!s1.draws[0].history);
    CHECK(SameMatrix(s1.draws[0].previous, s1.draws[0].world));
    CHECK(SamePalette(s1.draws[0].previousPalette, s1.draws[0].palette));

    Draw b = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5u, {b}, true);
    CHECK(h.resolve(s2, false, 101u));
    CHECK(s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, a.world));
    CHECK(SamePalette(s2.draws[0].previousPalette, a.palette));
}

TEST(LevelSkin, HistoryPaletteContentChangeKeepsContinuity)
{
    // The key carries the palette size, not the palette contents: a pose change
    // with the same bone count is continuous and previousPalette is the old
    // palette bitwise.
    History h;
    Draw a = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    Stream s1 = MakeStream(5u, {a}, true);
    CHECK(h.resolve(s1, false, 100u));

    Draw b = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    b.palette = MakePalette(4u, 7.5f);
    b.previousPalette = b.palette;
    Stream s2 = MakeStream(5u, {b}, true);
    CHECK(h.resolve(s2, false, 101u));
    CHECK(s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, a.world));
    CHECK(SamePalette(s2.draws[0].previousPalette, a.palette));
    CHECK(!SamePalette(s2.draws[0].previousPalette, b.palette));
}

TEST(LevelSkin, HistoryKeyChangesReset)
{
    History h;
    Draw a = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    CHECK(ResolveOne(h, 5u, a, false, 100u));

    // Palette size change.
    Draw size = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 5u, 2.0f, 2.0f, false);
    Stream sizeStream = MakeStream(5u, {size}, true);
    CHECK(h.resolve(sizeStream, false, 101u));
    CHECK(!sizeStream.draws[0].history);
    CHECK(SameMatrix(sizeStream.draws[0].previous, sizeStream.draws[0].world));
    CHECK(SamePalette(sizeStream.draws[0].previousPalette, sizeStream.draws[0].palette));

    // Mesh change at the same palette size and identity.
    Draw meshA = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 3.0f, 3.0f, false);
    CHECK(ResolveOne(h, 5u, meshA, false, 200u));
    Draw meshB = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 3u, 2u, 4u, 4.0f, 4.0f, false);
    CHECK(meshB.mesh != meshA.mesh);
    Stream meshStream = MakeStream(5u, {meshB}, true);
    CHECK(h.resolve(meshStream, false, 201u));
    CHECK(!meshStream.draws[0].history);
    CHECK(SameMatrix(meshStream.draws[0].previous, meshStream.draws[0].world));

    // Lifetime, model, child and object changes.
    Draw base = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 5.0f, 5.0f, false);
    CHECK(ResolveOne(h, 5u, base, false, 300u));
    Draw lifetime = MakeDraw(1u, 11u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 6.0f, 6.0f, false);
    Stream lifetimeStream = MakeStream(5u, {lifetime}, true);
    CHECK(h.resolve(lifetimeStream, false, 301u));
    CHECK(!lifetimeStream.draws[0].history);
    Draw model = MakeDraw(1u, 10u, "mat2", 2u, 0u, 3u, 2u, 2u, 4u, 6.0f, 6.0f, false);
    Stream modelStream = MakeStream(5u, {model}, true);
    CHECK(h.resolve(modelStream, false, 302u));
    CHECK(!modelStream.draws[0].history);
    Draw child = MakeDraw(1u, 10u, "mat", 9u, 0u, 3u, 2u, 2u, 4u, 7.0f, 7.0f, false);
    Stream childStream = MakeStream(5u, {child}, true);
    CHECK(h.resolve(childStream, false, 303u));
    CHECK(!childStream.draws[0].history);
    Draw object = MakeDraw(2u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 8.0f, 8.0f, false);
    Stream objectStream = MakeStream(5u, {object}, true);
    CHECK(h.resolve(objectStream, false, 304u));
    CHECK(!objectStream.draws[0].history);
}

TEST(LevelSkin, HistoryGapAndPipIndependence)
{
    History h;
    Draw a = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    CHECK(ResolveOne(h, 5u, a, false, 100u));
    Draw b = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 2.0f, 2.0f, false);
    CHECK(ResolveOne(h, 5u, b, false, 101u));

    // Main frame 103: 102 is missing, so continuity resets.
    Draw c = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 3.0f, 3.0f, false);
    Stream main = MakeStream(5u, {c}, true);
    CHECK(h.resolve(main, false, 103u));
    CHECK(!main.draws[0].history);

    // PiP frames are independent: 100 then 101 consecutive.
    Draw pa = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 5.0f, 5.0f, false);
    Stream pipA = MakeStream(5u, {pa}, true);
    CHECK(h.resolve(pipA, true, 100u));
    CHECK(!pipA.draws[0].history);
    Draw pb = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 6.0f, 6.0f, false);
    Stream pipB = MakeStream(5u, {pb}, true);
    CHECK(h.resolve(pipB, true, 101u));
    CHECK(pipB.draws[0].history);
    CHECK(SameMatrix(pipB.draws[0].previous, pa.world));

    // A PiP gap (102 missing) does not disturb the main slot at 104.
    Draw pd = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 7.0f, 7.0f, false);
    Stream pipD = MakeStream(5u, {pd}, true);
    CHECK(h.resolve(pipD, true, 103u));
    CHECK(!pipD.draws[0].history);
    Draw e = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 9.0f, 9.0f, false);
    Stream mainE = MakeStream(5u, {e}, true);
    CHECK(h.resolve(mainE, false, 104u));
    CHECK(mainE.draws[0].history);
    CHECK(SameMatrix(mainE.draws[0].previous, c.world));
}

TEST(LevelSkin, HistoryNonIncreasingFrame)
{
    History h;
    Draw a = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    CHECK(ResolveOne(h, 5u, a, false, 100u));
    Draw b = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 2.0f, 2.0f, false);
    Stream rejected = MakeStream(5u, {b}, true);
    CHECK(!h.resolve(rejected, false, 100u));
    CHECK(!rejected.draws[0].history);
    CHECK(SameMatrix(rejected.draws[0].previous, rejected.draws[0].world));
    // The rejected frame did not advance: 101 is still consecutive to 100.
    Draw c = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 3.0f, 3.0f, false);
    Stream s3 = MakeStream(5u, {c}, true);
    CHECK(h.resolve(s3, false, 101u));
    CHECK(s3.draws[0].history);
    CHECK(SameMatrix(s3.draws[0].previous, a.world));
}

TEST(LevelSkin, HistoryGenerationChanges)
{
    History h;
    Draw a = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    CHECK(ResolveOne(h, 5u, a, false, 100u));

    // Generation regression is rejected and does not advance.
    Draw b = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 2.0f, 2.0f, false);
    Stream regression = MakeStream(4u, {b}, true);
    CHECK(!h.resolve(regression, false, 101u));
    CHECK(!regression.draws[0].history);

    // A new generation is accepted but not continuous.
    Draw c = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 3.0f, 3.0f, false);
    Stream newer = MakeStream(6u, {c}, true);
    CHECK(h.resolve(newer, false, 100u));
    CHECK(!newer.draws[0].history);
    CHECK(SameMatrix(newer.draws[0].previous, newer.draws[0].world));

    // Same generation as the accepted newer one and consecutive frame.
    Draw d = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 4.0f, 4.0f, false);
    Stream same = MakeStream(6u, {d}, true);
    CHECK(h.resolve(same, false, 101u));
    CHECK(same.draws[0].history);
    CHECK(SameMatrix(same.draws[0].previous, c.world));
}

TEST(LevelSkin, HistoryEmptyStreamBreaksContinuity)
{
    History h;
    Draw a = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    CHECK(ResolveOne(h, 5u, a, false, 100u));

    // Active empty stream (occlusion) is accepted but has no keys.
    Stream empty = MakeStream(5u, {}, true);
    CHECK(h.resolve(empty, false, 101u));

    // Frame 102: the empty frame broke continuity.
    Draw b = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5u, {b}, true);
    CHECK(h.resolve(s2, false, 102u));
    CHECK(!s2.draws[0].history);
    CHECK(SameMatrix(s2.draws[0].previous, s2.draws[0].world));

    // Inactive (absent) streams are never accepted.
    Stream absent;
    CHECK(!h.resolve(absent, false, 103u));
}

TEST(LevelSkin, HistoryAtomicFailureNoMutation)
{
    History h;
    Draw a = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    CHECK(ResolveOne(h, 5u, a, false, 100u));

    // Mesh identity mismatch: resolve must fail without touching the draws.
    Draw bad = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 2.0f, 2.0f, false);
    bad.mesh = bad.mesh + 1ull;
    Stream badStream = MakeStream(5u, {bad}, true);
    const float worldBefore[16] = {bad.world[0], bad.world[1], bad.world[2], bad.world[3],
                                   bad.world[4], bad.world[5], bad.world[6], bad.world[7],
                                   bad.world[8], bad.world[9], bad.world[10], bad.world[11],
                                   bad.world[12], bad.world[13], bad.world[14], bad.world[15]};
    CHECK(!h.resolve(badStream, false, 101u));
    CHECK(!badStream.draws[0].history);
    CHECK(SameMatrix(badStream.draws[0].previous, badStream.draws[0].world));
    CHECK(SameMatrix(badStream.draws[0].world, worldBefore));

    // The rejected frame did not advance: 101 is consecutive to 100.
    Draw good = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 3.0f, 3.0f, false);
    Stream s = MakeStream(5u, {good}, true);
    CHECK(h.resolve(s, false, 101u));
    CHECK(s.draws[0].history);
    CHECK(SameMatrix(s.draws[0].previous, a.world));
}

TEST(LevelSkin, HistoryOverwritesInputFields)
{
    History h;
    // Stale previous data from the producer (including a non-finite value) is
    // an output of resolve, never an input it validates.
    Draw d = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, true);
    d.previous[0] = std::numeric_limits<float>::quiet_NaN();
    d.previousPalette = MakePalette(4u, 99.0f);

    Stream s = MakeStream(5u, {d}, true);
    CHECK(h.resolve(s, false, 100u));
    CHECK(!s.draws[0].history);
    CHECK(SameMatrix(s.draws[0].previous, s.draws[0].world));
    CHECK(SamePalette(s.draws[0].previousPalette, s.draws[0].palette));
}

TEST(LevelSkin, HistoryClearDropsContinuity)
{
    History h;
    Draw a = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 1.0f, 1.0f, false);
    CHECK(ResolveOne(h, 5u, a, false, 100u));
    Draw b = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 2.0f, 2.0f, false);
    Stream s2 = MakeStream(5u, {b}, true);
    CHECK(h.resolve(s2, false, 101u));
    CHECK(s2.draws[0].history);

    h.clear();
    // Same generation and next frame, but continuity is gone; the old
    // generation baseline is gone too, so frame 102 is accepted.
    Draw c = MakeDraw(1u, 10u, "mat", 2u, 0u, 3u, 2u, 2u, 4u, 3.0f, 3.0f, false);
    Stream s3 = MakeStream(5u, {c}, true);
    CHECK(h.resolve(s3, false, 102u));
    CHECK(!s3.draws[0].history);
    CHECK(SameMatrix(s3.draws[0].previous, s3.draws[0].world));
    CHECK(SamePalette(s3.draws[0].previousPalette, s3.draws[0].palette));
}
} // namespace

TEST(LevelSkin, PnHandsVelocityStagesShareDeferredGeometry)
{
    using Microsoft::WRL::ComPtr;
    const std::string source = level_skin::pnVelocitySource();
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    const auto reflect = [&](const char* entry, const char* profile) {
        ComPtr<ID3DBlob> code, errors;
        const HRESULT compiled = D3DCompile(source.data(), source.size(), "level_skin_pn_velocity",
            nullptr, nullptr, entry, profile, flags, 0, &code, &errors);
        if (FAILED(compiled))
            mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) :
                "D3DCompile failed");
        ComPtr<ID3D11ShaderReflection> reflection;
        if (SUCCEEDED(compiled))
            CHECK(SUCCEEDED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(),
                IID_PPV_ARGS(reflection.GetAddressOf()))));
        return reflection;
    };
    const auto vs = reflect("VSDeferred", "vs_5_0");
    const auto hs = reflect("HSModel", "hs_5_0");
    const auto ds = reflect("DSModel", "ds_5_0");
    const auto ps = reflect("PSPnVelocity", "ps_5_0");
    if (!vs || !hs || !ds || !ps)
        return;

    D3D11_SHADER_VARIABLE_DESC previous{};
    CHECK(SUCCEEDED(vs->GetConstantBufferByName("LevelSkinConstants")
        ->GetVariableByName("prevHudVp")->GetDesc(&previous)));
    CHECK_EQ(previous.StartOffset, offsetof(level_skin::PnVelocityConstants, previousVp));
    CHECK_EQ(previous.Size, sizeof(level_skin::PnVelocityConstants::previousVp));

    for (auto* stage : {hs.Get(), ds.Get()})
    {
        D3D11_SHADER_INPUT_BIND_DESC pn{};
        CHECK(SUCCEEDED(stage->GetResourceBindingDescByName("LevelModelPN", &pn)));
        CHECK_EQ(pn.BindPoint, 3u);
        D3D11_SHADER_DESC desc{};
        CHECK(SUCCEEDED(stage->GetDesc(&desc)));
        CHECK_EQ(desc.BoundResources, 1u);
    }

    D3D11_SHADER_DESC desc{};
    CHECK(SUCCEEDED(ps->GetDesc(&desc)));
    CHECK_EQ(desc.BoundResources, 1u); // b0: the raster jitter to remove
    D3D11_SHADER_VARIABLE_DESC jitter{};
    CHECK(SUCCEEDED(ps->GetConstantBufferByName("LevelSkinConstants")
        ->GetVariableByName("hudJitter")->GetDesc(&jitter)));
    CHECK_EQ(jitter.StartOffset, offsetof(level_skin::DeferredConstants, pad));
    CHECK_EQ(desc.OutputParameters, 1u);
    D3D11_SIGNATURE_PARAMETER_DESC target{};
    CHECK(SUCCEEDED(ps->GetOutputParameterDesc(0, &target)));
    CHECK_EQ(target.SystemValueType, D3D_NAME_TARGET);
    CHECK_EQ(target.Mask, 3u);
}

// The HUD eyecup constants sit where the C++ tails put them (W1, Claude Sonnet 5.6).
TEST(LevelSkin, HudVelocityEyecupLayoutMatches)
{
    using Microsoft::WRL::ComPtr;
    const D3D_SHADER_MACRO macros[] = {{"HUD_VELOCITY", "1"}, {nullptr, nullptr}};
    ComPtr<ID3DBlob> code, errors;
    const HRESULT compiled = D3DCompile(level_object_velocity::source, sizeof(level_object_velocity::source) - 1,
        "level_object_velocity", macros, nullptr, "VSSkin", "vs_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(compiled))
    {
        mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "D3DCompile failed");
        return;
    }
    ComPtr<ID3D11ShaderReflection> reflection;
    CHECK(SUCCEEDED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(reflection.GetAddressOf()))));
    if (!reflection)
        return;
    D3D11_SHADER_VARIABLE_DESC eyecup{};
    CHECK(SUCCEEDED(reflection->GetConstantBufferByName("ObjectVelocityConstants")
        ->GetVariableByName("pip_eyecup_c")->GetDesc(&eyecup)));
    CHECK_EQ(eyecup.StartOffset, offsetof(level_object_velocity::Constants, eyecup));
}

