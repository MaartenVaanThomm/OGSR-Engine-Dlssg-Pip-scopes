#pragma once
// N6.1 portable dynamic rigid producer core, shared by the Vulkan route
// (-vk_rigid) and the R4 control (-r4_rigid). Self-contained: C++ standard
// library, level_rigid.h and the borrowed-pointer ABI structs of vk_game_api.h
// only. No D3D, Vulkan or engine types appear here, so the whole accounting,
// ordering, history and logging contract is unit tested without an engine
// build (tests/test_vk_rigid.cpp).
//
// Ported and adapted from the DX12 N6 M1 producer
// (ogsr_engine/Layers/xrRenderPC_R4/level_rigid_bridge.h at 06b78850d, authored
// by DeepSeek V4.1 Flash with the fixes of Muse Spark 1.3 and MiMo V2.6 Pro).
// Differences, all deliberate:
//   * no command-line parsing or logging here: the engine adapter
//     (cordon_rigid.h) owns the gate, the thread and the Msg calls;
//   * the candidate set is the structural dynamic set, taken before shader
//     selection (the CPU-only Vulkan route has no shader), see cordon_rigid.h;
//   * the stream is sorted into a canonical (object, lifetime, model, child)
//     order before validation, so the submission order cannot depend on
//     traversal ties or on process-local addresses;
//   * the R4 issue check matches every really issued call against the
//     selected stream instead of requiring both streams to be identical, and
//     hashes the calls in the order R4 really issued them (no reordering).
//
// Rows (formats are the DX12 ones, one LEVELRIGID per CORDONLIVE with play>=0):
//   LEVELRIGID <dev> main <total> <selected> <multi> <other> <history> <digest16>
//   LEVELRIGIDKEY <dev> main <selected> <hash16>
//   LEVELRIGIDISSUE <dev> main <issued> <hash16>        (R4 control only)
// total = selected + multi + other, always.
//
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "level_rigid.h"
#include "vk_game_api.h"

namespace vk_rigid
{

// Draws per view, frozen by level_rigid::validate (an empty active view is valid).
constexpr uint32_t kMaxDraws = 4096u;
// Mesh cache bound. Entries are only dropped between views, never while a
// candidate of the current view may still point at one.
constexpr size_t kMaxCachedMeshes = 8192u;

enum class Kind : uint8_t
{
    Other = 0,  // not a skeleton mesh (visual type other than 4/5)
    Multi = 1,  // skeleton mesh whose render mode is not RM_SINGLE
    Single = 2, // RM_SINGLE skeleton part: selected
};

// One dynamic candidate as the traversal sees it. All pointers address CPU
// replicas and stay valid for the duration of consider().
struct Candidate
{
    Kind kind = Kind::Other;
    uint32_t object = 0;
    uint32_t lifetime = 0;
    const char* model = nullptr; // exact debug name bytes including the part suffix
    uint32_t child = 0;
    uint32_t bone = 0;
    uint32_t first = 0;    // absolute index into the local index replica
    uint32_t count = 0;    // indices (multiple of 3)
    uint32_t vertices = 0; // selected vertex bound
    float world[16]{};
    const level_rigid::Vertex* vb = nullptr; // whole local-space vertex block
    uint32_t vbRows = 0;
    const uint16_t* ib = nullptr; // whole index replica
    uint32_t ibCount = 0;
    // Optional precomputed level_rigid::meshHash of exactly vb/ib. A wrong value
    // is caught by level_rigid::validate and fails the view.
    bool hasMeshHash = false;
    uint64_t meshHash = 0;
};

struct Counters
{
    uint32_t total = 0;
    uint32_t selected = 0;
    uint32_t multi = 0;
    uint32_t other = 0;
};

// Whole local meshes keyed by an opaque, process-local identity. A hit needs
// byte-identical rows and indices, so a recycled address can never alias a
// different mesh; the key never leaves this process and never reaches a log.
class MeshCache
{
public:
    struct Mesh
    {
        std::vector<level_rigid::Vertex> vb;
        std::vector<uint16_t> ib;
        uint64_t hash = 0;
    };

