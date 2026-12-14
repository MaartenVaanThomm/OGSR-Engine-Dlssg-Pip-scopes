#include "mini_test.h"

#include "../ogsr_engine/Include/vk_rigid.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

// N6.1 CPU tests for the portable dynamic rigid producer core (vk_rigid.h):
// accounting, canonical ordering, per-view history over consecutive device
// frames, animated motion, key hashing and the exact log rows, the R4 issue
// match, the ABI 8 marshalling and the mesh cache. No engine, D3D, Vulkan,
// device or game state involved; the independent FNV and row layout below are
// written out separately from vk_rigid.h so a shared mistake would not hide.
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

namespace
{
using level_rigid::History;
using level_rigid::Stream;
using level_rigid::Vertex;
using vk_rigid::Candidate;
using vk_rigid::Collector;
using vk_rigid::Counters;
using vk_rigid::Kind;

struct Mesh
{
    std::vector<Vertex> vb;
    std::vector<uint16_t> ib;
};

// Two triangles over four vertices, with a shifted copy so two meshes differ.
Mesh MakeMesh(float shift = 0.0f)
{
    Mesh m;
    const float p[4][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
    for (const auto& q : p)
    {
        Vertex v{};
        v.position[0] = q[0] + shift;
        v.position[1] = q[1];
        v.position[2] = q[2];
        v.normal[2] = 1.0f;
        m.vb.push_back(v);
    }
    m.ib = {0, 1, 2, 0, 2, 3};
    return m;
}

void Identity(float m[16], float tx = 0, float ty = 0, float tz = 0)
{
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    m[12] = tx;
    m[13] = ty;
    m[14] = tz;
}

Candidate Single(const Mesh& mesh, const char* model, uint32_t object, uint32_t lifetime, uint32_t child, float tx = 0)
{
    Candidate c;
    c.kind = Kind::Single;
    c.object = object;
    c.lifetime = lifetime;
    c.model = model;
    c.child = child;
    c.bone = 3;
    c.first = 0;
    c.count = 6;
    c.vertices = 4;
    Identity(c.world, tx, 1.0f, 2.0f);
    c.vb = mesh.vb.data();
    c.vbRows = static_cast<uint32_t>(mesh.vb.size());
    c.ib = mesh.ib.data();
    c.ibCount = static_cast<uint32_t>(mesh.ib.size());
    return c;
}

struct Result
{
    const char* error = nullptr;
    Stream stream;
    Counters counters;
};

Result Harvest(Collector& col, History& history, uint32_t generation, uint32_t dev, const std::vector<Candidate>& cands)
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

Candidate Skeleton(Kind kind)
{
    Candidate c;
    c.kind = kind;
    return c;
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

std::vector<uint32_t> RefKeyWords(const Stream& s)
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
        words.push_back(d.bone);
        words.push_back(d.first);
        words.push_back(d.count);
        words.push_back(d.vertices);
        for (int i = 0; i < 16; ++i)
        {
            uint32_t bits;
            std::memcpy(&bits, &d.world[i], 4);
            words.push_back(bits);
        }
    }
    return words;
}
} // namespace

TEST(VkRigid, ClassifiesAndAccountsEveryCandidate)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    const auto r = Harvest(col, h, 1, 10,
        {Skeleton(Kind::Other), Single(mesh, "actors\\a:1", 7, 1, 0), Skeleton(Kind::Multi), Skeleton(Kind::Multi),
         Single(mesh, "actors\\a:2", 7, 1, 1), Skeleton(Kind::Other), Skeleton(Kind::Other)});
    CHECK(r.error == nullptr);
    CHECK_EQ(r.counters.total, 7u);
    CHECK_EQ(r.counters.selected, 2u);
    CHECK_EQ(r.counters.multi, 2u);
    CHECK_EQ(r.counters.other, 3u);
    CHECK_EQ(r.counters.total, r.counters.selected + r.counters.multi + r.counters.other);
    CHECK_EQ(r.stream.draws.size(), 2u);
    CHECK(r.stream.active);
    CHECK_EQ(r.stream.generation, 1u);
}

