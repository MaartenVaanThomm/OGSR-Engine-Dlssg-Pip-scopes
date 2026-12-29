#include "stdafx.h"
#include "../../Include/r5_diag_gate.h"

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
#include "../xrRenderPC_R4/r4_draw_capture.h"
#include "../xrRenderPC_R4/r4_casters.h"
#include "../xrRenderPC_R4/r4_density.h"
#include "../../xr_3da/xr_object.h" // CObject::ID for DYNINV, same as LightTrack
#include "../xrRenderPC_R4/r4_pass_inventory.h" // R4SORTINV view + draw totals
#include "../xrRenderPC_R4/level_live_bridge.h"
#include "../../Include/level_peaks.h"
#include "../xrRenderPC_R4/r4_rigid_issue.h" // N6 M1 independent R4 issue observer hooks
#include "../../Include/level_hand_identity.h" // N6 M3 player-hand identity (levelHandSlot)
#include "../../Include/level_object_lifetime.h" // N6 M1 gameplay object lifetime
#include "../xrRenderDX10/level_live_mode.h"
#include "FVisual.h"
#include "FSkinned.h" // N6 M1 rigid producer: CSkeletonX CPU replicas
#include "FTreeVisual.h"
#include "../xrRenderPC_R4/level_model_bridge.h" // N7 M1 D deferred animated model scratch
#include "../xrRenderPC_R4/level_model_harvest.h" // N7 M1 D model binding harvest (SkeletonX)
#include "../xrRenderPC_R4/level_preview_bridge.h"
#include "../xrRenderPC_R4/level_fog_plane.h"
#include "../xrRenderPC_R4/level_equipment_bridge.h" // N7 M4 B primary HUD equipment producer
#include "PipEyecup.h"
#include "../../Include/level_scope_depth.h"
#include "LightTrack.h" // N6 M2 corrective: CROS_impl::update_smooth parity
#include <cstdio>
#include <cstring>
#endif

#include "../../xr_3da/render.h"
#include "../../xr_3da/CustomHUD.h"
#include "../../xrGame/ImmersionReplay.h"

#include "FBasicVisual.h"
#include "HUDInitializer.h"

extern float psHUD_FOV;
extern float ps_r__LOD_k;

using namespace R_dsgraph;

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
void levelLiveConsiderItem(const _NormalItem& item, u32 pass)
{
    if (!item.pVisual)
    {
        level_live_bridge::fail("null_visual");
        return;
    }

    level_live::Candidate candidate{};
    candidate.levelStatic = item.pVisual->is_level_static;
    candidate.type = item.pVisual->Type;
    candidate.shaderId = item.pVisual->getLevelShaderId();
    candidate.pass = pass;
    candidate.lodId = -1;
    candidate.set = level_geometry::GeomSet::normal;
    candidate.triangleList = true;
    level_live_bridge::fillBinding(item.pVisual, candidate);

    if (Fvisual* mesh = smart_cast<Fvisual*>(item.pVisual))
    {
        if (mesh->rm_geom)
        {
            candidate.stride = mesh->rm_geom->vb_stride;
            candidate.baseVertex = mesh->vBase;
            candidate.vertexCount = mesh->vCount;
            candidate.firstIndex = mesh->iBase;
            if (mesh->dwPrimitives > (UINT32_MAX / 3u))
            {
                level_live_bridge::fail("index_count_overflow");
                return;
            }
            candidate.indexCount = mesh->dwPrimitives * 3u;
        }
    }
    level_live_bridge::consider(candidate);
}

void levelLiveConsiderProgressive(const _NormalItem& item)
{
    if (!item.pVisual)
    {
        level_live_bridge::fail("null_visual");
        return;
    }

    level_live::ProgressiveQuery query{};
    query.ssa = item.ssa;
    query.glodStart = r_ssaGLOD_start;
    query.glodEnd = r_ssaGLOD_end;
    query.lodK = ps_r__LOD_k;
    query.type = item.pVisual->Type;
    query.shaderId = item.pVisual->getLevelShaderId();
    if (Fvisual* mesh = smart_cast<Fvisual*>(item.pVisual))
    {
        if (mesh->rm_geom)
        {
            query.hasMesh = true;
            query.stride = mesh->rm_geom->vb_stride;
            query.baseVertex = mesh->vBase;
            query.indexBase = mesh->iBase;
        }
    }
    level_live_bridge::considerProgressive(item.pVisual, query);
}

// Foliage pass-0 harvest for one actual tree batch of the current shader.
// Same immediate-context gating as the normal items, same _TreeItem the
// instanced loop below renders, same skip_tree_branches decision, before any
// clear drops the batch. The visual pointer resolves through the loader map
// to its catalog id; geometry and the selected ST/PM window come from
// FTreeVisual (never an Fvisual cast) and are cross-checked against the
// level catalog in the bridge. Instance payloads copy the first 16
// FloraVertData floats of each entry in batch order, the same source
// DoRenderInstanced memcpys, so the recorded data stays stable.
void levelLiveConsiderTree(u32 context, const _TreeItem& tree, const bool skip_tree_branches,
    const level_pip_wind::Binding& treeWind)
{
    if (!level_live_bridge::collecting())
        return;

    if (!tree.pVisual)
    {
        level_live_bridge::fail("null_visual");
        return;
    }
    if (skip_tree_branches && tree.pVisual->GetShaderFlags(SE_R2_SHADOW).bTreeBranch)
        return;

    FTreeVisual* treeVisual = smart_cast<FTreeVisual*>(tree.pVisual);
    if (!treeVisual)
    {
        level_live_bridge::fail("tree_visual_cast_failed");
        return;
    }

    level_live_bridge::TreeCandidate candidate{};
    candidate.key = treeVisual;
    candidate.type = tree.pVisual->Type;
    candidate.shaderId = tree.pVisual->getLevelShaderId();
    candidate.geom = treeVisual->tree_geom;
    treeVisual->treeSelection(context, candidate.selection);

    candidate.instances.reserve(tree.data.size());
    for (const FloraVertData* instance : tree.data)
    {
        if (!instance)
        {
            level_live_bridge::fail("null_tree_instance");
            return;
        }
        level_view::TreeInstance payload{};
        std::memcpy(payload.data, instance->data, sizeof(payload.data));
        candidate.instances.push_back(payload);
    }
    level_live_bridge::considerTree(std::move(candidate), treeWind);
}

// N7 M1 deferred static material of one pass-0 static group: the L_material
// word this group's own SPass feeds CBackend::apply_lmaterial - the stage-0
// sbase texture's m_material through the same (m_material+.5f)/4.f mapping,
// with the pinned exact original-shader overrides: 0.15f for
// deffer_base_aref_bump-hq and 0.95f for the six deffer terrain variants.
// Read-only inspection of the pass resources:
// the real PS cName and the live texture object are
// read, nothing is loaded, bound or uploaded, and no D3D11 call is made. The
// pinned observation of 1364 sampled groups holds exactly one stage-0 entry
// per group; a missing or ambiguous resource, an unsupported shader family
// or an out-of-range word fails the view through the live bridge.
//
// Bounded LEVELGBPASS diagnostics, armed deferred and immediate thread only
// (the single call site below is guarded on both): one row per exact terrain
// variant's first accepted occurrence, at most one per variant per run, and
// one row per rejected PS name right before the view fails. Each row carries
// Device.dwFrame, the PS name (precision-limited %.120s), the actual sbase m_material and the chosen
// word, or the failure reason when rejected. No pointer is retained or
// printed; the flags below are touched only by the immediate thread.
bool g_levelStaticTerrainLogged[level_view::kStaticMaterialTerrainCount] = {};
float levelLiveStaticMaterial(SPass* pass)
{
    if (!pass)
    {
        level_live_bridge::refuseStaticGroup("static_material_pass_missing");
        return 0.f;
    }

    STextureList* textures = pass->T._get();
    if (!textures)
    {
        level_live_bridge::refuseStaticGroup("static_material_texture_list_missing");
        return 0.f;
    }
    CTexture* sbase = nullptr;
    bool sawStage0 = false;
    for (const auto& entry : *textures)
    {
        if (entry.first != 0)
            continue;
        if (sawStage0)
        {
            level_live_bridge::refuseStaticGroup("static_material_stage0_ambiguous");
            return 0.f;
        }
        sawStage0 = true;
        sbase = entry.second._get();
    }
    // A null stage-0 texture fails even when a valid duplicate follows: the
    // duplicate above already made the list ambiguous.
    if (!sawStage0 || !sbase)
    {
        level_live_bridge::refuseStaticGroup("static_material_stage0_missing");
        return 0.f;
    }

    const auto* ps = pass->ps._get();
    const char* psName = ps ? ps->cName.c_str() : nullptr;
    if (!psName || !*psName)
    {
        level_live_bridge::refuseStaticGroup("static_material_ps_missing");
        return 0.f;
    }

    float material = 0.f;
    std::string error;
    if (!level_view::selectStaticMaterial(psName, sbase->m_material, material, error))
    {
        const char* reason = error.empty() ? "static_material_select_failed" : error.c_str();
        // Rejected PS name: one bounded LEVELGBPASS row before the view
        // fails, with the frame, the name, the actual sbase m_material and
        // the failure reason.
        Msg("LEVELGBPASS %u %.120s %f rejected %s", Device.dwFrame, psName, sbase->m_material, reason);
        level_live_bridge::refuseStaticGroup(reason);
        return 0.f;
    }
    // First accepted occurrence of each exact terrain variant: one bounded
    // LEVELGBPASS row with the frame, the PS name, the actual sbase
    // m_material and the chosen pinned word.
    const int terrain = level_view::staticMaterialTerrainIndex(psName);
    if (terrain >= 0 && !g_levelStaticTerrainLogged[terrain])
    {
        g_levelStaticTerrainLogged[terrain] = true;
        Msg("LEVELGBPASS %u %.120s %f chosen %f", Device.dwFrame, psName, sbase->m_material, material);
    }
    return material;
}

