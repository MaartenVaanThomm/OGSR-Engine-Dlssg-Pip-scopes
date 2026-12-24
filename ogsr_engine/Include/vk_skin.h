#pragma once
// N6.2 portable dynamic skinned-draw producer core, shared by the Vulkan route
// (-vk_skin) and the R4 control (-r4_skin). Self-contained: C++ standard
// library, level_rigid.h (modelHash), level_skin.h, vk_rigid.h (FNV helpers) and
// the borrowed-pointer ABI structs of vk_game_api.h only. No D3D, Vulkan or
// engine types appear here, so the whole packing, accounting, ordering,
// history, key hashing, issue matching and ABI 9 marshalling contract is unit
// tested without an engine build (tests/test_vk_skin.cpp).
//
// Ported and adapted from the DX12 N6 M2 producer (level_skin_bridge.h and
// r4_draw_capture.cpp at 070a99a90; DeepSeek V4.1 Flash 1017 for the producer
// and packing core, Muse Spark 1.3 for the independent R4 observer, MiMo
// V2.6 Pro for level_skin.h). Differences, all deliberate (same as vk_rigid.h):
//   * no command-line parsing or logging here: the engine adapter
//     (cordon_skin.h) owns the gate, the thread and the Msg calls;
//   * the candidate set is the structural multi-bone set taken from the rigid
//     producer's Multi branch at r_dsgraph_insert_dynamic, before shader
//     selection (the CPU-only Vulkan route has no shader);
//   * the stream is sorted into the canonical (object, lifetime, model, child)
//     order BEFORE level_skin::History::resolve, so the submission order cannot
//     depend on traversal ties or on process-local addresses;
//   * the R4 issue check verifies that every really issued skin call is one
//     selected draw (a verified subset, matched by identity, geometry range,
//     world bits and current palette bits) and hashes the calls in the order R4
//     really issued them: the actual order is never sorted or renumbered.
//
// Rows (one LEVELSKIN per CORDONLIVE with play>=0, directly after LEVELRIGIDKEY):
//   LEVELSKIN <dev> main <selected> <history> <digest16> <keyDigest16>
//   LEVELSKINISSUE <dev> main <issued> <keyDigest16>        (R4 control only)
// selected is the draw count of the view and always equals the LEVELRIGID multi
// count of the same view.
//
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "level_rigid.h"
#include "level_skin.h"
#include "vk_game_api.h"
#include "vk_rigid.h"