TEST(VkRigid, EmptyActiveViewIsValidAndZeroByteReceipt)
{
    Collector col;
    History h;
    const auto r = Harvest(col, h, 1, 5, {Skeleton(Kind::Other), Skeleton(Kind::Multi)});
    CHECK(r.error == nullptr);
    CHECK(r.stream.active);
    CHECK(r.stream.draws.empty());
    CHECK(level_rigid::receipt(r.stream).empty());
    CHECK_EQ(level_rigid::digest(r.stream), 0xcbf29ce484222325ULL);
    CHECK_EQ(r.counters.total, 2u);
}

TEST(VkRigid, CanonicalOrderIgnoresTraversalOrder)
{
    const Mesh a = MakeMesh(), b = MakeMesh(2.0f);
    const std::vector<Candidate> forward = {
        Single(a, "actors\\x:1", 9, 2, 0), Single(b, "actors\\y:1", 3, 1, 0), Single(a, "actors\\x:2", 9, 2, 1),
        Single(b, "actors\\z:1", 3, 1, 4)};
    std::vector<Candidate> reversed(forward.rbegin(), forward.rend());
    std::vector<Candidate> rotated = forward;
    std::rotate(rotated.begin(), rotated.begin() + 1, rotated.end());

    Collector c1, c2, c3;
    History h1, h2, h3;
    const auto r1 = Harvest(c1, h1, 1, 1, forward);
    const auto r2 = Harvest(c2, h2, 1, 1, reversed);
    const auto r3 = Harvest(c3, h3, 1, 1, rotated);
    CHECK(r1.error == nullptr && r2.error == nullptr && r3.error == nullptr);
    CHECK_EQ(level_rigid::digest(r1.stream), level_rigid::digest(r2.stream));
    CHECK_EQ(level_rigid::digest(r1.stream), level_rigid::digest(r3.stream));
    CHECK_EQ(vk_rigid::keyHash(r1.stream), vk_rigid::keyHash(r2.stream));
    // Objects ascend, then lifetime, model hash, child.
    for (size_t i = 1; i < r1.stream.draws.size(); ++i)
        CHECK(!vk_rigid::drawKeyLess(r1.stream.draws[i], r1.stream.draws[i - 1]));
    CHECK_EQ(r1.stream.draws.front().object, 3u);
    CHECK_EQ(r1.stream.draws.back().object, 9u);
}

TEST(VkRigid, DuplicateIdentityFailsClosedWithoutPublishingHistory)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    const auto bad = Harvest(col, h, 1, 10, {Single(mesh, "m", 1, 1, 0), Single(mesh, "m", 1, 1, 0)});
    CHECK(bad.error != nullptr && std::string(bad.error) == "duplicate_rigid_draw");
    CHECK(bad.stream.draws.empty() && !bad.stream.active);
    // The failed frame 10 published nothing: frame 11 starts without history.
    const auto next = Harvest(col, h, 1, 11, {Single(mesh, "m", 1, 1, 0)});
    CHECK(next.error == nullptr);
    CHECK(!next.stream.draws[0].history);
}

TEST(VkRigid, MalformedSelectedPartsReportExactTokens)
{
    const Mesh mesh = MakeMesh();
    auto expect = [&](Candidate c, const char* token) {
        Collector col;
        History h;
        const auto r = Harvest(col, h, 1, 1, {Single(mesh, "ok", 1, 1, 0), c});
        CHECK(r.error != nullptr);
        if (r.error)
            CHECK_EQ(std::string(r.error), std::string(token));
        CHECK(r.stream.draws.empty());
    };
    Candidate c = Single(mesh, "m", 2, 1, 0);
    c.model = nullptr;
    expect(c, "rigid_model_missing");
    c = Single(mesh, "m", 65535, 1, 0);
    expect(c, "rigid_object_id");
    c = Single(mesh, "m", 2, 0, 0);
    expect(c, "rigid_object_lifetime");
    c = Single(mesh, "m", 2, 1, 65535);
    expect(c, "rigid_child_id");
    c = Single(mesh, "m", 2, 1, 0);
    c.bone = 65535;
    expect(c, "rigid_bone_id");
    c = Single(mesh, "m", 2, 1, 0);
    c.vb = nullptr;
    expect(c, "rigid_vertex_replica_missing");
    c = Single(mesh, "m", 2, 1, 0);
    c.ib = nullptr;
    expect(c, "rigid_index_replica_missing");
    c = Single(mesh, "m", 2, 1, 0);
    c.count = 4;
    expect(c, "rigid_index_count");
    c = Single(mesh, "m", 2, 1, 0);
    c.first = 3;
    expect(c, "rigid_index_range");
    c = Single(mesh, "m", 2, 1, 0);
    c.vertices = 5;
    expect(c, "rigid_vertex_range");
    c = Single(mesh, "m", 2, 1, 0);
    c.world[5] = std::numeric_limits<float>::quiet_NaN();
    expect(c, "rigid_world_not_finite");
    // Index outside the vertex bound reaches level_rigid::validate.
    c = Single(mesh, "m", 2, 1, 0);
    c.vertices = 3;
    expect(c, "rigid_validate_failed");
}