namespace {
// [N6 M1] -level_rigid producer, one pass-0 dynamic item of the immediate view.
// The candidate is classified by the actual visual type and render mode, never
// by its name. Only the CPU replicas kept by the loader are read: the whole
// local-space single-bone vertex block and the duplicated u16 index buffer.
// The world matrix is the one CSkeletonX::_Render composes for RM_SINGLE, and
// the range is the one Render selects for this LOD. Anything that does not fit
// the frozen stream contract fails the view; nothing is skipped silently.
void levelRigidConsiderItem(const _MatrixItem& item, float lod)
{
    if (!item.pVisual)
    {
        level_rigid_bridge::refuse("null_visual");
        return;
    }

    const u32 type = item.pVisual->Type;
    const bool skeletonType = type == MT_SKELETON_GEOMDEF_PM || type == MT_SKELETON_GEOMDEF_ST;
    CSkeletonX* skeleton = skeletonType ? dynamic_cast<CSkeletonX*>(item.pVisual) : nullptr;
    if (skeletonType && !skeleton)
    {
        level_rigid_bridge::refuse("rigid_skeleton_cast_failed");
        return;
    }

    level_rigid_bridge::Candidate candidate{};
    if (!skeleton)
    {
        candidate.kind = level_rigid_bridge::Kind::Other;
        level_rigid_bridge::consider(candidate);
        return;
    }
    if (!skeleton->rigidSingle())
    {
        candidate.kind = level_rigid_bridge::Kind::Multi;
        level_rigid_bridge::consider(candidate);
        return;
    }

    candidate.kind = level_rigid_bridge::Kind::Single;
    CKinematics* parent = skeleton->rigidParent();
    if (!parent)
    {
        level_rigid_bridge::refuse("rigid_parent_missing");
        return;
    }
    const u32 bone = skeleton->rigidBone();
    if (bone >= parent->LL_BoneCount())
    {
        level_rigid_bridge::refuse("rigid_bone_out_of_range");
        return;
    }
    Fmatrix world;
    world.mul_43(item.Matrix, parent->LL_GetTransform_R(u16(bone)));
    std::memcpy(candidate.world, &world, sizeof(candidate.world));

    Fvisual* mesh = smart_cast<Fvisual*>(item.pVisual);
    if (!mesh)
    {
        level_rigid_bridge::refuse("rigid_mesh_missing");
        return;
    }
    // Skeleton parts are never placed in a shared index buffer: the actual
    // call starts at index 0 (ST) or at the PM window offset.
    if (mesh->iBase != 0)
    {
        level_rigid_bridge::refuse("rigid_index_base");
        return;
    }
    u32 rows = 0;
    const vertBoned1W* vertices = skeleton->rigidVertices1W(rows);
    if (!vertices || rows == 0 || rows != mesh->vCount)
    {
        level_rigid_bridge::refuse("rigid_vertex_replica_mismatch");
        return;
    }
    u32 indices = 0;
    const u16* index = skeleton->rigidIndices(indices);
    if (!index || indices != mesh->iCount || indices < 3)
    {
        level_rigid_bridge::refuse("rigid_index_replica_mismatch");
        return;
    }
    candidate.vb = vertices;
    candidate.vbRows = rows;
    candidate.ib = index;
    candidate.ibCount = indices;

    if (type == MT_SKELETON_GEOMDEF_PM)
    {
        CSkeletonX_PM* pm = dynamic_cast<CSkeletonX_PM*>(item.pVisual);
        if (!pm)
        {
            level_rigid_bridge::refuse("rigid_pm_cast_failed");
            return;
        }
        u32 numVerts = 0, offset = 0, numTris = 0;
        if (!pm->rigidWindow(lod, numVerts, offset, numTris))
        {
            level_rigid_bridge::refuse("rigid_window_missing");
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

    const CObject* object = item.pObject ? smart_cast<CObject*>(item.pObject) : nullptr;
    if (!object)
    {
        level_rigid_bridge::refuse("rigid_object_missing");
        return;
    }
    candidate.object = object->ID();
    candidate.lifetime = levelObjectLifetime(object);
    if (candidate.lifetime == 0)
    {
        level_rigid_bridge::refuse("rigid_object_unregistered");
        return;
    }

    shared_str modelName = item.pVisual->getDebugName();
    candidate.model = modelName.c_str();
    candidate.child = skeleton->rigidChild();
    candidate.bone = bone;
    level_rigid_bridge::consider(candidate);
}

// [N6 M2] -level_skin producer, one pass-0 dynamic item of the immediate view.
// Offers exactly the non-RM_SINGLE skeletons of the same M1 selection: same
// type test, same render-mode test, same CPU replicas, and the same index
// window CSkeletonX::_Render passes for this LOD. RM_SINGLE parts stay with the
// rigid producer, every other skeleton is packed by the bridge, and a mode the
// paired 1B..4B profile cannot represent fails the view loudly instead of
// being skipped.
void levelSkinConsiderItem(const _MatrixItem& item, float lod)
{
    if (!level_skin_bridge::collecting())
        return;

    if (!item.pVisual)
    {
        level_skin_bridge::refuse("null_visual");
        return;
    }

    const u32 type = item.pVisual->Type;
    const bool skeletonType = type == MT_SKELETON_GEOMDEF_PM || type == MT_SKELETON_GEOMDEF_ST;
    if (!skeletonType)
        return;

    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(item.pVisual);
    if (!skeleton)
    {
        level_skin_bridge::refuse("skin_skeleton_cast_failed");
        return;
    }
    if (skeleton->rigidSingle())
        return;

    CKinematics* parent = skeleton->rigidParent();
    if (!parent)
    {
        level_skin_bridge::refuse("skin_parent_missing");
        return;
    }
    Fvisual* mesh = smart_cast<Fvisual*>(item.pVisual);
    if (!mesh)
    {
        level_skin_bridge::refuse("skin_mesh_missing");
        return;
    }
    // The actual call starts at index 0 (ST) or at the PM window offset; a
    // skeleton part is never placed in a shared index buffer.
    if (mesh->iBase != 0)
    {
        level_skin_bridge::refuse("skin_index_base");
        return;
    }

    const u32 influences = skeleton->skinInfluences();
    const u32 boneCount = skeleton->skinBones();
    if (influences == 0 || boneCount == 0)
    {
        // RM_SKINNING_SOFT and any other non-hardware mode cannot be expressed
        // by the paired profile: fail closed instead of dropping the part.
        level_skin_bridge::refuse("skin_mode_unsupported");
        return;
    }

    CSkeletonX::SSkinReplica replica;
    if (!skeleton->skinReplica(replica))
    {
        level_skin_bridge::refuse("skin_replica_missing");
        return;
    }
    if (replica.rows != mesh->vCount)
    {
        level_skin_bridge::refuse("skin_vertex_replica_mismatch");
        return;
    }
    if (replica.indexCount != mesh->iCount)
    {
        level_skin_bridge::refuse("skin_index_replica_mismatch");
        return;
    }

    level_skin_bridge::Candidate candidate{};
    if (type == MT_SKELETON_GEOMDEF_PM)
    {
        CSkeletonX_PM* pm = dynamic_cast<CSkeletonX_PM*>(item.pVisual);
        if (!pm)
        {
            level_skin_bridge::refuse("skin_pm_cast_failed");
            return;
        }
        u32 numVerts = 0, offset = 0, numTris = 0;
        if (!pm->rigidWindow(lod, numVerts, offset, numTris))
        {
            level_skin_bridge::refuse("skin_window_missing");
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
            level_skin_bridge::refuse("skin_index_count_overflow");
            return;
        }
        candidate.vertices = mesh->vCount;
        candidate.first = 0;
        candidate.count = mesh->dwPrimitives * 3u;
    }

    const CObject* object = item.pObject ? smart_cast<CObject*>(item.pObject) : nullptr;
    if (!object)
    {
        level_skin_bridge::refuse("skin_object_missing");
        return;
    }
    candidate.object = object->ID();
    candidate.lifetime = levelObjectLifetime(object);
    if (candidate.lifetime == 0)
    {
        level_skin_bridge::refuse("skin_object_unregistered");
        return;
    }

    shared_str modelName = item.pVisual->getDebugName();
    candidate.model = modelName.c_str();
    candidate.child = skeleton->rigidChild();
    std::memcpy(candidate.world, &item.Matrix, sizeof(candidate.world));
    candidate.influences = influences;
    candidate.boneCount = boneCount;
    candidate.parentBones = parent->LL_BoneCount();
    candidate.parent = parent;
    candidate.replica = std::move(replica);
    level_skin_bridge::consider(std::move(candidate));
}
} // namespace
#endif

void R_dsgraph_structure::r_dsgraph_render_graph_static(const u32 _priority, const bool skip_tree_branches)
{
    Device.Statistic->RenderDUMP.Begin();

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
    // Immediate context before the native-live decision and before any producer
    // call. Deferred shadow workers keep the original draws and never touch it.
    bool nativeLiveStatic = false;
    if (context_id == CHW::IMM_CTX_ID)
        nativeLiveStatic = r5::liveStaticMode() && _priority == 0 && phase == CRender::PHASE_NORMAL;
#else
    constexpr bool nativeLiveStatic = false;
#endif

    if (!nativeLiveStatic)
        cmd_list.set_xform_world(Fidentity);

    // **************************************************** NORMAL
    {
        ZoneScopedN("dsgraph_render_static");

        PIX_EVENT_CTX(cmd_list, dsgraph_render_static);

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
        // Immediate context first: deferred shadow graphs overlap this call and must not
        // read the live producer or reject its scope.
        if (context_id == CHW::IMM_CTX_ID &&
            level_live_bridge::collecting() &&
            (_priority != 0 || phase != CRender::PHASE_NORMAL))
            level_live_bridge::rejectScope();
#endif

        // Render several passes
        for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass)
        {
            auto& map = mapNormalPasses[_priority][iPass];

            if (map.empty())
                continue;

            ID3DState* state{};
            STextureList* textures{};

            normalSorted.reserve(map.size());
            for (auto it = map.cbegin(); it != map.cend(); ++it)
            {
                normalSorted.push_back(it);
            }

            if (ImmersionReplay::ReferenceActive())
            {
                // Reference recording needs a repeatable pass order. Equal ssa
                // falls back to build creation order, never to map (pointer)
                // order. The default path below is unchanged.
                std::ranges::sort(normalSorted, [](const auto& a, const auto& b) {
                    if (a->second.ssa > b->second.ssa)
                        return true;
                    if (b->second.ssa > a->second.ssa)
                        return false;
                    return a->second.refOrder < b->second.refOrder;
                });
            }
            else
                std::ranges::sort(normalSorted, [](const auto& a, const auto& b) { return a->second.ssa > b->second.ssa; });

            for (auto& it : normalSorted)
            {
                if (it->second.items->empty() && it->second.trees->empty())
                    continue;

                const mapNormalItems& items = it->second;
                auto& normal_items = *items.items;
                // sort by SSA before any per-batch D3D11 binding; same comparator, one sort
                std::ranges::sort(normal_items, [](const auto& lhs, const auto& rhs) {
                    return lhs.ssa > rhs.ssa;
                });

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                if (context_id == CHW::IMM_CTX_ID &&
                    level_live_bridge::collecting() &&
                    _priority == 0 && iPass == 0)
                {
                    // Deferred static materials bracket this group's harvest
                    // by the dense draw count: every draw appended below -
                    // normal items, progressive windows and tree batches -
                    // takes one material word from this group's own SPass.
                    const size_t staticMaterialFirst = level_live_bridge::state().draws.size();
                    for (const auto& item : normal_items)
                    {
                        if (!level_live_bridge::collecting())
                            break;
                        if (item.pVisual && item.pVisual->Type == MT_PROGRESSIVE)
                            levelLiveConsiderProgressive(item);
                        else
                            levelLiveConsiderItem(item, iPass);
                    }

                    if (nativeLiveStatic && level_live_bridge::staticMaterialActive() &&
                        staticMaterialFirst < level_live_bridge::state().draws.size() &&
                        level_live_bridge::staticArefRequested(RImplementation.IsRenderingPipScope(), true))
                    {
                        level_live_bridge::considerStaticAref(staticMaterialFirst, it->first);
                    }

                    // Foliage: the actual tree batches of this shader join
                    // the view right after its normal items, in the same
                    // container order the instanced loop below renders,
                    // before the native-live clear drops the batch.
                    if (level_live_bridge::foliageActive() && !items.trees->empty())
                    {
                        const auto treeWind = level_live_bridge::treeWindRequested(
                                RImplementation.IsRenderingPipScope(),
                                level_live_bridge::staticMaterialActive(), true)
                            ? level_live_bridge::captureTreeWind(it->first)
                            : level_pip_wind::Binding{};
                        for (const auto& tree : *items.trees)
                        {
                            if (!level_live_bridge::collecting())
                                break;
                            levelLiveConsiderTree(context_id, tree.second, skip_tree_branches, treeWind);
                        }
                    }


                    // N7 M1 deferred: one L_material word per draw this group
                    // just accepted, only when the accepted range is nonempty
                    // and the -level_deferred arm is live. Read-only SPass
                    // inspection before the native bypass; a failure or a
                    // range that stayed empty appends nothing.
                    if (level_live_bridge::staticMaterialActive() &&
                        level_live_bridge::state().draws.size() > staticMaterialFirst)
                    {
                        const float material = levelLiveStaticMaterial(it->first);
                        if (level_live_bridge::collecting())
                            level_live_bridge::considerStaticMaterial(staticMaterialFirst, material);
                    }

                    // N7 M1 deferred gloss: one gloss binding per draw this
                    // group just accepted, from this group's own SPass through
                    // level_gloss_loader::bind, alongside the material words
                    // above. Same arm, same accepted range; an unknown PS, a
                    // null or duplicate required stage or a missing image
                    // fails the view closed, and a range that stayed empty
                    // appends nothing.
                    if (level_live_bridge::staticMaterialActive() &&
                        level_live_bridge::state().draws.size() > staticMaterialFirst)
                    {
                        level_gloss::Binding gloss{};
                        if (!level_gloss_loader::bind(it->first, gloss))
                        {
                            // Include the actual failed variant in the tester log.
                            const SPass* pass = it->first;
                            const char* ps = pass && pass->ps._get() ? pass->ps->cName.c_str() : nullptr;
                            Msg("LEVELGLOSSREJECT %u ps=%.120s", Device.dwFrame, ps ? ps : "-");
                            level_live_bridge::refuseStaticGroup("static_gloss_bind_failed");
                        }
                        else if (level_live_bridge::collecting())
                            level_live_bridge::considerStaticGloss(staticMaterialFirst, gloss);
                    }
                    level_live_bridge::dropStaticGroup(staticMaterialFirst);
                }
#endif

                // Native live keeps the sort and the selection above, then drops
                // the batch. No D3D11 bind, shader, world matrix, visual Render
                // or tree/instance draw. Scratch is cleared even after a failure.
                if (nativeLiveStatic)
                {
                    items.items->clear();
                    items.trees->clear();
                    continue;
                }

                cmd_list.set_VS(it->first->vs);
                cmd_list.set_GS(it->first->gs);
                cmd_list.set_PS(it->first->ps);
                cmd_list.set_HS(it->first->hs);
                cmd_list.set_DS(it->first->ds);

                cmd_list.set_Constants(it->first->constants);
                if (it->first->state._get()->state != state)
                {
                    cmd_list.set_States(state = it->first->state._get()->state);
                }
                if (it->first->T._get() != textures)
                {
                    cmd_list.set_Textures(textures = it->first->T._get());
                    cmd_list.apply_lmaterial();
                }

                for (const auto& item : normal_items)
                {
                    const float lod = calcLOD(item.ssa);
                    cmd_list.lod.set_lod(lod);

                    {
                        ZoneScopedN("render_static_visual");

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                        if (r4density::active)
                            r4density::active->normal = item.pVisual->Type == MT_NORMAL;
                        // Deferred contexts must not alter immediate-context capture state.
                        if (context_id == CHW::IMM_CTX_ID) {
                            r4draw::leaf(item.pVisual, it->first, iPass, item.pVisual->Type == MT_NORMAL);
                            if (r4draw::boundsEnabled()) {
                                const vis_data& vis = item.pVisual->getVisData();
                                r4draw::leafBounds(vis.box.min.x, vis.box.min.y, vis.box.min.z,
                                    vis.box.max.x, vis.box.max.y, vis.box.max.z);
                            }
                        }
                        else
                            r4casters::leaf(context_id, item.pVisual, it->first, iPass, item.pVisual->Type == MT_NORMAL);
#endif
                        item.pVisual->Render(cmd_list, clampr(1.f - (1.f - lod) * ps_r__LOD_k, 0.01f, 1.f), phase != CRender::PHASE_NORMAL);
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                        if (context_id == CHW::IMM_CTX_ID)
                            r4draw::endLeaf();
                        else
                            r4casters::endLeaf(context_id);
                        if (r4density::active)
                            r4density::active->normal = false;
#endif
                    }
                }

                if (!items.trees->empty())
                {
                    cmd_list.set_c("benders_setup",
                                   Fvector4{ps_ssfx_int_grass_params_1.x, ps_ssfx_int_grass_params_1.y, ps_ssfx_int_grass_params_1.z,
                                            ps_r2_ls_flags_ext.test(R2FLAGEXT_SSFX_INTER_BRANCHES) ? ps_ssfx_grass_interactive.y : 0.f});

                    if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SSFX_INTER_BRANCHES))
                    {
                        static const shared_str benders_pos{"benders_pos"}, benders_pos_old{"benders_pos_old"};

                        Fvector4* c_grass{};
                        cmd_list.get_ConstantDirect(benders_pos, sizeof grass_shader_data.pos + sizeof grass_shader_data.dir, reinterpret_cast<void**>(&c_grass), nullptr, nullptr);
                        if (c_grass)
                        {
                            std::memcpy(c_grass, &grass_shader_data.pos, sizeof grass_shader_data.pos);
                            std::memcpy(c_grass + std::size(grass_shader_data.pos), &grass_shader_data.dir, sizeof grass_shader_data.dir);
                        }

                        Fvector4* b_pos_old{};
                        cmd_list.get_ConstantDirect(benders_pos_old, sizeof grass_shader_data_old.pos + sizeof grass_shader_data_old.dir, reinterpret_cast<void**>(&b_pos_old),
                                                    nullptr, nullptr);
                        if (b_pos_old)
                        {
                            std::memcpy(b_pos_old, &grass_shader_data_old.pos, sizeof grass_shader_data_old.pos);
                            std::memcpy(b_pos_old + std::size(grass_shader_data_old.pos), &grass_shader_data_old.dir, sizeof grass_shader_data_old.dir);
                        }
                    }

                    const float lod = 1.f; // fixed lod for shaders
                    cmd_list.lod.set_lod(lod);

                    for (const auto& tree : *items.trees)
                    {
                        {
                            ZoneScopedN("render_static_visual_trees");

                            if (skip_tree_branches && tree.second.pVisual->GetShaderFlags(SE_R2_SHADOW).bTreeBranch)
                                continue;

                            tree.second.pVisual->RenderInstanced(cmd_list, tree.second.data);
                        }
                    }
                }

                items.items->clear();
                items.trees->clear();
            }
            normalSorted.clear();
            map.clear();
        }
    }
}

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
namespace {
// Gameplay object id for DYNINV: the same smart_cast<CObject*> the render
// layer's LightTrack uses. Null, failed-cast and 0xFFFF ids report unknown.
unsigned gameplayObjectId(IRenderable* p) {
    if (!p)
        return r4dyninv::kUnknown;
    const CObject* o = smart_cast<CObject*>(p);
    if (!o || o->ID() == u16(-1))
        return r4dyninv::kUnknown;
    return o->ID();
}
}
#endif

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
// [N7 M1 D] -level_deferred animated model producer, one accepted dynamic
// draw. Grown around the rigid/skin consider calls on the actual priority-0
// pass-0 harvest, after the existing update_smooth and before the native
// continue: consumes the actual group SPass, the item visual and
// item.pObject->renderable.pROS - no extra renderable_ROS() call, no timing
// change, no R4 control change. rigidBefore/skinBefore are the bridge stream
// sizes taken before the consider calls: exactly one accepted draw grows its
// stream by one, so the authoritative replica row count comes from the
// just-appended draw (full replica, never a PM window count). Only with the
// deferred arm live; any missing data or invalid value fails the view loudly
// through the live bridge with a model_* token, never a substitute.
// harvestLod is the actual calcLOD(item.ssa) word computed for this item at
// the same harvest boundary; PN modes copy it with a row-major Device.mProject
// into the binding (hands use Device.mProject_hud in their own producer),
// never a combined VP, and every other mode keeps both words zero.
void levelModelFail(SPass* pass, const char* token)
{
    const SPS* ps = pass ? pass->ps._get() : nullptr;
    const char* name = (ps && ps->cName.c_str() && *ps->cName.c_str()) ? ps->cName.c_str() : "<noname>";
    Msg("LEVELMODELPASS %u %.120s %s", Device.dwFrame, name, token ? token : "unknown");
    level_live_bridge::fail(token);
}

