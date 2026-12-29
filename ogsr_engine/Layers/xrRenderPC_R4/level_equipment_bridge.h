#pragma once

#include "../../Include/level_recover.h"
#include "../../Include/level_peaks.h"
// N7 M4 primary first-person equipment producer (-level_fx, exact argv
// switch owned by level_lighting_bridge). Included from the engine PCH
// context (r__dsgraph_render.cpp directly, level_live_bridge.h for the R4
// translation units); never from a backend header.
//
// Scope: the real main HUD map of the same view, i.e. exactly the visual set
// the ordinary HUD pass renders, visited at the same per-item boundary as the
// hands producer: every mapHUD item the hands accept declined is offered to
// this stream. One item belongs to the equipment stream only when its visual
// is a skeleton child whose IKinematics parent is the registered primary
// attachment (levelEquipmentSlot slot 1 with a nonzero pair lifetime);
// nothing is ever guessed from names, ids, ordinals or draw positions. Every
// registered leaf uses a full-range MT_SKELETON_GEOMDEF_ST window at iBase 0
// and one pass without hull/domain stages. In addition to 1W Hud, ordinary
// OGSR models use Flat and Classic with a verified skin suffix (GPT-6.3 Astra).
// The lens surface (PS 3dss_lplanes or 3dss_base, N8) is the
// only ignored leaf in replay. In interactive mode the producer may omit
// unsupported passes before offering them here (GPT-6.3 Astra, Codex).
//
// Rigid single leaves keep their real render mode: the immutable mesh is the
// retained vertBoned1W block converted to a one-weight palette mesh (actual
// position/normal, joint 0, weight 1, the whole retained index replica
// unchanged), keyed and cached by the retained replica identity with its
// handles, bounded, and dropped on fail, level load and unload. Skinned
// leaves mirror the hands producer: the shared immutable geometry cache
// (level_skin_bridge::geometryForHands) and the real current palette
// (level_skin_bridge::fillPalette). Both kinds use the item world matrix
// unchanged, object 1, the attachment lifetime and the real model hash and
// child id. In N8 native mode, a separate level_skin::History resolves the
// previous world and palette of matching draws from consecutive valid main
// views. This changes the history and previous-pose words in .equipment
// receipts and their LEVELEQUIP digest by design. Legacy N7 and non-native
// modes use the current pose as previous with history false every frame.
// The paired HUD view-projections are shared with hands, whose producer
// samples the same main views even when the hands stream is empty. Hands
// draws with history false now emit zero velocity instead of a camera-
// rotation term.
//
// Continuity, generation and validation are not owned here: the stream is a
// level_skin::Stream whose generation is the same view's hands generation,
// activity is decided by level_equipment::validate against the wallmark
// stream (active exactly on an armed non-PiP view with active wallmarks), and
// preplay/boot frames close the view without publishing anything. One
// sampled-only LEVELEQUIP row per accepted main view, logged by
// level_live_bridge after that view's LEVELWMARK rows, carries the existing
// level_skin digest/keyDigest pair. Pip views, unarmed runs and failures
// never log a row; a failure is loud (LEVELEQUIP error) and fails the commit
// instead of publishing a view without its equipment.
//
// Author: GLM 5.3 Flash (Z.ai, T3 Code)

#include "../../Include/level_equipment.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../Include/level_model_surface.h"
#include "../../Include/level_skin.h"
#include "../../Include/level_view.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "level_skin_bridge.h"
#include "level_lighting_bridge.h"

class R_dsgraph_structure;