TEST(VkRigid, FailureIsStickyAndTheViewCanBeReopenedAfterwards)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    CHECK(col.begin(1, 4));
    CHECK(!col.begin(1, 4)); // duplicate view
    Candidate bad = Single(mesh, "m", 1, 0, 0);
    col.consider(bad);
    col.consider(Single(mesh, "m", 2, 1, 0)); // ignored after the first failure
    CHECK_EQ(col.counters().selected, 0u);
    Stream out;
    Counters c;
    const char* err = col.finish(h, false, out, c);
    CHECK(err != nullptr);
    CHECK(!col.open());
    CHECK(col.begin(1, 5)); // closed by finish even on failure
    col.cancel();
    CHECK(!col.open());
    CHECK(col.finish(h, false, out, c) != nullptr); // nothing open
}

TEST(VkRigid, HistoryNeedsConsecutiveDeviceFramesAndTheSameKey)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    auto run = [&](uint32_t dev, float tx, uint32_t lifetime = 1) {
        return Harvest(col, h, 1, dev, {Single(mesh, "actors\\walker:4", 12, lifetime, 0, tx)});
    };
    const auto f100 = run(100, 0.0f);
    CHECK(f100.error == nullptr);
    CHECK(!f100.stream.draws[0].history);
    CHECK(std::memcmp(f100.stream.draws[0].previous, f100.stream.draws[0].world, 64) == 0);

    // Animated motion: the part moves 0.25 m per device frame.
    const auto f101 = run(101, 0.25f);
    CHECK(f101.error == nullptr);
    const auto& d101 = f101.stream.draws[0];
    CHECK(d101.history);
    CHECK_EQ(d101.world[12], 0.25f);
    CHECK_EQ(d101.previous[12], 0.0f); // exactly last frame's world, bit for bit
    CHECK(std::memcmp(d101.previous, f100.stream.draws[0].world, 64) == 0);

    const auto f102 = run(102, 0.50f);
    CHECK(f102.stream.draws[0].history);
    CHECK_EQ(f102.stream.draws[0].previous[12], 0.25f);
    CHECK_EQ(vk_rigid::historyCount(f102.stream), 1u);

    // A skipped device frame (the view was absent) restarts continuity.
    const auto f104 = run(104, 0.75f);
    CHECK(f104.error == nullptr);
    CHECK(!f104.stream.draws[0].history);
    CHECK(std::memcmp(f104.stream.draws[0].previous, f104.stream.draws[0].world, 64) == 0);

    // A new registration lifetime of the same object id is a different part.
    const auto f105 = run(105, 1.0f, 2);
    CHECK(!f105.stream.draws[0].history);
    // ... and continues from there.
    const auto f106 = run(106, 1.25f, 2);
    CHECK(f106.stream.draws[0].history);
}