// Interactive material fallback by GPT-6.3 Astra (Codex). Geometry is
// collected just before its binding, with no history update until commit.
// Never pop an earlier draw or continue with an inconsistent counter.
template<class State>
void levelModelBindingRejected(const char* family, SPass* pass, const char* error,
    State& state, size_t bindings, uint32_t& offered, uint64_t other = 0)
{
    if (!level_preview::discardUnbound(level_interactive::enabled(), state.stream.draws,
            bindings, state.selected, offered, other))
    {
        level_live_bridge::fail(error);
        return;
    }
    const auto* vs = pass ? pass->vs._get() : nullptr;
    const auto* ps = pass ? pass->ps._get() : nullptr;
    level_preview::omit(level_preview::Issue::DrawInput, family, error,
        vs ? vs->cName.c_str() : nullptr, ps ? ps->cName.c_str() : nullptr);
}

void levelModelConsiderDynamic(SPass* pass, const _MatrixItem& item, size_t rigidBefore, size_t skinBefore,
    float harvestLod)
{
    if (!level_lighting_bridge::active() || !level_lighting_bridge::state().deferred)
        return;
    if (level_live_bridge::state().failed || level_rigid_bridge::state().failed || level_skin_bridge::failed())
        return;
    const size_t rigidAfter = level_rigid_bridge::state().stream.draws.size();
    const size_t skinAfter = level_skin_bridge::state().stream.draws.size();
    const bool rigidAccepted = rigidAfter == rigidBefore + 1;
    const bool skinAccepted = !rigidAccepted && skinAfter == skinBefore + 1;
    if (!rigidAccepted && !skinAccepted)
        return;
    // In interactive native play the refused model takes its own draw with it.
    const auto refuseModel = [&](const char* token) {
        if (!level_recover::policy())
            levelModelFail(pass, token);
        else if (rigidAccepted)
        {
            auto& state = level_rigid_bridge::state();
            levelModelBindingRejected("rigid", pass, token, state, level_model_bridge::scratch().rigid.size(), state.total,
                static_cast<uint64_t>(state.multi) + state.other);
        }
        else
        {
            auto& state = level_skin_bridge::state();
            levelModelBindingRejected("skin", pass, token, state, level_model_bridge::scratch().skin.size(), state.offered);
        }
    };
    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(item.pVisual);
    if (!skeleton)
    {
        refuseModel("model_skeleton_cast_failed");
        return;
    }
    if (!item.pObject)
    {
        refuseModel("model_object_missing");
        return;
    }
    CROS_impl* lt = smart_cast<CROS_impl*>(item.pObject->renderable.pROS);
    if (!lt)
    {
        refuseModel("model_ros_missing");
        return;
    }
    level_model_surface::Binding binding{};
    const char* error = nullptr;
    if (rigidAccepted)
    {
        const level_rigid::Draw& draw = level_rigid_bridge::state().stream.draws.back();
        error = level_model_harvest::buildBinding(
            pass, skeleton, lt, false, static_cast<u32>(draw.vb.size()), harvestLod,
            &Device.mProject.m[0][0], binding, level_model_harvest::DrawLane::RigidWorld, item.pObject);
        if (error)
        {
            auto& state = level_rigid_bridge::state();
            levelModelBindingRejected("rigid", pass, error, state, level_model_bridge::scratch().rigid.size(), state.total,
                static_cast<uint64_t>(state.multi) + state.other);
            return;
        }
        if (binding.mode == level_model_surface::Mode::WorldLensDepth)
        {
            level_reticle::Params params{};
            params.pipParams = level_reticle_bridge::readLivePipParams();
            binding.hideMarked = params.pipParams.x > level_reticle::kFlagThreshold;
            if (params.pipParams.y > level_reticle::kFlagThreshold &&
                params.pipParams.w > level_reticle::kScaleThreshold)
            {
                params.eyecupCW = PipEyecup_GetConstant(PEC_C).w;
                params.eyecupFitZ = PipEyecup_GetConstant(PEC_T).z;
                binding.lensHoleScale = level_scope_depth::holeScale(params);
            }
        }
        if (!level_model_bridge::considerRigid(std::move(binding)))
            refuseModel("model_draw_limit");
        return;
    }
    const level_skin::Draw& draw = level_skin_bridge::state().stream.draws.back();
    if (!draw.geometry)
    {
        refuseModel("model_mesh_missing");
        return;
    }
    error = level_model_harvest::buildBinding(
        pass, skeleton, lt, false, static_cast<u32>(draw.geometry->vb.size()), harvestLod,
        &Device.mProject.m[0][0], binding, level_model_harvest::DrawLane::Default, item.pObject);
    if (error)
    {
        auto& state = level_skin_bridge::state();
        levelModelBindingRejected("skin", pass, error, state, level_model_bridge::scratch().skin.size(), state.offered);
        return;
    }
    if (!level_model_bridge::considerSkin(std::move(binding)))
        refuseModel("model_draw_limit");
}
#endif

