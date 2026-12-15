#pragma once
// N6.2 dynamic skinned-draw producer adapter for -vk_skin (CPU-only Vulkan
// route) and -r4_skin (R4 control). Engine-bound half of vk_skin.h and the
// sibling of cordon_rigid.h: owns the per-run state, the immutable geometry
// cache, the real current palette read, the view commit with the LEVELSKIN row
// and the R4 issue comparison. Skin never opens its own traversal: it rides on
// the rigid producer's view (cordon_rigid::beginFrame opens both, observe()
// offers every multi-bone candidate to observe() below, commit() closes both),
// so the two streams of a view always start and end at the same point.
//
// What is a candidate. Exactly the rigid producer's Multi class: a skeleton part
// (MT_SKELETON_GEOMDEF_PM / _ST) that is not RM_SINGLE, taken at
// r_dsgraph_insert_dynamic before any shader selection, by the same rule on both
// backends (see cordon_rigid.h). Every such part must become one skin draw, so
// selected == offered == the LEVELRIGID multi count of the same view; a part the
// paired profile cannot express (RM_SKINNING_SOFT, more than 128 bones, any
// replica mismatch) fails the view closed with one LEVELIVE error line instead
// of being skipped or approximated.
//
// What a draw carries. CPU replicas only: the typed vertBoned1W..4W block packed
// the way FSkinned.cpp builds vertHW_1W..4W (vk_skin::core), the whole index
// replica, the slide window CSkeletonX::_Render passes for calcLOD(ssa) (or the
// full ST range), the object world matrix, and the real current palette:
// boneCount = CSkeletonX::skinBones() = RMS_bonecount, 3 float4 rows per bone
// read from the same LL_GetTransform_R that fill_array uploads. The geometry is
// immutable and shared per real replica identity (vk_skin::GeometryCache); each
// entry owns the replica blocks it was packed from.
//
// Threads. As in cordon_rigid.h: in R4 the harvest runs inside main_pass_dynamic
// on a pool thread while CRender::End (main thread) commits after r_main.sync();
// the join is the ordering. In the Vulkan route everything runs on the render
// thread.
//
// Ported and adapted from the DX12 N6 M2 producer (level_skin_bridge.h and
// r__dsgraph_render.cpp at 070a99a90; DeepSeek V4.1 Flash 1017, Muse Spark 1.3,
// MiMo V2.6 Pro). Author of this adaptation: Claude Sonnet 5.5 (Anthropic,
// claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

#include "../../Include/level_object_lifetime.h"
#include "../../Include/level_rigid.h"
#include "../../Include/level_skin.h"
#include "../../Include/vk_skin.h"
#include "../../xr_3da/vk_startup.h"
#include "../../xr_3da/fmesh.h"
#include "../../xr_3da/xr_object.h"
#include "../../xr_3da/irenderable.h"
#include "../../xr_3da/bone.h"
#include "../xrRender/FBasicVisual.h"
#include "../xrRender/FSkinned.h"
#include "../xrRender/SkeletonCustom.h"
#include "../xrRender/SkeletonX.h"
#include "../xrRender/r__dsgraph_structure.h" // calcLOD
#include "r4_rigid_issue.h"
#include "cordon_model.h"