TEST(VkRigid, ProgressiveWindowSwitchKeepsContinuityWhenTheWholeMeshIsUnchanged)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    auto run = [&](uint32_t dev, uint32_t first, uint32_t count, uint32_t vertices) {
        Candidate c = Single(mesh, "actors\\pm:1", 5, 1, 0);
        c.first = first;
        c.count = count;
        c.vertices = vertices;
        return Harvest(col, h, 1, dev, {c});
    };
    CHECK(!run(1, 0, 6, 4).stream.draws[0].history);
    const auto lower = run(2, 0, 3, 3);
    CHECK(lower.error == nullptr);
    CHECK(lower.stream.draws[0].history);
    CHECK_EQ(lower.stream.draws[0].count, 3u);
    // A different whole mesh under the same identity is a new part.
    const Mesh other = MakeMesh(1.0f);
    Candidate swapped = Single(other, "actors\\pm:1", 5, 1, 0);
    const auto s = Harvest(col, h, 1, 3, {swapped});
    CHECK(!s.stream.draws[0].history);
}

TEST(VkRigid, GenerationChangeAndClearDropContinuity)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    auto run = [&](uint32_t gen, uint32_t dev) {
        return Harvest(col, h, gen, dev, {Single(mesh, "m", 1, 1, 0)});
    };
    CHECK(!run(1, 10).stream.draws[0].history);
    CHECK(run(1, 11).stream.draws[0].history);
    // Level replacement: the engine clears the history and bumps the generation.
    h.clear();
    CHECK(!run(2, 12).stream.draws[0].history);
    CHECK(run(2, 13).stream.draws[0].history);
    // A stale generation or a non-increasing device frame is rejected and publishes nothing.
    CHECK(run(1, 14).error != nullptr);
    CHECK(run(2, 13).error != nullptr);
    CHECK(run(2, 14).stream.draws[0].history);
}

TEST(VkRigid, KeyHashAndRowsMatchTheIndependentReference)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    const auto r = Harvest(col, h, 3, 777,
        {Single(mesh, "actors\\a:1", 20, 4, 1, 0.5f), Single(mesh, "actors\\a:2", 20, 4, 2, -0.5f), Single(mesh, "b", 8, 1, 0)});
    CHECK(r.error == nullptr);
    CHECK_EQ(vk_rigid::keyHash(r.stream), RefHash(RefKeyWords(r.stream)));
    const uint64_t digest = level_rigid::digest(r.stream);
    const std::string line = vk_rigid::rigidLine(777, r.counters, vk_rigid::historyCount(r.stream), digest);
    char expected[256];
    std::snprintf(expected, sizeof(expected), "LEVELRIGID 777 main 3 3 0 0 0 %016llx", static_cast<unsigned long long>(digest));
    CHECK_EQ(line, std::string(expected));
    std::snprintf(expected, sizeof(expected), "LEVELRIGIDKEY 777 main 3 %016llx", static_cast<unsigned long long>(vk_rigid::keyHash(r.stream)));
    CHECK_EQ(vk_rigid::keyLine(777, 3, vk_rigid::keyHash(r.stream)), std::string(expected));
    CHECK_EQ(vk_rigid::issueLine(9, 2, 0xabcdef0123456789ULL), std::string("LEVELRIGIDISSUE 9 main 2 abcdef0123456789"));
    CHECK_EQ(vk_rigid::issueErrorLine(9, "issue_unmatched"), std::string("LEVELRIGIDISSUE error 9 main issue_unmatched"));
    CHECK_EQ(vk_rigid::hex16(0x1ULL), std::string("0000000000000001"));
    CHECK_EQ(vk_rigid::keyHash(Stream{}), 14695981039346656037ULL);
}