namespace level_equipment_bridge
{
// While 3DSS is zoomed the engine files strict back-to-front HUD surfaces in
// mapHUD instead of mapHUDSorted. The equipment walk hands them to the native
// HUD sorted harvest of the same frame (main view).
// What the accepted equipment draws of one view actually were, for the
// -level_equip_names row (tour coverage provable from the log).
struct DrawnItem
{
    std::uint32_t frame = 0;
    std::uint32_t parts = 0;
    std::uint64_t partSet = 0; // order independent hash of the drawn child ids
    std::uint64_t bones[2]{};  // visible-bone mask of the drawn model
    std::string model, section, addons;
};
inline DrawnItem& drawnItem()
{
    static DrawnItem item;
    return item;
}

struct ZoomedSorted
{
    u32 frame = 0;
    std::vector<std::pair<float, R_dsgraph::_MatrixItemS>> items;
};
inline ZoomedSorted& zoomedSorted()
{
    static ZoomedSorted value;
    return value;
}


// Frozen draw-list limit of level_skin::validate (draws per view, empty
// included). Checked before any allocation so a runaway list fails, not grows.
constexpr uint32_t kMaxDraws = 4096u;
// Distinct immutable meshes kept per level generation, each entry owning the
// retained replica blocks it was built from, so the bound is real memory. The
// cap matches the frozen per-view draw limit of level_skin::validate.
constexpr uint32_t kMaxGeometry = 4096u;
// Replica bounds mirrored from the level_skin and shadow mesh producers.
constexpr uint32_t kMaxRows = 65536u;
constexpr uint32_t kMaxIndices = 3145728u;

// Real replica identity of one rigid single part: the reference-counted
// vertex and index block pair plus both replica sizes. The naked addresses
// are never used without the entry's retained handles.
struct RigidMeshKey
{
    const void* vertexBlock = nullptr;
    const void* indexBlock = nullptr;
    uint32_t rows = 0;
    uint32_t indexCount = 0;

    friend bool operator==(const RigidMeshKey&, const RigidMeshKey&) = default;
};

struct RigidMeshKeyHash
{
    size_t operator()(const RigidMeshKey& key) const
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
        mix(key.rows);
        mix(key.indexCount);
        return static_cast<size_t>(state);
    }
};

struct RigidMeshEntry
{
    std::shared_ptr<const level_skin::Mesh> mesh;
    uint64_t hash = 0;
    // Opaque replica pins: the entry keeps the retained handles alive, so a
    // freed replica can never alias a later unrelated block.
    ref_smem<vertBoned1W> holdVertices;
    ref_smem<u16> holdIndices;
};

struct State
{
    bool parsed = false;        // the exact -level_fx pairing was judged once
    bool failed = false;
    bool open = false;          // a main view is being harvested
    bool viewRequested = false; // that view must be prepared or its commit fails
    uint32_t viewDev = 0;
    uint32_t offered = 0;  // eligible non-lens leaves offered in this view
    uint32_t selected = 0; // draws built from them
    uint32_t lifetime = 0; // the one common attachment lifetime of this view
    level_skin::Stream stream;
    level_skin::History history;
    std::vector<level_model_surface::Binding> bindings;
    std::unordered_map<RigidMeshKey, RigidMeshEntry, RigidMeshKeyHash> meshes;
};

inline State& state()
{
    static State s;
    return s;
}

inline void clearView(State& s)
{
    s.stream = level_skin::Stream{};
    s.bindings.clear();
    s.offered = 0;
    s.selected = 0;
    s.lifetime = 0;
    s.viewDev = 0;
    s.open = false;
    s.viewRequested = false;
}

inline void fail(const char* token)
{
    State& s = state();
    if (s.failed)
        return;
    s.failed = true;
    s.open = false;
    // A view that already began a harvest stays requested: its commit must
    // fail before dispatch instead of publishing an equipment-free view.
    s.stream = level_skin::Stream{};
    s.bindings.clear();
    s.offered = 0;
    s.selected = 0;
    s.lifetime = 0;
    // A poisoned producer never keeps a cached mesh with its retained
    // replica pins: stale identity blocks are never silently recovered.
    s.history.clear();
    s.meshes.clear();
    Msg("LEVELEQUIP error %s", token ? token : "unknown");
}

// Armed for the whole run only when the exact -level_fx switch is accepted
// and the equipment producer's own traversal exists: the harvest rides the
// -level_hands native HUD traversal, so an fx request without it is a
// mispaired command line that fails loudly instead of failing later at the
// frozen activity rule. Silent when -level_fx is absent.
inline bool enabled()
{
    if (!level_lighting_bridge::fx())
        return false;
    if (!state().parsed)
    {
        state().parsed = true;
        if (!level_hands_bridge::enabled())
        {
            fail("level_fx_requires_level_hands");
            return false;
        }
    }
    return !state().failed;
}