namespace vk_skin
{

// Draws per view, frozen by level_skin::validate (an empty active view is valid).
constexpr uint32_t kMaxDraws = 4096u;
// Distinct immutable geometries kept for one level generation. Each entry owns
// the engine replica blocks it was packed from, so the bound is real memory: a
// runaway list fails closed instead of growing without limit.
constexpr size_t kMaxGeometry = 4096u;
// Paired profile limits: one palette block per draw, 1..128 bones.
constexpr uint32_t kMaxBones = 128u;
// Rows of one local vertex block.
constexpr uint32_t kMaxRows = 65536u;

// ---------------------------------------------------------------------------
// Capture selection. The N5 wall samples are the stock list of
// cordon_live::capturePlay; the copy here is pinned by tests/test_vk_skin.cpp
// and must follow it. With skin off nothing here is consulted (the stock
// switch in cordon_live.h stays untouched). With skin on:
//   * wall route (default): the N5 samples plus play 251 (the adjacent play the
//     rigid history needs);
//   * -skin_actor_route (supplemental route): exactly the actor samples below
//     and nothing else, to bound disk use on the second route.
inline bool n5Sample(int play)
{
    switch (play)
    {
    case 50: case 250: case 800: case 1600: case 1760:
    case 1768: case 1769: case 1770: case 1775: case 1900:
    case 1972: case 2050: case 2125: case 2299: case 2500: return true;
    default: return false;
    }
}

inline bool actorRouteSample(int play)
{
    switch (play)
    {
    case 80: case 250: case 251:
    case 972: case 973: case 974: case 975:
    case 1020: case 1342: case 1400: case 1500: case 1950:
    case 2142: case 2143: case 2144: case 2420: return true;
    default: return false;
    }
}

// Returns play when it is sampled, -1 otherwise (same convention as
// cordon_live::capturePlay).
inline int capturePlay(int play, bool actorRoute)
{
    if (actorRoute)
        return actorRouteSample(play) ? play : -1;
    return (n5Sample(play) || play == 251) ? play : -1;
}

// ---------------------------------------------------------------------------
// Packing core: the exact float expressions FSkinned.cpp uses when it builds
// vertHW_1W..4W, kept free of engine types so the producer and a CPU test share
// one implementation. Nothing here allocates or reads state. (DeepSeek V4.1
// Flash 1017, level_skin_bridge.h at 070a99a90; moved here unchanged.)
namespace core
{

// u8(clampr(iFloor(w * 255.f + .5f), 0, 255)) of the vertHW setters, as the
// float the shader reads. R4 clamps stored weights outside [0,1]; the clamp is
// done in float so a huge finite value never reaches the int conversion.
inline float quantizeWeight(float w)
{
    const float scaled = std::floor(w * 255.f + 0.5f);
    return static_cast<float>(static_cast<int>(scaled < 0.f ? 0.f : (scaled > 255.f ? 255.f : scaled))) / 255.f;
}

// u8(clampr(iFloor((v + 1.f) * 127.5f), 0, 255)) of q_N.
inline uint8_t quantizeNormal(float v)
{
    const int q = static_cast<int>(std::floor((v + 1.f) * 127.5f));
    return static_cast<uint8_t>(q < 0 ? 0 : (q > 255 ? 255 : q));
}

// The shader's unpack_normal: 2 * (q / 255) - 1.
inline float decodeNormal(uint8_t q)
{
    return (2.f * static_cast<float>(q)) / 255.f - 1.f;
}

// Fvector::normalize_safe: sqrt(1 / square_magnitude) scaling, leaving a
// degenerate vector untouched, exactly as the vertHW setters do before q_N.
inline void normalizeSafe(float n[3])
{
    const float magnitude = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    if (magnitude > (std::numeric_limits<float>::min)())
    {
        const float scale = std::sqrt(1.f / magnitude);
        n[0] *= scale;
        n[1] *= scale;
        n[2] *= scale;
    }
}

// Lowest residual that quantized weights in [0,1] can leave: 1 minus one, two
// or three of them. R4's shader uses a negative residual as it is.
inline float residualFloor(uint32_t influences)
{
    return (influences > 2u ? 2.f - static_cast<float>(influences) : 0.f) - 1e-5f;
}

// One portable vertex row from one source row. influences is the number of
// joint slots (1..4); explicitWeights holds the influences-1 stored source
// weights (2W: the weight of slot 1, 3W/4W: w[0..n-2]). Validates the source
// data and clamps stored weights like R4; a negative residual is kept bitwise. error names the failing rule and is
// never null on failure.
inline bool packVertex(const float position[3], const float normal[3], const uint16_t joints[4], const float explicitWeights[4],
    uint32_t influences, level_skin::Vertex& out, const char*& error)
{
    error = nullptr;
    out = level_skin::Vertex{};
    for (uint32_t i = 0; i < 3u; ++i)
    {
        if (!std::isfinite(position[i]))
        {
            error = "skin_position_not_finite";
            return false;
        }
        if (!std::isfinite(normal[i]))
        {
            error = "skin_normal_not_finite";
            return false;
        }
        out.position[i] = position[i];
    }
    if (influences < 1u || influences > 4u)
    {
        error = "skin_influences";
        return false;
    }

    float packedNormal[3] = {normal[0], normal[1], normal[2]};
    normalizeSafe(packedNormal);
    for (uint32_t i = 0; i < 3u; ++i)
    {
        out.normal[i] = decodeNormal(quantizeNormal(packedNormal[i]));
        if (!std::isfinite(out.normal[i]))
        {
            error = "skin_normal_not_finite";
            return false;
        }
    }

    if (influences == 1u)
    {
        out.joints[0] = joints[0];
        out.weights[0] = 1.f;
    }
    else
    {
        const uint32_t explicitCount = influences - 1u;
        for (uint32_t i = 0; i < explicitCount; ++i)
        {
            const float w = explicitWeights[i];
            if (!std::isfinite(w))
            {
                error = "skin_weight_not_finite";
                return false;
            }
        }

        if (influences == 2u)
        {
            // The one stored weight belongs to slot 1; slot 0 holds the
            // residual, exactly the shader's lerp(m0_0, m0_1, w).
            const float q = quantizeWeight(explicitWeights[0]);
            const float residual = 1.f - q;
            if (residual < residualFloor(influences) || residual > 1.00001f)
            {
                error = "skin_residual_range";
                return false;
            }
            out.joints[0] = joints[0];
            out.weights[0] = residual;
            out.joints[1] = joints[1];
            out.weights[1] = q;
        }
        else
        {
            // 3W/4W: explicit quantized weights first, residual last, built by
            // the shader's sequential float32 subtraction 1 - w0 - w1 (- w2).
            float residual = 1.f;
            for (uint32_t i = 0; i < explicitCount; ++i)
            {
                const float q = quantizeWeight(explicitWeights[i]);
                out.joints[i] = joints[i];
                out.weights[i] = q;
                residual -= q;
            }
            if (residual < residualFloor(influences) || residual > 1.00001f)
            {
                error = "skin_residual_range";
                return false;
            }
            out.joints[influences - 1u] = joints[influences - 1u];
            out.weights[influences - 1u] = residual;
        }
    }

    float sum = 0.f;
    for (uint32_t i = 0; i < 4u; ++i)
    {
        if (!std::isfinite(out.weights[i]))
        {
            error = "skin_weight_not_finite";
            return false;
        }
        sum += out.weights[i];
    }
    if (std::fabs(sum - 1.f) > 1e-5f)
    {
        error = "skin_weight_sum";
        return false;
    }
    return true;
}

} // namespace core

// ---------------------------------------------------------------------------
// Immutable geometry cache. The key is the real replica identity the engine
// reports: the reference-counted shared-memory block pair (so two parts that
// share one source block share one mesh), the influence count and both replica
// sizes. The adapter stores in `hold` an owning handle of exactly those blocks,
// so a freed replica's address can never be mistaken for a later unrelated
// block (ownership, never a stale pointer). Three independent protections keep
// a cached mesh honest:
//   * identity: key + sizes + influence count are re-checked on every hit;
//   * ownership: `hold` keeps the keyed blocks alive for the entry's lifetime;
//   * content: Entry::hash is level_skin::meshHash of the immutable copy, and
//     level_skin::validate recomputes the hash of every referenced mesh in each
//     view and compares it with Draw::mesh, so a mutated mesh fails the view.
// The cache lives for one level generation and is dropped on level load/unload.
struct GeometryKey
{
    const void* vertexBlock = nullptr;
    const void* indexBlock = nullptr;
    uint32_t influences = 0;
    uint32_t rows = 0;
    uint32_t indexCount = 0;

