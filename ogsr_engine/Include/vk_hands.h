#pragma once
// N6.3 portable first-person hands producer core, shared by the Vulkan route
// (-vk_skin -level_hands) and the matched R4 control (-r4_skin -r4_rigid_control
// -level_hands). Self-contained: C++ standard library, level_hands.h,
// level_live.h (row formatting), level_skin.h and vk_skin.h only. No D3D, Vulkan
// or engine types appear here, so the whole hand packing contract (ordered
// stream, own history, exact issue match, exact log rows) is unit tested without
// an engine build (tests/test_vk_hands.cpp).
//
// Ported and adapted from the DX12 N6 M3 producer (level_hands_bridge.h and
// r__dsgraph_render.cpp at 87e2feb47: DeepSeek V4.1 Flash 1017 for the producer,
// Muse Spark 1.3 for the identity table and the independent R4 observer,
// MiMo-V2.6-Pro (Xiaomi, T3 Code) for level_hands.h). Differences, all deliberate:
//   * no command-line parsing or logging here: the engine adapter
//     (cordon_hands.h) owns the gate, the thread and the Msg calls, and the
//     switch itself is parsed once by vk_startup::Select;
//   * the stream is NOT sorted. The draw order is the raw HUD map traversal
//     order (xr_fixed_map traverse_left_right), so ordinals, receipts and ids
//     follow what the ordinary HUD pass would issue; only the unique key
//     (object slot, lifetime, model, child) is checked;
//   * the R4 issue check is an exact ordered equality, not a subset: the
//     really issued hand calls, in the order R4 issued them, must be exactly the
//     selected stream (same count, same rows, same order, same HUD projection).
//
// Rows (one of each per sampled main view, play >= 0, directly after that
// view's LEVELSKIN / LEVELSKINISSUE row; none before the replay starts):
//   LEVELHANDS <dev> main <selected> <history> <digest16> <keyDigest16> <16 hex8 projection words>
//   LEVELHANDSISSUE <dev> main <issued> <keyDigest16> <16 hex8 projection words>   (R4 control only)
//   LEVELHANDSISSUE error <dev> main <token>                                        (R4 control only)
// The projection words are the IEEE bit patterns of Device.mFullTransform_hud,
// lowercase hex8 in matrix order, the same grammar as LEVELSKY. selected is the
// hand draw count of the view (zero on a hidden HUD), history counts the draws
// that reused the previous world and palette.
//
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "level_hands.h"
#include "level_live.h"
#include "level_rigid.h"
#include "level_skin.h"
#include "vk_skin.h"

namespace vk_hands
{

// ---------------------------------------------------------------------------
// Capture selection. Hands mode samples exactly these plays on both backends
// (cordon_live::capturePlay asks vk_hands::capturePlay before the skin
// selection); with the switch off nothing here is consulted.
inline constexpr int kSamples[] = {80, 250, 251, 439, 440, 441, 489, 490, 710, 712, 759, 760, 800, 1769, 2125, 2500};

inline bool handsSample(int play)
{
    for (int sample : kSamples)
        if (sample == play)
            return true;
    return false;
}

// Returns play when it is sampled, -1 otherwise (same convention as
// cordon_live::capturePlay).
inline int capturePlay(int play) { return handsSample(play) ? play : -1; }

// ---------------------------------------------------------------------------
// Row formatting.
inline void appendWords(std::string& out, const uint32_t words[16])
{
    char hex[9];
    for (int i = 0; i < 16; ++i)
    {
        if (i != 0)
            out.push_back(' ');
        std::snprintf(hex, sizeof(hex), "%08x", words[i]);
        out += hex;
    }
}

inline void projectionWords(const float projection[16], uint32_t words[16])
{
    std::memcpy(words, projection, 16u * sizeof(uint32_t));
}

inline std::string handsLine(uint32_t dev, uint32_t selected, uint32_t history, uint64_t digest, uint64_t keyDigest, const float projection[16])
{
    std::string line = "LEVELHANDS ";
    level_live::appendU32(line, dev);
    line += " main ";
    level_live::appendU32(line, selected);
    line.push_back(' ');
    level_live::appendU32(line, history);
    line.push_back(' ');
    level_live::appendDigest(line, digest);
    line.push_back(' ');
    level_live::appendDigest(line, keyDigest);
    line.push_back(' ');
    level_live::appendVp(line, projection);
    return line;
}

inline std::string issueLine(uint32_t dev, uint32_t issued, uint64_t keyDigest, const uint32_t projection[16])
{
    std::string line = "LEVELHANDSISSUE ";
    level_live::appendU32(line, dev);
    line += " main ";
    level_live::appendU32(line, issued);
    line.push_back(' ');
    level_live::appendDigest(line, keyDigest);
    line.push_back(' ');
    appendWords(line, projection);
    return line;
}

inline std::string issueErrorLine(uint32_t dev, const char* token)
{
    return "LEVELHANDSISSUE error " + std::to_string(dev) + " main " + (token ? token : "unknown");
}

inline std::string errorLine(const char* token) { return std::string("LEVELHANDS error ") + (token ? token : "unknown"); }

// ---------------------------------------------------------------------------
// One view's ordered harvest. Not thread safe by itself: the engine adapter
// serialises a view (the R4 dynamic job opens it, the main thread offers the
// leaves and closes it after the join).
using Candidate = vk_skin::Candidate;
using Counters = vk_skin::Counters;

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

