#pragma once
// N6.3 first-person hands producer adapter for -vk_skin -level_hands (CPU-only
// Vulkan route) and -r4_skin -r4_rigid_control -level_hands (matched R4 control).
// Engine-bound half of vk_hands.h and the sibling of cordon_skin.h: owns the
// per-run state, the hand-only HUD list of the Vulkan route, the per-leaf
// packing, the view commit with the LEVELHANDS row and the R4 issue comparison.
// Like skin it never opens its own traversal: cordon_rigid::beginFrame opens the
// hand half of the view together with the rigid and skin halves, and
// cordon_rigid::commit closes it directly after the skin half, so the three
// streams of a view carry the same generation and device frame.
//
// What is a hand draw. Exactly the real HUD map of the view: every item of the
// immediate main mapHUD in its raw traverse_left_right order, with the original
// calcLOD(item.first) (the HUD key is the squared distance, not an SSA) and the
// original mesh window. One item belongs to the hands stream only when its visual
// is a hardware skinned CSkeletonX part whose CKinematics parent is a live
// player_hud arm: levelHandSlot (slot 1 = m_model, slot 2 = m_model_2) with a
// nonzero pair lifetime assigned at the last player_hud::load. Everything else in
// the HUD (attached weapons, scope lenses, UI) is excluded from this pass and is
// never packed and never drawn. A registered arm leaf the paired profile cannot
// express (single-bone part, soft skinning, more than 128 bones, any replica
// mismatch) fails the view closed with one LEVELHANDS error line instead of being
// skipped or approximated.
//
// What a draw carries. The same CPU replicas as a world skin draw (shared
// immutable geometry through cordon_skin::geometryFor, the real current palette
// read from LL_GetTransform_R through cordon_skin::fillPalette), the HUD item
// matrix, the mesh window of the original traversal, and as identity: the arm
// slot (the object of a hand draw lives in a namespace scoped to hands), the
// pair lifetime, the model hash and the child. History is a separate
// level_skin::History resolved on main only, so hands never share the world skin
// counters, history or observer session; a new pair lifetime resets continuity.
//
// Two routes, one rule.
//  * R4 matched control: the dynamic harvest of main_pass_dynamic also walks
//    g_hud->Render_MAIN (the matched control otherwise skips the HUD), the real
//    mapHUD is filled by the unchanged r_dsgraph_insert_dynamic, and
//    onMainDynamicEnd (r__dsgraph_render.cpp) traverses it under
//    CHUDTransformHelper(true, true) + rmNear, packs every arm leaf and issues the
//    real draws so the independent r4hands observer sees the actual calls.
//  * Vulkan: r_dsgraph_insert_dynamic stops at the rigid harvest before any shader
//    selection, so a HUD root cannot reach mapHUD. insertHud records each arm leaf
//    into a hand-only list of the same container type and key (xr_fixed_map keyed
//    by dist_sqr, insert_anyway), harvestList traverses it in the same order.
//    No D3D renderer, shader or RCache is touched.
//
// Threads. As in cordon_skin.h: in R4 the view is opened on the pool thread that
// runs main_pass_dynamic and every leaf is offered and the view closed on the main
// thread after r_main.wait_dynamic; the join is the ordering. In the Vulkan route
// everything runs on the render thread.
//
// Ported and adapted from the DX12 N6 M3 producer (level_hands_bridge.h and
// r__dsgraph_render.cpp at 87e2feb47; DeepSeek V4.1 Flash 1017, Muse Spark 1.3,
// MiMo-V2.6-Pro). Author of this adaptation: Claude Sonnet 5.5 (Anthropic,
// claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).
// N71Armed (Mistral Vibe, mistral-large-4-0, 15 December 2026): listItem passes
// the real item.second.pObject root and the original item.first key into
// acceptItem; HUD quality is chosen by root->renderable_HUD(), and
// calcLOD(item.first) stays the hands LOD while world draws use calcLOD(ssa).
// N71Armed2 (Gemini 4 Hydrogen (Medium), 15 December 2026): forward accepted
// hand leaves with root, item.first, replicaRows and optional R4 SPass* to
// cordon_model::observeHands.
// N71Armed3 (Claude Sonnet 5.5, claude-sonnet-5-5, 15 December 2026): acceptItem
// is the N6 acceptor again, unchanged in logic when -level_model_inputs is off:
// the registered-hand filter (handSlot) runs first and nothing is admitted or
// rejected by renderable_HUD() (that flag is already cleared when the hand list
// is traversed). root and the R4 pass are only read for an accepted leaf of an
// armed model view; the HUD quality flag comes from the insertion record
// (cordon_model::noteHudInsert), not from the root at this point.
// N71Armed6 (Gemini 4 Hydrogen (Medium), 15 December 2026): avoid cascading
// LEVELHANDS error hands_view_not_open in prepare()/harvestList() when
// cordon_model is armed and already unhealthy.

