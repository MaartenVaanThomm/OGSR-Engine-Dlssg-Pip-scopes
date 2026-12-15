#pragma once
// N6.1 dynamic rigid producer adapter for -vk_rigid (CPU-only Vulkan route) and
// -r4_rigid (R4 control). Engine-bound half of vk_rigid.h: owns the per-run
// state, the per-level generation and history, the dynamic harvest hook, the
// view commit with the LEVELRIGID rows, and the R4 issue comparison.
//
// What is a candidate. Both backends take the dynamic leaf the moment
// R_dsgraph_structure::r_dsgraph_insert_dynamic accepts it (immediate context,
// normal phase, not HUD, not invisible, above the SSA discard threshold, first
// insertion per marker), BEFORE any shader is selected. The CPU-only Vulkan
// route has no shader, so a "priority 0, pass 0" test would be unanswerable
// there; using one rule on both sides keeps total / selected / multi / other
// comparable. Consequence: the R4 diagnostic also draws rigid parts that stock
// R4 renders in a later pass (translucent or sorted ones), and the R4 issue
// observer reports only what R4 really issued in priority 0, pass 0. Particle
// visuals (types 8 and 9) are not candidates at all: their update timing
// differs between the routes and they are not rigid meshes.
//
// Classification (never by name): MT_SKELETON_GEOMDEF_PM / _ST = skeleton part;
// RM_SINGLE parts are selected (the part moves with one bone), other skeleton
// parts are counted as multi, everything else as other. A selected part uses
// CPU replicas only: the whole local-space single-bone vertex block, the whole
// index replica, the chosen slide window for calcLOD(ssa) (or the full ST
// range), and the world matrix CSkeletonX::_Render itself composes,
// mul_43(item.Matrix, LL_GetTransform_R(bone)). Object identity is the net id
// plus the per-registration lifetime of xr_object_list.cpp, so two objects that
// share a mesh, or a replacement that reuses an id or an address, never share
// history. Anything that does not fit the frozen stream contract fails the run
// closed with one LEVELIVE error line; nothing is skipped silently.
//
// Threads. In R4 the harvest runs inside main_pass_dynamic on a pool thread
// while CRender::End (main thread) commits after r_main.sync(); the join is the
// ordering. The thread_local `collecting` flag keeps shadow and secondary
// contexts out. In the Vulkan route everything runs on the render thread.
//
// Ported and adapted from the DX12 N6 M1 producer (level_rigid_bridge.h and
// r__dsgraph_render.cpp at 06b78850d; DeepSeek V4.1 Flash, Muse Spark 1.3,
// MiMo V2.6 Pro). Author of this adaptation: Claude Sonnet 5.5 (Anthropic,
// claude-sonnet-5-5), 14 December 2026.
//
// N6.2 skin (Claude Sonnet 5.5, claude-sonnet-5-5, 14 December 2026): with -vk_skin /
// -r4_skin the multi-bone class counted below is also offered, candidate by
// candidate, to cordon_skin.h from the same Multi branch. The two producers share
// the view: beginFrame opens both, commit() closes both (rigid first, then skin
// with its canonical sort BEFORE level_skin::History), the LEVELSKIN row follows
// LEVELRIGIDKEY and the R4 control also checks the skin issue rows. Without the
// skin flags nothing in cordon_skin.h runs.
//
// N6.3 hands (Claude Sonnet 5.5, claude-sonnet-5-5, 14 December 2026): with
// -level_hands the first-person arm stream is a third half of the same view
// (cordon_hands.h). beginFrame opens it after skin, commit() closes it right after
// the skin half with its own history and logs LEVELHANDS directly after LEVELSKIN,
// and the matched R4 control also compares the really issued hand calls. Without
// the switch nothing in cordon_hands.h runs.
//
// Matched opaque control (-r4_rigid_control, N6.1 follow-up, Claude Sonnet 5.5,
// 14 December 2026). The ordinary -r4_rigid control runs the whole R4 frame
// (light, shadow and weather work, asynchronous bone and particle jobs, ROS and
// light tracking, the HUD walk, the PiP lens pass). That workload visits and
// updates objects the CPU-only Vulkan route never touches and its dynamic walk
// runs concurrently with the static graph, so rigid poses can differ between the
// routes (full R4 against Vulkan: 1807 LEVELRIGID rows differed, DX12 saw the
// same and fixed it with a separate opaque control, c90b0abdc). The matched mode
// keeps the real R4 priority 0 opaque setup, the real submission, the independent
// issue observer and the diagnostic pass, but selects the Vulkan task set. See
// docs/renderer/vulkan/N6-1-rigid-engine.md. Without the flag nothing here runs.
// N7 M1 -level_light_inputs (by Mistral Vibe, mistral-large-4-0, engine worker A,
// 14 December 2026; pre-play boot gating and control cleanup by Gemini 4 Hydrogen (Medium)): when the switch is armed, commit() prepares the lighting
// input stream after the hands half, logs the strict DX12 LEVELIVE view row
// (real sector, generation, draw count, digest and VP of the same CORDONLIVE
// sample) immediately before LEVELRIGID on both logs, and the LEVELLIGHT row
// (plus LEVELLIGHTDATA on every sampled hands play) directly after LEVELHANDS.
// Without the switch nothing here runs.
// N7.1 (Claude Sonnet 5.5, claude-sonnet-5-5, 14 December 2026): the LEVELIVE sector keeps the
// native sector_id_t width (the invalid sentinel now maps to -1 through
// vk_lighting::sectorToSigned), the boot view logs its LEVELIVE view row directly
// before LEVELLIGHTBOOT (and nothing else), and an unlogged accepted preplay view
// ends the boot window. Regular play rows and the inactive route are unchanged.
// N71StaticDraw2 (Gemini 4 Hydrogen (Medium), Google Antigravity, 14 December 2026):
// log LEVELSTATIC and sampled-only LEVELGBMAT/LEVELGBGLOSS/LEVELGBLEAF/LEVELGBDETAIL/LEVELGBPOM
// after vk_lighting_bridge::logAccepted in commit() (no boot/preplay GB logs).
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5); Gemini 4 Hydrogen (Medium).
// N71Armed (Mistral Vibe, mistral-large-4-0, 15 December 2026): dist_sqr carried
// straight from r__dsgraph_build.cpp into rigid::observe then skin::observe.
// N71Armed2 (Gemini 4 Hydrogen (Medium), 15 December 2026): wire cordon_model
// lifecycle, keyed per-view candidate capture, synchronous commit after join,
// boot-view exclusion and sampled-only DX12 weather/model logging.
// N71Armed3 (Claude Sonnet 5.5, claude-sonnet-5-5, 15 December 2026): with
// -level_model_inputs every failed or abandoned view closes the lighting half
// (including a view that the matched R4 render site opened after this producer
// had already failed), the model half drops its pointers and committed view, and
// the run stops in order (disconnect before quit); without the switch nothing
// of that runs.
// N71Armed5 (Gemini 4 Hydrogen (Medium), 15 December 2026): when armed, exclude
// verified forward world rigid/skin skeleton leaves before N6 collector
// consideration/history/counters/keyed candidates, and log per-dev excluded
// counts/digest in order.