void R_dsgraph_structure::r_dsgraph_render_graph_dynamic(u32 _priority)
{
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
    // [N6 M1] rigid producer. The harvest reads the same sorted list this loop
    // renders, in the same order, at priority 0, pass 0, phase NORMAL on the
    // immediate context. Native rigid mode renders nothing here: every D3D11
    // call of this graph, state sets included, is skipped and only the list is
    // harvested and cleared. The bypass follows the view request, not the
    // producer's health, so a failure can never fall back to D3D11. Control
    // mode renders the original graph and offers each pass-0 item to the
    // independent issue observer.
    // The context test comes first: deferred shadow workers short-circuit
    // before requested()/native()/control() are ever touched.
    const bool rigidRequest = context_id == CHW::IMM_CTX_ID && _priority == 0 && phase == CRender::PHASE_NORMAL &&
                              level_rigid_bridge::requested();
    const bool nativeRigid = rigidRequest && level_rigid_bridge::native();
    const bool rigidLeaf = rigidRequest && level_rigid_bridge::control();
    // [N6 M1 pilot] Reference recording: the rigid view (R4 control and
    // native alike) walks the dynamic pass maps in stable first-insertion
    // order instead of SPass* order, so both sides render the same group
    // sequence. Every other mode keeps the map order below.
    const bool rigidOrder = rigidRequest && ImmersionReplay::ReferenceActive();
#else
    constexpr bool rigidRequest = false;
    constexpr bool nativeRigid = false;
    constexpr bool rigidLeaf = false;
    constexpr bool rigidOrder = false;
#endif

    // **************************************************** MATRIX
    // Perform sorting based on ScreenSpaceArea
    // Sorting by SSA and changes minimizations
    {
        ZoneScopedN("dsgraph_render_dynamic");

        PIX_EVENT_CTX(cmd_list, dsgraph_render_dynamic);

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
        // Pointer scratch for rigidOrder; never filled outside those passes.
        xr_vector<const mapMatrix_T::value_type*> rigidGroupOrder;
#endif

        // Render several passes
        for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass)
        {
            auto& map = mapMatrixPasses[_priority][iPass];

            ID3DState* state{};
            STextureList* textures{};

            // Candidates are the pass-0 list only; higher passes never join.
            const bool harvestPass = rigidRequest && iPass == 0;

            const auto renderGroup = [&](const mapMatrix_T::value_type& it)
            {
                if (it.second.items->empty())
                    return;

                // cmd_list.set_Pass(it->first);

                if (!nativeRigid)
                {
                    cmd_list.set_VS(it.first->vs);
                    cmd_list.set_GS(it.first->gs);
                    cmd_list.set_PS(it.first->ps);
                    cmd_list.set_HS(it.first->hs);
                    cmd_list.set_DS(it.first->ds);

                    cmd_list.set_Constants(it.first->constants);
                    if (it.first->state._get()->state != state)
                    {
                        cmd_list.set_States(state = it.first->state._get()->state);
                    }
                    if (it.first->T._get() != textures)
                    {
                        cmd_list.set_Textures(textures = it.first->T._get());
                        cmd_list.apply_lmaterial();
                    }
                }

                const mapMatrixItems& items = it.second;
                // Keep per-object CPU updates even when an interactive material
                // is outside the native preview. By GPT-6.3 Astra (Codex).
                bool collectGroup = harvestPass;
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                if (harvestPass && nativeRigid && level_lighting_bridge::state().deferred &&
                    level_model_harvest::skipUnsupportedWorldPass(it.first))
                    collectGroup = false;
#endif
                for (auto& item : *items.items)
                {
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                    size_t modelRigidDraws = 0;
                    size_t modelSkinDraws = 0;
                    float harvestLod = 0.f;
                    if (collectGroup)
                    {
                        harvestLod = calcLOD(item.ssa);
                        modelRigidDraws = level_rigid_bridge::state().stream.draws.size();
                        modelSkinDraws = level_skin_bridge::state().stream.draws.size();
                        levelRigidConsiderItem(item, harvestLod);
                        levelSkinConsiderItem(item, harvestLod);
                    }
#endif
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                    // [N6 M2 corrective experiment] The control path below calls
                    // CRender::apply_object (r4.h) for this item and every pass;
                    // on a main-phase item that runs CROS_impl::update_smooth(O).
                    // smart_update -> update -> calc_sun_value ->
                    // ObjectSpace.RayTest(rqtBoth) then queries dynamic collide
                    // forms on the main thread and can reach
                    // CCF_Skeleton::Calculate -> BuildState, which invalidates
                    // and recalculates bones, so this CPU work is gameplay
                    // observable. The native bypass skips the whole control
                    // path and with it that per-frame update. Restore only the
                    // update at the same per-item boundary, in all passes, and
                    // only while a -level_skin view is requested. The null,
                    // renderable_ROS and smart_cast guard mirror apply_object;
                    // no D3D11 call, state, backend or cmd_list use, and the
                    // non-skin native rigid path is unchanged.
                    if (nativeRigid && level_skin_bridge::requested() && item.pObject)
                    {
                        if (IRender_ObjectSpecific* ros = item.pObject->renderable_ROS())
                        {
                            if (CROS_impl* lt = smart_cast<CROS_impl*>(ros))
                                lt->update_smooth(item.pObject);
                        }
                    }
#endif
                    // [N7 M1 D] deferred animated models: one binding per draw
                    // the rigid/skin producers just accepted above, after the
                    // existing update_smooth and before the native continue.
                    if (collectGroup)
                        levelModelConsiderDynamic(it.first, item, modelRigidDraws, modelSkinDraws,
                            harvestLod);
                    if (nativeRigid)
                        continue;

                    cmd_list.set_xform_world(item.Matrix);
                    RImplementation.apply_object(cmd_list, item.pObject, phase == CRender::PHASE_NORMAL);
                    cmd_list.apply_lmaterial();

                    const float lod = calcLOD(item.ssa);
                    cmd_list.lod.set_lod(lod);
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                    // Narrow dynamic bracket: lets the R4DRAW/R4CAST hooks attach
                    // stable identity (object, type, model, material, pass, LOD,
                    // transform) to the actual submission. The object id uses the
                    // same smart_cast<CObject*> the render layer's LightTrack uses.
                    // Classifications are untouched (no leaf/endLeaf here).
                    // r4level::active, not levelInventory(): that parses the command
                    // line, which is unsafe on deferred worker threads.
                    const bool dynInv = r4level::active;
                    r4dyninv::Begin dynBegin;
                    if (dynInv) {
                        const shared_str dynModel = item.pVisual->getDebugName();
                        dynBegin.object = gameplayObjectId(item.pObject);
                        dynBegin.type = item.pVisual->Type;
                        dynBegin.model = dynModel.c_str();
                        dynBegin.material = item.pVisual->getLevelShaderId();
                        dynBegin.pass = iPass;
                        dynBegin.lod = lod;
                        dynBegin.matrix16 = reinterpret_cast<const float*>(&item.Matrix);
                        if (context_id == CHW::IMM_CTX_ID)
                            r4draw::dynamicLeaf(dynBegin);
                        else
                            r4casters::dynamicLeaf(context_id, dynBegin);
                    }
                    // [N6 M1] independent issue observer bracket, pass 0 only.
                    if (rigidLeaf)
                        r4rigid::leaf(item.pObject, item.pVisual);
#endif
                    item.pVisual->Render(cmd_list, lod, phase != CRender::PHASE_NORMAL);
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                    if (rigidLeaf)
                        r4rigid::endLeaf();
                    if (dynInv) {
                        if (context_id == CHW::IMM_CTX_ID)
                            r4draw::endDynamicLeaf();
                        else
                            r4casters::endDynamicLeaf(context_id);
                    }
#endif
                }
                items.items->clear();
            };

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
            if (rigidOrder)
            {
                // Stable first-insertion order for the rigid reference view:
                // sort pointers to the map entries, no copy and no ownership
                // change, and keep the grouping as is.
                rigidGroupOrder.clear();
                rigidGroupOrder.reserve(map.size());
                for (const auto& it : map)
                    rigidGroupOrder.push_back(&it);
                std::ranges::sort(rigidGroupOrder, [](const auto* lhs, const auto* rhs) {
                    return lhs->second.refOrder < rhs->second.refOrder;
                });
                for (const auto* it : rigidGroupOrder)
                    renderGroup(*it);
                rigidGroupOrder.clear();
            }
            else
#endif
            {
                for (const auto& it : map)
                    renderGroup(it);
            }
            map.clear();
        }
    }

    Device.Statistic->RenderDUMP.End();
}

void R_dsgraph_structure::r_dsgraph_render_graph(const u32 _priority, const bool skip_tree_branches)
{    
    PIX_EVENT_CTX(cmd_list, dsgraph_render_graph);

    r_dsgraph_render_graph_static(_priority, skip_tree_branches);
    r_dsgraph_render_graph_dynamic(_priority);
}