inline bool failed()
{
    return state().failed;
}

// True from beginMain until prepare, cancel, failure or unload: this view
// must be prepared or its commit fails.
inline bool requested()
{
    return state().viewRequested;
}

// Called per mapHUD item of the armed view only; never parses the command
// line and never runs on a deferred worker.
inline bool collecting()
{
    const State& s = state();
    return s.open && !s.failed;
}

// Level replacement: the stream shares the hands/skin generation and this
// producer owns no generation of its own. Drop the open view, history and
// rigid mesh cache at the boundary. No visual pointer is ever
// retained past a cache entry's retained handles.
// M4 1c: forget a recoverable failure (the live bridge decides when).
inline void recover()
{
    State& s = state();
    s.failed = false;
    clearView(s);
    s.history.clear();
}

inline void onLevelLoad()
{
    if (!enabled())
        return;
    State& s = state();
    if (s.open || s.viewRequested)
    {
        fail("equipment_view_not_closed");
        return;
    }
    clearView(s);
    s.history.clear();
    s.meshes.clear();
}

inline void onLevelUnload()
{
    State& s = state();
    clearView(s);
    s.history.clear();
    s.meshes.clear();
}

// View-boundary scratch reset: drops the scratch, keeps the open/request
// flags, the counters and the resident mesh cache, exactly like the model
// scratch reset next to which it is called.
inline void resetView()
{
    State& s = state();
    s.stream = level_skin::Stream{};
    s.bindings.clear();
}

// Fail/unload/poison reset: drop scratch, history and the rigid mesh cache.
inline void clearCaches()
{
    State& s = state();
    resetView();
    s.history.clear();
    s.meshes.clear();
}

// Opens one main view. Called from the producer entry at the end of the
// immediate priority-0 normal dynamic traversal, main view only, right after
// the hands view opened and before the view commit.
inline bool beginMain(uint32_t dev)
{
    if (!enabled())
        return false;
    State& s = state();
    if (s.open || s.viewRequested)
    {
        fail("duplicate_equipment_view");
        return false;
    }
    s.stream = level_skin::Stream{};
    s.bindings.clear();
    s.offered = 0;
    s.selected = 0;
    s.lifetime = 0;
    s.viewDev = dev;
    s.open = true;
    s.viewRequested = true;
    return true;
}

// Close the current view without publishing anything: drops the request too,
// so the next view starts clean. A producer failure keeps the request
// instead, see fail().
inline void cancel(bool pip = false)
{
    if (level_equipment::historyAction(pip, true) != level_equipment::HistoryAction::Cancel)
        return;
    State& s = state();
    clearView(s);
    s.history.clear();
}

// Close the current view and install its stream and bindings in the view
// that is about to be dispatched. Resolve continuity before publishing.
inline bool prepare(level_view::View& view, uint32_t dev, bool pip, bool cut)
{
    State& s = state();
    s.open = false;
    if (!s.viewRequested)
        return false;
    if (s.failed)
        return false;
    if (pip)
    {
        fail("equipment_pip_view");
        return false;
    }
    if (dev != s.viewDev)
    {
        fail("equipment_view_mismatch");
        return false;
    }
    // The active equipment stream is defined on top of the same view's active
    // hands stream and shares its nonzero generation.
    if (!view.hands.active || view.hands.generation == 0)
    {
        fail("equipment_requires_hands");
        return false;
    }
    if (s.bindings.size() != s.stream.draws.size())
    {
        fail("equipment_bindings_size_mismatch");
        return false;
    }
    if (static_cast<uint64_t>(s.selected) != static_cast<uint64_t>(s.stream.draws.size()))
    {
        fail("equipment_selected_count_mismatch");
        return false;
    }
    if (s.selected != s.offered)
    {
        fail("equipment_offered_count_mismatch");
        return false;
    }
    // A view without active wallmarks (preplay/boot, sunArmed false) cannot
    // carry an active equipment stream: the frozen activity rule equates the
    // two, so this view closes without publishing anything and the next view
    // starts clean.
    if (!view.wallmarks.active)
    {
        cancel();
        return true;
    }

    level_skin::Stream& stream = s.stream;
    stream.active = true;
    stream.generation = view.hands.generation;
    if (!level_skin::validate(stream))
    {
        fail("equipment_validate_failed");
        return false;
    }
    if (cut)
        s.history.clear();
    if (!s.history.resolve(stream, false, dev))
    {
        fail("equipment_history_rejected");
        return false;
    }
    if (!level_skin::validate(stream))
    {
        fail("equipment_history_validate_failed");
        return false;
    }

    view.equipment = std::move(stream);
    view.equipmentBindings = std::move(s.bindings);
    s.bindings.clear();
    s.viewRequested = false;
    s.offered = 0;
    s.selected = 0;
    return true;
}