#include "../../Include/level_object_lifetime.h"
#include "../../Include/level_rigid.h"
#include "../../Include/vk_rigid.h"
#include "../../xr_3da/vk_startup.h"
#include "../../xr_3da/fmesh.h"
#include "../../xr_3da/xr_object.h"
#include "../../xr_3da/irenderable.h"
#include "../../xr_3da/bone.h" // vertBoned1W rows of the CPU replicas
#include "../../xrGame/ImmersionReplay.h"
#include "../xrRender/FBasicVisual.h"
#include "../xrRender/FSkinned.h"
#include "../xrRender/SkeletonCustom.h"
#include "../xrRender/r__dsgraph_structure.h" // calcLOD
#include "r4_rigid_issue.h"
#include "cordon_skin.h" // N6.2 skinned producer (Claude Sonnet 5.5)
#include "cordon_hands.h" // N6.3 first-person hands producer (Claude Sonnet 5.5)
#include "cordon_live.h"  // [N7 M1] the CORDONLIVE sample behind the LEVELIVE row
#include "vk_lighting_bridge.h" // [N7 M1] lighting input producer (-level_light_inputs)

#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

// [N7.1] vk_lighting::sectorToSigned compares at the native width of the sector id.
static_assert(IRender_Sector::INVALID_SECTOR_ID == (std::numeric_limits<IRender_Sector::sector_id_t>::max)(),
    "the invalid sector sentinel must be the maximum of its unsigned type");