TEST(VkRigid, IssueMatchRequiresExactRowsAndIsOrderedByIssue)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    const auto r = Harvest(col, h, 1, 50,
        {Single(mesh, "a", 1, 1, 0), Single(mesh, "b", 2, 1, 0), Single(mesh, "c", 3, 1, 0, 4.0f)});
    CHECK(r.error == nullptr);
    std::vector<vk_rigid::KeyRow> all;
    for (const auto& d : r.stream.draws)
        all.push_back(vk_rigid::keyRow(d, static_cast<uint32_t>(all.size())));

    uint64_t hash = 0;
    CHECK(vk_rigid::matchIssued(r.stream, all, hash) == nullptr);
    CHECK_EQ(hash, vk_rigid::keyHash(r.stream));

    // R4 issued only the second and the third part (the first was translucent in R4).
    std::vector<vk_rigid::KeyRow> subset = {vk_rigid::keyRow(r.stream.draws[1], 0), vk_rigid::keyRow(r.stream.draws[2], 1)};
    CHECK(vk_rigid::matchIssued(r.stream, subset, hash) == nullptr);
    CHECK_EQ(hash, vk_rigid::hashRows(subset));
    CHECK(hash != vk_rigid::keyHash(r.stream));

    // A world float that differs by one bit is not the selected part.
    auto bad = subset;
    bad[0][10 + 12] ^= 1u;
    CHECK(vk_rigid::matchIssued(r.stream, bad, hash) != nullptr);
    // A changed range, vertex bound or bone is rejected.
    for (size_t word : {6u, 7u, 8u, 9u})
    {
        bad = subset;
        bad[1][word] += 3;
        CHECK(vk_rigid::matchIssued(r.stream, bad, hash) != nullptr);
    }
    // A part issued twice, or an out-of-sequence ordinal, is rejected.
    bad = {vk_rigid::keyRow(r.stream.draws[1], 0), vk_rigid::keyRow(r.stream.draws[1], 1)};
    CHECK_EQ(std::string(vk_rigid::matchIssued(r.stream, bad, hash)), std::string("issue_duplicate"));
    bad = {vk_rigid::keyRow(r.stream.draws[1], 1)};
    CHECK_EQ(std::string(vk_rigid::matchIssued(r.stream, bad, hash)), std::string("issue_ordinal"));
    // Nothing issued is a valid (empty) observation.
    CHECK(vk_rigid::matchIssued(r.stream, {}, hash) == nullptr);
    CHECK_EQ(hash, 14695981039346656037ULL);
}

TEST(VkRigid, ActualIssueOrderIsHashedAsIssuedAndStillVerifies)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    const auto r = Harvest(col, h, 1, 9,
        {Single(mesh, "a", 1, 1, 0), Single(mesh, "b", 2, 1, 0), Single(mesh, "c", 3, 1, 0), Single(mesh, "c", 3, 1, 1)});
    CHECK(r.error == nullptr);

    // Canonical order, as the diagnostic stream submits it.
    std::vector<vk_rigid::KeyRow> canonical;
    for (size_t i = 0; i < r.stream.draws.size(); ++i)
        canonical.push_back(vk_rigid::keyRow(r.stream.draws[i], static_cast<uint32_t>(i)));
    uint64_t canonicalHash = 0;
    CHECK(vk_rigid::matchIssued(r.stream, canonical, canonicalHash) == nullptr);
    CHECK_EQ(canonicalHash, vk_rigid::keyHash(r.stream));

    // R4 issued the same parts in another (address-map) order. The observer
    // numbers the calls as they happen, so the ordinals are 0..n-1 in issue
    // order: the rows are verified one-to-one and hashed exactly as issued.
    std::vector<vk_rigid::KeyRow> raw;
    for (size_t i : {3u, 1u, 0u, 2u})
        raw.push_back(vk_rigid::keyRow(r.stream.draws[i], static_cast<uint32_t>(raw.size())));
    uint64_t rawHash = 0;
    CHECK(vk_rigid::matchIssued(r.stream, raw, rawHash) == nullptr);
    CHECK(rawHash != canonicalHash);
    std::vector<uint32_t> words;
    for (const auto& row : raw)
        words.insert(words.end(), row.begin(), row.end());
    CHECK_EQ(rawHash, RefHash(words));
    // The same call twice, even with a correct ordinal, is not one-to-one.
    auto twice = raw;
    twice[3] = twice[1];
    twice[3][0] = 3;
    CHECK_EQ(std::string(vk_rigid::matchIssued(r.stream, twice, rawHash)), std::string("issue_duplicate"));
}