    friend bool operator==(const GeometryKey&, const GeometryKey&) = default;
};

struct GeometryKeyHash
{
    size_t operator()(const GeometryKey& key) const
    {
        uint64_t state = 14695981039346656037ull;
        auto mix = [&state](uint64_t value) {
            for (int i = 0; i < 8; ++i)
            {
                state ^= (value >> (8 * i)) & 0xFFu;
                state *= 1099511628211ull;
            }
        };
        mix(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(key.vertexBlock)));
        mix(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(key.indexBlock)));
        mix(key.influences);
        mix(key.rows);
        mix(key.indexCount);
        return static_cast<size_t>(state);
    }
};

struct Geometry
{
    std::shared_ptr<const level_skin::Mesh> mesh;
    uint64_t hash = 0;     // level_skin::meshHash(*mesh) at build time
    uint32_t maxJoint = 0; // highest referenced joint index + 1 over every row
    std::shared_ptr<const void> hold; // owns the blocks named by the key
};

class GeometryCache
{
public:
    // The entry for key, or nullptr on a miss. A hit whose stored mesh no longer
    // matches the key sizes (an internal error, never expected) is a miss that
    // the caller rebuilds through insert().
    const Geometry* find(const GeometryKey& key) const
    {
        const auto it = entries_.find(key);
        if (it == entries_.end())
            return nullptr;
        const Geometry& g = it->second;
        if (!g.mesh || g.mesh->vb.size() != key.rows || g.mesh->ib.size() != key.indexCount || g.mesh->influences != key.influences)
            return nullptr;
        return &g;
    }
    bool full() const { return entries_.size() >= kMaxGeometry; }
    // Stores a freshly built mesh. Computes the hash and the joint bound here so
    // callers cannot skip them. nullptr when the cache is full.
    const Geometry* insert(const GeometryKey& key, std::shared_ptr<const level_skin::Mesh> mesh, std::shared_ptr<const void> hold)
    {
        if (!mesh || (entries_.find(key) == entries_.end() && full()))
            return nullptr;
        Geometry g;
        g.hash = level_skin::meshHash(*mesh);
        uint32_t maxJoint = 0;
        for (const level_skin::Vertex& v : mesh->vb)
        {
            const uint32_t slots = mesh->influences > 4u ? 4u : mesh->influences;
            for (uint32_t i = 0; i < slots; ++i)
                maxJoint = (std::max)(maxJoint, static_cast<uint32_t>(v.joints[i]) + 1u);
        }
        g.maxJoint = maxJoint;
        g.mesh = std::move(mesh);
        g.hold = std::move(hold);
        return &(entries_[key] = std::move(g));
    }
    void clear() { entries_.clear(); }
    size_t size() const { return entries_.size(); }

private:
    std::unordered_map<GeometryKey, Geometry, GeometryKeyHash> entries_;
};