namespace
{
template <class T>
void render_item(u32 context_id, const T& item)
{
    auto& dsgraph = RImplementation.get_context(context_id);

    dxRender_Visual* V = item.second.pVisual;
    VERIFY(V && V->shader._get());

    dsgraph.cmd_list.set_Element(item.second.se);

    dsgraph.cmd_list.set_xform_world(item.second.Matrix);
    RImplementation.apply_object(dsgraph.cmd_list, item.second.pObject, dsgraph.phase == CRender::PHASE_NORMAL);
    dsgraph.cmd_list.apply_lmaterial();

    // Change culling mode if HUD meshes were flipped
    // if (cullMode != CULL_NONE)
    //{
    //     cmd_list.set_CullMode(cullMode == CULL_CW ? CULL_CCW : CULL_CW);
    // }

    const float lod = calcLOD(item.first);
    dsgraph.cmd_list.lod.set_lod(lod); // !!!
    V->Render(dsgraph.cmd_list, lod, dsgraph.phase != CRender::PHASE_NORMAL);
}

template <class T>
ICF void sort_front_to_back_render_and_clean(u32 context_id, T& vec)
{
    vec.traverse_left_right(context_id, render_item);
    vec.clear();
}

template <class T>
ICF void sort_back_to_front_render_and_clean(u32 context_id, T& vec)
{
    vec.traverse_right_left(context_id, render_item);
    vec.clear();
}

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
// R4SORTINV tracing state. Set only around the two traversals in
// r_dsgraph_render_sorted (strict-sorted geoms) on active R4 frames; the
// traversal callback cannot carry extra parameters, so the state is
// thread_local and is never touched on the inactive path.
thread_local const char* sortInvScope = nullptr;
thread_local unsigned sortInvOrd = 0;

const char* sortInvView(unsigned v) { return v == r4pass::kMain ? "main" : v == r4pass::kPip ? "pip" : "frame"; }

// Traced render_item for sort_back_to_front_render_and_clean_tagged below:
// emits one R4SORTINV line per item in traversal (render) order, then renders
// exactly as render_item. Gate reads only (no init): zero cost otherwise.
template <class T>
void render_item_sortinv(u32 context_id, const T& item) {
    bool trace = sortInvScope && r4pass::active() && r4level::active;
    unsigned view = r4pass::kFrame, before = 0;
    if (trace) {
        view = r4pass::st().view.load(std::memory_order_relaxed);
        if (context_id < r4pass::kMaxCtx)
            before = r4pass::st().total[view][context_id].load(std::memory_order_relaxed);
        else
            trace = false;
    }
    render_item(context_id, item);
    if (!trace)
        return;
    const unsigned after = r4pass::st().total[view][context_id].load(std::memory_order_relaxed);
    dxRender_Visual* const visual = item.second.pVisual;
    char typeTok[16], objTok[16], drawsTok[16];
    if (visual)
        std::snprintf(typeTok, sizeof typeTok, "%u", visual->Type);
    else
        std::strcpy(typeTok, "unknown");
    const unsigned obj = gameplayObjectId(item.second.pObject);
    if (obj == r4dyninv::kUnknown)
        std::strcpy(objTok, "unknown");
    else
        std::snprintf(objTok, sizeof objTok, "%u", obj);
    std::snprintf(drawsTok, sizeof drawsTok, "%u", after - before);
    const char* model = "unknown";
    shared_str modelName;
    if (visual) {
        modelName = visual->getDebugName();
        if (modelName.c_str() && *modelName.c_str())
            model = modelName.c_str();
    }
    // position: visual world-matrix translation; key: traversal sort key as
    // stored; draws: backend Render calls issued while rendering this item.
    Msg("R4SORTINV item %s %s %u %u %u %s %s %.9g %.3f %.3f %.3f %s %.63s",
        sortInvScope, sortInvView(view), Device.dwFrame, context_id, sortInvOrd,
        typeTok, objTok, item.first,
        item.second.Matrix.c.x, item.second.Matrix.c.y, item.second.Matrix.c.z,
        drawsTok, model);
    ++sortInvOrd;
}

template <class T>
ICF void sort_back_to_front_render_and_clean_tagged(u32 context_id, T& vec, const char* scope) {
    if (!r4pass::active() || !r4level::active) {
        sort_back_to_front_render_and_clean(context_id, vec);
        return;
    }
    sortInvScope = scope;
    sortInvOrd = 0;
    vec.traverse_right_left(context_id, render_item_sortinv);
    vec.clear();
    sortInvScope = nullptr;
}
#endif

void render_large_map(const u32 context_id, mapSortedLarge_T& map)
{
    auto& dsgraph = RImplementation.get_context(context_id);

    ID3DState* state{};
    STextureList* textures{};

    for (const auto& it : map)
    {
        if (it.second.items->empty())
            continue;

        // cmd_list.set_Pass(it->first);

        dsgraph.cmd_list.set_VS(it.first->vs);
        dsgraph.cmd_list.set_GS(it.first->gs);
        dsgraph.cmd_list.set_PS(it.first->ps);
        dsgraph.cmd_list.set_HS(it.first->hs);
        dsgraph.cmd_list.set_DS(it.first->ds);

        dsgraph.cmd_list.set_Constants(it.first->constants);
        if (it.first->state._get()->state != state)
        {
            dsgraph.cmd_list.set_States(state = it.first->state._get()->state);
        }
        if (it.first->T._get() != textures)
        {
            dsgraph.cmd_list.set_Textures(textures = it.first->T._get());
            dsgraph.cmd_list.apply_lmaterial();
        }

        const mapMatrixItems& items = it.second;
        for (auto& item : *items.items)
        {
            dsgraph.cmd_list.set_xform_world(item.Matrix);
            RImplementation.apply_object(dsgraph.cmd_list, item.pObject, dsgraph.phase == CRender::PHASE_NORMAL);
            dsgraph.cmd_list.apply_lmaterial();

            const float lod = calcLOD(item.ssa);
            dsgraph.cmd_list.lod.set_lod(lod);
            item.pVisual->Render(dsgraph.cmd_list, lod, dsgraph.phase != CRender::PHASE_NORMAL);
        }
        items.items->clear();
    }
    map.clear();
}
} // namespace

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
extern bool Is3dssZoomed;
namespace {
// [N6 M3] -level_hands producer, one item of the immediate main mapHUD in its
// real traverse_left_right order. Only a hardware skinned CSkeletonX part whose
// IKinematics parent is a live player hand (levelHandSlot slot 1/2 with a
// nonzero pair lifetime) belongs to the hands stream; every other HUD item,
// attached weapon parts included, is excluded from this milestone, never packed
// and never drawn here. An accepted leaf is packed from the same CPU replicas
// and palette rows the world skin producer reads, into this view's separate
// hands stream: source rows through the shared immutable geometry cache
// (level_skin_bridge::geometryForHands), the real current palette from the same
// LL_GetTransform_R fill_array uploads, the selected mesh window of the
// original calcLOD(item.first), and the real part matrix. Object identity is
// the hand slot in a namespace scoped to hands, so the two slot instances stay
// distinct even when two loads share one model name and one shared geometry.
bool levelHandsAcceptItem(const R_dsgraph::mapSorted_T::value_type& item, bool* omitted = nullptr)
{
    const auto refuse = [omitted](const char* token) -> bool {
        level_hands_bridge::State& refused = level_hands_bridge::state();
        if (level_recover::dropDraw("hands", token))
        {
            if (refused.offered > refused.selected)
                --refused.offered;
            if (omitted)
                *omitted = true;
            return false;
        }
        return (level_hands_bridge::fail(token), false);
    };
    if (!level_hands_bridge::collecting())
        return false;

    dxRender_Visual* V = item.second.pVisual;
    if (!V)
    {
        return refuse("null_visual");
    }

    const u32 type = V->Type;
    const bool skeletonType = type == MT_SKELETON_GEOMDEF_PM || type == MT_SKELETON_GEOMDEF_ST;
    if (!skeletonType)
        return false; // no animated arm leaf, nothing of this milestone
    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(V);
    if (!skeleton)
    {
        return refuse("hands_skeleton_cast_failed");
    }
    CKinematics* parent = skeleton->rigidParent();
    if (!parent)
        return false; // not a child of a skeleton model: never a hand
    // The frozen identity API takes the CKinematics parent behind the visual as
    // a const void*: the live pointer only, no name, mask or address.
    unsigned lifetime = 0;
    const unsigned slot = levelHandSlot(parent->dcast_RenderVisual(), lifetime);
    if (slot == 0 && lifetime == 0)
        return false; // not a registered player hand
    if (slot < 1u || slot > 2u || lifetime == 0)
    {
        return refuse("hands_identity_malformed");
    }

    // Paired 1B..4B profile only: a registered hand leaf that this profile
    // cannot express fails the view instead of being dropped or approximated.
    // Single-bone hand parts (exoskeleton arms) are drawn natively as a
    // one-bone palette over the retained 1W replica; hybrid keeps refusing.
    const bool rigid = skeleton->rigidSingle();
    if (rigid && !HW.nativeOnly)
    {
        return refuse("hands_single_bone_part");
    }
    Fvisual* mesh = smart_cast<Fvisual*>(V);
    if (!mesh)
    {
        return refuse("hands_mesh_missing");
    }
    // The actual call starts at index 0 (ST) or at the PM window offset; a
    // skeleton part is never placed in a shared index buffer.
    if (mesh->iBase != 0)
    {
        return refuse("hands_index_base");
    }
    const u32 influences = rigid ? 1u : skeleton->skinInfluences();
    const u32 boneCount = rigid ? 1u : skeleton->skinBones();
    if (influences == 0u || boneCount == 0u)
    {
        return refuse("hands_mode_unsupported");
    }
    if (boneCount > level_skin_bridge::kMaxBones)
    {
        return refuse("hands_bone_count");
    }
    CSkeletonX::SSkinReplica replica;
    if (rigid)
    {
        replica.rows = mesh->vCount;
        replica.indexCount = mesh->iCount;
    }
    else if (!skeleton->skinReplica(replica))
    {
        return refuse("hands_replica_missing");
    }
    if (replica.rows != mesh->vCount)
    {
        return refuse("hands_vertex_replica_mismatch");
    }
    if (replica.indexCount != mesh->iCount)
    {
        return refuse("hands_index_replica_mismatch");
    }

    level_skin_bridge::Candidate candidate{};
    const float lod = calcLOD(item.first); // the original HUD pass LOD
    if (type == MT_SKELETON_GEOMDEF_PM)
    {
        CSkeletonX_PM* pm = dynamic_cast<CSkeletonX_PM*>(V);
        if (!pm)
        {
            return refuse("hands_pm_cast_failed");
        }
        u32 numVerts = 0, offset = 0, numTris = 0;
        if (!pm->rigidWindow(lod, numVerts, offset, numTris))
        {
            return refuse("hands_window_missing");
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
            return refuse("hands_index_count_overflow");
        }
        candidate.vertices = mesh->vCount;
        candidate.first = 0;
        candidate.count = mesh->dwPrimitives * 3u;
    }

    if (candidate.vertices == 0u || candidate.vertices > replica.rows)
    {
        return refuse("hands_vertex_range");
    }
    if (candidate.count == 0u || (candidate.count % 3u) != 0u)
    {
        return refuse("hands_index_count");
    }
    if (static_cast<uint64_t>(candidate.first) + candidate.count >
        static_cast<uint64_t>(replica.indexCount))
    {
        return refuse("hands_index_range");
    }

    candidate.object = slot;
    candidate.lifetime = lifetime;
    shared_str modelName = V->getDebugName();
    candidate.model = modelName.c_str();
    candidate.child = skeleton->rigidChild();
    std::memcpy(candidate.world, &item.second.Matrix, sizeof(candidate.world));
    candidate.influences = influences;
    candidate.boneCount = boneCount;
    candidate.parentBones = parent->LL_BoneCount();
    candidate.parent = parent;
    candidate.replica = std::move(replica);

    level_hands_bridge::State& s = level_hands_bridge::state();
    if (s.offered == UINT32_MAX)
    {
        return refuse("hands_offer_overflow");
    }
    ++s.offered;
    if (!candidate.model || !*candidate.model)
    {
        return refuse("hands_model_missing");
    }
    if (candidate.child >= 65535u)
    {
        return refuse("hands_child_id");
    }
    for (int i = 0; i < 16; ++i)
    {
        if (!std::isfinite(candidate.world[i]))
        {
            return refuse("hands_world_not_finite");
        }
    }
    if (level_recover::policy() && !level_skin::detail::affineMatrix(candidate.world))
        return refuse("hands_world_not_affine");
    level_peaks::note(level_peaks::List::hands_draw, s.stream.draws.size() + 1, level_hands_bridge::kMaxDraws);
    if (s.stream.draws.size() >= level_hands_bridge::kMaxDraws)
    {
        return refuse("hands_draw_limit");
    }

    std::shared_ptr<const level_skin::Mesh> geometry;
    uint64_t meshHash = 0;
    std::vector<level_skin::Bone> palette;
    if (rigid)
    {
        const u32 bone = skeleton->rigidBone();
        if (bone >= parent->LL_BoneCount())
        {
            return refuse("hands_bone_out_of_range");
        }
        const char* rigidError = nullptr;
        const level_equipment_bridge::RigidMeshEntry* entry = level_equipment_bridge::rigidMesh(
            skeleton->retainRigidVertices1W(), skeleton->retainRigidIndices(), mesh->vCount, mesh->iCount, rigidError);
        if (!entry)
        {
            return refuse(rigidError ? rigidError : "hands_geometry_invalid");
        }
        geometry = entry->mesh;
        meshHash = entry->hash;
        palette.assign(1u, level_skin::Bone{});
        const Fmatrix& M = parent->LL_GetTransform_R(static_cast<u16>(bone));
        const float rows[12] = {M._11, M._21, M._31, M._41, M._12, M._22, M._32, M._42, M._13, M._23, M._33, M._43};
        for (u32 i = 0; i < 12u; ++i)
        {
            if (!std::isfinite(rows[i]))
            {
                return refuse("hands_palette_not_finite");
            }
            palette[0].rows[i] = rows[i];
        }
    }
    else
    {
        const char* geometryError = nullptr;
        const level_skin_bridge::GeometryEntry* entry =
            level_skin_bridge::geometryForHands(candidate, geometryError);
        if (!entry)
        {
            if (omitted && level_skin_bridge::omitRefused(candidate.model, geometryError))
            {
                --s.offered;
                *omitted = true;
                return false;
            }
            return refuse(geometryError);
        }
        if (entry->maxJoint > candidate.boneCount)
        {
            return refuse("hands_joint_out_of_range");
        }

        // Real current palette: 3 consecutive float4 rows per bone in fill_array
        // order, read from the same LL_GetTransform_R the engine uploads.
        if (!level_skin_bridge::fillPalette(parent, boneCount, palette))
        {
            return refuse("hands_palette_not_finite");
        }
        geometry = entry->geometry;
        meshHash = entry->mesh;
    }

    level_skin::Draw draw{};
    draw.object = candidate.object;
    draw.lifetime = candidate.lifetime;
    draw.model = level_rigid::modelHash(candidate.model);
    if (draw.model == 0)
    {
        return refuse("hands_model_hash");
    }
    draw.child = candidate.child;
    draw.mesh = meshHash;
    draw.first = candidate.first;
    draw.count = candidate.count;
    draw.vertices = candidate.vertices;
    std::memcpy(draw.world, candidate.world, sizeof(draw.world));
    // No accepted history yet: the no-history rule requires an identical
    // previous world and previous palette until History::resolve proves
    // continuity.
    std::memcpy(draw.previous, candidate.world, sizeof(draw.previous));
    draw.history = false;
    draw.geometry = std::move(geometry);
    draw.palette = std::move(palette);
    draw.previousPalette = draw.palette;
    PipEyecup_GetWorldConstants(skeleton, draw.eyecup);

    for (const level_skin::Draw& other : s.stream.draws)
    {
        if (other.object == draw.object && other.lifetime == draw.lifetime &&
            other.model == draw.model && other.child == draw.child)
        {
            return refuse("duplicate_hands_draw");
        }
    }

    s.stream.draws.push_back(std::move(draw));
    ++s.selected;
    return true;
}

// Strict equipment failure: the bridge keeps its own poisoned state and the
// live view fails here and now, so an unsupported registered leaf is never
// silently dropped and never reaches dispatch.
bool levelEquipmentFail(const char* token)
{
    level_equipment_bridge::fail(token);
    level_live_bridge::fail(token);
    return false;
}

// [N7 M4] -level_fx primary HUD equipment producer, one item of the same
// immediate main mapHUD in its real traverse_left_right order, visited only
// when the hands accept above declined the item. The leaf belongs to the
// equipment stream exactly when its skeleton parent is the registered primary
// attachment (levelEquipmentSlot slot 1 with a nonzero pair lifetime);
// nothing is ever guessed from names, ids, ordinals or draw positions. A
// registered leaf requires a full-range MT_SKELETON_GEOMDEF_ST at iBase 0,
// one supported shader pair matching the skin layout and no tessellation.
// The lens
// surface of a registered parent (PS 3dss_lplanes or 3dss_base, N8) is the
// only ignored leaf during replay. Interactive preview may also omit
// unsupported passes before they enter the draw and binding streams.
bool levelEquipmentAcceptItem(const R_dsgraph::mapSorted_T::value_type& item, bool* omitted = nullptr)
{
    const auto refuse = [omitted](const char* token) -> bool {
        level_equipment_bridge::State& refused = level_equipment_bridge::state();
        if (level_recover::dropDraw("equipment", token))
        {
            if (refused.offered > refused.selected)
                --refused.offered;
            if (omitted)
                *omitted = true;
            return false;
        }
        return levelEquipmentFail(token);
    };
    if (!level_equipment_bridge::collecting())
        return false;
    if (level_live_bridge::state().failed || level_hands_bridge::failed() ||
        level_skin_bridge::failed())
        return false; // the view is already failing elsewhere

    dxRender_Visual* V = item.second.pVisual;
    if (!V)
        return refuse("equipment_null_visual");

    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(V);
    if (!skeleton)
        return false; // not a skeleton child: never equipment
    CKinematics* parent = skeleton->rigidParent();
    if (!parent)
        return false; // not a child of a skeleton model: never equipment
    // The frozen identity API takes the CKinematics parent behind the visual
    // as a const void*: the live pointer only, no name, mask or address.
    unsigned lifetime = 0;
    const unsigned slot = levelEquipmentSlot(parent->dcast_RenderVisual(), lifetime);
    if (slot == 0 && lifetime == 0)
        return false; // not a registered primary attachment
    if (slot != 1u || lifetime == 0)
        return refuse("equipment_identity_malformed");

    // Preview fallback by GPT-6.3 Astra (Codex). Decline the complete
    // item before lifetime, offer, geometry or binding state changes.
    const auto unsupported = [V, &refuse](level_preview::Issue issue, const char* reason,
                                 const char* vs = nullptr, const char* ps = nullptr) {
        if (level_preview::omit(issue, "equipment", reason, vs, ps))
            return false;
        const shared_str name = V->getDebugName();
        Msg("LEVELEQUIP unsupported %u %s vs=%s ps=%s model=%s", Device.dwFrame, reason,
            vs ? vs : "-", ps ? ps : "-", name.c_str() ? name.c_str() : "-");
        return refuse(reason);
    };
    if (V->Type != MT_SKELETON_GEOMDEF_ST && V->Type != MT_SKELETON_GEOMDEF_PM)
        return refuse("equipment_type_unsupported");
    // PM windows are native only (lead 44A).
    if (V->Type == MT_SKELETON_GEOMDEF_PM && !HW.nativeOnly)
        return unsupported(level_preview::Issue::PassLayout, "equipment_type_unsupported");
    Fvisual* mesh = smart_cast<Fvisual*>(V);
    if (!mesh)
        return refuse("equipment_mesh_missing");
    // The actual call starts at index 0: a skeleton part is never placed in
    // a shared index buffer.
    if (mesh->iBase != 0)
        return refuse("equipment_index_base");
    ShaderElement* se = item.second.se;
    if (!se || se->passes.empty())
        return refuse("equipment_pass_missing");
    if (se->passes.size() != 1)
        return unsupported(level_preview::Issue::PassLayout, "equipment_pass_count");
    SPass* pass = se->passes[0]._get();
    if (!pass)
        return refuse("equipment_pass_missing");
    const SPS* ps = pass->ps._get();
    const char* psName = (ps != nullptr && ps->cName.c_str() != nullptr) ? ps->cName.c_str() : nullptr;
    if (psName == nullptr || *psName == '\0')
        return refuse("equipment_ps_missing");
    if (std::strcmp(psName, "3dss_lplanes") == 0 || std::strcmp(psName, "3dss_base") == 0)
        return false; // N8 lens surface of a registered parent
    if (HW.nativeOnly && se->flags.bStrictB2F && ::Is3dssZoomed)
    {
        level_equipment_bridge::ZoomedSorted& sorted = level_equipment_bridge::zoomedSorted();
        if (sorted.frame != Device.dwFrame)
        {
            sorted.frame = Device.dwFrame;
            sorted.items.clear();
        }
        sorted.items.emplace_back(item.first, item.second);
        if (omitted)
            *omitted = true; // the CPU side effect still runs
        return false;
    }
    const bool rigid = skeleton->rigidSingle();
    const SVS* vs = pass->vs._get();
    const char* vsName = (vs != nullptr && vs->cName.c_str() != nullptr) ? vs->cName.c_str() : nullptr;
    if (!vsName || !*vsName)
        return refuse("equipment_vs_missing");
    const SHS* hs = pass->hs._get();
    const SDS* ds = pass->ds._get();
    // OGSR first-person model materials by GPT-6.3 Astra (Codex).
    const unsigned weights = rigid ? 1u : skeleton->skinInfluences();
    if (weights < 1u || weights > 4u)
        return refuse("equipment_influences_unsupported");
    // Hybrid keeps the M1 shader set (lead 44A).
    if (!HW.nativeOnly)
        if (const char* added = level_preview::equipmentAddedInM3(psName, rigid, weights))
            return unsupported(level_preview::Issue::Shader, added, vsName, psName);
    if (const char* issue = level_preview::equipmentShaderIssue(vsName, psName, rigid,
            hs && hs->present, ds && ds->present, weights))
        return unsupported(level_preview::Issue::Shader, issue, vsName, psName);

    level_equipment_bridge::State& s = level_equipment_bridge::state();
    // Every draw of one view shares the registered attachment lifetime.
    if (s.lifetime == 0)
        s.lifetime = lifetime;
    else if (s.lifetime != lifetime)
        return refuse("equipment_lifetime_mismatch");
    if (s.offered == UINT32_MAX)
        return refuse("equipment_offer_overflow");
    ++s.offered;

    // ST draws the whole part; PM the window CSkeletonX_PM::Render selects
    // for the HUD pass LOD.
    u32 vertices = mesh->vCount;
    u32 first = 0;
    u32 count = 0;
    if (V->Type == MT_SKELETON_GEOMDEF_PM)
    {
        CSkeletonX_PM* pm = dynamic_cast<CSkeletonX_PM*>(V);
        u32 numTris = 0;
        if (!pm || !pm->rigidWindow(calcLOD(item.first), vertices, first, numTris) || numTris > (UINT32_MAX / 3u))
            return refuse("equipment_window_missing");
        count = numTris * 3u;
    }
    else
    {
        if (mesh->dwPrimitives > (UINT32_MAX / 3u))
            return refuse("equipment_index_count_overflow");
        count = mesh->dwPrimitives * 3u;
    }
    if (vertices == 0u || count == 0u || (count % 3u) != 0u)
        return refuse("equipment_index_count");

    shared_str modelName = V->getDebugName();
    if (!modelName.c_str() || !*modelName.c_str())
        return refuse("equipment_model_missing");
    const u32 child = skeleton->rigidChild();
    if (child >= 65535u)
        return refuse("equipment_child_id");

    float world[16];
    std::memcpy(world, &item.second.Matrix, sizeof(world));
    for (int i = 0; i < 16; ++i)
    {
        if (!std::isfinite(world[i]))
            return refuse("equipment_world_not_finite");
    }
    if (level_recover::policy() && !level_skin::detail::affineMatrix(world))
        return refuse("equipment_world_not_affine");

    std::shared_ptr<const level_skin::Mesh> geometry;
    uint64_t meshHash = 0;
    uint32_t boneCount = 0;
    std::vector<level_skin::Bone> palette;
    const char* error = nullptr;
    if (rigid)
    {
        // Rigid single part: the palette is the one real bone's current
        // transform and the immutable mesh is the retained 1W replica
        // converted to joint 0, weight 1 with the whole retained index
        // replica unchanged, cached by retained replica identity.
        const u32 bone = skeleton->rigidBone();
        if (bone >= parent->LL_BoneCount())
            return refuse("equipment_bone_out_of_range");
        const level_equipment_bridge::RigidMeshEntry* entry = level_equipment_bridge::rigidMesh(
            skeleton->retainRigidVertices1W(), skeleton->retainRigidIndices(), mesh->vCount,
            mesh->iCount, error);
        if (!entry)
            return refuse(error != nullptr ? error : "equipment_geometry_invalid");
        if (first > entry->mesh->ib.size() || count > entry->mesh->ib.size() - first)
            return refuse("equipment_index_range");
        geometry = entry->mesh;
        meshHash = entry->hash;
        boneCount = 1u;
        palette.assign(1u, level_skin::Bone{});
        const Fmatrix& M = parent->LL_GetTransform_R(static_cast<u16>(bone));
        float* rows = palette[0].rows;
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
        {
            if (!std::isfinite(rows[i]))
                return refuse("equipment_palette_not_finite");
        }
    }
    else
    {
        // Skinned part: the same immutable geometry cache, packing
        // and palette rows as the hands producer.
        boneCount = skeleton->skinBones();
        if (boneCount == 0u || boneCount > level_skin_bridge::kMaxBones)
            return refuse("equipment_bone_count");
        CSkeletonX::SSkinReplica replica;
        if (!skeleton->skinReplica(replica))
            return refuse("equipment_replica_missing");
        if (replica.rows != mesh->vCount)
            return refuse("equipment_vertex_replica_mismatch");
        if (replica.indexCount != mesh->iCount)
            return refuse("equipment_index_replica_mismatch");
        if (vertices > replica.rows)
            return refuse("equipment_vertex_range");
        if (first > replica.indexCount || count > replica.indexCount - first)
            return refuse("equipment_index_range");

        level_skin_bridge::Candidate candidate{};
        candidate.object = 1u;
        candidate.lifetime = lifetime;
        candidate.model = modelName.c_str();
        candidate.child = child;
        candidate.first = first;
        candidate.count = count;
        candidate.vertices = vertices;
        std::memcpy(candidate.world, world, sizeof(candidate.world));
        candidate.influences = weights;
        candidate.boneCount = boneCount;
        candidate.parentBones = parent->LL_BoneCount();
        candidate.parent = parent;
        candidate.replica = std::move(replica);

        const level_skin_bridge::GeometryEntry* entry =
            level_skin_bridge::geometryForHands(candidate, error);
        if (!entry)
        {
            if (omitted && level_skin_bridge::omitRefused(candidate.model, error))
            {
                --s.offered;
                *omitted = true;
                return false;
            }
            return refuse(error != nullptr ? error : "equipment_geometry_invalid");
        }
        if (entry->maxJoint > candidate.boneCount)
            return refuse("equipment_joint_out_of_range");
        geometry = entry->geometry;
        meshHash = entry->mesh;
        if (!level_skin_bridge::fillPalette(parent, boneCount, palette))
            return refuse("equipment_palette_not_finite");
    }

    level_skin::Draw draw{};
    draw.object = 1u;
    draw.lifetime = lifetime;
    draw.model = level_rigid::modelHash(modelName.c_str());
    if (draw.model == 0)
        return refuse("equipment_model_hash");
    draw.child = child;
    draw.mesh = meshHash;
    draw.first = first;
    draw.count = count;
    draw.vertices = vertices;
    std::memcpy(draw.world, world, sizeof(draw.world));
    // No accepted history yet: current data is copied to previous until a
    // separate level_skin::History resolves.
    std::memcpy(draw.previous, draw.world, sizeof(draw.previous));
    draw.history = false;
    draw.geometry = std::move(geometry);
    draw.palette = std::move(palette);
    draw.previousPalette = draw.palette;
    PipEyecup_GetWorldConstants(skeleton, draw.eyecup);

    for (const level_skin::Draw& other : s.stream.draws)
    {
        if (other.object == draw.object && other.lifetime == draw.lifetime &&
            other.model == draw.model && other.child == draw.child)
            return refuse("duplicate_equipment_draw");
    }
    level_peaks::note(level_peaks::List::equipment_draw, s.stream.draws.size() + 1, level_equipment_bridge::kMaxDraws);
    if (s.stream.draws.size() >= level_equipment_bridge::kMaxDraws)
        return refuse("equipment_draw_limit");

    s.stream.draws.push_back(std::move(draw));
    ++s.selected;
    // Which HUD item was drawn (-level_equip_names): gathered per draw, logged
    // once per change at the view commit.
    static const bool logNames = r5_diag_gate::has("-level_equip_names");
    if (logNames)
    {
        level_equipment_bridge::DrawnItem& drawn = level_equipment_bridge::drawnItem();
        if (drawn.frame != Device.dwFrame)
        {
            drawn = {};
            drawn.frame = Device.dwFrame;
            char section[128]{};
            levelEquipmentSection(section, sizeof section);
            drawn.section = section;
            const shared_str visual = parent->dcast_RenderVisual()->getDebugName();
            drawn.model = visual.c_str() ? visual.c_str() : "-";
            VisMask mask = parent->LL_GetBonesVisible();
            drawn.bones[0] = mask._visimask.flags;
            drawn.bones[1] = mask._visimask_ex.flags;
            for (const char* bone : {"wpn_scope", "wpn_silencer", "wpn_launcher", "wpn_laser"})
            {
                const u16 id = parent->LL_BoneID(bone);
                if (id != BI_NONE && mask.is(id))
                    drawn.addons += std::string(drawn.addons.empty() ? "" : ",") + (bone + 4);
            }
        }
        ++drawn.parts;
        drawn.partSet += (static_cast<std::uint64_t>(child) + 1ull) * 0x9E3779B97F4A7C15ull;
    }
    return true;
}

// Native live: the ordinary HUD pass never runs, so the CPU side effect
// render_item would have produced for a hand item is replayed at the same
// per-item boundary - the apply_object(main) lighting update only, exactly like
// the M2 native skin path. No D3D11 call, no state set, no visual Render, and
// nothing at all for non-hand items.
void levelHandsCpuOnly(const R_dsgraph::mapSorted_T::value_type& item)
{
    if (!item.second.pObject)
        return;
    if (IRender_ObjectSpecific* ros = item.second.pObject->renderable_ROS())
    {
        if (CROS_impl* lt = smart_cast<CROS_impl*>(ros))
            lt->update_smooth(item.second.pObject);
    }
}

// [N7 M1 D] -level_deferred animated hands producer, one accepted main-hand
// draw. The accept above already validated the part and appended it to the
// hands stream, and the CpuOnly replay just ran, so this consumes the real
// item.second.se pass-0 SPass and item.second.pObject->renderable.pROS with
// no extra renderable_ROS() call. Only with the deferred arm live; failures
// are loud model_* tokens, never substitutes. The PN words of the binding
// are the actual calcLOD(item.first) word and a row-major
// Device.mProject_hud copy, never the world projection or a combined VP.
void levelModelConsiderHands(const R_dsgraph::mapSorted_T::value_type& item)
{
    if (!level_lighting_bridge::active() || !level_lighting_bridge::state().deferred)
        return;
    if (level_live_bridge::state().failed || level_hands_bridge::failed() || level_skin_bridge::failed())
        return;
    const level_skin::Draw& draw = level_hands_bridge::state().stream.draws.back();
    if (!draw.geometry)
    {
        levelModelFail(nullptr, "model_mesh_missing");
        return;
    }
    ShaderElement* se = item.second.se;
    if (!se || se->passes.empty())
    {
        levelModelFail(nullptr, "model_pass_missing");
        return;
    }
    SPass* pass = se->passes[0]._get();
    if (!pass)
    {
        levelModelFail(nullptr, "model_pass_missing");
        return;
    }
    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(item.second.pVisual);
    if (!skeleton)
    {
        levelModelFail(pass, "model_skeleton_cast_failed");
        return;
    }
    if (!item.second.pObject)
    {
        levelModelFail(pass, "model_object_missing");
        return;
    }
    CROS_impl* lt = smart_cast<CROS_impl*>(item.second.pObject->renderable.pROS);
    if (!lt)
    {
        levelModelFail(pass, "model_ros_missing");
        return;
    }
    level_model_surface::Binding binding{};
    const char* error = level_model_harvest::buildBinding(
        pass, skeleton, lt, true, static_cast<u32>(draw.geometry->vb.size()),
        calcLOD(item.first), &Device.mProject_hud.m[0][0], binding, level_model_harvest::DrawLane::Default, item.second.pObject);
    if (error)
    {
        auto& state = level_hands_bridge::state();
        levelModelBindingRejected("hands", pass, error, state, level_model_bridge::scratch().hands.size(), state.offered);
        return;
    }
    if (!level_model_bridge::considerHands(std::move(binding)))
        levelModelFail(pass, "model_draw_limit");
}

// [N7 M4] deferred HUD equipment surface producer, one accepted primary
// attachment draw. The accept above already validated the leaf and appended
// it to the equipment stream, and the CpuOnly replay just ran, so this
// consumes the real item.second.se pass-0 SPass and
// item.second.pObject->renderable.pROS with no extra renderable_ROS() call.
// Only with the deferred arm live; failures are loud model_* tokens, never
// substitutes. Rigid single leaves reach the shared harvest through the same
// skeleton->rigidSingle() gate the world rigid draws use.
void levelModelConsiderEquipment(const R_dsgraph::mapSorted_T::value_type& item)
{
    if (!level_lighting_bridge::active() || !level_lighting_bridge::state().deferred)
        return;
    if (level_live_bridge::state().failed || level_hands_bridge::failed() ||
        level_skin_bridge::failed() || level_equipment_bridge::failed())
        return;
    const level_skin::Draw& draw = level_equipment_bridge::state().stream.draws.back();
    if (!draw.geometry)
    {
        levelModelFail(nullptr, "model_mesh_missing");
        return;
    }
    ShaderElement* se = item.second.se;
    if (!se || se->passes.empty())
    {
        levelModelFail(nullptr, "model_pass_missing");
        return;
    }
    SPass* pass = se->passes[0]._get();
    if (!pass)
    {
        levelModelFail(nullptr, "model_pass_missing");
        return;
    }
    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(item.second.pVisual);
    if (!skeleton)
    {
        levelModelFail(pass, "model_skeleton_cast_failed");
        return;
    }
    if (!item.second.pObject)
    {
        levelModelFail(pass, "model_object_missing");
        return;
    }
    CROS_impl* lt = smart_cast<CROS_impl*>(item.second.pObject->renderable.pROS);
    if (!lt)
    {
        levelModelFail(pass, "model_ros_missing");
        return;
    }
    level_model_surface::Binding binding{};
    const bool hudMaterial = std::strcmp(pass->ps->cName.c_str(), "deffer_base_hud_bump-hq") == 0;
    const char* error = level_model_harvest::buildBinding(
        pass, skeleton, lt, hudMaterial, static_cast<u32>(draw.geometry->vb.size()),
        calcLOD(item.first), &Device.mProject_hud.m[0][0], binding, level_model_harvest::DrawLane::Equipment, item.second.pObject);
    if (error)
    {
        auto& state = level_equipment_bridge::state();
        levelModelBindingRejected("equipment", pass, error, state, state.bindings.size(), state.offered);
        return;
    }
    if (level_model_surface::hudParticle(binding.mode))
    {
        if (!level_particle_bridge::copyFogPlane(Device.mFullTransform_hud, binding.hudFogPlane))
        {
            level_equipment_bridge::fail("equipment_particle_fog");
            return;
        }
    }
    binding.handsBefore = level_hands_bridge::state().selected;
    if (!level_equipment_bridge::considerBinding(std::move(binding)))
        level_equipment_bridge::fail("equipment_draw_limit");
}

void levelHandsItemNative(u32, const R_dsgraph::mapSorted_T::value_type& item)
{
    if (!level_hands_bridge::collecting())
        return;
    bool omitted = false;
    if (!levelHandsAcceptItem(item, &omitted))
    {
        // A weight-refused model keeps its CPU side effect and draws nothing.
        if (omitted)
        {
            levelHandsCpuOnly(item);
            return;
        }
        // [N7 M4] primary HUD equipment: a leaf the hands accept declined may
        // still be a registered attachment child; the equipment producer owns
        // it or fails the view loudly, then replays the same CPU side effect
        // and harvests one Hud binding at the accepted boundary.
        if (!levelEquipmentAcceptItem(item, &omitted))
        {
            if (omitted)
                levelHandsCpuOnly(item);
            return;
        }
        levelHandsCpuOnly(item);
        levelModelConsiderEquipment(item);
        return;
    }
    levelHandsCpuOnly(item);
    // [N7 M1 D] deferred animated models: one binding for this accepted hand
    // draw, after the lighting replay above.
    levelModelConsiderHands(item);
}

void levelHandsItemDraw(u32 context_id, const R_dsgraph::mapSorted_T::value_type& item)
{
    if (!level_hands_bridge::collecting())
        return;
    bool omitted = false;
    if (!levelHandsAcceptItem(item, &omitted))
    {
        // Control path: R4 still draws it, outside the compared bracket.
        if (omitted)
            render_item(context_id, item);
        return;
    }
    // The real hand submission of the R4 opaque-control path: the frozen
    // r4hands bracket around exactly the item render_item issues, inside the
    // HUD transform and the rmNear viewport established by the caller.
    dxRender_Visual* V = item.second.pVisual; // non-null: acceptance above
    r4hands::leaf(V);
    render_item(context_id, item);
    r4hands::endLeaf();
}
} // namespace