#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cordon_skin
{
struct Committed
{
    bool valid = false;
    uint32_t dev = 0;
    level_skin::Stream stream;
    vk_skin::Counters counters{};
    uint64_t digest = 0;
    uint64_t keyDigest = 0;
};

struct State
{
    bool failed = false;
    uint32_t generation = 0;
    vk_skin::Collector collector;
    level_skin::History history;
    vk_skin::GeometryCache cache;
    bool frameOpen = false;
    int framePlay = -1;
    Committed committed;
};

inline State g;

// -vk_skin or -r4_skin. Select() guarantees the matching rigid pairing.
inline bool armed() { return vk_startup::options.skin && vk_startup::options.rigid; }
inline bool healthy() { return armed() && !g.failed; }

// Sticks on the first failure. Fail closed: the Vulkan frame returns false (the
// engine then stops the run), the R4 reference frame is refused.
inline void fail(const char* token)
{
    if (g.failed)
        return;
    g.failed = true;
    g.collector.cancel();
    g.frameOpen = false;
    g.committed = Committed{};
    Msg("LEVELIVE error %s", token ? token : "unknown");
}

// Level replacement: no continuity and no geometry reuse across it. The
// generation is the rigid producer's (passed to beginFrame), so both streams of
// a view carry the same one.
inline void onLevelLoad()
{
    if (!armed())
        return;
    if (g.frameOpen)
    {
        fail("skin_view_not_closed");
        return;
    }
    g.history.clear();
    g.cache.clear();
    g.committed = Committed{};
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
}

// Opened by cordon_rigid::beginFrame with the rigid generation.
inline bool beginFrame(uint32_t generation, uint32_t dev, int play)
{
    if (!healthy())
        return false;
    if (g.frameOpen)
    {
        fail("duplicate_skin_view");
        return false;
    }
    if (generation == 0)
    {
        fail("invalid_generation");
        return false;
    }
    g.generation = generation;
    if (!g.collector.begin(generation, dev))
    {
        fail("duplicate_skin_view");
        return false;
    }
    g.frameOpen = true;
    g.framePlay = play;
    g.committed.valid = false;
    return true;
}

// Real current palette: 3 consecutive float4 rows per bone in fill_array order
// (row 0 = M_11 M_21 M_31 M_41, row 1 = M_12 M_22 M_32 M_42, row 2 = M_13 M_23
// M_33 M_43), read from the same LL_GetTransform_R the engine uploads. False on
// a non-finite row.
inline bool fillPalette(CKinematics* parent, uint32_t boneCount, std::vector<level_skin::Bone>& out)
{
    out.assign(boneCount, level_skin::Bone{});
    for (uint32_t mid = 0; mid < boneCount; ++mid)
    {
        const Fmatrix& M = parent->LL_GetTransform_R(static_cast<u16>(mid));
        float* rows = out[mid].rows;
        rows[0] = M._11;
        rows[1] = M._21;
        rows[2] = M._31;
        rows[3] = M._41;
        rows[4] = M._12;
        rows[5] = M._22;
        rows[6] = M._32;
        rows[7] = M._42;
        rows[8] = M._13;
        rows[9] = M._23;
        rows[10] = M._33;
        rows[11] = M._43;
        for (uint32_t i = 0; i < 12u; ++i)
            if (!std::isfinite(rows[i]))
                return false;
    }
    return true;
}

// One portable row from the typed replica row. joints/weights keep the shader's
// slot order; 2W stores its single weight on slot 1.
inline bool packRow(const CSkeletonX::SSkinReplica& replica, uint32_t row, uint32_t influences, level_skin::Vertex& out, const char*& error)
{
    float position[3] = {0.f, 0.f, 0.f};
    float normal[3] = {0.f, 0.f, 0.f};
    uint16_t joints[4] = {0u, 0u, 0u, 0u};
    float weights[4] = {0.f, 0.f, 0.f, 0.f};
    switch (influences)
    {
    case 1u:
    {
        const vertBoned1W& src = static_cast<const vertBoned1W*>(replica.vertices)[row];
        position[0] = src.P.x;
        position[1] = src.P.y;
        position[2] = src.P.z;
        normal[0] = src.N.x;
        normal[1] = src.N.y;
        normal[2] = src.N.z;
        joints[0] = static_cast<uint16_t>(src.matrix);
        break;
    }
    case 2u:
    {
        const vertBoned2W& src = static_cast<const vertBoned2W*>(replica.vertices)[row];
        position[0] = src.P.x;
        position[1] = src.P.y;
        position[2] = src.P.z;
        normal[0] = src.N.x;
        normal[1] = src.N.y;
        normal[2] = src.N.z;
        joints[0] = src.matrix0;
        joints[1] = src.matrix1;
        weights[0] = src.w;
        break;
    }
    case 3u:
    {
        const vertBoned3W& src = static_cast<const vertBoned3W*>(replica.vertices)[row];
        position[0] = src.P.x;
        position[1] = src.P.y;
        position[2] = src.P.z;
        normal[0] = src.N.x;
        normal[1] = src.N.y;
        normal[2] = src.N.z;
        for (uint32_t i = 0; i < 3u; ++i)
            joints[i] = src.m[i];
        weights[0] = src.w[0];
        weights[1] = src.w[1];
        break;
    }
    default:
    {
        const vertBoned4W& src = static_cast<const vertBoned4W*>(replica.vertices)[row];
        position[0] = src.P.x;
        position[1] = src.P.y;
        position[2] = src.P.z;
        normal[0] = src.N.x;
        normal[1] = src.N.y;
        normal[2] = src.N.z;
        for (uint32_t i = 0; i < 4u; ++i)
            joints[i] = src.m[i];
        weights[0] = src.w[0];
        weights[1] = src.w[1];
        weights[2] = src.w[2];
        break;
    }
    }
    return vk_skin::core::packVertex(position, normal, joints, weights, influences, out, error);
}

// Resolves (or builds once) the immutable geometry of one replica. On a miss
// every source row is validated and packed into an own copy; on a hit the cached
// mesh is reused. Never caches an invalid mesh and never reads a mutated replica
// after the first build.
inline const vk_skin::Geometry* geometryFor(const CSkeletonX::SSkinReplica& replica)
{
    const vk_skin::GeometryKey key{replica.vertexBlock, replica.indexBlock, replica.influences, replica.rows, replica.indexCount};
    if (const vk_skin::Geometry* hit = g.cache.find(key))
        return hit;
    if (g.cache.full())
    {
        fail("skin_geometry_limit");
        return nullptr;
    }
    if (!replica.vertices || !replica.index || replica.rows == 0u || replica.rows > vk_skin::kMaxRows || replica.indexCount < 3u)
    {
        fail("skin_replica_missing");
        return nullptr;
    }

    auto mesh = std::make_shared<level_skin::Mesh>();
    mesh->influences = replica.influences;
    mesh->vb.resize(replica.rows);
    mesh->ib.assign(replica.index, replica.index + replica.indexCount);
    const char* error = nullptr;
    for (uint32_t row = 0; row < replica.rows; ++row)
    {
        if (!packRow(replica, row, replica.influences, mesh->vb[row], error))
        {
            fail(error);
            return nullptr;
        }
    }
    // The entry owns the replica handle, so the keyed blocks live as long as it.
    const vk_skin::Geometry* entry = g.cache.insert(key, std::move(mesh), std::make_shared<CSkeletonX::SSkinReplica>(replica));
    if (!entry)
        fail("skin_geometry_limit");
    return entry;
}

// One multi-bone skeleton of the rigid selection (the Multi branch of
// cordon_rigid::observe). Every structural precondition is checked here so a
// malformed draw reports a specific token instead of only failing
// level_skin::validate later. `xform` is the object world matrix r_dsgraph
// inserted: skinning keeps the object world and applies the palette itself.
// N71Armed / N71Armed2: `dist_sqr` is carried straight from r__dsgraph_build.cpp
// via cordon_rigid::observe and forwarded to cordon_model::observeSkin.
inline void observe(IRenderable* root, dxRender_Visual* visual, CSkeletonX* skeleton, const Fmatrix& xform, float ssa, float dist_sqr)
{
    if (!healthy() || !g.collector.open())
        return;
    if (!skeleton)
    {
        fail("skin_skeleton_cast_failed");
        return;
    }
    const u32 type = visual->Type;
    CKinematics* parent = skeleton->rigidParent();
    if (!parent)
    {
        fail("skin_parent_missing");
        return;
    }
    Fvisual* mesh = smart_cast<Fvisual*>(visual);
    if (!mesh)
    {
        fail("skin_mesh_missing");
        return;
    }
    // The actual call starts at index 0 (ST) or at the PM window offset; a
    // skeleton part is never placed in a shared index buffer.
    if (mesh->iBase != 0)
    {
        fail("skin_index_base");
        return;
    }

    const u32 influences = skeleton->skinInfluences();
    const u32 boneCount = skeleton->skinBones();
    if (influences == 0 || boneCount == 0)
    {
        // RM_SKINNING_SOFT and any other non-hardware mode cannot be expressed by
        // the paired profile: fail closed instead of dropping the part.
        fail("skin_mode_unsupported");
        return;
    }

    CSkeletonX::SSkinReplica replica;
    if (!skeleton->skinReplica(replica))
    {
        fail("skin_replica_missing");
        return;
    }
    if (replica.rows != mesh->vCount)
    {
        fail("skin_vertex_replica_mismatch");
        return;
    }
    if (replica.indexCount != mesh->iCount)
    {
        fail("skin_index_replica_mismatch");
        return;
    }

    vk_skin::Candidate candidate;
    if (type == MT_SKELETON_GEOMDEF_PM)
    {
        CSkeletonX_PM* pm = dynamic_cast<CSkeletonX_PM*>(visual);
        if (!pm)
        {
            fail("skin_pm_cast_failed");
            return;
        }
        u32 numVerts = 0, offset = 0, numTris = 0;
        if (!pm->rigidWindow(calcLOD(ssa), numVerts, offset, numTris))
        {
            fail("skin_window_missing");
            return;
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
            fail("skin_index_count_overflow");
            return;
        }
        candidate.vertices = mesh->vCount;
        candidate.first = 0;
        candidate.count = mesh->dwPrimitives * 3u;
    }

    const CObject* object = root ? smart_cast<CObject*>(root) : nullptr;
    if (!object)
    {
        fail("skin_object_missing");
        return;
    }
    candidate.object = object->ID();
    candidate.lifetime = levelObjectLifetime(object);
    if (candidate.lifetime == 0)
    {
        fail("skin_object_unregistered");
        return;
    }

    if (!fillPalette(parent, boneCount, candidate.palette))
    {
        fail("skin_palette_not_finite");
        return;
    }
    const vk_skin::Geometry* geometry = geometryFor(replica);
    if (!geometry)
        return; // geometryFor already failed the producer

    const shared_str modelName = visual->getDebugName();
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
        return;
    }
    if (cordon_model::armed())
    {
        const cordon_model_align::SkinKey key{
            candidate.object, candidate.lifetime,
            level_rigid::modelHash(candidate.model), candidate.child, geometry->hash};
        cordon_model::observeSkin(key, root, visual, skeleton, ssa, dist_sqr, replica.rows);
    }
}