    // Counts the leaf as offered (every registered hand leaf of the view is
    // offered exactly once, finish() proves none was dropped) and builds one
    // draw from it in call order. The object is the hand slot 1 or 2.
    void consider(const Candidate& c)
    {
        if (!open_ || failed_)
            return;
        if (counters_.offered == UINT32_MAX)
            return fail("hands_offer_overflow");
        ++counters_.offered;
        if (!c.model || !*c.model) return fail("hands_model_missing");
        if (c.object != 1u && c.object != 2u) return fail("hands_slot_invalid");
        if (c.lifetime == 0) return fail("hands_identity_malformed");
        if (c.child >= 65535u) return fail("hands_child_id");
        if (c.influences < 1u || c.influences > 4u) return fail("hands_mode_unsupported");
        const uint32_t boneCount = static_cast<uint32_t>(c.palette.size());
        if (boneCount == 0u || boneCount > vk_skin::kMaxBones) return fail("hands_bone_count");
        if (boneCount > c.parentBones) return fail("hands_bone_count_exceeds_parent");
        const vk_skin::Geometry* geometry = c.geometry;
        if (!geometry || !geometry->mesh) return fail("hands_geometry_missing");
        const level_skin::Mesh& mesh = *geometry->mesh;
        if (mesh.influences != c.influences) return fail("hands_replica_influence_mismatch");
        if (mesh.vb.empty() || mesh.vb.size() > vk_skin::kMaxRows) return fail("hands_replica_missing");
        if (mesh.ib.size() < 3u) return fail("hands_replica_missing");
        if (c.vertices == 0u || c.vertices > mesh.vb.size()) return fail("hands_vertex_range");
        if (c.count == 0u || (c.count % 3u) != 0u) return fail("hands_index_count");
        if (static_cast<uint64_t>(c.first) + c.count > static_cast<uint64_t>(mesh.ib.size())) return fail("hands_index_range");
        if (geometry->maxJoint > boneCount) return fail("hands_joint_out_of_range");
        for (float v : c.world)
            if (!std::isfinite(v))
                return fail("hands_world_not_finite");
        for (const level_skin::Bone& b : c.palette)
            for (float v : b.rows)
                if (!std::isfinite(v))
                    return fail("hands_palette_not_finite");
        if (stream_.draws.size() >= vk_skin::kMaxDraws)
            return fail("hands_draw_limit");

        level_skin::Draw draw{};
        draw.object = c.object;
        draw.lifetime = c.lifetime;
        draw.model = level_rigid::modelHash(c.model);
        if (draw.model == 0)
            return fail("hands_model_hash");
        draw.child = c.child;
        for (const level_skin::Draw& other : stream_.draws)
            if (other.object == draw.object && other.lifetime == draw.lifetime && other.model == draw.model && other.child == draw.child)
                return fail("duplicate_hands_draw");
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

    // Closes the view: validation, own history, accounting. The draws keep the
    // order they were offered in. nullptr on success. A failure publishes no
    // history and leaves `out` empty. The collector is closed either way.
    const char* finish(level_skin::History& history, level_skin::Stream& out, Counters& counters)
    {
        out = level_skin::Stream{};
        if (!open_)
            return "hands_view_not_open";
        open_ = false;
        if (failed_)
            return failed_;
        if (generation_ == 0)
            return "hands_requires_skin";
        stream_.active = true;
        stream_.generation = generation_;
        if (!level_skin::validate(stream_))
            return "hands_validate_failed";
        if (!history.resolve(stream_, false, dev_))
            return "hands_history_rejected";
        if (!level_skin::validate(stream_))
            return "hands_history_validate_failed";
        if (static_cast<uint64_t>(counters_.selected) != static_cast<uint64_t>(stream_.draws.size()))
            return "hands_selected_count_mismatch";
        if (counters_.selected != counters_.offered)
            return "hands_offered_count_mismatch";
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

// ---------------------------------------------------------------------------
// The frozen view validation (level_hands::validate) for a stream that is not
// yet inside a view: the view only needs the active skin generation, the world
// view-projection (a hands projection equal to it is rejected), the main flag
// and the hands stream itself. `hands` is copied (a handful of draws, shared
// geometry). False with the validator's error token in `error`.
inline bool validate(uint32_t skinGeneration, const level_skin::Stream& hands, const float projection[16],
    const float worldViewProjection[16], std::string& error)
{
    level_view::View view{};
    view.pip = false;
    view.skin.active = true;
    view.skin.generation = skinGeneration;
    view.hands = hands;
    std::memcpy(view.handsProjection, projection, sizeof(view.handsProjection));
    std::memcpy(view.viewProjection, worldViewProjection, sizeof(view.viewProjection));
    error.clear();
    if (level_hands::validate(view, error))
        return true;
    if (error.empty())
        error = "hands_validate_failed";
    return false;
}

// ---------------------------------------------------------------------------
// R4 issue check. `issued` are the rows the observer built from the real
// indexed calls and the real CPU palette sends of the actual hand draws, in the
// order R4 issued them; head[0] is the dense 0-based issue ordinal and must be
// exactly that position. The hand pass issues every selected leaf once, in the
// raw HUD map order, so this is exact ordered equality, not membership: same
// count, row i is selected draw i (identity, geometry range, influence and bone
// counts, world float bits, current palette float bits) and the observed HUD
// projection bits equal the stream's. The hash covers the issued rows as given
// and therefore equals vk_skin::keyHash(selected) on success. Returns nullptr on
// success.
inline const char* matchIssued(const level_skin::Stream& selected, const std::vector<vk_skin::IssueRow>& issued,
    const uint32_t observedProjection[16], const float expectedProjection[16], uint64_t& hash)
{
    hash = vk_rigid::kFnvOffset;
    if (issued.size() != selected.draws.size())
        return "issue_count";
    for (size_t i = 0; i < issued.size(); ++i)
    {
        const vk_skin::IssueRow& row = issued[i];
        if (row.head[0] != static_cast<uint32_t>(i))
            return "issue_ordinal";
        const vk_skin::IssueRow expected = vk_skin::keyRow(selected.draws[i], static_cast<uint32_t>(i));
        for (size_t w = 1; w <= 5; ++w)
            if (row.head[w] != expected.head[w])
                return "issue_identity";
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
    }
    uint32_t expectedWords[16];
    projectionWords(expectedProjection, expectedWords);
    if (std::memcmp(observedProjection, expectedWords, sizeof(expectedWords)) != 0)
        return "issue_projection";
    hash = vk_skin::hashRows(issued);
    return nullptr;
}

} // namespace vk_hands