// ---------------------------------------------------------------------------
// One multi-bone skeleton as the traversal sees it, already resolved by the
// adapter: geometry from the cache and the real current palette from the
// kinematics. The collector re-checks every structural rule.
struct Candidate
{
    uint32_t object = 0;
    uint32_t lifetime = 0;
    const char* model = nullptr; // exact debug name bytes including the part suffix
    uint32_t child = 0;
    uint32_t first = 0;    // absolute index into the local index replica
    uint32_t count = 0;    // indices (multiple of 3)
    uint32_t vertices = 0; // selected vertex bound
    float world[16]{};
    uint32_t influences = 0;
    uint32_t parentBones = 0;
    const Geometry* geometry = nullptr;
    std::vector<level_skin::Bone> palette; // boneCount rows, boneCount = palette.size()
};

struct Counters
{
    uint32_t offered = 0;  // multi-bone candidates offered by the traversal
    uint32_t selected = 0; // draws built from them
};

// Canonical stream order: the unique per-view key of level_skin::validate.
inline bool drawKeyLess(const level_skin::Draw& a, const level_skin::Draw& b)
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
    bool begin(uint32_t generation, uint32_t dev)
    {
        if (open_)
            return false;
        open_ = true;
        failed_ = nullptr;
        generation_ = generation;
        dev_ = dev;
        counters_ = Counters{};
        stream_ = level_skin::Stream{};
        return true;
    }
    bool open() const { return open_; }
    uint32_t dev() const { return dev_; }
    const char* failure() const { return failed_; }
    const Counters& counters() const { return counters_; }

    void cancel()
    {
        open_ = false;
        failed_ = nullptr;
        counters_ = Counters{};
        stream_ = level_skin::Stream{};
    }

    // Sticks on the first failure token; later candidates are ignored.
    void fail(const char* token)
    {
        if (!failed_)
            failed_ = token ? token : "unknown";
    }

    // Counts the candidate as offered (every multi-bone skeleton of the rigid
    // selection is offered exactly once, finish() proves none was dropped) and
    // builds one draw from it.
    void consider(const Candidate& c)
    {
        if (!open_ || failed_)
            return;
        if (counters_.offered == UINT32_MAX)
            return fail("skin_offer_overflow");
        ++counters_.offered;
        if (!c.model || !*c.model) return fail("skin_model_missing");
        if (c.object >= 65535u) return fail("skin_object_id");
        if (c.lifetime == 0) return fail("skin_object_lifetime");
        if (c.child >= 65535u) return fail("skin_child_id");
        if (c.influences < 1u || c.influences > 4u) return fail("skin_influences");
        const uint32_t boneCount = static_cast<uint32_t>(c.palette.size());
        if (boneCount == 0u || boneCount > kMaxBones) return fail("skin_bone_count");
        if (boneCount > c.parentBones) return fail("skin_bone_count_exceeds_parent");
        const Geometry* geometry = c.geometry;
        if (!geometry || !geometry->mesh) return fail("skin_geometry_missing");
        const level_skin::Mesh& mesh = *geometry->mesh;
        if (mesh.influences != c.influences) return fail("skin_replica_influence_mismatch");
        if (mesh.vb.empty() || mesh.vb.size() > kMaxRows) return fail("skin_vertex_replica_missing");
        if (mesh.ib.size() < 3u) return fail("skin_index_replica_missing");
        if (c.vertices == 0u || c.vertices > mesh.vb.size()) return fail("skin_vertex_range");
        if (c.count == 0u || (c.count % 3u) != 0u) return fail("skin_index_count");
        if (static_cast<uint64_t>(c.first) + c.count > static_cast<uint64_t>(mesh.ib.size())) return fail("skin_index_range");
        if (geometry->maxJoint > boneCount) return fail("skin_joint_out_of_range");
        for (float v : c.world)
            if (!std::isfinite(v))
                return fail("skin_world_not_finite");
        for (const level_skin::Bone& b : c.palette)
            for (float v : b.rows)
                if (!std::isfinite(v))
                    return fail("skin_palette_not_finite");
        if (stream_.draws.size() >= kMaxDraws)
            return fail("skin_draw_limit");

        level_skin::Draw draw{};
        draw.object = c.object;
        draw.lifetime = c.lifetime;
        draw.model = level_rigid::modelHash(c.model);
        if (draw.model == 0)
            return fail("skin_model_hash");
        draw.child = c.child;
        draw.mesh = geometry->hash;
        draw.first = c.first;
        draw.count = c.count;
        draw.vertices = c.vertices;
        std::memcpy(draw.world, c.world, sizeof(draw.world));
        // No accepted history yet: the no-history rule needs an identical
        // previous world and previous palette until History::resolve proves
        // continuity.
        std::memcpy(draw.previous, c.world, sizeof(draw.previous));
        draw.history = false;
        draw.geometry = geometry->mesh;
        draw.palette = c.palette;
        draw.previousPalette = draw.palette;
        stream_.draws.push_back(std::move(draw));
        ++counters_.selected;
    }

    // Closes the view: canonical order, duplicate check, validation, history,
    // accounting. nullptr on success. A failure publishes no history and leaves
    // `out` empty. The collector is closed either way.
    const char* finish(level_skin::History& history, bool pip, level_skin::Stream& out, Counters& counters)
    {
        out = level_skin::Stream{};
        if (!open_)
            return "skin_view_not_open";
        open_ = false;
        if (failed_)
            return failed_;
        if (generation_ == 0)
            return "invalid_generation";

        // Canonical order first, THEN history: History keys on the draw tuple
        // and level_skin::validate treats the list as a set, but the ordinals of
        // every receipt, digest and diagnostic id follow this order.
        std::stable_sort(stream_.draws.begin(), stream_.draws.end(), drawKeyLess);
        for (size_t i = 1; i < stream_.draws.size(); ++i)
        {
            const level_skin::Draw& a = stream_.draws[i - 1];
            const level_skin::Draw& b = stream_.draws[i];
            if (a.object == b.object && a.lifetime == b.lifetime && a.model == b.model && a.child == b.child)
                return "duplicate_skin_draw";
        }
        stream_.active = true;
        stream_.generation = generation_;
        if (!level_skin::validate(stream_))
            return "skin_validate_failed";
        if (!history.resolve(stream_, pip, dev_))
            return "skin_history_rejected";
        if (!level_skin::validate(stream_))
            return "skin_history_validate_failed";
        if (static_cast<uint64_t>(counters_.selected) != static_cast<uint64_t>(stream_.draws.size()))
            return "skin_selected_count_mismatch";
        if (counters_.selected != counters_.offered)
            return "skin_offered_count_mismatch";
        out = std::move(stream_);
        counters = counters_;
        stream_ = level_skin::Stream{};
        return nullptr;
    }