void level_hands_bridge::onMainDynamicEnd(R_dsgraph_structure& dsgraph, bool draw)
{
    if (!level_hands_bridge::enabled())
        return;
    if (dsgraph.context_id != CHW::IMM_CTX_ID)
    {
        level_hands_bridge::fail("hands_non_immediate_context");
        return;
    }
    if (draw != level_hands_bridge::state().control)
    {
        level_hands_bridge::fail("hands_mode_mismatch");
        return;
    }
    // The projection is the frame's real HUD transform, bit for bit, taken
    // before any draw and installed in the view by prepare().
    if (!level_hands_bridge::beginMain(Device.dwFrame, &Device.mFullTransform_hud.m[0][0]))
        return;
    // [N7 M4] primary HUD equipment: the equipment view opens at the same
    // boundary only when the exact -level_fx arm is live and this frame will
    // actually carry the shadow/wallmark streams, so no producer work - ROS
    // replay, image resolves, mesh cache entries - is done only to be
    // discarded at prepare.
    if (level_lighting_bridge::fx())
    {
        const int playIdx = level_lighting_bridge::renderFrameIndex();
        if (level_lighting_bridge::sunArmed(
                playIdx < 0 ? level_live::kUnavailablePlay : static_cast<u32>(playIdx)))
            level_equipment_bridge::beginMain(Device.dwFrame);
    }

    if (draw)
    {
        // R4 control is a reference-replay diagnostic: the real hand draws and
        // the r4hands row exist only inside an active reference replay. Checked
        // here at the first actual render, never at init, because the replay
        // state is not final when the command line is first read (the existing
        // level_opaque_control gate refuses the same combination earlier, this
        // keeps the hands contract self-contained).
        if (!ImmersionReplay::ReferenceActive())
        {
            level_hands_bridge::fail("hands_requires_reference");
            return;
        }
        CBackend& cmd_list = dsgraph.cmd_list;
        CHUDTransformHelper initializer(cmd_list, true, true);
        RImplementation.rmNear(cmd_list);
        r4hands::begin(Device.dwFrame);
        dsgraph.mapHUD.traverse_left_right(dsgraph.context_id, levelHandsItemDraw);
        r4hands::end();
        RImplementation.rmNormal(cmd_list);
    }
    else
    {
        dsgraph.mapHUD.traverse_left_right(dsgraph.context_id, levelHandsItemNative);
    }
    // Consumption: the native live and opaque-control paths both return before
    // the ordinary HUD pass, so this mode owns the HUD set of the frame. The
    // traversed map was this frame's complete set (created and rendered every
    // frame, no differencing) and is dropped here, never re-read as stale data.
    // No depth is cleared and the original viewport/pipeline are restored above.
    dsgraph.mapHUD.clear();
}
#endif