    // Returns the cached mesh when rows and indices are identical, otherwise
    // replaces the entry. The reference stays valid until the next trim()/clear().
    const Mesh& acquire(const void* key, std::vector<level_rigid::Vertex>&& rows, const uint16_t* indices, uint32_t indexCount)
    {
        Mesh& m = entries_[key];
        const bool same = m.vb.size() == rows.size() && m.ib.size() == indexCount &&
            (rows.empty() || std::memcmp(m.vb.data(), rows.data(), rows.size() * sizeof(level_rigid::Vertex)) == 0) &&
            (indexCount == 0 || std::memcmp(m.ib.data(), indices, static_cast<size_t>(indexCount) * sizeof(uint16_t)) == 0);
        if (!same || m.hash == 0)
        {
            m.vb = std::move(rows);
            m.ib.assign(indices, indices + indexCount);
            level_rigid::Draw probe{};
            probe.vb = m.vb;
            probe.ib = m.ib;
            m.hash = level_rigid::meshHash(probe);
        }
        return m;
    }
    void trim()
    {
        if (entries_.size() > kMaxCachedMeshes)
            entries_.clear();
    }
    void clear() { entries_.clear(); }
    size_t size() const { return entries_.size(); }

private:
    std::unordered_map<const void*, Mesh> entries_;
};

// Canonical stream order: the unique per-view key of level_rigid::validate.
inline bool drawKeyLess(const level_rigid::Draw& a, const level_rigid::Draw& b)
{
    if (a.object != b.object) return a.object < b.object;
    if (a.lifetime != b.lifetime) return a.lifetime < b.lifetime;
    if (a.model != b.model) return a.model < b.model;
    return a.child < b.child;
}

// One view's harvest. Not thread safe by itself: the engine adapter serialises
// a view (the R4 dynamic job writes it, the main thread reads after the join).
class Collector
{
public:
    // Opens one view. False when one is already open (duplicate view).
    bool begin(uint32_t generation, uint32_t dev)
    {
        if (open_)
            return false;
        open_ = true;
        failed_ = nullptr;
        generation_ = generation;
        dev_ = dev;
        counters_ = Counters{};
        stream_ = level_rigid::Stream{};
        return true;
    }
    bool open() const { return open_; }
    uint32_t dev() const { return dev_; }
    const char* failure() const { return failed_; }
    const Counters& counters() const { return counters_; }

    // Drops an open view without publishing anything.
    void cancel()
    {
        open_ = false;
        failed_ = nullptr;
        counters_ = Counters{};
        stream_ = level_rigid::Stream{};
    }

    // Sticks on the first failure token; later candidates are ignored.
    void fail(const char* token)
    {
        if (!failed_)
            failed_ = token ? token : "unknown";
    }

    void consider(const Candidate& c)
    {
        if (!open_ || failed_)
            return;
        if (counters_.total == UINT32_MAX)
            return fail("rigid_candidate_overflow");
        ++counters_.total;
        if (c.kind == Kind::Other)
        {
            ++counters_.other;
            return;
        }
        if (c.kind == Kind::Multi)
        {
            ++counters_.multi;
            return;
        }
        if (!c.model || !*c.model) return fail("rigid_model_missing");
        if (c.object >= 65535u) return fail("rigid_object_id");
        if (c.lifetime == 0) return fail("rigid_object_lifetime");
        if (c.child >= 65535u) return fail("rigid_child_id");
        if (c.bone >= 65535u) return fail("rigid_bone_id");
        if (!c.vb || c.vbRows == 0 || c.vbRows > level_rigid::detail::kMaxVertices)
            return fail("rigid_vertex_replica_missing");
        if (!c.ib || c.ibCount == 0) return fail("rigid_index_replica_missing");
        if (c.count == 0 || (c.count % 3u) != 0) return fail("rigid_index_count");
        if (static_cast<uint64_t>(c.first) + c.count > c.ibCount) return fail("rigid_index_range");
        if (c.vertices == 0 || c.vertices > c.vbRows) return fail("rigid_vertex_range");
        for (float v : c.world)
            if (!std::isfinite(v))
                return fail("rigid_world_not_finite");
        if (counters_.selected == UINT32_MAX || stream_.draws.size() >= kMaxDraws)
            return fail("rigid_draw_limit");

        level_rigid::Draw draw{};
        draw.object = c.object;
        draw.lifetime = c.lifetime;
        draw.model = level_rigid::modelHash(c.model);
        if (draw.model == 0)
            return fail("rigid_model_hash");
        draw.child = c.child;
        draw.bone = c.bone;
        draw.first = c.first;
        draw.count = c.count;
        draw.vertices = c.vertices;
        std::memcpy(draw.world, c.world, sizeof(draw.world));
        // No accepted history yet: the no-history rule needs an identical
        // previous until History::resolve proves continuity.
        std::memcpy(draw.previous, c.world, sizeof(draw.previous));
        draw.history = false;
        draw.vb.assign(c.vb, c.vb + c.vbRows);
        draw.ib.assign(c.ib, c.ib + c.ibCount);
        draw.mesh = c.hasMeshHash ? c.meshHash : level_rigid::meshHash(draw);
        stream_.draws.push_back(std::move(draw));
        ++counters_.selected;
    }