private:
    bool open_ = false;
    const char* failed_ = nullptr;
    uint32_t generation_ = 0;
    uint32_t dev_ = 0;
    Counters counters_{};
    level_skin::Stream stream_{};
};

inline uint32_t historyCount(const level_skin::Stream& stream)
{
    uint32_t n = 0;
    for (const level_skin::Draw& d : stream.draws)
        if (d.history)
            ++n;
    return n;
}

// ---------------------------------------------------------------------------
// Key rows. One row per draw: the 11 frozen head words (ordinal, object,
// lifetime, model low/high, child, first, count, vertices, influences,
// boneCount), the 16 world floats as bits and the current palette
// (boneCount*12 floats as bits). hashRows over the rows of a stream, in stream
// order with ordinals 0..n-1, equals level_skin::keyDigest(stream); the
// independent R4 observer builds the same rows from the real indexed call and
// the real CPU palette it was handed.
struct IssueRow
{
    std::array<uint32_t, 11> head{};
    std::array<uint32_t, 16> world{};
    std::vector<uint32_t> palette;
};

inline uint32_t floatBits(float v)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

inline IssueRow keyRow(const level_skin::Draw& d, uint32_t ordinal)
{
    IssueRow r;
    r.head[0] = ordinal;
    r.head[1] = d.object;
    r.head[2] = d.lifetime;
    r.head[3] = static_cast<uint32_t>(d.model & 0xFFFFFFFFull);
    r.head[4] = static_cast<uint32_t>(d.model >> 32);
    r.head[5] = d.child;
    r.head[6] = d.first;
    r.head[7] = d.count;
    r.head[8] = d.vertices;
    r.head[9] = d.geometry ? d.geometry->influences : 0u;
    r.head[10] = static_cast<uint32_t>(d.palette.size());
    for (uint32_t i = 0; i < 16u; ++i)
        r.world[i] = floatBits(d.world[i]);
    r.palette.reserve(d.palette.size() * 12u);
    for (const level_skin::Bone& b : d.palette)
        for (float v : b.rows)
            r.palette.push_back(floatBits(v));
    return r;
}