namespace cordon_rigid
{
struct Committed
{
    bool valid = false;
    uint32_t dev = 0;
    level_rigid::Stream stream;
    vk_rigid::Counters counters{};
    uint64_t digest = 0;
};

struct State
{
    bool failed = false;
    uint32_t generation = 0;
    vk_rigid::Collector collector;
    level_rigid::History history;
    vk_rigid::MeshCache cache;
    bool frameOpen = false;
    int framePlay = -1;
    Committed committed;
};

inline State g;
// Set only on the thread that is currently walking the immediate-context
// dynamic list for the main view.
inline thread_local bool collecting = false;

inline bool armed() { return vk_startup::options.rigid; }
// -r4_rigid: the R4 control (normal D3D11 render, diagnostic pass, observer).
inline bool control() { return vk_startup::options.rigid && vk_startup::options.liveReference; }
// -vk_rigid: the CPU-only Vulkan route.
inline bool vulkan() { return vk_startup::options.rigid && vk_startup::options.world; }
// -r4_rigid_control: the matched opaque R4 control. Select() guarantees that the
// flag comes with -r4_rigid and -immersion_reference; the live reference state
// is still checked at Render() time (checkMatchedRender) and fails closed.
inline bool matched() { return vk_startup::options.matchedRigidControl(); }
inline bool healthy() { return armed() && !g.failed; }

inline int currentPlay() { return ImmersionReplay::Recording() ? ImmersionReplay::PlayFrameIndex() : -1; }

// Sticks on the first failure. Fail closed: the Vulkan frame returns false
// (the engine then stops the run), the R4 reference frame is refused.
inline void fail(const char* token)
{
    if (g.failed)
        return;
    g.failed = true;
    g.collector.cancel();
    g.frameOpen = false;
    g.committed = Committed{};
    if (cordon_skin::armed())
    {
        // N6.2: one failed view closes both halves; the skin half stays silent
        // here (its own failure already logged its token).
        cordon_skin::g.collector.cancel();
        cordon_skin::g.frameOpen = false;
        cordon_skin::g.committed = cordon_skin::Committed{};
    }
    if (cordon_hands::armed())
    {
        // N6.3: the hand half of the failed view closes silently too.
        cordon_hands::g.collector.cancel();
        cordon_hands::g.frameOpen = false;
        cordon_hands::g.prepared = false;
        cordon_hands::g.committed = cordon_hands::Committed{};
    }
    if (vk_lighting_bridge::armed())
        vk_lighting_bridge::cancel(); // [N7 M1] a failed view closes the lighting half too
    if (cordon_model::armed())
        cordon_model::cancel();
    Msg("LEVELIVE error %s", token ? token : "unknown");
    if (cordon_model::armed())
        cordon_model::requestStop(); // [N71Armed3] orderly disconnect, then quit
}

// N6.2: the skin half failed on its own (a harvest or commit token, already
// logged by cordon_skin::fail). Closes the rigid half without a second line.
inline void failFromSkin()
{
    if (g.failed)
        return;
    g.failed = true;
    g.collector.cancel();
    g.frameOpen = false;
    g.committed = Committed{};
    if (cordon_hands::armed())
    {
        // N6.3: a skin failure also closes the hand half (it needs the skin stream).
        cordon_hands::g.collector.cancel();
        cordon_hands::g.frameOpen = false;
        cordon_hands::g.prepared = false;
        cordon_hands::g.committed = cordon_hands::Committed{};
    }
    if (vk_lighting_bridge::armed())
        vk_lighting_bridge::cancel();
    if (cordon_model::armed())
    {
        cordon_model::cancel();
        cordon_model::requestStop(); // [N71Armed3]
    }
}

// N6.3: the hands half failed on its own (a harvest or commit token, already
// logged by cordon_hands::fail). Closes the rigid and skin halves without a
// second line.
inline void failFromHands()
{
    if (g.failed)
        return;
    g.failed = true;
    g.collector.cancel();
    g.frameOpen = false;
    g.committed = Committed{};
    if (cordon_skin::armed())
    {
        cordon_skin::g.collector.cancel();
        cordon_skin::g.frameOpen = false;
        cordon_skin::g.committed = cordon_skin::Committed{};
    }
    if (vk_lighting_bridge::armed())
        vk_lighting_bridge::cancel();
    if (cordon_model::armed())
    {
        cordon_model::cancel();
        cordon_model::requestStop(); // [N71Armed3]
    }
}

// N71Armed2: the model/weather half failed on its own (already logged by
// cordon_model::fail). Closes rigid, skin, hands and lighting silently.
inline void failFromModel()
{
    if (g.failed)
        return;
    g.failed = true;
    g.collector.cancel();
    g.frameOpen = false;
    g.committed = Committed{};
    if (cordon_skin::armed())
    {
        cordon_skin::g.collector.cancel();
        cordon_skin::g.frameOpen = false;
        cordon_skin::g.committed = cordon_skin::Committed{};
    }
    if (cordon_hands::armed())
    {
        cordon_hands::g.collector.cancel();
        cordon_hands::g.frameOpen = false;
        cordon_hands::g.prepared = false;
        cordon_hands::g.committed = cordon_hands::Committed{};
    }
    if (vk_lighting_bridge::armed())
        vk_lighting_bridge::cancel();
    cordon_model::requestStop(); // [N71Armed3] (no-op unless armed; already requested by the model failure)
}

// Level replacement: one monotonic generation, no wrap, no continuity across it.
inline void onLevelLoad()
{
    if (!armed())
        return;
    if (g.frameOpen)
    {
        fail("rigid_view_not_closed");
        return;
    }
    if (g.generation == UINT32_MAX)
    {
        fail("rigid_generation_exhausted");
        return;
    }
    ++g.generation;
    g.history.clear();
    g.cache.clear();
    g.committed = Committed{};
    cordon_skin::onLevelLoad(); // [N6.2] no history or geometry across levels
    if (cordon_skin::armed() && cordon_skin::g.failed)
        failFromSkin();
    cordon_hands::onLevelLoad(); // [N6.3] no hand continuity across levels
    if (cordon_hands::armed() && cordon_hands::g.failed)
        failFromHands();
    vk_lighting_bridge::onLevelLoad(); // [N7 M1] no lighting continuity across levels
    cordon_model::onLevelLoad();
    if (cordon_model::armed() && cordon_model::g.failed)
        failFromModel();
}

inline void onLevelUnload()
{
    if (!armed())
        return;
    g.collector.cancel();
    g.frameOpen = false;
    g.history.clear();
    g.cache.clear();
    g.committed = Committed{};
    cordon_skin::onLevelUnload(); // [N6.2]
    cordon_hands::onLevelUnload(); // [N6.3]
    vk_lighting_bridge::onLevelUnload(); // [N7 M1]
    cordon_model::onLevelUnload();
}

// Render-time gate of the matched control, main thread only. The reference
// replay must be active (clock, seeds and isolation of -immersion_reference);
// otherwise the run fails closed with one LEVELIVE error line and no frame is
// committed, so no sampled output can exist. Never falls back to the full path.
inline bool checkMatchedRender()
{
    if (!matched())
        return false;
    if (g.failed)
        return true;
    if (!ImmersionReplay::ReferenceActive())
        fail("rigid_control_requires_reference");
    return true;
}

// Exactly one marker per control process, at the first real matched opaque view
// that was issued while the producer is still healthy.
inline void markMatchedView()
{
    static bool logged = false;
    if (logged || g.failed)
        return;
    logged = true;
    Msg("LEVELOPAQUE control=1");
}

inline bool beginFrame(uint32_t dev, int play)
{
    if (!healthy())
        return false;
    if (g.frameOpen)
    {
        fail("duplicate_rigid_view");
        return false;
    }
    if (g.generation == 0)
    {
        fail("invalid_generation");
        return false;
    }
    g.cache.trim();
    if (!g.collector.begin(g.generation, dev))
    {
        fail("duplicate_rigid_view");
        return false;
    }
    g.frameOpen = true;
    g.framePlay = play;
    g.committed.valid = false;
    // [N6.2] The skin half of the view opens at the same point, with the same
    // generation, before the dynamic graph is entered.
    if (cordon_skin::armed() && !cordon_skin::beginFrame(g.generation, dev, play))
    {
        failFromSkin();
        return false;
    }
    // [N6.3] The hand half opens right after skin, with the same generation.
    if (cordon_hands::armed() && !cordon_hands::beginFrame(g.generation, dev, play))
    {
        failFromHands();
        return false;
    }
    if (cordon_model::armed() && !cordon_model::beginFrame(g.generation, dev, play))
    {
        failFromModel();
        return false;
    }
    return true;
}

// RAII scope of one main-view dynamic harvest. `enable` is false for shadow
// contexts, PiP and every non-main walk, which then cost nothing.
class DynamicScope
{
public:
    explicit DynamicScope(bool enable)
    {
        if (enable && beginFrame(Device.dwFrame, currentPlay()))
        {
            collecting = true;
            if (cordon_model::armed())
                cordon_model::collecting = true;
            on_ = true;
        }
    }
    ~DynamicScope() { end(); }
    DynamicScope(const DynamicScope&) = delete;
    DynamicScope& operator=(const DynamicScope&) = delete;
    bool on() const { return on_; }
    void end()
    {
        if (on_)
        {
            collecting = false;
            cordon_model::collecting = false;
        }
        on_ = false;
    }

private:
    bool on_ = false;
};

inline bool skipVisualType(u32 type) { return type == MT_PARTICLE_EFFECT || type == MT_PARTICLE_GROUP; }

// One immediate-context dynamic leaf, classified by the actual visual type and
// render mode. Reads CPU replicas only. `dist_sqr` is carried straight from
// r__dsgraph_build.cpp for model quality selection.
inline void observe(IRenderable* root, dxRender_Visual* visual, const Fmatrix& xform, float ssa, float dist_sqr)
{
    if (!collecting || !visual || g.failed || !g.collector.open())
        return;
    if (root && (root->renderable_HUD() || root->renderable_Invisible()))
        return;
    const u32 type = visual->Type;
    if (skipVisualType(type))
        return;

    vk_rigid::Candidate candidate;
    const bool skeletonType = type == MT_SKELETON_GEOMDEF_PM || type == MT_SKELETON_GEOMDEF_ST;
    CSkeletonX* skeleton = skeletonType ? dynamic_cast<CSkeletonX*>(visual) : nullptr;
    if (skeletonType && !skeleton)
    {
        fail("rigid_skeleton_cast_failed");
        return;
    }
    if (!skeleton)
    {
        candidate.kind = vk_rigid::Kind::Other;
        g.collector.consider(candidate);
        return;
    }
    if (cordon_model::armed())
    {
        const bool isRigid = skeleton->rigidSingle();
        const CObject* obj = root ? smart_cast<CObject*>(root) : nullptr;
        const uint32_t objId = obj ? obj->ID() : 0u;
        const uint32_t objLife = obj ? levelObjectLifetime(obj) : 0u;
        const shared_str dbgName = visual->getDebugName();
        const uint64_t modHash = level_rigid::modelHash(dbgName.c_str());
        const uint32_t childIdx = skeleton->rigidChild();
        bool skipForward = false;
        if (!cordon_model::classifyWorldLeaf(root, visual, isRigid, objId, objLife, modHash, childIdx, skipForward))
        {
            failFromModel();
            return;
        }
        if (skipForward)
            return;
    }
    if (!skeleton->rigidSingle())
    {
        candidate.kind = vk_rigid::Kind::Multi;
        g.collector.consider(candidate);
        // [N6.2] Every multi-bone candidate of the view is also a skin draw.
        if (cordon_skin::armed())
        {
            cordon_skin::observe(root, visual, skeleton, xform, ssa, dist_sqr);
            if (cordon_skin::g.failed)
                failFromSkin();
        }
        return;
    }

    candidate.kind = vk_rigid::Kind::Single;
    CKinematics* parent = skeleton->rigidParent();
    if (!parent)
    {
        fail("rigid_parent_missing");
        return;
    }
    const u32 bone = skeleton->rigidBone();
    if (bone >= parent->LL_BoneCount())
    {
        fail("rigid_bone_out_of_range");
        return;
    }
    Fmatrix world;
    world.mul_43(xform, parent->LL_GetTransform_R(u16(bone)));
    std::memcpy(candidate.world, &world, sizeof(candidate.world));

    Fvisual* mesh = smart_cast<Fvisual*>(visual);
    if (!mesh)
    {
        fail("rigid_mesh_missing");
        return;
    }
    // Skeleton parts are never placed in a shared index buffer: the actual call
    // starts at index 0 (ST) or at the PM window offset.
    if (mesh->iBase != 0)
    {
        fail("rigid_index_base");
        return;
    }
    u32 rows = 0;
    const vertBoned1W* vertices = skeleton->rigidVertices1W(rows);
    if (!vertices || rows == 0 || rows != mesh->vCount)
    {
        fail("rigid_vertex_replica_mismatch");
        return;
    }
    u32 indices = 0;
    const u16* index = skeleton->rigidIndices(indices);
    if (!index || indices != mesh->iCount || indices < 3)
    {
        fail("rigid_index_replica_mismatch");
        return;
    }

    if (type == MT_SKELETON_GEOMDEF_PM)
    {
        CSkeletonX_PM* pm = dynamic_cast<CSkeletonX_PM*>(visual);
        if (!pm)
        {
            fail("rigid_pm_cast_failed");
            return;
        }
        u32 numVerts = 0, offset = 0, numTris = 0;
        if (!pm->rigidWindow(calcLOD(ssa), numVerts, offset, numTris))
        {
            fail("rigid_window_missing");
            return;
        }
        candidate.vertices = numVerts;
        candidate.first = offset; // absolute: iBase is proven 0 above
        candidate.count = numTris * 3u;
    }
    else
    {
        // CSkeletonX_ST::Render passes offset 0 and the part's full range.
        candidate.vertices = mesh->vCount;
        candidate.first = 0;
        candidate.count = mesh->dwPrimitives * 3u;
    }

    const CObject* object = root ? smart_cast<CObject*>(root) : nullptr;
    if (!object)
    {
        fail("rigid_object_missing");
        return;
    }
    candidate.object = object->ID();
    candidate.lifetime = levelObjectLifetime(object);
    if (candidate.lifetime == 0)
    {
        fail("rigid_object_unregistered");
        return;
    }

    // Local mesh: typed position and normal members, never raw float casts.
    std::vector<level_rigid::Vertex> local(rows);
    for (u32 row = 0; row < rows; ++row)
    {
        const vertBoned1W& src = vertices[row];
        local[row].position[0] = src.P.x;
        local[row].position[1] = src.P.y;
        local[row].position[2] = src.P.z;
        local[row].normal[0] = src.N.x;
        local[row].normal[1] = src.N.y;
        local[row].normal[2] = src.N.z;
    }
    // The index buffer replica identifies the part; the cache still compares the
    // content, so a recycled address cannot alias another mesh.
    const auto& cached = g.cache.acquire(index, std::move(local), index, indices);
    candidate.vb = cached.vb.data();
    candidate.vbRows = static_cast<uint32_t>(cached.vb.size());
    candidate.ib = cached.ib.data();
    candidate.ibCount = static_cast<uint32_t>(cached.ib.size());
    candidate.hasMeshHash = true;
    candidate.meshHash = cached.hash;

    const shared_str modelName = visual->getDebugName();
    candidate.model = modelName.c_str();
    candidate.child = skeleton->rigidChild();
    candidate.bone = bone;
    g.collector.consider(candidate); // copies everything it keeps
    if (const char* failure = g.collector.failure())
    {
        fail(failure);
        return;
    }
    if (cordon_model::armed())
    {
        const cordon_model_align::RigidKey key{
            candidate.object, candidate.lifetime,
            level_rigid::modelHash(candidate.model), candidate.child, candidate.bone, candidate.meshHash};
        cordon_model::observeRigid(key, root, visual, skeleton, ssa, dist_sqr, candidate.vbRows);
    }
}

enum class Commit { None, Ok, Failed };

// Closes the view after the dynamic job has joined: canonical order, validation,
// history, accounting; then one LEVELRIGID row and one LEVELRIGIDKEY row when
// the view is a CORDONLIVE sample (play >= 0). Main thread.
inline Commit commit()
{
    if (!g.frameOpen)
    {
        // [N71Armed3] A producer that failed earlier in this frame closed its
        // view, but the matched R4 render site opens the lighting view after the
        // dynamic job joined, i.e. after that failure: nothing else would ever
        // close it and the next frame would report duplicate_light_view on top of
        // the real error. Armed lighting only; nothing is published.
        if (vk_lighting_bridge::armed())
            vk_lighting_bridge::cancel();
        if (cordon_model::armed())
            cordon_model::cancel();
        return Commit::None;
    }
    g.frameOpen = false;
    if (cordon_model::armed() && cordon_model::g.failed)
    {
        failFromModel();
        return Commit::Failed;
    }
    level_rigid::Stream stream;
    vk_rigid::Counters counters{};
    const uint32_t dev = g.collector.dev();
    const char* error = g.collector.finish(g.history, false, stream, counters);
    if (error)
    {
        fail(error);
        return Commit::Failed;
    }
    if (cordon_skin::armed())
    {
        // [N6.2] The skin half closes with the rigid half: canonical sort, then
        // history, then the equality of its draw count with the rigid multi
        // count of this view. Any skin failure fails the whole view, whether it
        // happened in the harvest or here.
        if (cordon_skin::g.failed || cordon_skin::finish(counters.multi) != cordon_skin::Commit::Ok)
        {
            failFromSkin();
            return Commit::Failed;
        }
    }
    if (cordon_hands::armed())
    {
        // [N6.3] The hand half closes directly after skin: own history, the frozen
        // validation and the equality of offered and selected leaves. Any hand
        // failure fails the whole view.
        if (cordon_hands::g.failed || cordon_hands::finish() != cordon_hands::Commit::Ok)
        {
            failFromHands();
            return Commit::Failed;
        }
    }
    // [N7 M1] -level_light_inputs: prepare the lighting input stream after the
    // hands half and before any dispatch, from the live main viewpoint, the
    // rigid generation and the same CORDONLIVE sample. Any capture error fails
    // the whole view closed. Without the switch nothing here runs.
    level_lighting::Stream lighting{};
    bool lightingAccepted = false;
    const cordon_live::Sample& liveSample = cordon_live::scene.sample;
    float liveVp[16];
    std::memcpy(liveVp, &liveSample.vp._11, sizeof(liveVp));
    // [N7.1] full-width comparison: INVALID_SECTOR_ID -> -1, every real id unchanged.
    int64_t liveSector = level_live::kUnknownSector;
    const bool sectorOk = vk_lighting::sectorToSigned(liveSample.sector, liveSector);
    const bool sampled = g.framePlay >= 0 && vk_hands::handsSample(g.framePlay);
    if (vk_lighting_bridge::armed())
    {
        if (!sectorOk)
        {
            fail("light_sector_unrepresentable");
            return Commit::Failed;
        }
        const uint32_t play = g.framePlay < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(g.framePlay);
        if (!vk_lighting_bridge::prepare(RImplementation, dev, g.generation, liveVp, play, liveSector, sampled, lighting))
        {
            fail("light_prepare_failed");
            return Commit::Failed;
        }
        lightingAccepted = true;
    }
    if (cordon_model::armed())
    {
        if (!lightingAccepted)
        {
            // Select() guarantees -level_light_inputs under -level_model_inputs.
            cordon_model::fail("model_requires_light_inputs");
            failFromModel();
            return Commit::Failed;
        }
        if (vk_lighting_bridge::state().bootView)
        {
            cordon_model::discardBootView();
        }
        else if (!cordon_model::commit(dev, g.generation, g.framePlay, sampled,
                     stream, cordon_skin::g.committed.stream, cordon_hands::g.committed.stream, control()))
        {
            failFromModel();
            return Commit::Failed;
        }
    }
    g.committed.valid = true;
    g.committed.dev = dev;
    g.committed.counters = counters;
    g.committed.digest = level_rigid::digest(stream);
    g.committed.stream = std::move(stream);
    if (g.framePlay >= 0)
    {
        const Committed& c = g.committed;
        if (lightingAccepted)
            // [N7 M1] the strict DX12 LEVELIVE view row (real sector, generation,
            // draw count, issued digest and VP of the same CORDONLIVE sample),
            // immediately before LEVELRIGID on nonnegative plays only.
            Msg("%s", level_live::formatViewLine(dev, static_cast<uint32_t>(g.framePlay), false,
                liveSector, g.generation, Device.dwWidth, Device.dwHeight,
                liveSample.draws.data(), liveSample.draws.size(), liveVp).c_str());
        Msg("%s", vk_rigid::rigidLine(dev, c.counters, vk_rigid::historyCount(c.stream), c.digest).c_str());
        Msg("%s", vk_rigid::keyLine(dev, c.counters.selected, vk_rigid::keyHash(c.stream)).c_str());
        if (cordon_skin::armed())
            cordon_skin::logRow(); // [N6.2] directly after LEVELRIGIDKEY
        if (cordon_hands::armed())
            cordon_hands::logRow(); // [N6.3] directly after LEVELSKIN
        if (lightingAccepted && !vk_lighting_bridge::logAccepted(dev, lighting, sampled))
        {
            // [N7 M1] LEVELLIGHT directly after LEVELHANDS, plus LEVELLIGHTDATA
            // chunks on the existing vk_hands::handsSample plays.
            fail("light_log_failed");
            return Commit::Failed;
        }
        if (cordon_live::staticArmed())
        {
            if (liveSample.invalid ||
                liveSample.staticMaterial.size() != liveSample.draws.size() ||
                liveSample.staticGloss.size() != liveSample.draws.size() ||
                liveSample.staticHemi.size() != liveSample.draws.size() ||
                liveSample.staticQuality.size() != liveSample.draws.size())
            {
                cordon_live::failStatic(liveSample.staticError ? liveSample.staticError : "static_stream_mismatch");
                fail("static_stream_invalid");
                return Commit::Failed;
            }
            Msg("%s", cordon_static::levelStaticLine(dev, g.framePlay, liveSample.staticStats, liveSample.skipped).c_str());
            if (sampled)
            {
                std::string rows;
                cordon_static::appendSampledGbRows(rows, dev, liveSample.staticMaterial, liveSample.staticGloss);
                size_t pos = 0;
                while (pos < rows.size())
                {
                    const size_t nl = rows.find('\n', pos);
                    Msg("%s", rows.substr(pos, nl == std::string::npos ? nl : nl - pos).c_str());
                    if (nl == std::string::npos) break;
                    pos = nl + 1;
                }
            }
        }
        if (lightingAccepted && cordon_model::armed())
            cordon_model::logExcluded(dev, g.generation);
        if (lightingAccepted && cordon_model::armed() && sampled)
            cordon_model::logSample(dev, g.generation);
    }
    else if (lightingAccepted)
    {
        if (vk_lighting_bridge::state().bootView)
        {
            // [N7.1] boot view: exactly its LEVELIVE view row (play UINT32_MAX,
            // sector -1, real generation, size, draws and VP) immediately followed
            // by LEVELLIGHTBOOT; no LEVELRIGID, LEVELSKIN or LEVELHANDS row.
            if (!vk_lighting_bridge::logBoot(dev, vk_lighting::bootViewLine(dev, g.generation,
                    Device.dwWidth, Device.dwHeight, liveSample.draws.data(), liveSample.draws.size(), liveVp)))
            {
                fail("light_log_failed");
                return Commit::Failed;
            }
        }
        else
            vk_lighting_bridge::consumeFirstMain(); // [N7.1] accepted, unlogged preplay view
    }
    vk_lighting_bridge::cancel();
    return Commit::Ok;
}

// R4 control: commit, then compare what R4 really issued with the selected
// stream. The LEVELRIGIDISSUE digest follows the actual issue order, which can
// differ from the canonical diagnostic order and between launches. Called from
// CRender::End after r_main.sync().
inline Commit commitControl()
{
    const Commit result = commit();
    if (result != Commit::Ok)
        return result;
    const uint32_t dev = g.committed.dev;
    r4rigid::Observation observation;
    const char* token = nullptr;
    if (!r4rigid::take(dev, observation))
        token = "observer_missing";
    else if (observation.failed)
        token = observation.why ? observation.why : "observer_failed";
    uint64_t hash = 0;
    if (!token)
    {
        // Rows keep the observer's original issue ordinals and the actual R4
        // issue order. matchIssued checks the dense ordinals, one-to-one
        // membership in the structural selection (no draw twice, no unknown
        // call) and hashes the rows as issued; nothing is sorted or renumbered.
        const std::vector<vk_rigid::KeyRow> rows(observation.rows.begin(), observation.rows.end());
        token = vk_rigid::matchIssued(g.committed.stream, rows, hash);
        if (!token && g.framePlay >= 0)
            Msg("%s", vk_rigid::issueLine(dev, static_cast<uint32_t>(rows.size()), hash).c_str());
    }
    if (token)
    {
        Msg("%s", vk_rigid::issueErrorLine(dev, token).c_str());
        if (cordon_skin::armed())
            Msg("%s", vk_skin::issueErrorLine(dev, token).c_str()); // [N6.2] DX12 reports both rows
        fail(token);
        return Commit::Failed;
    }
    if (cordon_skin::armed())
    {
        // [N6.2] The skin issue row follows the rigid issue row: every really
        // issued multi-bone call is one selected skin draw (a verified subset,
        // actual order kept), then one LEVELSKINISSUE row.
        if (cordon_skin::commitIssued(dev, nullptr, observation.skinRows) != cordon_skin::Commit::Ok)
        {
            failFromSkin();
            return Commit::Failed;
        }
    }
    if (cordon_hands::armed())
    {
        // [N6.3] The really issued hand calls of the matched control, in the
        // order R4 issued them, must be exactly the selected hand stream and the
        // HUD projection (LEVELHANDSISSUE, after LEVELSKINISSUE).
        r4hands::Observation handsObservation;
        const bool seen = r4hands::take(dev, handsObservation);
        const cordon_hands::Commit handsResult = cordon_hands::commitIssued(dev, seen ? &handsObservation : nullptr);
        if (handsResult == cordon_hands::Commit::None)
            cordon_hands::fail("hands_stream_unavailable"); // armed, but no committed stream for this frame
        if (handsResult != cordon_hands::Commit::Ok)
        {
            failFromHands();
            return Commit::Failed;
        }
    }
    vk_lighting_bridge::cancel();
    return Commit::Ok;
}

// The committed stream for this device frame, for the R4 diagnostic view.
inline bool attach(level_rigid::Stream& out, uint32_t dev)
{
    if (!g.committed.valid || g.committed.dev != dev || g.failed)
        return false;
    out = g.committed.stream;
    return true;
}
} // namespace cordon_rigid
