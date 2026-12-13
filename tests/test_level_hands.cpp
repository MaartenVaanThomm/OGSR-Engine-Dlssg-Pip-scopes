#include "mini_test.h"

#include "../ogsr_engine/Include/level_hands.h"
#include "../ogsr_engine/Include/level_rigid.h"
#include "../ogsr_engine/Include/level_skin.h"
#include "../ogsr_engine/Include/level_view.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// CPU-only tests for the portable first-person hands validation
// (ogsr_engine/Include/level_hands.h, frozen N6 M3 interface) and the two
// appended level_view::View fields. Covers the whole portable contract
// without an engine, D3D, device, WARP or game state:
//  - View field defaults and independence from the skin stream,
//  - the inactive path: valid exactly with generation 0 and no draws (even
//    with a garbage projection or an inactive skin), PiP always inactive,
//  - the active path: !pip, skin.active, matching nonzero generation,
//  - the offline validator's projection conditions exactly, even for empty
//    hands: finite words, numeric zeros at [12] [13] [15] with either sign
//    (the -0.0f regression), the [14] depth word on both float32-exact
//    decimal bounds, the (3,7,11) perspective axis bounds, and the bitwise
//    world-VP rejection,
//  - the hands-only rules: arm slot namespace 1/2, shared geometry across
//    slots, the per-slot and cross-slot (loaded pair) lifetime regressions,
//  - the reused level_skin stream rules reached through this seam (mesh
//    identity, duplicate keys, palette bounds, the frozen 4096 draw limit),
//  - the reused level_skin::History hands reset contract: first frame,
//    consecutive reuse, mesh/slot/lifetime/child/palette-size changes,
//    non-adjacent and hidden frames, generation changes, and independence
//    from the world skin history instance,
//  - the reused receipt/digest/keyDigest grammar for main.hands rows.
// The reference receipt words and hashes are recomputed independently of
// the headers in this file.
// Author: MiMo-V2.6-Pro (Xiaomi, T3 Code)