inline uint64_t hashRows(const std::vector<IssueRow>& rows)
{
    uint64_t h = vk_rigid::kFnvOffset;
    for (const IssueRow& r : rows)
    {
        for (uint32_t w : r.head)
            vk_rigid::fnvWord(h, w);
        for (uint32_t w : r.world)
            vk_rigid::fnvWord(h, w);
        for (uint32_t w : r.palette)
            vk_rigid::fnvWord(h, w);
    }
    return h;
}

// Same value as level_skin::keyDigest, built from the shared row layout.
inline uint64_t keyHash(const level_skin::Stream& stream)
{
    std::vector<IssueRow> rows;
    rows.reserve(stream.draws.size());
    uint32_t ordinal = 0;
    for (const level_skin::Draw& d : stream.draws)
        rows.push_back(keyRow(d, ordinal++));
    return hashRows(rows);
}

inline std::string skinLine(uint32_t dev, uint32_t selected, uint32_t history, uint64_t digest, uint64_t keyDigest)
{
    return "LEVELSKIN " + std::to_string(dev) + " main " + std::to_string(selected) + " " + std::to_string(history) + " " +
        vk_rigid::hex16(digest) + " " + vk_rigid::hex16(keyDigest);
}

inline std::string issueLine(uint32_t dev, uint32_t issued, uint64_t hash)
{
    return "LEVELSKINISSUE " + std::to_string(dev) + " main " + std::to_string(issued) + " " + vk_rigid::hex16(hash);
}

inline std::string issueErrorLine(uint32_t dev, const char* token)
{
    return "LEVELSKINISSUE error " + std::to_string(dev) + " main " + (token ? token : "unknown");
}