//////////////////////////////////////////////////////////////////////////
// HUD render
void R_dsgraph_structure::r_dsgraph_render_hud()
{
    if (!mapHUD.empty())
    {
        ZoneScoped;

        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud);

        CHUDTransformHelper initializer(cmd_list, true, true);

        RImplementation.rmNear(cmd_list);

        sort_front_to_back_render_and_clean(context_id, mapHUD);

        RImplementation.rmNormal(cmd_list);
    }
}

void R_dsgraph_structure::r_dsgraph_render_hud_scope_depth()
{
    if (!mapScopeHUD.empty())
    {
        ZoneScoped;

        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_scope_depth);

        CHUDTransformHelper initializer(cmd_list, true, true);

        RImplementation.rmNormal(cmd_list);

        sort_front_to_back_render_and_clean(context_id, mapScopeHUD);
    }
}

void R_dsgraph_structure::r_dsgraph_render_hud_ui()
{
    ZoneScoped;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_ui);

    CHUDTransformHelper initializer(cmd_list,true, true);

    RImplementation.rmNear(cmd_list);
    g_hud->RenderActiveItemUI();
    RImplementation.rmNormal(cmd_list);
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_sorted()
{
    ZoneScoped;

    if (!mapSorted.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_sorted);

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
        sort_back_to_front_render_and_clean_tagged(context_id, mapSorted, "sorted");
#else
        sort_back_to_front_render_and_clean(context_id, mapSorted);
#endif
    }

    if (!mapHUDSorted.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_sorted);

        CHUDTransformHelper initializer(cmd_list,true, true);

        RImplementation.rmNear(cmd_list);

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
        sort_back_to_front_render_and_clean_tagged(context_id, mapHUDSorted, "hud_sorted");