    // Closes the view: canonical order, duplicate check, validation, history,
    // accounting. nullptr on success. A failure publishes no history and leaves
    // `out` empty. The collector is closed either way.
    const char* finish(level_rigid::History& history, bool pip, level_rigid::Stream& out, Counters& counters)
    {
        out = level_rigid::Stream{};
        if (!open_)
            return "rigid_view_not_open";
        open_ = false;
        if (failed_)
            return failed_;
        if (generation_ == 0)
            return "invalid_generation";

        std::stable_sort(stream_.draws.begin(), stream_.draws.end(), drawKeyLess);
        for (size_t i = 1; i < stream_.draws.size(); ++i)
        {
            const level_rigid::Draw& a = stream_.draws[i - 1];
            const level_rigid::Draw& b = stream_.draws[i];
            if (a.object == b.object && a.lifetime == b.lifetime && a.model == b.model && a.child == b.child)
                return "duplicate_rigid_draw";
        }
        stream_.active = true;
        stream_.generation = generation_;
        if (!level_rigid::validate(stream_))
            return "rigid_validate_failed";
        if (!history.resolve(stream_, pip, dev_))
            return "rigid_history_rejected";
        if (!level_rigid::validate(stream_))
            return "rigid_history_validate_failed";
        const uint64_t classified = static_cast<uint64_t>(counters_.selected) +
            static_cast<uint64_t>(counters_.multi) + static_cast<uint64_t>(counters_.other);
        if (classified != static_cast<uint64_t>(counters_.total))
            return "rigid_count_mismatch";
        if (static_cast<uint64_t>(counters_.selected) != static_cast<uint64_t>(stream_.draws.size()))
            return "rigid_selected_count_mismatch";
        out = std::move(stream_);
        counters = counters_;
        stream_ = level_rigid::Stream{};
        return nullptr;
    }

private:
    bool open_ = false;
    const char* failed_ = nullptr;
    uint32_t generation_ = 0;
    uint32_t dev_ = 0;
    Counters counters_{};
    level_rigid::Stream stream_{};
};

// ---------------------------------------------------------------------------
// Key hash. One row of 26 little-endian uint32 words per draw: ordinal,
// object, lifetime, model low/high, child, bone, first, count, vertices and the
// 16 world floats. The independent R4 observer produces the same rows from the
// real indexed call; the layout is the DX12 one.
using KeyRow = std::array<uint32_t, 26>;
constexpr uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr uint64_t kFnvPrime = 1099511628211ULL;

inline void fnvWord(uint64_t& h, uint32_t w)
{
    for (int i = 0; i < 4; ++i)
    {
        h ^= static_cast<uint64_t>((w >> (8 * i)) & 0xFFu);
        h *= kFnvPrime;
    }
}

inline KeyRow keyRow(const level_rigid::Draw& d, uint32_t ordinal)
{
    KeyRow r{};
    r[0] = ordinal;
    r[1] = d.object;
    r[2] = d.lifetime;
    r[3] = static_cast<uint32_t>(d.model & 0xFFFFFFFFull);
    r[4] = static_cast<uint32_t>(d.model >> 32);
    r[5] = d.child;
    r[6] = d.bone;
    r[7] = d.first;
    r[8] = d.count;
    r[9] = d.vertices;
    std::memcpy(&r[10], d.world, sizeof(d.world));
    return r;
}

inline uint64_t hashRows(const std::vector<KeyRow>& rows)
{
    uint64_t h = kFnvOffset;
    for (const KeyRow& r : rows)
        for (uint32_t w : r)
            fnvWord(h, w);
    return h;
}

inline uint64_t keyHash(const level_rigid::Stream& stream)
{
    std::vector<KeyRow> rows;
    rows.reserve(stream.draws.size());
    uint32_t ordinal = 0;
    for (const level_rigid::Draw& d : stream.draws)
        rows.push_back(keyRow(d, ordinal++));
    return hashRows(rows);
}

inline uint32_t historyCount(const level_rigid::Stream& stream)
{
    uint32_t n = 0;
    for (const level_rigid::Draw& d : stream.draws)
        if (d.history)
            ++n;
    return n;
}

inline std::string hex16(uint64_t value)
{
    static const char digits[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i)
    {
        out[static_cast<size_t>(i)] = digits[value & 0xFu];
        value >>= 4;
    }
    return out;
}

inline std::string rigidLine(uint32_t dev, const Counters& c, uint32_t history, uint64_t digest)
{
    return "LEVELRIGID " + std::to_string(dev) + " main " + std::to_string(c.total) + " " + std::to_string(c.selected) +
        " " + std::to_string(c.multi) + " " + std::to_string(c.other) + " " + std::to_string(history) + " " + hex16(digest);
}

inline std::string keyLine(uint32_t dev, uint32_t selected, uint64_t hash)
{
    return "LEVELRIGIDKEY " + std::to_string(dev) + " main " + std::to_string(selected) + " " + hex16(hash);
}

inline std::string issueLine(uint32_t dev, uint32_t issued, uint64_t hash)
{
    return "LEVELRIGIDISSUE " + std::to_string(dev) + " main " + std::to_string(issued) + " " + hex16(hash);
}

inline std::string issueErrorLine(uint32_t dev, const char* token)
{
    return "LEVELRIGIDISSUE error " + std::to_string(dev) + " main " + (token ? token : "unknown");
}

// ---------------------------------------------------------------------------
// R4 issue check. `issued` are the key rows the observer built from the real
// indexed calls, in the order R4 issued them; row[0] is the dense 0-based issue
// ordinal and must be exactly that position (the observer numbers the calls as
// they happen). The issue order is NOT canonical: R4 submits through maps keyed
// by process-local addresses, so it can differ between launches and from the
// canonical diagnostic stream. Matching is therefore by membership: every
// issued row (all words but the ordinal) must equal the key row of exactly one
// selected draw (object, lifetime, model, child, bone, range, vertex bound and
// exact world float bits), each selected draw at most once. The hash covers the
// issued rows as given, in issue order, so two legitimate calls issued in the
// other order verify but hash differently. Returns nullptr on success.
inline const char* matchIssued(const level_rigid::Stream& selected, const std::vector<KeyRow>& issued, uint64_t& hash)
{
    hash = kFnvOffset;
    std::vector<uint8_t> used(selected.draws.size(), 0);
    std::vector<KeyRow> keys;
    keys.reserve(selected.draws.size());
    for (size_t i = 0; i < selected.draws.size(); ++i)
        keys.push_back(keyRow(selected.draws[i], 0));
    uint32_t ordinal = 0;
    for (const KeyRow& row : issued)
    {
        if (row[0] != ordinal)
            return "issue_ordinal";
        bool found = false;
        for (size_t i = 0; i < keys.size(); ++i)
        {
            if (std::memcmp(keys[i].data() + 1, row.data() + 1, (row.size() - 1) * sizeof(uint32_t)) != 0)
                continue;
            if (used[i])
                return "issue_duplicate";
            used[i] = 1;
            found = true;
            break;
        }
        if (!found)
            return "issue_unmatched";
        for (uint32_t w : row)
            fnvWord(hash, w);
        ++ordinal;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// ABI 8: vk_game::Api::rigidFrame treats rigid == nullptr as "inactive" (no
// main.rigid at all), so an active view with zero draws must still pass a
// non-null pointer with count 0. std::vector::data() of an empty vector may be
// null, hence this helper. The sentinel is a valid, zeroed RigidDraw that the
// callee must never read (count is 0); it is shared and immutable.
inline const vk_game::RigidDraw kEmptyRigidSentinel{};

inline const vk_game::RigidDraw* rigidPointer(const std::vector<vk_game::RigidDraw>& draws)
{
    return draws.empty() ? &kEmptyRigidSentinel : draws.data();
}

// ---------------------------------------------------------------------------
// ABI 8 marshalling. words are level_rigid::receipt() per draw; vertices is the
// whole VB tightly packed position3 normal3 float rows (count in rows); indices
// the whole IB. Every pointer borrows from `stream`, which must outlive the
// rigidFrame call. False when the stream cannot be expressed (inactive,
// invalid, too large): the caller fails the frame.
inline bool marshal(const level_rigid::Stream& stream, std::vector<vk_game::RigidDraw>& out)
{
    out.clear();
    if (!stream.active || !level_rigid::validate(stream) || stream.draws.size() > kMaxDraws)
        return false;
    static_assert(sizeof(level_rigid::Vertex) == 6 * sizeof(float), "rows must be packed pos3 normal3");
    static_assert(sizeof(vk_game::RigidDraw::words) / sizeof(uint32_t) == 46u, "receipt rows are 46 words");
    const std::vector<uint32_t> receipt = level_rigid::receipt(stream);
    if (receipt.size() != stream.draws.size() * 46u)
        return false;
    out.reserve(stream.draws.size());
    for (size_t i = 0; i < stream.draws.size(); ++i)
    {
        const level_rigid::Draw& d = stream.draws[i];
        vk_game::RigidDraw draw{};
        std::memcpy(draw.words, receipt.data() + i * 46u, sizeof(draw.words));
        draw.vertices = reinterpret_cast<const float*>(d.vb.data());
        draw.vertexCount = static_cast<uint32_t>(d.vb.size());
        draw.indices = d.ib.data();
        draw.indexCount = static_cast<uint32_t>(d.ib.size());
        out.push_back(draw);
    }
    return true;
}

} // namespace vk_rigid