// One immutable surface binding per accepted draw, in encounter order.
inline bool considerBinding(level_model_surface::Binding&& binding)
{
    State& s = state();
    level_peaks::note(level_peaks::List::equipment, s.bindings.size() + 1, kMaxDraws);
    if (s.bindings.size() >= kMaxDraws)
        return false;
    s.bindings.push_back(std::move(binding));
    return true;
}

// Resolves (or builds once) the immutable one-weight palette mesh of one
// rigid single part: every retained vertex row keeps its actual position and
// normal with joint 0 and weight 1, and the whole retained index replica is
// copied unchanged. On a hit nothing is re-read; on a miss every source row
// is checked and the entry keeps both retained handles, so the key can never
// alias a freed replica. expectedRows/expectedIndexCount are the part's own
// Fvisual sizes the replica must match before any row is read. Null return
// carries an equipment_* token in error; the caller owns the failure path.
inline const RigidMeshEntry* rigidMesh(ref_smem<vertBoned1W> vertices, ref_smem<u16> indices,
    uint32_t expectedRows, uint32_t expectedIndexCount, const char*& error)
{
    error = nullptr;
    const uint32_t rows = vertices.size();
    const uint32_t indexCount = indices.size();
    if (*vertices == nullptr || rows == 0u || rows != expectedRows || rows > kMaxRows)
    {
        error = "equipment_vertex_replica_mismatch";
        return nullptr;
    }
    if (*indices == nullptr || indexCount < 3u || indexCount != expectedIndexCount ||
        indexCount > kMaxIndices)
    {
        error = "equipment_index_replica_mismatch";
        return nullptr;
    }
    const RigidMeshKey key{vertices._get(), indices._get(), rows, indexCount};
    State& s = state();
    const auto found = s.meshes.find(key);
    if (found != s.meshes.end())
        return &found->second;
    if (s.meshes.size() >= kMaxGeometry)
    {
        error = "equipment_geometry_limit";
        return nullptr;
    }

    auto mesh = std::make_shared<level_skin::Mesh>();
    mesh->influences = 1u;
    mesh->vb.resize(rows);
    const vertBoned1W* src = *vertices;
    for (uint32_t r = 0; r < rows; ++r)
    {
        if (!std::isfinite(src[r].P.x) || !std::isfinite(src[r].P.y) || !std::isfinite(src[r].P.z) ||
            !std::isfinite(src[r].N.x) || !std::isfinite(src[r].N.y) || !std::isfinite(src[r].N.z))
        {
            error = "equipment_vertex_not_finite";
            return nullptr;
        }
        level_skin::Vertex& dst = mesh->vb[r];
        dst.position[0] = src[r].P.x;
        dst.position[1] = src[r].P.y;
        dst.position[2] = src[r].P.z;
        dst.normal[0] = src[r].N.x;
        dst.normal[1] = src[r].N.y;
        dst.normal[2] = src[r].N.z;
        dst.joints[0] = 0u;
        dst.weights[0] = 1.f;
    }
    mesh->ib.assign(*indices, *indices + indexCount);

    RigidMeshEntry entry;
    entry.mesh = std::move(mesh);
    entry.hash = level_skin::meshHash(*entry.mesh);
    entry.holdVertices = vertices;
    entry.holdIndices = indices;
    const auto inserted = s.meshes.emplace(key, std::move(entry));
    return &inserted.first->second;
}

} // namespace level_equipment_bridge