#include "../../Include/level_hand_identity.h"
#include "../../Include/vk_hands.h"
#include "../../xr_3da/vk_startup.h"
#include "cordon_skin.h"
#include "r4_rigid_issue.h"

#include <cstring>
#include <string>
#include <utility>
#include <vector>

class R_dsgraph_structure;

namespace cordon_hands
{
struct Committed
{
    bool valid = false;
    uint32_t dev = 0;
    level_skin::Stream stream;
    float projection[16]{};
    uint32_t selected = 0;
    uint32_t history = 0;
    uint64_t digest = 0;
    uint64_t keyDigest = 0;
};

struct State
{
    bool failed = false;
    vk_hands::Collector collector;
    level_skin::History history; // separate from the world skin history
    bool frameOpen = false;
    bool prepared = false; // the HUD projection of this view is snapshotted
    int framePlay = -1;
    float projection[16]{}; // Device.mFullTransform_hud of this view, bit for bit
    float world[16]{};      // Device.mFullTransform of this view (rejects projection == world VP)
    Committed committed;
};

inline State g;

// Exact -level_hands on a valid skin pairing. Select() guarantees the pairing,
// the backend rules and the R4 matched control; nothing here parses the command line.
inline bool armed() { return vk_startup::options.hands && cordon_skin::armed(); }
inline bool healthy() { return armed() && !g.failed; }

// Sticks on the first failure. Fail closed: the Vulkan frame returns false (the
// engine then stops the run), the R4 reference frame is refused. The view that
// was open stays unpublished: its commit fails before dispatch.
inline void fail(const char* token)
{
    if (g.failed)
        return;
    g.failed = true;
    g.collector.cancel();
    g.frameOpen = false;
    g.prepared = false;
    g.committed = Committed{};
    Msg("%s", vk_hands::errorLine(token).c_str());
}

// ---------------------------------------------------------------------------
// The hand-only HUD list of the Vulkan route. Same container, key and insertion
// call as R_dsgraph_structure::mapHUD, so the traversal order is the real one.
// Allocated on first use and deliberately never freed (a static destructor could
// run after the engine memory manager is gone); clear() keeps its capacity.
inline R_dsgraph::mapSorted_T& hudList()
{
    static R_dsgraph::mapSorted_T* list = new R_dsgraph::mapSorted_T();
    return *list;
}

// Level replacement: no continuity across it. The generation is the rigid
// producer's (passed to beginFrame), so all three streams of a view carry it.
inline void onLevelLoad()
{
    if (!armed())
        return;
    if (g.frameOpen)
    {
        fail("hands_view_not_closed");
        return;
    }
    g.history.clear();
    g.committed = Committed{};
    g.prepared = false;
    hudList().clear();
}

inline void onLevelUnload()
{
    if (!armed())
        return;
    g.collector.cancel();
    g.frameOpen = false;
    g.prepared = false;
    g.history.clear();
    g.committed = Committed{};
    hudList().clear();
}

// Opened by cordon_rigid::beginFrame with the rigid generation.
inline bool beginFrame(uint32_t generation, uint32_t dev, int play)
{
    if (!healthy())
        return false;
    if (g.frameOpen)
    {
        fail("duplicate_hands_view");
        return false;
    }
    if (generation == 0)
    {
        fail("hands_requires_skin");
        return false;
    }
    if (!g.collector.begin(generation, dev))
    {
        fail("duplicate_hands_view");
        return false;
    }
    g.frameOpen = true;
    g.prepared = false;
    g.framePlay = play;
    g.committed.valid = false;
    hudList().clear();
    return true;
}

// True while this view's leaves may be offered.
inline bool collecting() { return healthy() && g.frameOpen && g.prepared && g.collector.open(); }

// Snapshot of the frame's real HUD transform, bit for bit, taken before any hand
// draw (outside any CHUDTransformHelper scope, so mFullTransform is the world
// transform here). Once per view.
inline bool prepare()
{
    if (!healthy())
        return false;
    if (!g.frameOpen)
    {
        if (cordon_model::armed() && !cordon_model::healthy())
            return false;
        fail("hands_view_not_open");
        return false;
    }
    if (g.prepared)
    {
        fail("duplicate_hands_view");
        return false;
    }
    std::memcpy(g.projection, &Device.mFullTransform_hud, sizeof(g.projection));
    std::memcpy(g.world, &Device.mFullTransform, sizeof(g.world));
    g.prepared = true;
    return true;
}

// Resolves a visual to its arm slot (1 or 2) and pair lifetime through the
// frozen identity API, never by name or address. 0 when the visual is not a
// registered hand leaf. `skeleton`/`parent` are set when it is a skeleton part.
inline unsigned handSlot(dxRender_Visual* visual, unsigned& lifetime, CSkeletonX*& skeleton, CKinematics*& parent)
{
    lifetime = 0;
    skeleton = nullptr;
    parent = nullptr;
    if (!visual)
        return 0;
    const u32 type = visual->Type;
    if (type != MT_SKELETON_GEOMDEF_PM && type != MT_SKELETON_GEOMDEF_ST)
        return 0; // no animated arm leaf
    skeleton = dynamic_cast<CSkeletonX*>(visual);
    if (!skeleton)
        return 0;
    parent = skeleton->rigidParent();
    if (!parent)
        return 0; // not a child of a skeleton model: never a hand
    return levelHandSlot(parent->dcast_RenderVisual(), lifetime);
}

// One item of the real HUD traversal: `key` is the map key (the original
// calcLOD(item.first) argument), `xform` the HUD item matrix. Returns true when
// the item is a registered arm leaf that became one draw of the view, false for
// every other HUD item (silently excluded) and after a failure. `root`
// (item.second.pObject) and `r4Pass` (pass 0 of item.second.se on the matched R4
// control) are read only for an accepted leaf while -level_model_inputs is armed.
inline bool acceptItem(float key, dxRender_Visual* visual, const Fmatrix& xform, IRenderable* root = nullptr,
                       SPass* r4Pass = nullptr)
{
    if (!collecting())
        return false;
    if (!visual)
    {
        fail("null_visual");
        return false;
    }

    unsigned lifetime = 0;
    CSkeletonX* skeleton = nullptr;
    CKinematics* parent = nullptr;
    const unsigned slot = handSlot(visual, lifetime, skeleton, parent);
    const u32 type = visual->Type;
    if ((type == MT_SKELETON_GEOMDEF_PM || type == MT_SKELETON_GEOMDEF_ST) && !skeleton)
    {
        fail("hands_skeleton_cast_failed");
        return false;
    }
    if (slot == 0 && lifetime == 0)
        return false; // not a registered player hand
    if (slot < 1u || slot > 2u || lifetime == 0)
    {
        fail("hands_identity_malformed");
        return false;
    }

    // Paired 1B..4B profile only: a registered hand leaf that this profile cannot
    // express fails the view instead of being dropped or approximated.
    if (skeleton->rigidSingle())
    {
        fail("hands_single_bone_part");
        return false;
    }
    Fvisual* mesh = smart_cast<Fvisual*>(visual);
    if (!mesh)
    {
        fail("hands_mesh_missing");
        return false;
    }
    // The actual call starts at index 0 (ST) or at the PM window offset; a
    // skeleton part is never placed in a shared index buffer.
    if (mesh->iBase != 0)
    {
        fail("hands_index_base");
        return false;
    }
    const u32 influences = skeleton->skinInfluences();
    const u32 boneCount = skeleton->skinBones();
    if (influences == 0u || boneCount == 0u)
    {
        fail("hands_mode_unsupported");
        return false;
    }
    if (boneCount > vk_skin::kMaxBones)
    {
        fail("hands_bone_count");
        return false;
    }
    CSkeletonX::SSkinReplica replica;
    if (!skeleton->skinReplica(replica))
    {
        fail("hands_replica_missing");
        return false;
    }
    if (replica.rows != mesh->vCount)
    {
        fail("hands_vertex_replica_mismatch");
        return false;
    }
    if (replica.indexCount != mesh->iCount)
    {
        fail("hands_index_replica_mismatch");
        return false;
    }

    vk_hands::Candidate candidate;
    if (type == MT_SKELETON_GEOMDEF_PM)
    {
        CSkeletonX_PM* pm = dynamic_cast<CSkeletonX_PM*>(visual);
        if (!pm)
        {
            fail("hands_pm_cast_failed");
            return false;
        }
        u32 numVerts = 0, offset = 0, numTris = 0;
        if (!pm->rigidWindow(calcLOD(key), numVerts, offset, numTris)) // the original HUD pass LOD
        {
            fail("hands_window_missing");
            return false;
        }
        candidate.vertices = numVerts;
        candidate.first = offset; // absolute: iBase is proven 0 above
        candidate.count = numTris * 3u;
    }
    else
    {
        // CSkeletonX_ST::Render passes offset 0 and the part's full range.
        if (mesh->dwPrimitives > (UINT32_MAX / 3u))
        {
            fail("hands_index_count_overflow");
            return false;
        }
        candidate.vertices = mesh->vCount;
        candidate.first = 0;
        candidate.count = mesh->dwPrimitives * 3u;
    }

    // Real current palette: 3 consecutive float4 rows per bone in fill_array
    // order, read from the same LL_GetTransform_R the engine uploads.
    if (!cordon_skin::fillPalette(parent, boneCount, candidate.palette))
    {
        fail("hands_palette_not_finite");
        return false;
    }
    // Shared immutable geometry: the same per-generation cache, replica-keyed
    // entries and packRow quantization as the world skin stream.
    const vk_skin::Geometry* geometry = cordon_skin::geometryFor(replica);
    if (!geometry)
    {
        fail("hands_geometry_failed"); // cordon_skin already logged its token
        return false;
    }

    const shared_str modelName = visual->getDebugName();
    candidate.object = slot;
    candidate.lifetime = lifetime;
    candidate.model = modelName.c_str();
    candidate.child = skeleton->rigidChild();
    std::memcpy(candidate.world, &xform, sizeof(candidate.world));
    candidate.influences = influences;
    candidate.parentBones = parent->LL_BoneCount();
    candidate.geometry = geometry;
    g.collector.consider(candidate); // copies everything it keeps
    if (const char* failure = g.collector.failure())
    {
        fail(failure);
        return false;
    }
    if (cordon_model::armed())
    {
        const cordon_model_align::SkinKey modelKey{
            candidate.object, candidate.lifetime,
            level_rigid::modelHash(candidate.model), candidate.child, geometry->hash};
        // Sticky model failure on a missing root or a missing insertion record;
        // the view is then closed by cordon_rigid::failFromModel at its commit.
        if (!cordon_model::observeHands(modelKey, root, visual, skeleton, key, replica.rows, r4Pass))
            return false;
    }
    return true;
}

// Vulkan route: one HUD insertion of r_dsgraph_insert_dynamic (main view, normal
// phase, root is the actor's HUD root), taken before any shader selection. Only
// registered arm leaves enter the list; the key is the same dist_sqr mapHUD uses.
inline void insertHud(float key, float ssa, IRenderable* root, dxRender_Visual* visual, const Fmatrix& xform)
{
    if (!healthy() || !g.frameOpen)
        return;
    unsigned lifetime = 0;
    CSkeletonX* skeleton = nullptr;
    CKinematics* parent = nullptr;
    if (handSlot(visual, lifetime, skeleton, parent) == 0)
        return;
    hudList().insert_anyway(key, R_dsgraph::_MatrixItemS{.ssa = ssa, .pObject = root, .pVisual = visual, .Matrix = xform, .se = nullptr});
}

inline void __fastcall listItem(u32, const R_dsgraph::mapSorted_T::value_type& item)
{
    acceptItem(item.first, item.second.pVisual, item.second.Matrix, item.second.pObject, nullptr);
}

// Vulkan route: after the dynamic CPU walk (and Render_MAIN) of the main view,
// snapshot the HUD projection and offer the whole list in its raw order. The
// list is consumed here and never re-read as stale data. False after a failure.
inline bool harvestList()
{
    if (cordon_model::armed() && !cordon_model::healthy())
    {
        hudList().clear();
        return false;
    }
    if (!prepare())
        return false;
    hudList().traverse_left_right(0, listItem);
    hudList().clear();
    return !g.failed;
}

enum class Commit { None, Ok, Failed };

// Closes the hand half of the view after the skin half finished: own history,
// validation (level_hands::validate rules incl. the HUD projection conditions)
// and accounting. Logs nothing; logRow() prints LEVELHANDS after LEVELSKIN.
// Main thread.
inline Commit finish()
{
    if (!g.frameOpen)
        return Commit::None;
    g.frameOpen = false;
    if (!g.prepared)
    {
        fail("hands_view_not_prepared");
        return Commit::Failed;
    }
    g.prepared = false;
    level_skin::Stream stream;
    vk_hands::Counters counters{};
    const uint32_t dev = g.collector.dev();
    if (const char* error = g.collector.finish(g.history, stream, counters))
    {
        fail(error);
        return Commit::Failed;
    }
    // Active hands are defined on top of the same view's active skin stream and
    // share its nonzero generation; the two streams can never be mixed.
    if (!cordon_skin::g.committed.valid || cordon_skin::g.committed.dev != dev)
    {
        fail("hands_requires_skin");
        return Commit::Failed;
    }
    std::string error;
    if (!vk_hands::validate(cordon_skin::g.committed.stream.generation, stream, g.projection, g.world, error))
    {
        fail(error.c_str());
        return Commit::Failed;
    }
    g.committed.valid = true;
    g.committed.dev = dev;
    g.committed.selected = counters.selected;
    g.committed.history = vk_skin::historyCount(stream);
    g.committed.digest = level_skin::digest(stream);
    g.committed.keyDigest = level_skin::keyDigest(stream);
    std::memcpy(g.committed.projection, g.projection, sizeof(g.committed.projection));
    g.committed.stream = std::move(stream);
    return Commit::Ok;
}

// One LEVELHANDS row per sampled (play >= 0) active view, directly after that
// view's LEVELSKIN row. Never before the replay starts, never for PiP.
inline void logRow()
{
    if (!g.committed.valid || g.framePlay < 0)
        return;
    const Committed& c = g.committed;
    Msg("%s", vk_hands::handsLine(c.dev, c.selected, c.history, c.digest, c.keyDigest, c.projection).c_str());
}

// R4 control: compare what R4 really issued with the selected stream: exact
// ordered equality of the whole hand list and of the HUD projection bits.
// `observation` is null when no observation exists for the frame. One
// LEVELHANDSISSUE row (sampled views only) or one error row.
inline Commit commitIssued(uint32_t dev, const r4hands::Observation* observation)
{
    if (!g.committed.valid || g.committed.dev != dev)
        return Commit::None;
    const char* token = nullptr;
    if (!observation)
        token = "observer_missing";
    else if (observation->failed)
        token = observation->why ? observation->why : "observer_failed";
    uint64_t hash = 0;
    if (!token)
        token = vk_hands::matchIssued(g.committed.stream, observation->rows, observation->projection, g.committed.projection, hash);
    if (token)
    {
        Msg("%s", vk_hands::issueErrorLine(dev, token).c_str());
        fail(token);
        return Commit::Failed;
    }
    if (g.framePlay >= 0)
        Msg("%s", vk_hands::issueLine(dev, static_cast<uint32_t>(observation->rows.size()), hash, observation->projection).c_str());
    return Commit::Ok;
}

// The committed hand stream and HUD projection for this device frame, for the R4
// diagnostic view.
inline bool attach(level_skin::Stream& out, float projection[16], uint32_t dev)
{
    if (!g.committed.valid || g.committed.dev != dev || g.failed)
        return false;
    out = g.committed.stream;
    std::memcpy(projection, g.committed.projection, 16u * sizeof(float));
    return true;
}

// Implemented in Layers/xrRender/r__dsgraph_render.cpp, the only translation
// unit that owns the actual main mapHUD traversal. Called at the end of the main
// view's immediate priority-0 normal dynamic traversal of the matched R4 control
// (after r_main.wait_dynamic and the dynamic graph, before the view commit).
void onMainDynamicEnd(R_dsgraph_structure& dsgraph);
} // namespace cordon_hands