// ---------------------------------------------------------------------------
// R4 issue check. `issued` are the rows the observer built from the real
// indexed calls and the real CPU palette sends, in the order R4 issued them;
// head[0] is the dense 0-based issue ordinal and must be exactly that position.
// The issue order is NOT canonical (R4 submits through maps keyed by
// process-local addresses) and R4 issues only the priority 0 pass 0 subset of
// the selection, so the check is membership, never equality: every issued row
// must name exactly one selected draw by (object, lifetime, model, child) and
// then agree with it on the geometry range (first, count, vertices), influence
// count, bone count, the exact world float bits and the exact current palette
// float bits; each selected draw at most once. The hash covers the issued rows
// as given, in issue order; the actual list is never sorted or renumbered.
// Returns nullptr on success.
inline const char* matchIssued(const level_skin::Stream& selected, const std::vector<IssueRow>& issued, uint64_t& hash)
{
    hash = vk_rigid::kFnvOffset;
    using Identity = std::array<uint32_t, 5>;
    std::map<Identity, size_t> byIdentity;
    for (size_t i = 0; i < selected.draws.size(); ++i)
    {
        const level_skin::Draw& d = selected.draws[i];
        const Identity id{d.object, d.lifetime, static_cast<uint32_t>(d.model & 0xFFFFFFFFull), static_cast<uint32_t>(d.model >> 32), d.child};
        if (!byIdentity.emplace(id, i).second)
            return "issue_selection_duplicate";
    }
    std::vector<uint8_t> used(selected.draws.size(), 0);
    uint32_t ordinal = 0;
    for (const IssueRow& row : issued)
    {
        if (row.head[0] != ordinal)
            return "issue_ordinal";
        const Identity id{row.head[1], row.head[2], row.head[3], row.head[4], row.head[5]};
        const auto it = byIdentity.find(id);
        if (it == byIdentity.end())
            return "issue_unmatched";
        const size_t index = it->second;
        if (used[index])
            return "issue_duplicate";
        used[index] = 1;
        const IssueRow expected = keyRow(selected.draws[index], ordinal);
        if (row.head[6] != expected.head[6] || row.head[7] != expected.head[7] || row.head[8] != expected.head[8])
            return "issue_range";
        if (row.head[9] != expected.head[9])
            return "issue_influences";
        if (row.head[10] != expected.head[10])
            return "issue_bone_count";
        if (row.world != expected.world)
            return "issue_world";
        if (row.palette.size() != expected.palette.size() ||
            (!row.palette.empty() && std::memcmp(row.palette.data(), expected.palette.data(), row.palette.size() * sizeof(uint32_t)) != 0))
            return "issue_palette";
        for (uint32_t w : row.head)
            vk_rigid::fnvWord(hash, w);
        for (uint32_t w : row.world)
            vk_rigid::fnvWord(hash, w);
        for (uint32_t w : row.palette)
            vk_rigid::fnvWord(hash, w);
        ++ordinal;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// ABI 9: vk_game::Api::skinFrame treats skin == nullptr as "inactive" (no
// main.skin at all), so an active view with zero draws must still pass a
// non-null pointer with count 0. std::vector::data() of an empty vector may be
// null, hence this helper. The sentinel is a valid, zeroed SkinDraw that the
// callee must never read (count is 0); it is shared and immutable.
inline const vk_game::SkinDraw kEmptySkinSentinel{};

inline const vk_game::SkinDraw* skinPointer(const std::vector<vk_game::SkinDraw>& draws)
{
    return draws.empty() ? &kEmptySkinSentinel : draws.data();
}

// ABI 9 marshalling. words are the first 47 words of the level_skin::receipt
// of the draw (ordinal .. previous matrix; word 12 is the bone count); palette
// and previousPalette point at boneCount*12 floats each; vertices is the whole
// 48-byte row VB and indices the whole IB. Every pointer borrows from `stream`,
// which must outlive the skinFrame call. False when the stream cannot be
// expressed (inactive, invalid, too large): the caller fails the frame.
inline bool marshal(const level_skin::Stream& stream, std::vector<vk_game::SkinDraw>& out)
{
    out.clear();
    if (!stream.active || !level_skin::validate(stream) || stream.draws.size() > kMaxDraws)
        return false;
    static_assert(sizeof(level_skin::Vertex) == 48, "rows must be the 48-byte skin vertex");
    static_assert(sizeof(level_skin::Bone) == 12 * sizeof(float), "bones must be 12 packed floats");
    static_assert(sizeof(vk_game::SkinDraw::words) / sizeof(uint32_t) == 47u, "skin receipt prefix is 47 words");
    const std::vector<uint32_t> receipt = level_skin::receipt(stream);
    out.reserve(stream.draws.size());
    size_t offset = 0;
    for (const level_skin::Draw& d : stream.draws)
    {
        const size_t bones = d.palette.size();
        if (bones == 0 || bones > kMaxBones || d.previousPalette.size() != bones || !d.geometry)
            return false;
        const size_t rowWords = 47u + 24u * bones;
        if (offset + rowWords > receipt.size() || receipt[offset + 12] != bones)
            return false;
        vk_game::SkinDraw draw{};
        std::memcpy(draw.words, receipt.data() + offset, sizeof(draw.words));
        draw.palette = reinterpret_cast<const float*>(d.palette.data());
        draw.previousPalette = reinterpret_cast<const float*>(d.previousPalette.data());
        draw.vertices = d.geometry->vb.data();
        draw.vertexCount = static_cast<uint32_t>(d.geometry->vb.size());
        draw.indices = d.geometry->ib.data();
        draw.indexCount = static_cast<uint32_t>(d.geometry->ib.size());
        out.push_back(draw);
        offset += rowWords;
    }
    return offset == receipt.size();
}

} // namespace vk_skin