#else
        sort_back_to_front_render_and_clean(context_id, mapHUDSorted);
#endif

        RImplementation.rmNormal(cmd_list);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_scope_sorted(const bool upscaled)
{
    ZoneScoped;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_scope_sorted);

    CHUDTransformHelper initializer(cmd_list, true, true);

    RImplementation.rmNear(cmd_list);

    sort_back_to_front_render_and_clean(context_id, upscaled ? mapScopeHUDSorted2 : mapScopeHUDSorted);

    RImplementation.rmNormal(cmd_list);
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_emissive(bool clear)
{
    ZoneScoped;

    if (!mapEmissive.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_emissive);

        // sort_front_to_back_render_and_clean(context_id, mapEmissive);
        mapEmissive.traverse_left_right(context_id, render_item);
        if (clear)
            mapEmissive.clear();
    }

    if (!mapHUDEmissive.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_emissive);

        CHUDTransformHelper initializer(cmd_list, true, true);

        RImplementation.rmNear(cmd_list);

        //sort_front_to_back_render_and_clean(context_id, mapHUDEmissive);
        mapHUDEmissive.traverse_left_right(context_id, render_item);
        if (clear)
            mapHUDEmissive.clear();

        RImplementation.rmNormal(cmd_list);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_wmarks()
{
    if (!mapWmark.empty())
    {
        ZoneScoped;

        PIX_EVENT_CTX(cmd_list, dsgraph_render_wmarks);

        // Sorted (back to front)
        sort_front_to_back_render_and_clean(context_id, mapWmark);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_distort()
{
    ZoneScoped;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_distort);

    // Sorted (back to front)
    render_large_map(context_id, mapDistort);
}