TEST(VkRigid, ReorderingTwoLegitimateCallsChangesTheIssueHashButNotTheVerdict)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    const auto r = Harvest(col, h, 1, 9, {Single(mesh, "a", 1, 1, 0), Single(mesh, "b", 2, 1, 0)});
    CHECK(r.error == nullptr);
    const auto& first = r.stream.draws[0];
    const auto& second = r.stream.draws[1];

    const std::vector<vk_rigid::KeyRow> forward = {vk_rigid::keyRow(first, 0), vk_rigid::keyRow(second, 1)};
    // Swapped calls with corrected (dense, issue-order) ordinals.
    const std::vector<vk_rigid::KeyRow> swapped = {vk_rigid::keyRow(second, 0), vk_rigid::keyRow(first, 1)};
    uint64_t forwardHash = 0, swappedHash = 0;
    CHECK(vk_rigid::matchIssued(r.stream, forward, forwardHash) == nullptr);
    CHECK(vk_rigid::matchIssued(r.stream, swapped, swappedHash) == nullptr);
    CHECK(forwardHash != swappedHash);
    CHECK_EQ(forwardHash, vk_rigid::hashRows(forward));
    CHECK_EQ(swappedHash, vk_rigid::hashRows(swapped));
    // Swapped rows that keep their canonical ordinals are an observer fault.
    const std::vector<vk_rigid::KeyRow> stale = {vk_rigid::keyRow(second, 1), vk_rigid::keyRow(first, 0)};
    uint64_t hash = 0;
    CHECK_EQ(std::string(vk_rigid::matchIssued(r.stream, stale, hash)), std::string("issue_ordinal"));
    // A call that is not in the selection is still rejected after a reorder.
    auto unknown = swapped;
    unknown[1][1] += 1; // object id
    CHECK_EQ(std::string(vk_rigid::matchIssued(r.stream, unknown, hash)), std::string("issue_unmatched"));
}

TEST(VkRigid, ActiveEmptyViewPassesANonNullSentinelWithCountZero)
{
    // ABI 8: rigid == nullptr means inactive, so an empty active view must give
    // rigidFrame a non-null pointer with count 0.
    Stream empty;
    empty.active = true;
    empty.generation = 1;
    std::vector<vk_game::RigidDraw> out;
    CHECK(vk_rigid::marshal(empty, out));
    CHECK_EQ(out.size(), 0u);
    const vk_game::RigidDraw* pointer = vk_rigid::rigidPointer(out);
    CHECK(pointer != nullptr);
    CHECK(pointer == &vk_rigid::kEmptyRigidSentinel);
    // Even a vector whose data() is null (default constructed) gets the sentinel.
    const std::vector<vk_game::RigidDraw> never;
    CHECK(vk_rigid::rigidPointer(never) != nullptr);
    // The sentinel is a zeroed, valid row.
    CHECK_EQ(pointer->words[0], 0u);
    CHECK(pointer->vertices == nullptr && pointer->indices == nullptr);
    CHECK_EQ(pointer->vertexCount, 0u);

    // A non-empty marshal keeps its own storage, never the sentinel.
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    const auto r = Harvest(col, h, 1, 1, {Single(mesh, "a", 1, 1, 0)});
    CHECK(r.error == nullptr);
    CHECK(vk_rigid::marshal(r.stream, out));
    CHECK_EQ(out.size(), 1u);
    CHECK(vk_rigid::rigidPointer(out) == out.data());
    CHECK(vk_rigid::rigidPointer(out) != &vk_rigid::kEmptyRigidSentinel);
}