namespace
{
using level_skin::Bone;
using level_skin::Draw;
using level_skin::History;
using level_skin::Mesh;
using level_skin::Stream;
using level_skin::Vertex;

// --- builders: valid 1W geometry, palettes and hand draws ---

std::shared_ptr<const Mesh> MakeMesh(float bump, uint32_t rows = 3u)
{
    auto m = std::make_shared<Mesh>();
    m->influences = 1u;
    m->vb.resize(rows);
    for (uint32_t i = 0; i < rows; ++i)
    {
        Vertex& v = m->vb[i];
        v.position[0] = static_cast<float>(i) + 1.0f + bump;
        v.position[1] = 2.0f;
        v.position[2] = 3.0f;
        v.normal[2] = 1.0f;
        v.joints[0] = static_cast<uint16_t>(i % 4u);
        v.weights[0] = 1.0f;
    }
    m->ib.resize(3u);
    m->ib[0] = 0u;
    m->ib[1] = rows > 1u ? 1u : 0u;
    m->ib[2] = rows > 2u ? 2u : 0u;
    return m;
}

std::vector<Bone> MakePalette(uint32_t size, float x)
{
    std::vector<Bone> palette(size);
    for (uint32_t b = 0; b < size; ++b)
    {
        Bone& bone = palette[b];
        bone.rows[0] = 1.0f;
        bone.rows[5] = 1.0f;
        bone.rows[10] = 1.0f;
        bone.rows[3] = x + static_cast<float>(b);
        bone.rows[7] = -x;
        bone.rows[11] = x * 0.5f;
    }
    return palette;
}

void MakeMatrix(float m[16], float x)
{
    for (uint32_t i = 0; i < 16u; ++i)
        m[i] = 0.0f;
    m[0] = 1.0f;
    m[5] = 1.0f;
    m[10] = 1.0f;
    m[12] = x;
    m[15] = 1.0f;
}

Draw MakeHand(uint32_t slot, uint32_t lifetime, const char* name, uint32_t child,
              const std::shared_ptr<const Mesh>& mesh, uint32_t paletteSize, float x)
{
    Draw d;
    d.object = slot;
    d.lifetime = lifetime;
    d.model = level_rigid::modelHash(name);
    d.child = child;
    d.mesh = level_skin::meshHash(*mesh);
    d.first = 0u;
    d.count = 3u;
    d.vertices = static_cast<uint32_t>(mesh->vb.size());
    d.geometry = mesh;
    d.palette = MakePalette(paletteSize, x);
    d.previousPalette = d.palette;
    MakeMatrix(d.world, x);
    std::memcpy(d.previous, d.world, sizeof(d.previous));
    d.history = false;
    return d;
}

// A valid HUD-like projection: zeros except the z axis word [11] = 1 and the
// depth word [14] = -0.005, distinct from any world VP.
void MakeHudProjection(float p[16])
{
    for (uint32_t i = 0; i < 16u; ++i)
        p[i] = 0.0f;
    p[11] = 1.0f;
    p[14] = -0.005f;
}

void MakeWorldVp(float p[16])
{
    for (uint32_t i = 0; i < 16u; ++i)
        p[i] = 0.0f;
    p[0] = 1.0f;
    p[5] = 1.0f;
    p[10] = 1.0f;
    p[15] = 1.0f;
}

level_view::View MakeView(uint32_t generation)
{
    level_view::View v{};
    v.pip = false;
    v.frame = 10u;
    v.play = 1u;
    v.width = 64u;
    v.height = 64u;
    MakeWorldVp(v.viewProjection);
    v.directory = L"test";
    v.skin.active = true;
    v.skin.generation = generation;
    v.hands.active = true;
    v.hands.generation = generation;
    MakeHudProjection(v.handsProjection);
    return v;
}

Stream MakeStream(std::vector<Draw> draws, uint32_t generation)
{
    Stream s;
    s.active = true;
    s.generation = generation;
    s.draws = std::move(draws);
    return s;
}

// --- failure-path assertions with the exact diagnostic token ---

bool SameMatrix(const float a[16], const float b[16])
{
    return std::memcmp(a, b, 16 * sizeof(float)) == 0;
}

bool SamePalette(const std::vector<Bone>& a, const std::vector<Bone>& b)
{
    if (a.size() != b.size())
        return false;
    if (a.empty())
        return true;
    return std::memcmp(a.data(), b.data(), a.size() * sizeof(Bone)) == 0;
}

#define CHECK_INVALID(view, token)                                              \
    do                                                                          \
    {                                                                           \
        std::string err_;                                                       \
        if (level_hands::validate((view), err_))                                \
            mini::Fail(__FILE__, __LINE__, "expected invalid: " token);         \
        else if (!(err_ == (token)))                                            \
            mini::Fail(__FILE__, __LINE__, "expected " token ", got " + err_);  \
    } while (0)

#define CHECK_VALID(view)                                                       \
    do                                                                          \
    {                                                                           \
        std::string err_;                                                       \
        if (!level_hands::validate((view), err_))                               \
            mini::Fail(__FILE__, __LINE__, "expected valid, got " + err_);      \
    } while (0)

// --- independent FNV-1a 64 reference over explicit little-endian words ---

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
    void U32(uint32_t v)
    {
        for (int i = 0; i < 4; ++i)
            Byte(static_cast<uint8_t>(v >> (8 * i)));
    }
    void Float(float f) { U32(FloatBits(f)); }
};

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
        for (uint32_t i = 0; i < 16u; ++i)
            words.push_back(FloatBits(d.world[i]));
        for (uint32_t i = 0; i < 16u; ++i)
            words.push_back(FloatBits(d.previous[i]));
        for (const Bone& bone : d.palette)
            for (uint32_t r = 0; r < 12u; ++r)
                words.push_back(FloatBits(bone.rows[r]));
        for (const Bone& bone : d.previousPalette)
            for (uint32_t r = 0; r < 12u; ++r)
                words.push_back(FloatBits(bone.rows[r]));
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
        for (uint32_t i = 0; i < 16u; ++i)
            h.Float(d.world[i]);
        for (const Bone& bone : d.palette)
            for (uint32_t r = 0; r < 12u; ++r)
                h.Float(bone.rows[r]);
    }
    return h.state;
}

} // namespace