enum class Commit { None, Ok, Failed };

// Closes the skin half of the view after the dynamic job has joined and the
// rigid stream finished: canonical order, validation, history (the sort comes
// BEFORE level_skin::History), accounting against the rigid multi count. Logs
// nothing; logRow() prints LEVELSKIN after the rigid rows. Main thread.
inline Commit finish(uint32_t rigidMulti)
{
    if (!g.frameOpen)
        return Commit::None;
    g.frameOpen = false;
    level_skin::Stream stream;
    vk_skin::Counters counters{};
    const uint32_t dev = g.collector.dev();
    if (const char* error = g.collector.finish(g.history, false, stream, counters))
    {
        fail(error);
        return Commit::Failed;
    }
    // The skin stream is paired with the rigid stream of the same view: every
    // multi-bone candidate the rigid producer counted must be one skin draw.
    if (counters.selected != rigidMulti)
    {
        fail("skin_rigid_multi_mismatch");
        return Commit::Failed;
    }
    g.committed.valid = true;
    g.committed.dev = dev;
    g.committed.counters = counters;
    g.committed.digest = level_skin::digest(stream);
    g.committed.keyDigest = level_skin::keyDigest(stream);
    g.committed.stream = std::move(stream);
    return Commit::Ok;
}

// One LEVELSKIN row per sampled (play >= 0) active view, directly after that
// view's LEVELRIGIDKEY row.
inline void logRow()
{
    if (!g.committed.valid || g.framePlay < 0)
        return;
    const Committed& c = g.committed;
    Msg("%s", vk_skin::skinLine(c.dev, c.counters.selected, vk_skin::historyCount(c.stream), c.digest, c.keyDigest).c_str());
}