TEST(VkRigid, MarshalsAbi8RigidDrawsFromTheReceipt)
{
    Collector col;
    History h;
    const Mesh a = MakeMesh(), b = MakeMesh(3.0f);
    (void)Harvest(col, h, 1, 1, {Single(a, "a", 1, 1, 0), Single(b, "b", 2, 1, 0)});
    const auto r = Harvest(col, h, 1, 2, {Single(a, "a", 1, 1, 0, 1.0f), Single(b, "b", 2, 1, 0, 2.0f)});
    CHECK(r.error == nullptr);

    std::vector<vk_game::RigidDraw> out;
    CHECK(vk_rigid::marshal(r.stream, out));
    CHECK_EQ(out.size(), 2u);
    const std::vector<uint32_t> receipt = level_rigid::receipt(r.stream);
    CHECK_EQ(receipt.size(), 92u);
    for (size_t i = 0; i < out.size(); ++i)
    {
        CHECK(std::memcmp(out[i].words, receipt.data() + i * 46, 46 * sizeof(uint32_t)) == 0);
        CHECK_EQ(out[i].words[0], static_cast<uint32_t>(i)); // dense ordinal
        CHECK_EQ(out[i].words[12], 1u);                       // history flag
        CHECK_EQ(out[i].words[13], 1u);                       // generation
        CHECK_EQ(out[i].vertexCount, 4u);
        CHECK_EQ(out[i].indexCount, 6u);
        CHECK(out[i].vertices == reinterpret_cast<const float*>(r.stream.draws[i].vb.data()));
        CHECK(out[i].indices == r.stream.draws[i].ib.data());
    }
    // Rows are tightly packed position3 normal3 floats.
    CHECK_EQ(out[1].vertices[6], 4.0f); // second vertex x of the shifted mesh b: 1 + 3
    CHECK_EQ(out[1].vertices[6 + 5], 1.0f); // its normal z

    // Inactive, invalid and oversized streams are refused.
    CHECK(!vk_rigid::marshal(Stream{}, out));
    Stream bad = r.stream;
    bad.draws[0].mesh ^= 1;
    CHECK(!vk_rigid::marshal(bad, out));
    CHECK(out.empty());
    Stream empty;
    empty.active = true;
    empty.generation = 1;
    CHECK(vk_rigid::marshal(empty, out));
    CHECK(out.empty());
}

TEST(VkRigid, MeshCacheNeverAliasesAReusedAddress)
{
    vk_rigid::MeshCache cache;
    const Mesh a = MakeMesh(), b = MakeMesh(5.0f);
    int key = 0;
    auto rows = [](const Mesh& m) { return std::vector<Vertex>(m.vb); };
    level_rigid::Draw probe;
    probe.vb = a.vb;
    probe.ib = a.ib;
    const uint64_t expectA = level_rigid::meshHash(probe);
    probe.vb = b.vb;
    probe.ib = b.ib;
    const uint64_t expectB = level_rigid::meshHash(probe);
    CHECK(expectA != expectB);

    const auto& first = cache.acquire(&key, rows(a), a.ib.data(), static_cast<uint32_t>(a.ib.size()));
    CHECK_EQ(first.hash, expectA);
    // The same address now holds a different model: the entry must not be reused.
    const auto& second = cache.acquire(&key, rows(b), b.ib.data(), static_cast<uint32_t>(b.ib.size()));
    CHECK_EQ(second.hash, expectB);
    CHECK_EQ(cache.size(), 1u);
    // Identical content keeps the hash; a different index buffer alone changes it.
    CHECK_EQ(cache.acquire(&key, rows(b), b.ib.data(), static_cast<uint32_t>(b.ib.size())).hash, expectB);
    const uint16_t other[6] = {0, 1, 2, 0, 3, 2};
    const auto& third = cache.acquire(&key, rows(b), other, 6);
    CHECK(third.hash != expectB);
    cache.clear();
    CHECK_EQ(cache.size(), 0u);

    // A cached hash flows through the collector and validate agrees.
    Collector col;
    History h;
    Candidate c = Single(a, "m", 1, 1, 0);
    const auto& m = cache.acquire(&key, rows(a), a.ib.data(), static_cast<uint32_t>(a.ib.size()));
    c.hasMeshHash = true;
    c.meshHash = m.hash;
    CHECK(Harvest(col, h, 1, 1, {c}).error == nullptr);
    // A wrong precomputed hash fails the view closed.
    c.meshHash ^= 1;
    const auto wrong = Harvest(col, h, 1, 2, {c});
    CHECK(wrong.error != nullptr);
}

TEST(VkRigid, DrawLimitFailsBeforeGrowingWithoutBound)
{
    Collector col;
    History h;
    const Mesh mesh = MakeMesh();
    CHECK(col.begin(1, 1));
    for (uint32_t i = 0; i < vk_rigid::kMaxDraws; ++i)
        col.consider(Single(mesh, "m", i, 1, 0));
    CHECK(col.failure() == nullptr);
    CHECK_EQ(col.counters().selected, vk_rigid::kMaxDraws);
    col.consider(Single(mesh, "m", 5000, 1, 0));
    CHECK(col.failure() != nullptr);
    Stream out;
    Counters c;
    CHECK(col.finish(h, false, out, c) != nullptr);
    CHECK(out.draws.empty());
}