// --- View fields ---

TEST(LevelHands, ViewHandsFieldsDefault)
{
    level_view::View v{};
    CHECK(!v.hands.active);
    CHECK_EQ(v.hands.generation, 0u);
    CHECK(v.hands.draws.empty());
    for (uint32_t i = 0; i < 16u; ++i)
        CHECK_EQ(v.handsProjection[i], 0.0f);
    // The hands stream is independent of the skin stream it is paired with.
    v.skin.active = true;
    v.skin.generation = 9u;
    CHECK(!v.hands.active);
    CHECK_EQ(v.hands.generation, 0u);
}

// --- inactive path ---

TEST(LevelHands, InactiveHandsValidOnlyAsEmpty)
{
    level_view::View v = MakeView(5u);
    v.hands.active = false;
    v.hands.generation = 0u;
    CHECK_VALID(v); // active skin, armed-looking projection: fine when inactive
    v.skin.active = false;
    v.pip = true;
    for (uint32_t i = 0; i < 16u; ++i)
        v.handsProjection[i] = std::nanf("");
    CHECK_VALID(v); // nothing but stream shape is inspected on this path
}

TEST(LevelHands, InactiveRejectsGenerationOrDraws)
{
    const auto mesh = MakeMesh(0.0f);
    level_view::View v = MakeView(5u);
    v.hands.active = false;
    v.hands.generation = 1u;
    CHECK_INVALID(v, "hands_inactive_generation");
    v.hands.generation = 0u;
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f));
    CHECK_INVALID(v, "hands_inactive_draws");
}

// --- active path: main, skin pairing, generation ---

TEST(LevelHands, ActiveRequiresMainSkinGeneration)
{
    level_view::View v = MakeView(5u);
    CHECK_VALID(v);
    v.pip = true;
    CHECK_INVALID(v, "hands_active_on_pip");
    v.pip = false;
    v.skin.active = false;
    CHECK_INVALID(v, "hands_without_active_skin");
    v.skin.active = true;
    v.hands.generation = 0u;
    CHECK_INVALID(v, "hands_zero_generation");
    v.hands.generation = 4u;
    CHECK_INVALID(v, "hands_generation_mismatch");
    v.hands.generation = 5u;
    CHECK_VALID(v);
}

TEST(LevelHands, ActiveEmptyDrawsValid)
{
    level_view::View v = MakeView(5u); // preplay or hidden frame: zero draws
    v.hands.draws.clear();
    CHECK_VALID(v);
}

TEST(LevelHands, SharedGeometryBothSlotsValid)
{
    const auto shared = MakeMesh(0.0f);
    level_view::View v = MakeView(5u);
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 0u, shared, 4u, 1.0f));
    v.hands.draws.push_back(MakeHand(2u, 7u, "arm", 0u, shared, 4u, 2.0f));
    CHECK_VALID(v); // both slots valid in one view even with shared geometry
    // Two leaves of one slot may share geometry when the child differs.
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 1u, shared, 4u, 3.0f));
    CHECK_VALID(v);
}

// --- arm slot namespace ---

TEST(LevelHands, ArmSlotNamespace)
{
    const auto mesh = MakeMesh(0.0f);
    level_view::View v = MakeView(5u);
    v.hands.draws.push_back(MakeHand(0u, 7u, "arm", 0u, mesh, 4u, 1.0f));
    CHECK_INVALID(v, "hands_slot_invalid");
    v.hands.draws[0] = MakeHand(3u, 7u, "arm", 0u, mesh, 4u, 1.0f);
    CHECK_INVALID(v, "hands_slot_invalid");
    v.hands.draws[0] = MakeHand(65534u, 7u, "arm", 0u, mesh, 4u, 1.0f);
    CHECK_INVALID(v, "hands_slot_invalid");
    v.hands.draws[0] = MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f);
    CHECK_VALID(v);
    v.hands.draws[0] = MakeHand(2u, 7u, "arm", 0u, mesh, 4u, 1.0f);
    CHECK_VALID(v);
}