// R4 control: compare what R4 really issued with the selected stream. The
// LEVELSKINISSUE digest follows the actual issue order, which can differ from
// the canonical order and between launches; the actual list is verified as a
// subset of the selection and never sorted. Called from cordon_rigid::
// commitControl after the rigid comparison. `observationToken` is the failure
// token of the closed observation (null when it is clean).
inline Commit commitIssued(uint32_t dev, const char* observationToken, const std::vector<vk_skin::IssueRow>& rows)
{
    if (!g.committed.valid || g.committed.dev != dev)
        return Commit::None;
    uint64_t hash = 0;
    const char* token = observationToken;
    if (!token)
        token = vk_skin::matchIssued(g.committed.stream, rows, hash);
    if (token)
    {
        Msg("%s", vk_skin::issueErrorLine(dev, token).c_str());
        fail(token);
        return Commit::Failed;
    }
    if (g.framePlay >= 0)
        Msg("%s", vk_skin::issueLine(dev, static_cast<uint32_t>(rows.size()), hash).c_str());
    return Commit::Ok;
}

// The committed stream for this device frame, for the R4 diagnostic view.
inline bool attach(level_skin::Stream& out, uint32_t dev)
{
    if (!g.committed.valid || g.committed.dev != dev || g.failed)
        return false;
    out = g.committed.stream;
    return true;
}
} // namespace cordon_skin
