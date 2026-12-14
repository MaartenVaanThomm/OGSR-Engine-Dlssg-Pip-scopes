#include "mini_test.h"

#include "../ogsr_engine/Include/vk_hands.h"
#include "../ogsr_engine/Include/vk_skin.h"
#include "../ogsr_engine/Include/vk_startup_options.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// N6.3 CPU tests for the -level_hands startup option and the portable
// first-person hands producer core (vk_hands.h): the exact capture list, the
// ordered (never sorted) harvest, the separate history and its resets, the pair
// lifetime rules reached through the frozen level_hands::validate seam, the exact
// log rows, the exact ordered R4 issue match with the HUD projection, and the
// ABI 10 marshalling of the hand stream through the shared skin marshaller. No
// engine, D3D, Vulkan, device or game state involved; the independent FNV and row
// layout below are written out separately from the headers so a shared mistake
// would not hide.
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

namespace
{
using vk_hands::Candidate;
using vk_hands::Collector;
using vk_hands::Counters;
using vk_skin::Geometry;
using vk_skin::GeometryCache;
using vk_skin::GeometryKey;
using vk_skin::IssueRow;
using vk_startup::Mode;

vk_startup::Options Select(std::initializer_list<const wchar_t*> args)
{
    return vk_startup::Select(args.begin(), static_cast<int>(args.size()));
}

std::vector<const wchar_t*> Join(std::initializer_list<const wchar_t*> base, std::initializer_list<const wchar_t*> extra)
{
    std::vector<const wchar_t*> args(base);
    args.insert(args.end(), extra.begin(), extra.end());
    return args;
}

vk_startup::Options SelectV(const std::vector<const wchar_t*>& args)
{
    return vk_startup::Select(args.data(), static_cast<int>(args.size()));
}

// The full Vulkan and R4 chains the skin tests use, plus the R4 reference replay.
const std::initializer_list<const wchar_t*> kVkBase = {L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
    L"-vk_textures", L"-vk_surface", L"-vk_foliage", L"-vk_atmosphere", L"-load", L"save"};
const std::initializer_list<const wchar_t*> kR4Base = {L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
    L"-start", L"server(escape)"};
const std::initializer_list<const wchar_t*> kReference = {L"-immersion_sim", L"-immersion_reference", L"-immersion_replay",
    L"cordon-hands.imr"};

vk_startup::Options Vk(std::initializer_list<const wchar_t*> extra) { return SelectV(Join(kVkBase, extra)); }
vk_startup::Options R4(std::initializer_list<const wchar_t*> extra) { return SelectV(Join(kR4Base, extra)); }
vk_startup::Options R4Ref(std::initializer_list<const wchar_t*> extra)
{
    std::vector<const wchar_t*> args(kR4Base);
    args.insert(args.end(), kReference.begin(), kReference.end());
    args.insert(args.end(), extra.begin(), extra.end());
    return SelectV(args);
}

// ---------------------------------------------------------------------------
// Fixtures.

std::shared_ptr<level_skin::Mesh> MakeMesh(float shift = 0.0f)
{
    auto m = std::make_shared<level_skin::Mesh>();
    m->influences = 2;
    const float p[4][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
    for (const auto& q : p)
    {
        const float position[3] = {q[0] + shift, q[1], q[2]};
        const float normal[3] = {0, 0, 1};
        const uint16_t joints[4] = {0, 1, 0, 0};
        const float explicitWeights[4] = {0.25f, 0, 0, 0};
        level_skin::Vertex v{};
        const char* error = nullptr;
        if (!vk_skin::core::packVertex(position, normal, joints, explicitWeights, 2, v, error))
            std::printf("fixture packVertex failed: %s\n", error ? error : "?");
        m->vb.push_back(v);
    }
    m->ib = {0, 1, 2, 0, 2, 3};
    return m;
}

struct Fixture
{
    GeometryCache cache;
    const Geometry* geometry = nullptr;
    Fixture(float shift = 0.0f, uintptr_t id = 1)
    {
        geometry = cache.insert(GeometryKey{reinterpret_cast<const void*>(id), reinterpret_cast<const void*>(id + 1), 2, 4, 6}, MakeMesh(shift), nullptr);
    }
};

void Identity(float m[16], float tx = 0, float ty = 0, float tz = 0)
{
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    m[12] = tx;
    m[13] = ty;
    m[14] = tz;
}

std::vector<level_skin::Bone> Palette(uint32_t bones, float t = 0.0f)
{
    std::vector<level_skin::Bone> p(bones);
    for (uint32_t i = 0; i < bones; ++i)
    {
        float* r = p[i].rows;
        r[0] = 1; r[1] = 0; r[2] = 0; r[3] = t + static_cast<float>(i);
        r[4] = 0; r[5] = 1; r[6] = 0; r[7] = 0.5f * static_cast<float>(i);
        r[8] = 0; r[9] = 0; r[10] = 1; r[11] = 0.25f;
    }
    return p;
}

Candidate Hand(const Geometry* geometry, uint32_t slot, uint32_t lifetime, const char* model, uint32_t child, float tx = 0,
    uint32_t bones = 2, float paletteShift = 0.0f)
{
    Candidate c;
    c.object = slot;
    c.lifetime = lifetime;
    c.model = model;
    c.child = child;
    c.first = 0;
    c.count = 6;
    c.vertices = 4;
    Identity(c.world, tx, 1.0f, 2.0f);
    c.influences = 2;
    c.parentBones = 64;
    c.geometry = geometry;
    c.palette = Palette(bones, paletteShift);
    return c;
}

struct Result
{
    const char* error = nullptr;
    level_skin::Stream stream;
    Counters counters;
};

Result Harvest(Collector& col, level_skin::History& history, uint32_t generation, uint32_t dev, const std::vector<Candidate>& cands)
{
    Result r;
    if (!col.begin(generation, dev))
    {
        r.error = "begin";
        return r;
    }
    for (const Candidate& c : cands)
        col.consider(c);
    r.error = col.finish(history, r.stream, r.counters);
    return r;
}

uint32_t Bits(float f)
{
    uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

// Independent FNV-1a 64 over little-endian words.
uint64_t RefHash(const std::vector<uint32_t>& words)
{
    uint64_t h = 14695981039346656037ULL;
    for (uint32_t w : words)
        for (int i = 0; i < 4; ++i)
        {
            h ^= (w >> (8 * i)) & 0xFFu;
            h *= 1099511628211ULL;
        }
    return h;
}

std::vector<uint32_t> RefKeyWords(const level_skin::Stream& s)
{
    std::vector<uint32_t> words;
    uint32_t ordinal = 0;
    for (const auto& d : s.draws)
    {
        words.push_back(ordinal++);
        words.push_back(d.object);
        words.push_back(d.lifetime);
        words.push_back(static_cast<uint32_t>(d.model));
        words.push_back(static_cast<uint32_t>(d.model >> 32));
        words.push_back(d.child);
        words.push_back(d.first);
        words.push_back(d.count);
        words.push_back(d.vertices);
        words.push_back(d.geometry->influences);
        words.push_back(static_cast<uint32_t>(d.palette.size()));
        for (int i = 0; i < 16; ++i)
            words.push_back(Bits(d.world[i]));
        for (const auto& b : d.palette)
            for (float v : b.rows)
                words.push_back(Bits(v));
    }
    return words;
}

// A valid HUD-like projection: zeros except the z axis word [11] = 1 and the
// depth word [14] = -0.005, distinct from any world VP.
void HudProjection(float p[16])
{
    std::memset(p, 0, 16 * sizeof(float));
    p[0] = 1.1f;
    p[5] = 1.9f;
    p[10] = 1.0002f;
    p[11] = 1.0f;
    p[14] = -0.005f;
}

void WorldVp(float p[16])
{
    std::memset(p, 0, 16 * sizeof(float));
    p[0] = 1.0f;
    p[5] = 1.0f;
    p[10] = 1.0f;
    p[15] = 1.0f;
}

void ProjectionBits(const float p[16], uint32_t bits[16]) { std::memcpy(bits, p, 16 * sizeof(float)); }

// What the independent R4 observer builds for one actual hand call.
std::vector<IssueRow> ObservedRows(const level_skin::Stream& s)
{
    std::vector<IssueRow> rows;
    uint32_t ordinal = 0;
    for (const auto& d : s.draws)
        rows.push_back(vk_skin::keyRow(d, ordinal++));
    return rows;
}
} // namespace

// ---------------------------------------------------------------------------
// Startup option.

TEST(VkHands, OptionIsOptInAndPairsWithSkin)
{
    CHECK(!Select({}).hands);
    CHECK(!Vk({L"-vk_rigid", L"-vk_skin"}).hands);
    CHECK(!R4({L"-r4_rigid", L"-r4_skin"}).hands);

    const auto vk = Vk({L"-vk_rigid", L"-vk_skin", L"-level_hands"});
    CHECK(vk.error == nullptr && vk.mode == Mode::game);
    CHECK(vk.hands && vk.skin && vk.rigid && !vk.skinActorRoute && !vk.rigidControl && vk.atmosphere && vk.world && vk.live);

    const auto r4 = R4Ref({L"-r4_rigid", L"-r4_skin", L"-r4_rigid_control", L"-level_hands"});
    CHECK(r4.error == nullptr && r4.mode == Mode::r4);
    CHECK(r4.hands && r4.skin && r4.rigid && r4.liveReference && r4.matchedRigidControl() && !r4.skinActorRoute);

    // Switch order does not matter.
    CHECK(Vk({L"-level_hands", L"-vk_skin", L"-vk_rigid"}).hands);
    CHECK(R4Ref({L"-level_hands", L"-r4_rigid_control", L"-r4_skin", L"-r4_rigid"}).hands);
}

TEST(VkHands, OptionRejectsDuplicateOrphanAndMixedRequests)
{
    // Duplicate.
    const auto dup = Vk({L"-vk_rigid", L"-vk_skin", L"-level_hands", L"-level_hands"});
    CHECK(dup.mode == Mode::invalid && dup.error != nullptr && !dup.hands && !dup.skin && !dup.rigid);
    CHECK(R4Ref({L"-r4_rigid", L"-r4_skin", L"-r4_rigid_control", L"-level_hands", L"-level_hands"}).mode == Mode::invalid);

    // Orphan: hands without skin, with rigid only, or on a bare command line.
    CHECK(Vk({L"-level_hands"}).mode == Mode::invalid);
    CHECK(Vk({L"-vk_rigid", L"-level_hands"}).mode == Mode::invalid);
    CHECK(R4Ref({L"-r4_rigid", L"-r4_rigid_control", L"-level_hands"}).mode == Mode::invalid);
    CHECK(Select({L"-level_hands"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_skin", L"-level_hands"}).mode == Mode::invalid);

    // R4 hands need the matched opaque control, never the ordinary -r4_rigid control.
    const auto plain = R4Ref({L"-r4_rigid", L"-r4_skin", L"-level_hands"});
    CHECK(plain.mode == Mode::invalid && plain.error != nullptr && !plain.hands && !plain.skin);
    CHECK(R4({L"-r4_rigid", L"-r4_skin", L"-level_hands"}).mode == Mode::invalid);

    // The matched control is R4 only: hands on the Vulkan skin never accept it.
    CHECK(SelectV(Join(kVkBase, {L"-vk_rigid", L"-vk_skin", L"-level_hands", L"-r4_rigid_control", L"-immersion_reference"})).mode ==
        Mode::invalid);

    // Mixed skin backends.
    CHECK(Vk({L"-vk_rigid", L"-vk_skin", L"-r4_skin", L"-level_hands"}).mode == Mode::invalid);
    CHECK(Vk({L"-vk_rigid", L"-r4_rigid", L"-vk_skin", L"-level_hands"}).mode == Mode::invalid);
    CHECK(R4Ref({L"-r4_rigid", L"-vk_rigid", L"-r4_skin", L"-r4_rigid_control", L"-level_hands"}).mode == Mode::invalid);

    // The actor route is a different capture list: never combined with hands.
    const auto route = Vk({L"-vk_rigid", L"-vk_skin", L"-skin_actor_route", L"-level_hands"});
    CHECK(route.mode == Mode::invalid && route.error != nullptr && !route.hands && !route.skinActorRoute);
    CHECK(R4Ref({L"-r4_rigid", L"-r4_skin", L"-r4_rigid_control", L"-skin_actor_route", L"-level_hands"}).mode == Mode::invalid);

    // Hands cannot rescue a missing skin chain (no narrower fallback).
    CHECK(Vk({L"-vk_skin", L"-level_hands"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_rigid", L"-vk_skin", L"-level_hands"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_rigid", L"-r4_skin", L"-r4_rigid_control", L"-level_hands", L"-immersion_reference"}).mode == Mode::invalid);
}

TEST(VkHands, OptionPreservesOrdinaryR4AndEveryEarlierMode)
{
    // Lookalikes are not the switch: the command line is parsed exactly.
    CHECK(!Vk({L"-vk_rigid", L"-vk_skin", L"-level_hands2"}).hands);
    CHECK(!Vk({L"-vk_rigid", L"-vk_skin", L"-level_hand"}).hands);
    CHECK(!Vk({L"-vk_rigid", L"-vk_skin", L"-LEVEL_HANDS"}).hands);
    CHECK(Vk({L"-vk_rigid", L"-vk_skin", L"-level_hands_x"}).mode == Mode::game);

    // A plain R4 run, the ordinary control, the matched control and skin without
    // hands are exactly what they were.
    CHECK(Select({}).mode == Mode::r4 && !Select({}).hands);
    CHECK(Select({L"-r4", L"-start", L"server(escape)"}).mode == Mode::r4);
    const auto skinOnly = R4Ref({L"-r4_rigid", L"-r4_skin", L"-r4_rigid_control"});
    CHECK(skinOnly.error == nullptr && skinOnly.skin && skinOnly.matchedRigidControl() && !skinOnly.hands);
    const auto ordinary = R4({L"-r4_rigid", L"-r4_skin"});
    CHECK(ordinary.error == nullptr && ordinary.skin && !ordinary.hands);
    const auto vkSkin = Vk({L"-vk_rigid", L"-vk_skin", L"-skin_actor_route"});
    CHECK(vkSkin.error == nullptr && vkSkin.skinActorRoute && !vkSkin.hands);

    // Hands never changes the other flags of an accepted run.
    const auto base = Vk({L"-vk_rigid", L"-vk_skin"});
    const auto withHands = Vk({L"-vk_rigid", L"-vk_skin", L"-level_hands"});
    CHECK(base.mode == withHands.mode && base.rigid == withHands.rigid && base.skin == withHands.skin &&
        base.surface == withHands.surface && base.foliage == withHands.foliage && base.atmosphere == withHands.atmosphere &&
        base.live == withHands.live && base.world == withHands.world && base.textures == withHands.textures);

    // The torch evidence run of the earlier mode keeps its own rules: the
    // switch is never accepted on a run that has no skin pairing.
    CHECK(Select({L"-immersion_sim", L"-immersion_reference", L"-level_hands"}).mode == Mode::invalid);
}

// ---------------------------------------------------------------------------
// Capture selection.

TEST(VkHands, CaptureListIsTheExactSixteenSamples)
{
    const std::set<int> expected = {80, 250, 251, 439, 440, 441, 489, 490, 710, 712, 759, 760, 800, 1769, 2125, 2500};
    CHECK_EQ(expected.size(), size_t(16));
    static_assert(sizeof(vk_hands::kSamples) / sizeof(vk_hands::kSamples[0]) == 16, "the hands capture list has exactly 16 plays");
    for (int play = -5; play < 3000; ++play)
    {
        CHECK_EQ(vk_hands::handsSample(play), expected.count(play) != 0);
        CHECK_EQ(vk_hands::capturePlay(play), expected.count(play) ? play : -1);
    }
    // Not the wall or the actor route: neither list leaks in.
    CHECK_EQ(vk_hands::capturePlay(50), -1);
    CHECK_EQ(vk_hands::capturePlay(1768), -1);
    CHECK_EQ(vk_hands::capturePlay(972), -1);
    CHECK_EQ(vk_hands::capturePlay(439), 439);
}

// ---------------------------------------------------------------------------
// Harvest.

TEST(VkHands, HarvestKeepsTheTraversalOrderAndNeverSorts)
{
    Fixture f;
    Collector col;
    level_skin::History history;
    // Slot 2 first, then slot 1: the canonical skin order would swap them.
    const Result r = Harvest(col, history, 5, 100,
        {Hand(f.geometry, 2, 7, "actors\\hands:part1", 3, 1.0f), Hand(f.geometry, 1, 7, "actors\\hands:part0", 9, 2.0f),
            Hand(f.geometry, 2, 7, "actors\\hands:part0", 1, 3.0f)});
    CHECK(r.error == nullptr);
    CHECK_EQ(r.stream.draws.size(), size_t(3));
    CHECK(r.stream.active && r.stream.generation == 5u);
    CHECK_EQ(r.counters.offered, 3u);
    CHECK_EQ(r.counters.selected, 3u);
    CHECK_EQ(r.stream.draws[0].object, 2u);
    CHECK_EQ(r.stream.draws[1].object, 1u);
    CHECK_EQ(r.stream.draws[2].object, 2u);
    CHECK_EQ(r.stream.draws[0].child, 3u);
    CHECK_EQ(r.stream.draws[2].child, 1u);
    // The same two slots may share one immutable geometry.
    CHECK(r.stream.draws[0].geometry.get() == r.stream.draws[1].geometry.get());

    // The rows follow the offered order, and the reference key words agree.
    CHECK_EQ(level_skin::keyDigest(r.stream), RefHash(RefKeyWords(r.stream)));
    CHECK_EQ(vk_skin::keyHash(r.stream), level_skin::keyDigest(r.stream));
}

TEST(VkHands, EmptyActiveViewIsValidAndHashesToTheOffsetBasis)
{
    Collector col;
    level_skin::History history;
    const Result r = Harvest(col, history, 3, 10, {});
    CHECK(r.error == nullptr);
    CHECK(r.stream.active && r.stream.draws.empty() && r.stream.generation == 3u);
    CHECK_EQ(level_skin::keyDigest(r.stream), 0xcbf29ce484222325ULL);
    CHECK_EQ(r.counters.offered, 0u);
    CHECK_EQ(r.counters.selected, 0u);

    // An active empty stream still goes through the ABI 10 sentinel rule.
    std::vector<vk_game::SkinDraw> draws;
    CHECK(vk_skin::marshal(r.stream, draws));
    CHECK(draws.empty());
    CHECK(vk_skin::skinPointer(draws) != nullptr);
}

TEST(VkHands, SlotIdentityIsOneOrTwoAndEveryMalformedLeafReportsItsToken)
{
    Fixture f;
    Collector col;
    level_skin::History history;
    auto token = [&](Candidate c) {
        const Result r = Harvest(col, history, 1, 1, {c});
        return std::string(r.error ? r.error : "");
    };
    CHECK_EQ(token(Hand(f.geometry, 1, 1, "h:p", 0)), std::string(""));
    CHECK_EQ(token(Hand(f.geometry, 0, 1, "h:p", 0)), std::string("hands_slot_invalid"));
    CHECK_EQ(token(Hand(f.geometry, 3, 1, "h:p", 0)), std::string("hands_slot_invalid"));
    CHECK_EQ(token(Hand(f.geometry, 2, 0, "h:p", 0)), std::string("hands_identity_malformed"));
    CHECK_EQ(token(Hand(f.geometry, 2, 1, "", 0)), std::string("hands_model_missing"));
    CHECK_EQ(token(Hand(f.geometry, 2, 1, "h:p", 65535)), std::string("hands_child_id"));
    CHECK_EQ(token(Hand(f.geometry, 2, 1, "h:p", 0, 0, 0)), std::string("hands_bone_count"));
    CHECK_EQ(token(Hand(f.geometry, 2, 1, "h:p", 0, 0, 129)), std::string("hands_bone_count"));
    CHECK_EQ(token(Hand(f.geometry, 2, 1, "h:p", 0, 0, 1)), std::string("hands_joint_out_of_range"));
    {
        Candidate c = Hand(f.geometry, 2, 1, "h:p", 0);
        c.influences = 0;
        CHECK_EQ(token(c), std::string("hands_mode_unsupported"));
    }
    {
        Candidate c = Hand(f.geometry, 2, 1, "h:p", 0);
        c.parentBones = 1;
        CHECK_EQ(token(c), std::string("hands_bone_count_exceeds_parent"));
    }
    {
        Candidate c = Hand(f.geometry, 2, 1, "h:p", 0);
        c.geometry = nullptr;
        CHECK_EQ(token(c), std::string("hands_geometry_missing"));
    }
    {
        Candidate c = Hand(f.geometry, 2, 1, "h:p", 0);
        c.count = 7;
        CHECK_EQ(token(c), std::string("hands_index_count"));
    }
    {
        Candidate c = Hand(f.geometry, 2, 1, "h:p", 0);
        c.first = 3;
        CHECK_EQ(token(c), std::string("hands_index_range"));
    }
    {
        Candidate c = Hand(f.geometry, 2, 1, "h:p", 0);
        c.vertices = 5;
        CHECK_EQ(token(c), std::string("hands_vertex_range"));
    }
    {
        Candidate c = Hand(f.geometry, 2, 1, "h:p", 0);
        c.world[3] = std::numeric_limits<float>::quiet_NaN();
        CHECK_EQ(token(c), std::string("hands_world_not_finite"));
    }
    {
        Candidate c = Hand(f.geometry, 2, 1, "h:p", 0);
        c.palette[0].rows[4] = std::numeric_limits<float>::infinity();
        CHECK_EQ(token(c), std::string("hands_palette_not_finite"));
    }
}

TEST(VkHands, DuplicateKeyAndStickyFailureFailTheViewAndPublishNoHistory)
{
    Fixture f;
    Collector col;
    level_skin::History history;
    // Same (slot, lifetime, model, child) twice.
    const Result dup = Harvest(col, history, 1, 1, {Hand(f.geometry, 1, 4, "h:p", 2), Hand(f.geometry, 1, 4, "h:p", 2, 1.0f)});
    CHECK(dup.error != nullptr && std::string(dup.error) == "duplicate_hands_draw");
    CHECK(dup.stream.draws.empty() && !dup.stream.active);

    // The first failure token sticks and the view reopens afterwards.
    CHECK(col.begin(1, 2));
    col.consider(Hand(f.geometry, 3, 1, "h:p", 0));
    col.consider(Hand(f.geometry, 1, 1, "h:p", 1));
    level_skin::Stream out;
    Counters counters;
    const char* error = col.finish(history, out, counters);
    CHECK(error != nullptr && std::string(error) == "hands_slot_invalid");
    CHECK(!col.open());
    CHECK(col.begin(1, 3));
    col.cancel();

    // A failed view published nothing: the next frame has no history.
    const Result next = Harvest(col, history, 1, 4, {Hand(f.geometry, 1, 4, "h:p", 2)});
    CHECK(next.error == nullptr);
    CHECK(!next.stream.draws[0].history);
}

TEST(VkHands, GenerationZeroAndTheDrawLimitFailClosed)
{
    Fixture f;
    Collector col;
    level_skin::History history;
    const Result zero = Harvest(col, history, 0, 1, {Hand(f.geometry, 1, 1, "h:p", 0)});
    CHECK(zero.error != nullptr && std::string(zero.error) == "hands_requires_skin");

    // 4096 draws is the frozen limit; the next leaf fails before growing. Slot 1
    // and 2 plus 2048 children keep every key unique.
    CHECK(col.begin(1, 2));
    uint32_t offered = 0;
    for (uint32_t child = 0; child < 2048u; ++child)
        for (uint32_t slot = 1; slot <= 2; ++slot)
        {
            col.consider(Hand(f.geometry, slot, 1, "h:p", child));
            ++offered;
        }
    CHECK(col.failure() == nullptr);
    CHECK_EQ(col.counters().selected, 4096u);
    col.consider(Hand(f.geometry, 1, 1, "h:p", 4000));
    CHECK(col.failure() != nullptr && std::string(col.failure()) == "hands_draw_limit");
    col.cancel();
}

// ---------------------------------------------------------------------------
// History: separate instance, consecutive frames, exact resets.

TEST(VkHands, HistoryReusesWorldAndPaletteOnlyOnConsecutiveFramesWithTheSameKey)
{
    Fixture f;
    Collector col;
    level_skin::History hands;
    level_skin::History world; // the skin world history is an unrelated instance

    const Result a = Harvest(col, hands, 1, 100, {Hand(f.geometry, 1, 5, "h:p", 0, 1.0f, 2, 0.0f), Hand(f.geometry, 2, 5, "h:p", 0, 2.0f, 2, 0.0f)});
    CHECK(a.error == nullptr && !a.stream.draws[0].history && !a.stream.draws[1].history);

    const Result b = Harvest(col, hands, 1, 101, {Hand(f.geometry, 1, 5, "h:p", 0, 1.5f, 2, 0.5f), Hand(f.geometry, 2, 5, "h:p", 0, 2.5f, 2, 0.5f)});
    CHECK(b.error == nullptr);
    for (size_t i = 0; i < 2; ++i)
    {
        CHECK(b.stream.draws[i].history);
        CHECK(std::memcmp(b.stream.draws[i].previous, a.stream.draws[i].world, sizeof(float) * 16) == 0);
        CHECK(std::memcmp(b.stream.draws[i].previousPalette.data(), a.stream.draws[i].palette.data(),
                  a.stream.draws[i].palette.size() * sizeof(level_skin::Bone)) == 0);
    }
    CHECK_EQ(vk_skin::historyCount(b.stream), 2u);

    // A hidden frame (empty active view) breaks continuity for the next one.
    CHECK(Harvest(col, hands, 1, 102, {}).error == nullptr);
    const Result afterHidden = Harvest(col, hands, 1, 103, {Hand(f.geometry, 1, 5, "h:p", 0, 1.5f, 2, 0.5f)});
    CHECK(afterHidden.error == nullptr && !afterHidden.stream.draws[0].history);

    // A skipped device frame resets, a repeated frame is rejected without a change.
    const Result gap = Harvest(col, hands, 1, 105, {Hand(f.geometry, 1, 5, "h:p", 0, 1.5f, 2, 0.5f)});
    CHECK(gap.error == nullptr && !gap.stream.draws[0].history);
    const Result repeat = Harvest(col, hands, 1, 105, {Hand(f.geometry, 1, 5, "h:p", 0)});
    CHECK(repeat.error != nullptr && std::string(repeat.error) == "hands_history_rejected");

    // The world history instance never saw any of it.
    const Result worldFirst = Harvest(col, world, 1, 106, {Hand(f.geometry, 1, 5, "h:p", 0, 1.5f, 2, 0.5f)});
    CHECK(worldFirst.error == nullptr && !worldFirst.stream.draws[0].history);
}

TEST(VkHands, AnyKeyChangeResetsContinuityAndANewPairLifetimeNeverLeaks)
{
    Fixture f;
    Fixture other(0.5f, 11);
    Collector col;
    level_skin::History history;
    uint32_t dev = 200;
    auto step = [&](const Candidate& c) { return Harvest(col, history, 1, dev++, {c}); };

    CHECK(!step(Hand(f.geometry, 1, 5, "h:p", 0)).stream.draws[0].history);
    CHECK(step(Hand(f.geometry, 1, 5, "h:p", 0)).stream.draws[0].history);
    // New pair lifetime (a hand reload, a level reload, a reused address): reset.
    CHECK(!step(Hand(f.geometry, 1, 6, "h:p", 0)).stream.draws[0].history);
    CHECK(step(Hand(f.geometry, 1, 6, "h:p", 0)).stream.draws[0].history);
    // Another slot: reset.
    CHECK(!step(Hand(f.geometry, 2, 6, "h:p", 0)).stream.draws[0].history);
    CHECK(step(Hand(f.geometry, 2, 6, "h:p", 0)).stream.draws[0].history);
    // Another child, another model, another palette size, another mesh: reset.
    CHECK(!step(Hand(f.geometry, 2, 6, "h:p", 1)).stream.draws[0].history);
    CHECK(!step(Hand(f.geometry, 2, 6, "h:q", 1)).stream.draws[0].history);
    CHECK(!step(Hand(f.geometry, 2, 6, "h:q", 1, 0, 3)).stream.draws[0].history);
    CHECK(!step(Hand(other.geometry, 2, 6, "h:q", 1, 0, 3)).stream.draws[0].history);
    CHECK(step(Hand(other.geometry, 2, 6, "h:q", 1, 0, 3)).stream.draws[0].history);

    // clear() (level load or unload) drops all continuity.
    history.clear();
    CHECK(!step(Hand(other.geometry, 2, 6, "h:q", 1, 0, 3)).stream.draws[0].history);
    // A generation regression is rejected.
    const Result regress = Harvest(col, history, 0 + 1, dev - 1, {Hand(other.geometry, 2, 6, "h:q", 1, 0, 3)});
    CHECK(regress.error != nullptr);
}

// ---------------------------------------------------------------------------
// The frozen view validation seam.

TEST(VkHands, ValidationUsesTheFrozenProjectionAndPairLifetimeRules)
{
    Fixture f;
    Collector col;
    level_skin::History history;
    float proj[16], world[16];
    HudProjection(proj);
    WorldVp(world);
    std::string error;

    const Result both = Harvest(col, history, 4, 1, {Hand(f.geometry, 1, 9, "h:p", 0), Hand(f.geometry, 2, 9, "h:p", 0)});
    CHECK(both.error == nullptr);
    CHECK(vk_hands::validate(4, both.stream, proj, world, error));

    // Cross-slot pair lifetime: one levelHandBind of the pair, one lifetime.
    level_skin::History other;
    const Result split = Harvest(col, other, 4, 1, {Hand(f.geometry, 1, 9, "h:p", 0), Hand(f.geometry, 2, 10, "h:p", 0)});
    CHECK(split.error == nullptr);
    CHECK(!vk_hands::validate(4, split.stream, proj, world, error));
    CHECK_EQ(error, std::string("hands_pair_lifetime_mismatch"));

    // Same slot with two lifetimes.
    level_skin::History third;
    const Result sameSlot = Harvest(col, third, 4, 1, {Hand(f.geometry, 1, 9, "h:p", 0), Hand(f.geometry, 1, 10, "h:p", 1)});
    CHECK(sameSlot.error == nullptr);
    CHECK(!vk_hands::validate(4, sameSlot.stream, proj, world, error));
    CHECK_EQ(error, std::string("hands_slot_lifetime_mismatch"));

    // The generation is the skin generation.
    CHECK(!vk_hands::validate(5, both.stream, proj, world, error));
    CHECK_EQ(error, std::string("hands_generation_mismatch"));

    // Projection conditions are checked even for an empty view.
    level_skin::History fourth;
    const Result empty = Harvest(col, fourth, 4, 1, {});
    CHECK(vk_hands::validate(4, empty.stream, proj, world, error));
    float bad[16];
    std::memcpy(bad, proj, sizeof(bad));
    bad[14] = -0.5f;
    CHECK(!vk_hands::validate(4, empty.stream, bad, world, error));
    CHECK_EQ(error, std::string("hands_projection_depth_range"));
    std::memcpy(bad, proj, sizeof(bad));
    bad[12] = 1.0f;
    CHECK(!vk_hands::validate(4, empty.stream, bad, world, error));
    CHECK_EQ(error, std::string("hands_projection_zero_words"));
    // The HUD transform is never the world view-projection.
    std::memcpy(bad, proj, sizeof(bad));
    CHECK(!vk_hands::validate(4, empty.stream, proj, bad, error));
    CHECK_EQ(error, std::string("hands_projection_is_world_vp"));
    // -0.0f is a numeric zero.
    std::memcpy(bad, proj, sizeof(bad));
    bad[13] = -0.0f;
    CHECK(vk_hands::validate(4, empty.stream, bad, world, error));
}

// ---------------------------------------------------------------------------
// Log rows.

TEST(VkHands, LogRowsHaveTheExactFormats)
{
    float proj[16];
    HudProjection(proj);
    uint32_t bits[16];
    ProjectionBits(proj, bits);
    char words[16 * 9 + 1] = {};
    std::string expectedWords;
    for (int i = 0; i < 16; ++i)
    {
        std::snprintf(words, sizeof(words), "%08x", bits[i]);
        if (i)
            expectedWords += ' ';
        expectedWords += words;
    }
    CHECK_EQ(vk_hands::handsLine(314, 4, 3, 0x0123456789abcdefULL, 0xfedcba9876543210ULL, proj),
        std::string("LEVELHANDS 314 main 4 3 0123456789abcdef fedcba9876543210 ") + expectedWords);
    CHECK_EQ(vk_hands::issueLine(314, 4, 0xfedcba9876543210ULL, bits),
        std::string("LEVELHANDSISSUE 314 main 4 fedcba9876543210 ") + expectedWords);
    CHECK_EQ(vk_hands::issueErrorLine(7, "issue_world"), std::string("LEVELHANDSISSUE error 7 main issue_world"));
    CHECK_EQ(vk_hands::issueErrorLine(7, nullptr), std::string("LEVELHANDSISSUE error 7 main unknown"));
    CHECK_EQ(vk_hands::errorLine("hands_validate_failed"), std::string("LEVELHANDS error hands_validate_failed"));
    CHECK_EQ(vk_hands::errorLine(nullptr), std::string("LEVELHANDS error unknown"));
    // Seven separators before the projection (tag, dev, main, selected, history, digest, key digest) and
    // 15 inside its 16 lowercase hex8 words.
    const std::string line = vk_hands::handsLine(1, 0, 0, 0, 0, proj);
    size_t spaces = 0;
    for (char c : line)
        spaces += c == ' ';
    CHECK_EQ(spaces, size_t(7 + 15));
}

// ---------------------------------------------------------------------------
// R4 issue match: exact ordered equality plus the projection.

TEST(VkHands, IssueMatchAcceptsOnlyTheWholeOrderedStreamAndItsProjection)
{
    Fixture f;
    Collector col;
    level_skin::History history;
    float proj[16];
    HudProjection(proj);
    uint32_t projBits[16];
    ProjectionBits(proj, projBits);

    const Result r = Harvest(col, history, 2, 50,
        {Hand(f.geometry, 2, 3, "h:p", 4, 1.0f), Hand(f.geometry, 1, 3, "h:p", 8, 2.0f, 3, 1.0f)});
    CHECK(r.error == nullptr);
    std::vector<IssueRow> rows = ObservedRows(r.stream);
    uint64_t hash = 0;
    CHECK(vk_hands::matchIssued(r.stream, rows, projBits, proj, hash) == nullptr);
    // The hash of the issued rows is the stream's key digest, bit for bit.
    CHECK_EQ(hash, level_skin::keyDigest(r.stream));
    CHECK_EQ(hash, RefHash(RefKeyWords(r.stream)));

    auto expect = [&](std::vector<IssueRow> issued, const char* token) {
        uint64_t h = 0;
        const char* got = vk_hands::matchIssued(r.stream, issued, projBits, proj, h);
        CHECK(got != nullptr && std::string(got) == token);
    };
    // Count: a missing and an extra call.
    expect({rows[0]}, "issue_count");
    {
        auto extra = rows;
        extra.push_back(rows[0]);
        expect(extra, "issue_count");
    }
    // Order: swapped rows (ordinals renumbered) are a different stream.
    {
        auto swapped = rows;
        std::swap(swapped[0], swapped[1]);
        swapped[0].head[0] = 0;
        swapped[1].head[0] = 1;
        expect(swapped, "issue_identity");
    }
    // The dense ordinal must be the position.
    {
        auto bad = rows;
        bad[1].head[0] = 5;
        expect(bad, "issue_ordinal");
    }
    // Every field of the actual call.
    {
        auto bad = rows;
        bad[0].head[6] += 3;
        expect(bad, "issue_range");
    }
    {
        auto bad = rows;
        bad[0].head[9] = 4;
        expect(bad, "issue_influences");
    }
    {
        auto bad = rows;
        bad[1].head[10] = 2;
        bad[1].palette.resize(24);
        expect(bad, "issue_bone_count");
    }
    {
        auto bad = rows;
        bad[0].world[12] ^= 1u;
        expect(bad, "issue_world");
    }
    {
        auto bad = rows;
        bad[1].palette[5] ^= 1u;
        expect(bad, "issue_palette");
    }
    // The projection words, every one of them.
    for (int i = 0; i < 16; ++i)
    {
        uint32_t wrong[16];
        std::memcpy(wrong, projBits, sizeof(wrong));
        wrong[i] ^= 1u;
        uint64_t h = 0;
        const char* got = vk_hands::matchIssued(r.stream, rows, wrong, proj, h);
        CHECK(got != nullptr && std::string(got) == "issue_projection");
    }
}

TEST(VkHands, EmptyIssueMatchesAnEmptyStreamAndStillChecksTheProjection)
{
    Collector col;
    level_skin::History history;
    float proj[16];
    HudProjection(proj);
    uint32_t projBits[16];
    ProjectionBits(proj, projBits);
    const Result r = Harvest(col, history, 2, 50, {});
    uint64_t hash = 0;
    CHECK(vk_hands::matchIssued(r.stream, {}, projBits, proj, hash) == nullptr);
    CHECK_EQ(hash, 0xcbf29ce484222325ULL);
    projBits[3] ^= 1u;
    CHECK(vk_hands::matchIssued(r.stream, {}, projBits, proj, hash) != nullptr);
    // An issue that exists although the stream is empty fails.
    Fixture f;
    level_skin::History other;
    const Result one = Harvest(col, other, 2, 51, {Hand(f.geometry, 1, 1, "h:p", 0)});
    uint32_t okBits[16];
    ProjectionBits(proj, okBits);
    CHECK(vk_hands::matchIssued(r.stream, ObservedRows(one.stream), okBits, proj, hash) != nullptr);
}

// ---------------------------------------------------------------------------
// ABI 10: the hand stream goes through the skin marshaller unchanged.

TEST(VkHands, MarshalsTheHandStreamAsAbiSkinDrawsInOrder)
{
    Fixture f;
    Collector col;
    level_skin::History history;
    const Result r = Harvest(col, history, 2, 50, {Hand(f.geometry, 2, 3, "h:p", 4, 1.0f), Hand(f.geometry, 1, 3, "h:p", 8, 2.0f, 3, 1.0f)});
    CHECK(r.error == nullptr);
    std::vector<vk_game::SkinDraw> draws;
    CHECK(vk_skin::marshal(r.stream, draws));
    CHECK_EQ(draws.size(), size_t(2));
    // Word 0 is the ordinal, word 1 the arm slot (hands-scoped object), word 2 the lifetime, word 12 the bone count.
    CHECK_EQ(draws[0].words[0], 0u);
    CHECK_EQ(draws[0].words[1], 2u);
    CHECK_EQ(draws[0].words[2], 3u);
    CHECK_EQ(draws[0].words[12], 2u);
    CHECK_EQ(draws[1].words[0], 1u);
    CHECK_EQ(draws[1].words[1], 1u);
    CHECK_EQ(draws[1].words[12], 3u);
    CHECK(draws[0].vertices == r.stream.draws[0].geometry->vb.data());
    CHECK(vk_skin::skinPointer(draws) == draws.data());
}