// --- loaded-pair lifetime regressions ---

TEST(LevelHands, PairLifetimeMismatchAcrossSlots)
{
    const auto mesh = MakeMesh(0.0f);
    level_view::View v = MakeView(5u);
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f));
    v.hands.draws.push_back(MakeHand(2u, 8u, "arm", 0u, mesh, 4u, 2.0f));
    CHECK_INVALID(v, "hands_pair_lifetime_mismatch");
    v.hands.draws[1] = MakeHand(2u, 7u, "arm", 0u, mesh, 4u, 2.0f);
    CHECK_VALID(v);
    // A hidden second slot leaves the single slot's lifetime unconstrained.
    v.hands.draws.resize(1u);
    CHECK_VALID(v);
}

TEST(LevelHands, PerSlotLifetimeMismatch)
{
    const auto mesh = MakeMesh(0.0f);
    level_view::View v = MakeView(5u);
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f));
    v.hands.draws.push_back(MakeHand(1u, 8u, "arm", 1u, mesh, 4u, 2.0f));
    CHECK_INVALID(v, "hands_slot_lifetime_mismatch");
    v.hands.draws[1] = MakeHand(1u, 7u, "arm", 1u, mesh, 4u, 2.0f);
    CHECK_VALID(v);
}

// --- projection conditions (exact match of the offline validator) ---

TEST(LevelHands, ProjectionZeroWordsEitherSign)
{
    const auto mesh = MakeMesh(0.0f);
    level_view::View v = MakeView(5u);
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f));
    // Regression: numeric zeros accept either sign at [12] [13] [15].
    v.handsProjection[12] = -0.0f;
    v.handsProjection[13] = -0.0f;
    v.handsProjection[15] = -0.0f;
    CHECK_VALID(v);
    v.handsProjection[13] = 0.0f;
    CHECK_VALID(v);
    v.handsProjection[12] = 1e-30f; // tiny but numeric nonzero
    CHECK_INVALID(v, "hands_projection_zero_words");
    v.handsProjection[12] = 0.0f;
    v.handsProjection[13] = 0.25f;
    CHECK_INVALID(v, "hands_projection_zero_words");
    v.handsProjection[13] = 0.0f;
    v.handsProjection[15] = -0.5f;
    CHECK_INVALID(v, "hands_projection_zero_words");
    v.handsProjection[15] = -0.0f;
    CHECK_VALID(v); // the rejected word back to either zero sign
}

TEST(LevelHands, ProjectionDepthWordBounds)
{
    level_view::View v = MakeView(5u);
    v.hands.draws.clear();
    // The decimal bounds compare against the float32 value exactly like the
    // offline validator: float32(0.00499) is below 0.00499 and float32
    // (0.00501) is within 0.00501, so the low bound is exclusive of the
    // literal and the high bound includes it.
    v.handsProjection[14] = -0.005f;
    CHECK_VALID(v);
    v.handsProjection[14] = -std::nextafter(0.00499f, 0.0f);
    CHECK_INVALID(v, "hands_projection_depth_range");
    v.handsProjection[14] = -std::nextafter(0.00499f, 1.0f);
    CHECK_VALID(v);
    v.handsProjection[14] = -0.00501f;
    CHECK_VALID(v);
    v.handsProjection[14] = -std::nextafter(0.00501f, 1.0f);
    CHECK_INVALID(v, "hands_projection_depth_range");
    v.handsProjection[14] = -0.0049f;
    CHECK_INVALID(v, "hands_projection_depth_range");
    v.handsProjection[14] = -0.0051f;
    CHECK_INVALID(v, "hands_projection_depth_range");
    v.handsProjection[14] = 0.005f;
    CHECK_INVALID(v, "hands_projection_depth_sign");
    v.handsProjection[14] = -0.0f;
    CHECK_INVALID(v, "hands_projection_depth_sign");
}

