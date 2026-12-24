#include "mini_test.h"

#include "../ogsr_engine/Include/vk_skin.h"
#include "../ogsr_engine/Include/vk_startup_options.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <set>
#include <tuple>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

// N6.2 CPU tests for the portable dynamic skinned-draw producer core
// (vk_skin.h) and the -vk_skin / -r4_skin / -skin_actor_route startup options:
// capture selection, packing, the immutable geometry cache, accounting,
// canonical ordering before history, per-view history (current and previous
// palette) over consecutive device frames, key hashing, the exact log rows, the
// R4 issue match (verified subset, actual order, never sorted) and the ABI 9
// marshalling. No engine, D3D, Vulkan, device or game state involved; the
// independent FNV and row layout below are written out separately from vk_skin.h
// so a shared mistake would not hide.
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

namespace
{
using vk_skin::Candidate;
using vk_skin::Collector;
using vk_skin::Counters;
using vk_skin::Geometry;
using vk_skin::GeometryCache;
using vk_skin::GeometryKey;
using vk_skin::IssueRow;
using vk_startup::Mode;

vk_startup::Options Select(std::initializer_list<const wchar_t*> args)
{
    return vk_startup::Select(args.begin(), static_cast<int>(args.size()));
}

// ---------------------------------------------------------------------------
// Fixtures.

// Two triangles over four vertices, 2 influences, joints 0 and 1.
std::shared_ptr<level_skin::Mesh> MakeMesh(float shift = 0.0f, float weight = 0.25f)
{
    auto m = std::make_shared<level_skin::Mesh>();
    m->influences = 2;
    const float p[4][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
    for (const auto& q : p)
    {
        const float position[3] = {q[0] + shift, q[1], q[2]};
        const float normal[3] = {0, 0, 1};
        const uint16_t joints[4] = {0, 1, 0, 0};
        const float explicitWeights[4] = {weight, 0, 0, 0};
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
    std::shared_ptr<level_skin::Mesh> mesh;
    const Geometry* geometry = nullptr;
    Fixture(float shift = 0.0f, uintptr_t id = 1)
    {
        mesh = MakeMesh(shift);
        geometry = cache.insert(GeometryKey{reinterpret_cast<const void*>(id), reinterpret_cast<const void*>(id + 1), 2, 4, 6}, mesh, nullptr);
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

Candidate Skin(const Geometry* geometry, const char* model, uint32_t object, uint32_t lifetime, uint32_t child, float tx = 0, uint32_t bones = 2, float paletteShift = 0.0f)
{
    Candidate c;
    c.object = object;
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
    r.error = col.finish(history, false, r.stream, r.counters);
    return r;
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

uint32_t Bits(float f)
{
    uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

// The frozen key words of level_skin.h, written independently: 11 head words,
// 16 world floats, boneCount*12 current palette floats per draw.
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

IssueRow Observed(const level_skin::Draw& d, uint32_t ordinal) { return vk_skin::keyRow(d, ordinal); }
} // namespace

// ---------------------------------------------------------------------------
// Options and capture selection.

TEST(VkSkin, OptionsAreOptInAndNeedTheirOwnRigidPair)
{
    CHECK(!Select({}).skin && !Select({}).skinActorRoute);

    const std::initializer_list<const wchar_t*> vkBase = {L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
        L"-vk_textures", L"-vk_surface", L"-vk_foliage", L"-vk_atmosphere", L"-load", L"save"};
    auto vk = [&](std::initializer_list<const wchar_t*> extra) {
        std::vector<const wchar_t*> args(vkBase);
        args.insert(args.end(), extra.begin(), extra.end());
        return vk_startup::Select(args.data(), static_cast<int>(args.size()));
    };
    const std::initializer_list<const wchar_t*> r4Base = {L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
        L"-start", L"server(escape)"};
    auto r4 = [&](std::initializer_list<const wchar_t*> extra) {
        std::vector<const wchar_t*> args(r4Base);
        args.insert(args.end(), extra.begin(), extra.end());
        return vk_startup::Select(args.data(), static_cast<int>(args.size()));
    };

    // Rigid alone never turns skin on.
    CHECK(!vk({L"-vk_rigid"}).skin);
    CHECK(!r4({L"-r4_rigid"}).skin);

    const auto vkOk = vk({L"-vk_rigid", L"-vk_skin"});
    CHECK(vkOk.error == nullptr && vkOk.mode == Mode::game);
    CHECK(vkOk.skin && vkOk.rigid && !vkOk.skinActorRoute && vkOk.atmosphere && vkOk.world && vkOk.live);

    const auto r4Ok = r4({L"-r4_rigid", L"-r4_skin"});
    CHECK(r4Ok.error == nullptr && r4Ok.mode == Mode::r4);
    CHECK(r4Ok.skin && r4Ok.rigid && r4Ok.liveReference && !r4Ok.skinActorRoute);

    // Switch order does not matter.
    CHECK(vk({L"-vk_skin", L"-vk_rigid"}).skin);
    CHECK(r4({L"-r4_skin", L"-r4_rigid"}).skin);

    // The actor route is an exact opt-in on top of skin.
    const auto vkRoute = vk({L"-vk_rigid", L"-vk_skin", L"-skin_actor_route"});
    CHECK(vkRoute.error == nullptr && vkRoute.skin && vkRoute.skinActorRoute);
    const auto r4Route = r4({L"-skin_actor_route", L"-r4_rigid", L"-r4_skin"});
    CHECK(r4Route.error == nullptr && r4Route.skin && r4Route.skinActorRoute);
}

TEST(VkSkin, OptionsRejectMissingPairsMixedBackendsAndDuplicates)
{
    const std::initializer_list<const wchar_t*> vkBase = {L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
        L"-vk_textures", L"-vk_surface", L"-vk_foliage", L"-vk_atmosphere", L"-load", L"save"};
    const std::initializer_list<const wchar_t*> r4Base = {L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
        L"-start", L"server(escape)"};
    auto with = [](std::initializer_list<const wchar_t*> base, std::initializer_list<const wchar_t*> extra) {
        std::vector<const wchar_t*> args(base);
        args.insert(args.end(), extra.begin(), extra.end());
        return vk_startup::Select(args.data(), static_cast<int>(args.size()));
    };

    // Skin without its own backend's rigid never falls back to a narrower mode.
    const auto vkNoRigid = with(vkBase, {L"-vk_skin"});
    CHECK(vkNoRigid.mode == Mode::invalid && vkNoRigid.error != nullptr && !vkNoRigid.skin && !vkNoRigid.rigid);
    const auto r4NoRigid = with(r4Base, {L"-r4_skin"});
    CHECK(r4NoRigid.mode == Mode::invalid && r4NoRigid.error != nullptr && !r4NoRigid.skin);
    // The other backend's rigid does not count.
    CHECK(with(vkBase, {L"-vk_skin", L"-r4_rigid"}).mode == Mode::invalid);
    CHECK(with(r4Base, {L"-r4_skin", L"-vk_rigid"}).mode == Mode::invalid);
    // Mixed skin backends and duplicates.
    CHECK(with(vkBase, {L"-vk_rigid", L"-vk_skin", L"-r4_skin"}).mode == Mode::invalid);
    CHECK(with(vkBase, {L"-vk_rigid", L"-vk_skin", L"-vk_skin"}).mode == Mode::invalid);
    CHECK(with(r4Base, {L"-r4_rigid", L"-r4_skin", L"-r4_skin"}).mode == Mode::invalid);
    // The actor route alone, or doubled, is rejected.
    CHECK(with(vkBase, {L"-vk_rigid", L"-skin_actor_route"}).mode == Mode::invalid);
    CHECK(with(r4Base, {L"-r4_rigid", L"-skin_actor_route"}).mode == Mode::invalid);
    CHECK(with(r4Base, {L"-r4_rigid", L"-r4_skin", L"-skin_actor_route", L"-skin_actor_route"}).mode == Mode::invalid);
    // Skin on a narrower mode (no atmosphere pair) stays invalid through the rigid rules.
    CHECK(Select({L"-vk_rigid", L"-vk_skin"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_rigid", L"-r4_skin"}).mode == Mode::invalid);

    // Lookalikes are not switches (the command line is parsed exactly).
    CHECK(!with(r4Base, {L"-r4_rigid", L"-r4_skins"}).skin);
    CHECK(!with(r4Base, {L"-r4_rigid", L"-R4_SKIN"}).skin);
    CHECK(!with(r4Base, {L"-r4_rigid", L"-r4_skin2"}).skin);
    CHECK(!with(vkBase, {L"-vk_rigid", L"-vk_skin_extra"}).skin);
    CHECK(!with(r4Base, {L"-r4_rigid", L"-skin_actor_routes"}).skinActorRoute);

    // A rejected combination clears every flag.
    const auto bad = with(r4Base, {L"-r4_rigid", L"-r4_skin", L"-r4_skin"});
    CHECK(bad.mode == Mode::invalid && !bad.skin && !bad.skinActorRoute && !bad.rigid && bad.error != nullptr);
}

TEST(VkSkin, MatchedControlAndEveryEarlierModeKeepWorkingWithSkin)
{
    const std::initializer_list<const wchar_t*> r4Base = {L"-r4_rigid", L"-r4_skin", L"-r4_atmosphere", L"-r4_foliage",
        L"-r4_surface", L"-r4_live_world", L"-start", L"server(escape)", L"-immersion_sim", L"-immersion_reference",
        L"-immersion_replay", L"cordon-wall.imr"};
    std::vector<const wchar_t*> args(r4Base);
    args.push_back(L"-r4_rigid_control");
    const auto matched = vk_startup::Select(args.data(), static_cast<int>(args.size()));
    CHECK(matched.error == nullptr && matched.mode == Mode::r4);
    CHECK(matched.skin && matched.rigid && matched.matchedRigidControl());

    // Without the flag the ordinary control is unchanged.
    args.pop_back();
    const auto plain = vk_startup::Select(args.data(), static_cast<int>(args.size()));
    CHECK(plain.error == nullptr && plain.skin && plain.rigid && !plain.matchedRigidControl());

    // Skin never changes any earlier selection when absent.
    const auto rigidOnly = Select({L"-r4_rigid", L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
        L"-start", L"server(escape)"});
    CHECK(rigidOnly.error == nullptr && rigidOnly.rigid && !rigidOnly.skin && !rigidOnly.skinActorRoute);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live", L"-vk_textures", L"-vk_surface",
        L"-vk_foliage", L"-vk_atmosphere", L"-vk_rigid", L"-load", L"save"}).error == nullptr);
}

TEST(VkSkin, CaptureSelectionSplitsTheWallAndActorRoutes)
{
    // The N5 wall samples of cordon_live::capturePlay, pinned independently.
    const std::set<int> n5 = {50, 250, 800, 1600, 1760, 1768, 1769, 1770, 1775, 1900, 1972, 2050, 2125, 2299, 2500};
    const std::set<int> actor = {80, 250, 251, 972, 973, 974, 975, 1020, 1342, 1400, 1500, 1950, 2142, 2143, 2144, 2420};
    std::set<int> wall = n5;
    wall.insert(251);

    CHECK_EQ(n5.size(), size_t(15));
    CHECK_EQ(actor.size(), size_t(16));
    CHECK_EQ(wall.size(), size_t(16));
    for (int play = -5; play < 3000; ++play)
    {
        CHECK_EQ(vk_skin::n5Sample(play), n5.count(play) != 0);
        CHECK_EQ(vk_skin::actorRouteSample(play), actor.count(play) != 0);
        CHECK_EQ(vk_skin::capturePlay(play, false), wall.count(play) ? play : -1);
        CHECK_EQ(vk_skin::capturePlay(play, true), actor.count(play) ? play : -1);
    }
    // The actor route is a strict replacement, not a union: a wall-only sample is not captured.
    CHECK_EQ(vk_skin::capturePlay(1768, true), -1);
    CHECK_EQ(vk_skin::capturePlay(1768, false), 1768);
    CHECK_EQ(vk_skin::capturePlay(80, false), -1);
    CHECK_EQ(vk_skin::capturePlay(80, true), 80);
    CHECK_EQ(vk_skin::capturePlay(251, false), 251);
    CHECK_EQ(vk_skin::capturePlay(251, true), 251);
    CHECK_EQ(vk_skin::capturePlay(250, true), 250);
    // The union the coordinator named (N5 + actor) is covered by the two routes together.
    std::set<int> unionAll = n5;
    unionAll.insert(actor.begin(), actor.end());
    for (int play : unionAll)
        CHECK(vk_skin::capturePlay(play, false) == play || vk_skin::capturePlay(play, true) == play);
}

// ---------------------------------------------------------------------------
// Packing core.

TEST(VkSkin, PackingKeepsTheFSkinnedWeightLayoutAndNeverRepairsTheResidual)
{
    const float pos[3] = {1, 2, 3};
    const float nrm[3] = {0, 0, 2}; // normalized then quantized
    level_skin::Vertex v{};
    const char* error = nullptr;

    // 1W: the single slot is the residual.
    const uint16_t j1[4] = {7, 0, 0, 0};
    const float none[4] = {0, 0, 0, 0};
    CHECK(vk_skin::core::packVertex(pos, nrm, j1, none, 1, v, error));
    CHECK(error == nullptr && v.joints[0] == 7 && v.weights[0] == 1.0f && v.weights[1] == 0.0f);
    CHECK(v.position[0] == 1 && v.position[2] == 3);
    CHECK_NEAR(v.normal[2], 2.0 * (255.0 / 255.0) - 1.0, 1e-6); // normalized (0,0,1) -> q=255 -> 1

    // 2W: slot 1 holds q(w), slot 0 the residual 1 - q(w).
    const uint16_t j2[4] = {3, 4, 0, 0};
    const float w2[4] = {0.5f, 0, 0, 0};
    CHECK(vk_skin::core::packVertex(pos, nrm, j2, w2, 2, v, error));
    const float q = std::floor(0.5f * 255.f + 0.5f) / 255.f;
    CHECK(v.weights[1] == q && v.weights[0] == 1.0f - q && v.joints[0] == 3 && v.joints[1] == 4);
    CHECK(v.weights[2] == 0 && v.weights[3] == 0 && v.joints[2] == 0);

    // 3W: explicit first, residual last; two 0.5 weights leave the synthetic -1/255 residual untouched.
    const uint16_t j3[4] = {1, 2, 3, 0};
    const float w3[4] = {0.5f, 0.5f, 0, 0};
    CHECK(vk_skin::core::packVertex(pos, nrm, j3, w3, 3, v, error));
    CHECK(v.weights[0] == q && v.weights[1] == q);
    CHECK(v.weights[2] == 1.0f - q - q);
    CHECK(v.weights[2] < 0.0f && v.weights[2] >= -1.0f / 255.0f - 1e-5f);
    CHECK(v.joints[2] == 3);

    // 4W keeps three explicit slots and the residual in slot 3.
    const uint16_t j4[4] = {1, 2, 3, 4};
    const float w4[4] = {0.25f, 0.25f, 0.25f, 0};
    CHECK(vk_skin::core::packVertex(pos, nrm, j4, w4, 4, v, error));
    CHECK(v.joints[3] == 4 && v.weights[3] > 0.0f);
    const float sum = v.weights[0] + v.weights[1] + v.weights[2] + v.weights[3];
    CHECK_NEAR(sum, 1.0, 1e-5);

    // Failures name their rule and never repair.
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float badPos[3] = {nan, 0, 0};
    CHECK(!vk_skin::core::packVertex(badPos, nrm, j2, w2, 2, v, error) && std::string(error) == "skin_position_not_finite");
    const float badNrm[3] = {0, nan, 0};
    CHECK(!vk_skin::core::packVertex(pos, badNrm, j2, w2, 2, v, error) && std::string(error) == "skin_normal_not_finite");
    const float nanWeight[4] = {nan, 0, 0, 0};
    CHECK(!vk_skin::core::packVertex(pos, nrm, j2, nanWeight, 2, v, error) && std::string(error) == "skin_weight_not_finite");
    CHECK(!vk_skin::core::packVertex(pos, nrm, j2, w2, 0, v, error) && std::string(error) == "skin_influences");
    CHECK(!vk_skin::core::packVertex(pos, nrm, j2, w2, 5, v, error) && std::string(error) == "skin_influences");
    // Stored weights outside [0,1] take R4's clamped byte, u8(clampr(iFloor(w*255+.5),0,255))
    // (FSkinned.cpp:97, :150-151, :226-227).
    const auto r4 = [](float w) {
        const float f = std::floor(w * 255.f + .5f);
        return static_cast<float>(static_cast<uint8_t>(f < 0.f ? 0.f : (f > 255.f ? 255.f : f))) / 255.f;
    };
    for (const float w : {1.5f, -0.1f, 1e30f, -1e30f})
    {
        const float stored[4] = {w, 0, 0, 0};
        CHECK(vk_skin::core::packVertex(pos, nrm, j2, stored, 2, v, error));
        CHECK_EQ(v.weights[1], r4(w));
        CHECK_EQ(v.weights[0], 1.f - r4(w));
    }
    // 4W residual far below -1/255 is what R4's shader reads; kept bitwise.
    const uint16_t four[4] = {0, 1, 2, 3};
    const float heavy[4] = {0.9f, 1.2f, 0.8f, 0};
    CHECK(vk_skin::core::packVertex(pos, nrm, four, heavy, 4, v, error));
    CHECK_EQ(v.weights[0], r4(0.9f));
    CHECK_EQ(v.weights[1], 1.f);
    CHECK_EQ(v.weights[2], r4(0.8f));
    CHECK_EQ(v.weights[3], 1.f - r4(0.9f) - r4(1.2f) - r4(0.8f));
    CHECK(v.weights[3] < -1.f);

    // A degenerate normal stays untouched by normalize_safe and then quantizes to the centre.
    const float zero[3] = {0, 0, 0};
    CHECK(vk_skin::core::packVertex(pos, zero, j1, none, 1, v, error));
    CHECK_NEAR(v.normal[0], vk_skin::core::decodeNormal(vk_skin::core::quantizeNormal(0.0f)), 1e-7);
}

// ---------------------------------------------------------------------------
// Immutable geometry cache.

TEST(VkSkin, GeometryCacheOwnsItsBlocksAndComputesHashAndJointBound)
{
    GeometryCache cache;
    const auto mesh = MakeMesh();
    const GeometryKey key{reinterpret_cast<const void*>(0x1000), reinterpret_cast<const void*>(0x2000), 2, 4, 6};
    CHECK(cache.find(key) == nullptr);

    auto hold = std::make_shared<int>(7);
    std::weak_ptr<int> watch = hold;
    const Geometry* entry = cache.insert(key, mesh, hold);
    hold.reset();
    CHECK(entry != nullptr);
    CHECK(!watch.expired()); // the entry owns the replica handle
    CHECK_EQ(entry->maxJoint, 2u); // joints 0 and 1 -> highest + 1
    CHECK(entry->hash == level_skin::meshHash(*mesh) && entry->hash != 0);
    CHECK(cache.find(key) == entry);
    CHECK_EQ(cache.size(), size_t(1));

    // Any key part that differs is a different mesh: a recycled address with other sizes never hits.
    GeometryKey other = key;
    other.rows = 5;
    CHECK(cache.find(other) == nullptr);
    other = key;
    other.influences = 3;
    CHECK(cache.find(other) == nullptr);
    other = key;
    other.vertexBlock = reinterpret_cast<const void*>(0x1001);
    CHECK(cache.find(other) == nullptr);
    other = key;
    other.indexBlock = reinterpret_cast<const void*>(0x2001);
    CHECK(cache.find(other) == nullptr);

    // A cached entry whose payload no longer matches its key sizes is a miss (rebuilt by the caller).
    GeometryKey wrongSize = key;
    wrongSize.indexCount = 9;
    CHECK(cache.find(wrongSize) == nullptr);

    cache.clear();
    CHECK(cache.size() == 0u && cache.find(key) == nullptr);
    CHECK(watch.expired());
}

TEST(VkSkin, GeometryCacheIsBoundedAndFailsClosedWhenFull)
{
    GeometryCache cache;
    const auto mesh = MakeMesh();
    for (uintptr_t i = 0; i < vk_skin::kMaxGeometry; ++i)
        CHECK(cache.insert(GeometryKey{reinterpret_cast<const void*>(0x10000 + 2 * i), reinterpret_cast<const void*>(0x10001 + 2 * i), 2, 4, 6}, mesh, nullptr) != nullptr);
    CHECK(cache.full());
    CHECK(cache.insert(GeometryKey{reinterpret_cast<const void*>(0xdead0), reinterpret_cast<const void*>(0xdead1), 2, 4, 6}, mesh, nullptr) == nullptr);
    // Replacing an existing key is still allowed at the bound.
    CHECK(cache.insert(GeometryKey{reinterpret_cast<const void*>(0x10000), reinterpret_cast<const void*>(0x10001), 2, 4, 6}, mesh, nullptr) != nullptr);
    CHECK_EQ(cache.size(), vk_skin::kMaxGeometry);
}

// ---------------------------------------------------------------------------
// Collector.

TEST(VkSkin, CountsEveryOfferedCandidateAndBuildsOneDrawEach)
{
    Fixture f;
    level_skin::History history;
    Collector col;
    const Result r = Harvest(col, history, 1, 10,
        {Skin(f.geometry, "a:0", 3, 1, 0), Skin(f.geometry, "a:1", 3, 1, 1), Skin(f.geometry, "b:0", 4, 2, 0)});
    CHECK(r.error == nullptr);
    CHECK_EQ(r.counters.offered, 3u);
    CHECK_EQ(r.counters.selected, 3u);
    CHECK(r.stream.active && r.stream.generation == 1u && r.stream.draws.size() == 3u);
    CHECK(level_skin::validate(r.stream));
    // The draws share the one immutable geometry and carry its hash.
    CHECK(r.stream.draws[0].geometry == r.stream.draws[1].geometry);
    CHECK(r.stream.draws[0].mesh == f.geometry->hash);
}

TEST(VkSkin, EmptyActiveViewIsValidAndHashesToTheOffsetBasis)
{
    level_skin::History history;
    Collector col;
    const Result r = Harvest(col, history, 1, 10, {});
    CHECK(r.error == nullptr && r.stream.active && r.stream.draws.empty());
    CHECK(level_skin::receipt(r.stream).empty());
    CHECK(level_skin::digest(r.stream) == 0xcbf29ce484222325ull);
    CHECK(level_skin::keyDigest(r.stream) == 0xcbf29ce484222325ull);
    CHECK(vk_skin::keyHash(r.stream) == 0xcbf29ce484222325ull);
    std::vector<vk_game::SkinDraw> out;
    CHECK(vk_skin::marshal(r.stream, out) && out.empty());
}

TEST(VkSkin, CanonicalOrderIgnoresTraversalOrderAndHistoryFollowsIt)
{
    Fixture f;
    const std::vector<Candidate> forward = {Skin(f.geometry, "a:0", 3, 1, 0, 1), Skin(f.geometry, "a:1", 3, 1, 1, 2),
        Skin(f.geometry, "b:0", 4, 2, 0, 3), Skin(f.geometry, "c:0", 9, 1, 0, 4)};
    std::vector<Candidate> reversed(forward.rbegin(), forward.rend());

    level_skin::History h1, h2;
    Collector c1, c2;
    // Frame 1 and frame 2 of one run in different traversal orders: the sort
    // happens BEFORE history, so the previous palette and flags still resolve.
    const Result a1 = Harvest(c1, h1, 1, 10, forward);
    const Result b1 = Harvest(c2, h2, 1, 10, reversed);
    CHECK(a1.error == nullptr && b1.error == nullptr);
    CHECK(level_skin::digest(a1.stream) == level_skin::digest(b1.stream));
    CHECK(level_skin::keyDigest(a1.stream) == level_skin::keyDigest(b1.stream));
    for (size_t i = 1; i < a1.stream.draws.size(); ++i)
    {
        const auto& p = a1.stream.draws[i - 1];
        const auto& d = a1.stream.draws[i];
        CHECK(std::make_tuple(p.object, p.lifetime, p.model, p.child) < std::make_tuple(d.object, d.lifetime, d.model, d.child));
    }
    const Result a2 = Harvest(c1, h1, 1, 11, forward);
    const Result b2 = Harvest(c2, h2, 1, 11, reversed);
    CHECK(a2.error == nullptr && b2.error == nullptr);
    CHECK_EQ(vk_skin::historyCount(a2.stream), 4u);
    CHECK_EQ(vk_skin::historyCount(b2.stream), 4u);
    CHECK(level_skin::digest(a2.stream) == level_skin::digest(b2.stream));
}

TEST(VkSkin, DuplicateIdentityFailsClosedWithoutPublishingHistory)
{
    Fixture f;
    level_skin::History history;
    Collector col;
    CHECK(Harvest(col, history, 1, 10, {Skin(f.geometry, "a:0", 3, 1, 0)}).error == nullptr);
    const Result bad = Harvest(col, history, 1, 11, {Skin(f.geometry, "a:0", 3, 1, 0), Skin(f.geometry, "a:0", 3, 1, 0, 5)});
    CHECK(bad.error != nullptr && std::string(bad.error) == "duplicate_skin_draw");
    CHECK(!bad.stream.active && bad.stream.draws.empty());
    // The rejected view published nothing: frame 12 follows the accepted frame 10, not 11.
    const Result next = Harvest(col, history, 1, 12, {Skin(f.geometry, "a:0", 3, 1, 0)});
    CHECK(next.error == nullptr);
    CHECK_EQ(vk_skin::historyCount(next.stream), 0u); // gap: device frame 11 never became history
}

TEST(VkSkin, MalformedCandidatesReportExactTokens)
{
    Fixture f;
    auto expect = [&](const char* token, auto&& mutate) {
        level_skin::History history;
        Collector col;
        Candidate c = Skin(f.geometry, "m:0", 3, 1, 0);
        mutate(c);
        const Result r = Harvest(col, history, 1, 10, {c});
        CHECK(r.error != nullptr);
        if (r.error)
            CHECK_EQ(std::string(r.error), std::string(token));
        CHECK(!r.stream.active);
    };
    expect("skin_model_missing", [](Candidate& c) { c.model = nullptr; });
    expect("skin_model_missing", [](Candidate& c) { c.model = ""; });
    expect("skin_object_id", [](Candidate& c) { c.object = 65535; });
    expect("skin_object_lifetime", [](Candidate& c) { c.lifetime = 0; });
    expect("skin_child_id", [](Candidate& c) { c.child = 65535; });
    expect("skin_influences", [](Candidate& c) { c.influences = 0; });
    expect("skin_influences", [](Candidate& c) { c.influences = 5; });
    expect("skin_bone_count", [](Candidate& c) { c.palette.clear(); });
    expect("skin_bone_count", [](Candidate& c) { c.palette = Palette(129); });
    expect("skin_bone_count_exceeds_parent", [](Candidate& c) { c.parentBones = 1; });
    expect("skin_geometry_missing", [](Candidate& c) { c.geometry = nullptr; });
    expect("skin_replica_influence_mismatch", [](Candidate& c) { c.influences = 3; });
    expect("skin_vertex_range", [](Candidate& c) { c.vertices = 0; });
    expect("skin_vertex_range", [](Candidate& c) { c.vertices = 5; });
    expect("skin_index_count", [](Candidate& c) { c.count = 0; });
    expect("skin_index_count", [](Candidate& c) { c.count = 4; });
    expect("skin_index_range", [](Candidate& c) { c.first = 3; });
    expect("skin_index_range", [](Candidate& c) { c.first = 0xFFFFFFFFu; });
    expect("skin_joint_out_of_range", [](Candidate& c) { c.palette = Palette(1); }); // joint 1 needs 2 bones
    expect("skin_world_not_finite", [](Candidate& c) { c.world[3] = std::numeric_limits<float>::infinity(); });
    expect("skin_palette_not_finite", [](Candidate& c) { c.palette[1].rows[5] = std::numeric_limits<float>::quiet_NaN(); });
}

TEST(VkSkin, FailureIsStickyAndTheViewCanBeReopenedAfterwards)
{
    Fixture f;
    level_skin::History history;
    Collector col;
    CHECK(col.begin(1, 10));
    CHECK(!col.begin(1, 10)); // duplicate view
    Candidate bad = Skin(f.geometry, "m:0", 3, 1, 0);
    bad.lifetime = 0;
    col.consider(bad);
    col.consider(Skin(f.geometry, "ok:0", 4, 1, 0)); // ignored after the first failure
    CHECK(col.failure() != nullptr && std::string(col.failure()) == "skin_object_lifetime");
    Result r;
    r.error = col.finish(history, false, r.stream, r.counters);
    CHECK(r.error != nullptr && std::string(r.error) == "skin_object_lifetime");
    CHECK(!col.open());
    CHECK(col.begin(1, 11)); // reopened
    col.cancel();
    CHECK(!col.open() && col.failure() == nullptr);
    Result closed;
    closed.error = col.finish(history, false, closed.stream, closed.counters);
    CHECK(closed.error != nullptr && std::string(closed.error) == "skin_view_not_open");
}

TEST(VkSkin, HistoryReusesTheCurrentWorldAndPaletteOnlyOnConsecutiveFramesWithTheSameKey)
{
    Fixture f;
    level_skin::History history;
    Collector col;
    const Result r1 = Harvest(col, history, 1, 100, {Skin(f.geometry, "a:0", 3, 1, 0, 0.0f, 2, 0.0f)});
    CHECK(r1.error == nullptr && vk_skin::historyCount(r1.stream) == 0u);
    const auto& d1 = r1.stream.draws[0];
    CHECK(std::memcmp(d1.previous, d1.world, sizeof(d1.world)) == 0);
    CHECK(std::memcmp(d1.previousPalette.data(), d1.palette.data(), d1.palette.size() * sizeof(level_skin::Bone)) == 0);

    // Consecutive frame, animated pose: previous = last world and last palette.
    const Result r2 = Harvest(col, history, 1, 101, {Skin(f.geometry, "a:0", 3, 1, 0, 1.0f, 2, 0.5f)});
    CHECK(r2.error == nullptr && vk_skin::historyCount(r2.stream) == 1u);
    const auto& d2 = r2.stream.draws[0];
    CHECK(d2.history);
    CHECK(std::memcmp(d2.previous, d1.world, sizeof(d1.world)) == 0);
    CHECK(std::memcmp(d2.previousPalette.data(), d1.palette.data(), d1.palette.size() * sizeof(level_skin::Bone)) == 0);
    CHECK(std::memcmp(d2.palette.data(), d1.palette.data(), d1.palette.size() * sizeof(level_skin::Bone)) != 0);

    // A gap of one device frame resets continuity.
    const Result r3 = Harvest(col, history, 1, 103, {Skin(f.geometry, "a:0", 3, 1, 0, 2.0f, 2, 1.0f)});
    CHECK(r3.error == nullptr && vk_skin::historyCount(r3.stream) == 0u);
    const auto& d3 = r3.stream.draws[0];
    CHECK(std::memcmp(d3.previous, d3.world, sizeof(d3.world)) == 0);
    CHECK(std::memcmp(d3.previousPalette.data(), d3.palette.data(), d3.palette.size() * sizeof(level_skin::Bone)) == 0);

    // A palette size change is a different key (the bone is replaced by the palette size).
    const Result r4 = Harvest(col, history, 1, 104, {Skin(f.geometry, "a:0", 3, 1, 0, 2.0f, 3, 1.0f)});
    CHECK(r4.error == nullptr && vk_skin::historyCount(r4.stream) == 0u);

    // A different lifetime of the same object id is a different key (no pointer or id reuse).
    const Result r5 = Harvest(col, history, 1, 105, {Skin(f.geometry, "a:0", 3, 2, 0, 2.0f, 3, 1.0f)});
    CHECK(r5.error == nullptr && vk_skin::historyCount(r5.stream) == 0u);

    // A different mesh under the same identity is a different key too.
    Fixture other(0.5f, 100);
    const Result r6 = Harvest(col, history, 1, 106, {Skin(other.geometry, "a:0", 3, 2, 0, 2.0f, 3, 1.0f)});
    CHECK(r6.error == nullptr && vk_skin::historyCount(r6.stream) == 0u);

    // A new generation drops continuity even on the next device frame.
    Harvest(col, history, 2, 107, {Skin(f.geometry, "a:0", 3, 2, 0)});
    history.clear();
    const Result r7 = Harvest(col, history, 3, 108, {Skin(f.geometry, "a:0", 3, 2, 0)});
    CHECK(r7.error == nullptr && vk_skin::historyCount(r7.stream) == 0u);
    // A non-increasing device frame in the same generation is rejected and publishes nothing.
    const Result back = Harvest(col, history, 3, 108, {Skin(f.geometry, "a:0", 3, 2, 0)});
    CHECK(back.error != nullptr && std::string(back.error) == "skin_history_rejected");
}

TEST(VkSkin, AMutatedGeometryFailsTheViewThroughTheMeshHash)
{
    Fixture f;
    level_skin::History history;
    Collector col;
    CHECK(Harvest(col, history, 1, 10, {Skin(f.geometry, "a:0", 3, 1, 0)}).error == nullptr);
    // Mutate the shared immutable copy behind the cache entry: the recorded hash no longer matches.
    f.mesh->vb[2].position[0] += 1.0f;
    const Result r = Harvest(col, history, 1, 11, {Skin(f.geometry, "a:0", 3, 1, 0)});
    CHECK(r.error != nullptr && std::string(r.error) == "skin_validate_failed");
    CHECK(!r.stream.active);
}

TEST(VkSkin, DrawLimitFailsBeforeGrowingWithoutBound)
{
    Fixture f;
    level_skin::History history;
    Collector col;
    CHECK(col.begin(1, 10));
    for (uint32_t i = 0; i < vk_skin::kMaxDraws + 1u; ++i)
        col.consider(Skin(f.geometry, "m:0", i, 1, 0));
    CHECK(col.failure() != nullptr && std::string(col.failure()) == "skin_draw_limit");
    CHECK_EQ(col.counters().selected, vk_skin::kMaxDraws);
    Result r;
    CHECK(col.finish(history, false, r.stream, r.counters) != nullptr);
}

// ---------------------------------------------------------------------------
// Keys, rows and log lines.

TEST(VkSkin, KeyHashMatchesTheFrozenDigestAndTheIndependentReference)
{
    Fixture f;
    level_skin::History history;
    Collector col;
    const Result r = Harvest(col, history, 1, 10,
        {Skin(f.geometry, "a:0", 3, 1, 0, 1, 2, 0.0f), Skin(f.geometry, "b:0", 4, 2, 1, 2, 3, 0.5f)});
    CHECK(r.error == nullptr);
    const uint64_t key = vk_skin::keyHash(r.stream);
    CHECK(key == level_skin::keyDigest(r.stream));
    CHECK(key == RefHash(RefKeyWords(r.stream)));
    // Rows built with ordinals in stream order hash identically.
    std::vector<IssueRow> rows;
    for (uint32_t i = 0; i < r.stream.draws.size(); ++i)
        rows.push_back(Observed(r.stream.draws[i], i));
    CHECK(vk_skin::hashRows(rows) == key);
    // A one-bit palette change changes the key.
    level_skin::Stream changed = r.stream;
    changed.draws[1].palette[2].rows[11] += 0.001f;
    CHECK(vk_skin::keyHash(changed) != key && level_skin::keyDigest(changed) != key);
}

TEST(VkSkin, LogRowsHaveTheExactFormats)
{
    CHECK_EQ(vk_skin::skinLine(1234, 17, 9, 0x0123456789abcdefULL, 0xfedcba9876543210ULL),
        std::string("LEVELSKIN 1234 main 17 9 0123456789abcdef fedcba9876543210"));
    CHECK_EQ(vk_skin::skinLine(5, 0, 0, 0, 0xcbf29ce484222325ULL), std::string("LEVELSKIN 5 main 0 0 0000000000000000 cbf29ce484222325"));
    CHECK_EQ(vk_skin::issueLine(1234, 6, 0xabcdef0123456789ULL), std::string("LEVELSKINISSUE 1234 main 6 abcdef0123456789"));
    CHECK_EQ(vk_skin::issueErrorLine(7, "issue_palette"), std::string("LEVELSKINISSUE error 7 main issue_palette"));
    CHECK_EQ(vk_skin::issueErrorLine(7, nullptr), std::string("LEVELSKINISSUE error 7 main unknown"));
}

// ---------------------------------------------------------------------------
// R4 issue match.

namespace
{
struct IssueFixture
{
    Fixture f;
    Result r;
    IssueFixture()
    {
        level_skin::History history;
        Collector col;
        r = Harvest(col, history, 1, 10,
            {Skin(f.geometry, "a:0", 3, 1, 0, 1, 2, 0.0f), Skin(f.geometry, "a:1", 3, 1, 1, 2, 3, 0.25f),
                Skin(f.geometry, "b:0", 4, 2, 0, 3, 2, 0.5f), Skin(f.geometry, "c:0", 9, 1, 0, 4, 4, 0.75f)});
    }
};
} // namespace

TEST(VkSkin, IssueMatchAcceptsTheWholeSelectionAndAnyVerifiedSubset)
{
    IssueFixture fx;
    CHECK(fx.r.error == nullptr && fx.r.stream.draws.size() == 4u);
    std::vector<IssueRow> all;
    for (uint32_t i = 0; i < 4; ++i)
        all.push_back(Observed(fx.r.stream.draws[i], i));
    uint64_t hash = 0;
    CHECK(vk_skin::matchIssued(fx.r.stream, all, hash) == nullptr);
    CHECK(hash == vk_skin::keyHash(fx.r.stream)); // same order -> same digest as the selection

    // R4 only issues the pass-0 subset: two of the four, in the actual issue order.
    std::vector<IssueRow> subset;
    subset.push_back(Observed(fx.r.stream.draws[2], 0));
    subset.push_back(Observed(fx.r.stream.draws[0], 1));
    uint64_t subsetHash = 0;
    CHECK(vk_skin::matchIssued(fx.r.stream, subset, subsetHash) == nullptr);
    CHECK(subsetHash == vk_skin::hashRows(subset));
    CHECK(subsetHash != vk_skin::keyHash(fx.r.stream));

    // Nothing issued at all verifies and hashes to the offset basis.
    uint64_t emptyHash = 0;
    CHECK(vk_skin::matchIssued(fx.r.stream, {}, emptyHash) == nullptr && emptyHash == 0xcbf29ce484222325ull);
}

TEST(VkSkin, ActualIssueOrderIsHashedAsIssuedAndNeverSorted)
{
    IssueFixture fx;
    std::vector<IssueRow> canonical, swapped;
    for (uint32_t i = 0; i < 3; ++i)
        canonical.push_back(Observed(fx.r.stream.draws[i], i));
    swapped.push_back(Observed(fx.r.stream.draws[1], 0));
    swapped.push_back(Observed(fx.r.stream.draws[0], 1));
    swapped.push_back(Observed(fx.r.stream.draws[2], 2));
    uint64_t a = 0, b = 0;
    CHECK(vk_skin::matchIssued(fx.r.stream, canonical, a) == nullptr);
    CHECK(vk_skin::matchIssued(fx.r.stream, swapped, b) == nullptr);
    CHECK(a != b); // same set, other order: the verdict holds, the issue digest differs
    CHECK(b == vk_skin::hashRows(swapped));
    // The independent reference hashes the words as issued.
    std::vector<uint32_t> words;
    for (const IssueRow& row : swapped)
    {
        words.insert(words.end(), row.head.begin(), row.head.end());
        words.insert(words.end(), row.world.begin(), row.world.end());
        words.insert(words.end(), row.palette.begin(), row.palette.end());
    }
    CHECK(b == RefHash(words));
    // The ordinal is the dense issue position, so a row renumbered by canonical position is refused.
    std::vector<IssueRow> renumbered = swapped;
    renumbered[0].head[0] = 1;
    renumbered[1].head[0] = 0;
    uint64_t ignored = 0;
    CHECK(std::string(vk_skin::matchIssued(fx.r.stream, renumbered, ignored)) == "issue_ordinal");
}

TEST(VkSkin, IssueMatchRejectsEveryMismatchWithItsOwnToken)
{
    IssueFixture fx;
    auto base = [&]() {
        std::vector<IssueRow> rows;
        for (uint32_t i = 0; i < 2; ++i)
            rows.push_back(Observed(fx.r.stream.draws[i], i));
        return rows;
    };
    auto verdict = [&](const std::vector<IssueRow>& rows) {
        uint64_t hash = 0;
        const char* t = vk_skin::matchIssued(fx.r.stream, rows, hash);
        return std::string(t ? t : "ok");
    };
    CHECK_EQ(verdict(base()), std::string("ok"));

    { auto r = base(); r[1].head[0] = 5; CHECK_EQ(verdict(r), std::string("issue_ordinal")); }
    { auto r = base(); r[0].head[1] = 99; CHECK_EQ(verdict(r), std::string("issue_unmatched")); }    // object
    { auto r = base(); r[0].head[2] += 1; CHECK_EQ(verdict(r), std::string("issue_unmatched")); }    // lifetime
    { auto r = base(); r[0].head[3] ^= 1; CHECK_EQ(verdict(r), std::string("issue_unmatched")); }    // model low
    { auto r = base(); r[0].head[4] ^= 1; CHECK_EQ(verdict(r), std::string("issue_unmatched")); }    // model high
    { auto r = base(); r[0].head[5] = 7; CHECK_EQ(verdict(r), std::string("issue_unmatched")); }     // child
    { auto r = base(); r[1] = r[0]; r[1].head[0] = 1; CHECK_EQ(verdict(r), std::string("issue_duplicate")); }
    { auto r = base(); r[0].head[6] = 2; CHECK_EQ(verdict(r), std::string("issue_range")); }         // first
    { auto r = base(); r[0].head[7] = 3; CHECK_EQ(verdict(r), std::string("issue_range")); }         // count
    { auto r = base(); r[0].head[8] = 3; CHECK_EQ(verdict(r), std::string("issue_range")); }         // vertices
    { auto r = base(); r[0].head[9] = 3; CHECK_EQ(verdict(r), std::string("issue_influences")); }
    { auto r = base(); r[0].head[10] = 3; CHECK_EQ(verdict(r), std::string("issue_bone_count")); }
    { auto r = base(); r[0].world[12] ^= 1u; CHECK_EQ(verdict(r), std::string("issue_world")); }
    { auto r = base(); r[1].palette[7] ^= 0x80000000u; CHECK_EQ(verdict(r), std::string("issue_palette")); } // sign bit flip
    { auto r = base(); r[0].palette.pop_back(); CHECK_EQ(verdict(r), std::string("issue_palette")); }
    { auto r = base(); r[0].palette.push_back(0); CHECK_EQ(verdict(r), std::string("issue_palette")); }
    // A stale palette (the previous frame's rows) is refused: only the current send counts.
    {
        auto r = base();
        r[1].palette = Observed(fx.r.stream.draws[1], 1).palette;
        r[1].palette[0] = Bits(123.0f);
        CHECK_EQ(verdict(r), std::string("issue_palette"));
    }
}

TEST(VkSkin, IssueMatchRejectsASelectionWithADuplicateIdentity)
{
    IssueFixture fx;
    level_skin::Stream broken = fx.r.stream;
    broken.draws[1] = broken.draws[0];
    uint64_t hash = 0;
    CHECK_EQ(std::string(vk_skin::matchIssued(broken, {}, hash)), std::string("issue_selection_duplicate"));
}

// ---------------------------------------------------------------------------
// ABI 9.

TEST(VkSkin, MarshalsAbi9SkinDrawsFromTheReceiptPrefix)
{
    IssueFixture fx;
    std::vector<vk_game::SkinDraw> out;
    CHECK(vk_skin::marshal(fx.r.stream, out));
    CHECK_EQ(out.size(), size_t(4));
    const std::vector<uint32_t> receipt = level_skin::receipt(fx.r.stream);
    size_t offset = 0;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const level_skin::Draw& d = fx.r.stream.draws[i];
        const uint32_t bones = static_cast<uint32_t>(d.palette.size());
        CHECK(std::memcmp(out[i].words, receipt.data() + offset, 47 * sizeof(uint32_t)) == 0);
        CHECK_EQ(out[i].words[0], static_cast<uint32_t>(i)); // ordinal
        CHECK_EQ(out[i].words[11], 2u);                     // influences
        CHECK_EQ(out[i].words[12], bones);                  // bone count
        CHECK_EQ(out[i].words[14], 1u);                     // generation
        // World and previous matrices are inside the 47-word prefix (words 15..46).
        for (int k = 0; k < 16; ++k)
        {
            CHECK_EQ(out[i].words[15 + k], Bits(d.world[k]));
            CHECK_EQ(out[i].words[31 + k], Bits(d.previous[k]));
        }
        // Palettes are borrowed pointers to boneCount*12 floats, current and previous.
        CHECK(out[i].palette == reinterpret_cast<const float*>(d.palette.data()));
        CHECK(out[i].previousPalette == reinterpret_cast<const float*>(d.previousPalette.data()));
        for (uint32_t k = 0; k < bones * 12u; ++k)
        {
            CHECK_EQ(Bits(out[i].palette[k]), receipt[offset + 47 + k]);
            CHECK_EQ(Bits(out[i].previousPalette[k]), receipt[offset + 47 + bones * 12u + k]);
        }
        CHECK(out[i].vertices == d.geometry->vb.data() && out[i].vertexCount == 4u);
        CHECK(out[i].indices == d.geometry->ib.data() && out[i].indexCount == 6u);
        offset += 47u + 24u * bones;
    }
    CHECK_EQ(offset, receipt.size());
}

TEST(VkSkin, ActiveEmptyViewPassesANonNullSentinelWithCountZero)
{
    std::vector<vk_game::SkinDraw> none;
    const vk_game::SkinDraw* p = vk_skin::skinPointer(none);
    CHECK(p != nullptr); // null means inactive on the ABI
    CHECK(p == &vk_skin::kEmptySkinSentinel);
    CHECK_EQ(p->vertexCount, 0u);
    CHECK_EQ(p->indexCount, 0u);
    CHECK(p->palette == nullptr && p->previousPalette == nullptr && p->vertices == nullptr && p->indices == nullptr);

    IssueFixture fx;
    std::vector<vk_game::SkinDraw> some;
    CHECK(vk_skin::marshal(fx.r.stream, some));
    CHECK(vk_skin::skinPointer(some) == some.data());
}

TEST(VkSkin, MarshalRefusesInactiveOrInvalidStreams)
{
    IssueFixture fx;
    std::vector<vk_game::SkinDraw> out;
    out.resize(3);
    level_skin::Stream inactive;
    CHECK(!vk_skin::marshal(inactive, out) && out.empty());
    level_skin::Stream broken = fx.r.stream;
    broken.draws[0].mesh ^= 1; // hash no longer matches the geometry
    CHECK(!vk_skin::marshal(broken, out));
    level_skin::Stream badPalette = fx.r.stream;
    badPalette.draws[0].previousPalette.pop_back();
    CHECK(!vk_skin::marshal(badPalette, out));
}