TEST(LevelHands, ProjectionAxisBounds)
{
    level_view::View v = MakeView(5u);
    v.hands.draws.clear();
    v.handsProjection[3] = 0.0f;
    v.handsProjection[7] = 0.0f;
    v.handsProjection[11] = 1.0f;
    CHECK_VALID(v);
    v.handsProjection[11] = -1.0f; // any nonzero unit axis
    CHECK_VALID(v);
    v.handsProjection[3] = 0.6f;
    v.handsProjection[11] = 0.8f;
    CHECK_VALID(v);
    v.handsProjection[3] = 0.0f;
    v.handsProjection[11] = 1.00005f;
    CHECK_VALID(v);
    v.handsProjection[11] = 0.99995f;
    CHECK_VALID(v);
    v.handsProjection[11] = 1.0002f;
    CHECK_INVALID(v, "hands_projection_axis_length");
    v.handsProjection[11] = 0.9998f;
    CHECK_INVALID(v, "hands_projection_axis_length");
    v.handsProjection[11] = 2.0f;
    CHECK_INVALID(v, "hands_projection_axis_length");
    v.handsProjection[11] = 0.0f;
    CHECK_INVALID(v, "hands_projection_axis_zero");
}

TEST(LevelHands, ProjectionRejectsWorldVp)
{
    // A world VP that itself satisfies every other projection condition, so
    // the bitwise world-VP rejection is the only failing rule.
    level_view::View v = MakeView(5u);
    MakeHudProjection(v.viewProjection);
    MakeHudProjection(v.handsProjection);
    CHECK_INVALID(v, "hands_projection_is_world_vp");
    v.handsProjection[0] = 0.25f;
    CHECK_VALID(v);
}

TEST(LevelHands, ProjectionCheckedWhenActiveEmpty)
{
    level_view::View v = MakeView(5u);
    v.hands.draws.clear();
    MakeHudProjection(v.viewProjection);
    MakeHudProjection(v.handsProjection);
    CHECK_INVALID(v, "hands_projection_is_world_vp"); // empty hands still checked
    MakeWorldVp(v.viewProjection);
    v.handsProjection[3] = 0.3f;
    v.handsProjection[7] = 0.4f;
    v.handsProjection[11] = 0.0f; // zero axis, no draws at all
    CHECK_INVALID(v, "hands_projection_axis_length");
    v.handsProjection[3] = 0.0f;
    v.handsProjection[7] = 0.0f;
    v.handsProjection[11] = 1.0f;
    CHECK_VALID(v);
}

TEST(LevelHands, ProjectionNonFiniteRejected)
{
    level_view::View v = MakeView(5u);
    v.hands.draws.clear();
    v.handsProjection[6] = std::nanf("");
    CHECK_INVALID(v, "hands_projection_non_finite");
    v.handsProjection[6] = 0.0f;
    v.handsProjection[9] = std::numeric_limits<float>::infinity();
    CHECK_INVALID(v, "hands_projection_non_finite");
}

// --- reused level_skin stream rules through this seam ---

TEST(LevelHands, ReusedStreamRules)
{
    const auto mesh = MakeMesh(0.0f);
    level_view::View v = MakeView(5u);
    Draw bad = MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f);
    bad.mesh += 1u; // immutable mesh identity (reused level_skin::validate)
    v.hands.draws.push_back(bad);
    CHECK_INVALID(v, "hands_stream_invalid");

    // Duplicate (object,lifetime,model,child) tuple is the reused M2 rule.
    v.hands.draws.clear();
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f));
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 2.0f));
    CHECK_INVALID(v, "hands_stream_invalid");

    // Palette bound: 1..128 bones for this paired profile.
    v.hands.draws.clear();
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 0u, mesh, 128u, 1.0f));
    CHECK_VALID(v);
    v.hands.draws[0] = MakeHand(1u, 7u, "arm", 0u, mesh, 129u, 1.0f);
    CHECK_INVALID(v, "hands_stream_invalid");
}

TEST(LevelHands, ReusedDrawLimitBoundary)
{
    const auto mesh = MakeMesh(0.0f);
    level_view::View v = MakeView(5u);
    v.hands.draws.clear();
    // 2048 children per slot, both slots, one lifetime: exactly 4096 keys.
    for (uint32_t slot = 1u; slot <= 2u; ++slot)
        for (uint32_t child = 0u; child < 2048u; ++child)
            v.hands.draws.push_back(MakeHand(slot, 7u, "arm", child, mesh, 4u, 1.0f));
    CHECK_EQ(v.hands.draws.size(), static_cast<size_t>(4096));
    CHECK_VALID(v);
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 2048u, mesh, 4u, 1.0f));
    CHECK_INVALID(v, "hands_stream_invalid");
}

// --- reused level_skin::History hands reset contract (main only) ---

TEST(LevelHands, HistoryFirstFrameThenConsecutive)
{
    History history;
    const auto mesh = MakeMesh(0.0f);
    Stream first = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f)}, 5u);
    CHECK(history.resolve(first, false, 10u));
    CHECK(!first.draws[0].history);
    CHECK(SameMatrix(first.draws[0].previous, first.draws[0].world));
    CHECK(SamePalette(first.draws[0].previousPalette, first.draws[0].palette));

    float priorWorld[16];
    std::memcpy(priorWorld, first.draws[0].world, sizeof(priorWorld));
    const std::vector<Bone> priorPalette = first.draws[0].palette;

    Stream second = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 2.0f)}, 5u);
    CHECK(history.resolve(second, false, 11u));
    CHECK(second.draws[0].history);
    CHECK(SameMatrix(second.draws[0].previous, priorWorld));
    CHECK(SamePalette(second.draws[0].previousPalette, priorPalette));
}

TEST(LevelHands, HistoryKeyChangesReset)
{
    const auto meshA = MakeMesh(0.0f);
    const auto meshB = MakeMesh(0.25f);
    // Each frozen key field - mesh, slot, lifetime, child, palette size -
    // resets the previous world and palette bitwise on the next frame.
    struct KeyCase
    {
        const char* what;
        Draw a;
        Draw b;
    };
    const KeyCase cases[] = {
        {"mesh", MakeHand(1u, 7u, "arm", 0u, meshA, 4u, 1.0f), MakeHand(1u, 7u, "arm", 0u, meshB, 4u, 2.0f)},
        {"slot", MakeHand(1u, 7u, "arm", 0u, meshA, 4u, 1.0f), MakeHand(2u, 7u, "arm", 0u, meshA, 4u, 2.0f)},
        {"lifetime", MakeHand(1u, 7u, "arm", 0u, meshA, 4u, 1.0f), MakeHand(1u, 8u, "arm", 0u, meshA, 4u, 2.0f)},
        {"child", MakeHand(1u, 7u, "arm", 0u, meshA, 4u, 1.0f), MakeHand(1u, 7u, "arm", 1u, meshA, 4u, 2.0f)},
        {"palette", MakeHand(1u, 7u, "arm", 0u, meshA, 4u, 1.0f), MakeHand(1u, 7u, "arm", 0u, meshA, 5u, 2.0f)},
    };
    for (const auto& c : cases)
    {
        History history;
        Stream first = MakeStream({c.a}, 5u);
        CHECK(history.resolve(first, false, 10u));
        Stream second = MakeStream({c.b}, 5u);
        CHECK(history.resolve(second, false, 11u));
        if (second.draws[0].history || !SameMatrix(second.draws[0].previous, second.draws[0].world) ||
            !SamePalette(second.draws[0].previousPalette, second.draws[0].palette))
            mini::Fail(__FILE__, __LINE__, std::string("no bitwise reset after ") + c.what + " change");
    }
}

TEST(LevelHands, HistoryNonAdjacentAndHiddenReset)
{
    History history;
    const auto mesh = MakeMesh(0.0f);
    Stream f1 = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f)}, 5u);
    CHECK(history.resolve(f1, false, 10u));
    // Non-adjacent DEVICE frame resets.
    Stream f2 = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 2.0f)}, 5u);
    CHECK(history.resolve(f2, false, 12u));
    CHECK(!f2.draws[0].history);
    CHECK(SameMatrix(f2.draws[0].previous, f2.draws[0].world));
    CHECK(SamePalette(f2.draws[0].previousPalette, f2.draws[0].palette));
    // The frame after the reset reuses continuity again (same key, adjacent).
    Stream f3 = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 3.0f)}, 5u);
    CHECK(history.resolve(f3, false, 13u));
    CHECK(f3.draws[0].history);
    // A hidden (empty) frame between visible frames resets too.
    Stream hidden = MakeStream({}, 5u);
    CHECK(history.resolve(hidden, false, 14u));
    Stream f4 = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 4.0f)}, 5u);
    CHECK(history.resolve(f4, false, 15u));
    CHECK(!f4.draws[0].history);
    CHECK(SamePalette(f4.draws[0].previousPalette, f4.draws[0].palette));
}

TEST(LevelHands, HistoryGenerationChanges)
{
    History history;
    const auto mesh = MakeMesh(0.0f);
    Stream first = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f)}, 5u);
    CHECK(history.resolve(first, false, 10u));
    // Generation replacement resets continuity.
    Stream next = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 2.0f)}, 6u);
    CHECK(history.resolve(next, false, 11u));
    CHECK(!next.draws[0].history);
    // A generation regression is rejected without mutating the stream: the
    // draw carries nonzero pre-resolve history fields that must survive.
    Stream back = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 3.0f)}, 5u);
    back.draws[0].history = true;
    MakeMatrix(back.draws[0].previous, 99.0f);
    CHECK(!history.resolve(back, false, 12u));
    CHECK(back.draws[0].history);
    CHECK_EQ(back.draws[0].previous[12], 99.0f);
}

TEST(LevelHands, HistorySeparateFromSkinWorld)
{
    // Hands keep their own History instance; interleaved world skin resolves
    // never disturb hand continuity or vice versa.
    History world;
    History hands;
    const auto mesh = MakeMesh(0.0f);
    Stream skin1 = MakeStream({MakeHand(3u, 2u, "npc", 0u, mesh, 4u, 1.0f)}, 5u);
    CHECK(world.resolve(skin1, false, 10u));
    Stream hand1 = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 1.0f)}, 5u);
    CHECK(hands.resolve(hand1, false, 10u));
    Stream skin2 = MakeStream({MakeHand(3u, 2u, "npc", 0u, mesh, 4u, 2.0f)}, 5u);
    CHECK(world.resolve(skin2, false, 11u));
    Stream hand2 = MakeStream({MakeHand(1u, 7u, "arm", 0u, mesh, 4u, 2.0f)}, 5u);
    CHECK(hands.resolve(hand2, false, 11u));
    CHECK(skin2.draws[0].history);
    CHECK(hand2.draws[0].history);
}

// --- reused receipt/digest/keyDigest grammar for main.hands rows ---

TEST(LevelHands, ReceiptDigestReuse)
{
    const auto mesh = MakeMesh(0.0f);
    // An empty active view hashes to the offset basis (zero-byte .hands).
    level_view::View empty = MakeView(5u);
    empty.hands.draws.clear();
    CHECK_EQ(level_skin::digest(empty.hands), kRefOffsetBasis);
    CHECK(level_skin::receipt(empty.hands).empty());

    level_view::View v = MakeView(5u);
    v.hands.draws.push_back(MakeHand(1u, 7u, "arm", 0u, mesh, 2u, 1.0f));
    v.hands.draws.push_back(MakeHand(2u, 7u, "arm", 1u, mesh, 2u, 2.0f));
    const std::vector<uint32_t> words = level_skin::receipt(v.hands);
    CHECK_EQ(words.size(), 2u * (47u + 24u * 2u));
    CHECK(words == ExpectedReceipt(v.hands));
    CHECK_EQ(level_skin::digest(v.hands), ExpectedDigest(v.hands));
    CHECK_EQ(level_skin::keyDigest(v.hands), ExpectedKeyDigest(v.hands));
}
