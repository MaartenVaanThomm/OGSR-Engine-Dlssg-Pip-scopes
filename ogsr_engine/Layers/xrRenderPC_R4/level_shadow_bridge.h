#pragma once
#include "../../Include/r5_diag_gate.h"
// N7 M2 sun static shadow caster producer (D). Included from R4 translation
// units after stdafx.h / r4.h only: harvests the genuine R4 sun cascade
// graphs into a portable level_shadow::Stream, once per armed playback view.
// Never include from a backend header.
//
// Scope: the exact once-only -level_sun arm is parsed in
// level_lighting_bridge.h (duplicate or no -level_deferred fails loudly).
// On an armed playback view CRender::Render prepares the real sun cascade
// graphs EARLY in the liveStatic branch (SplitSun::prepare, right after
// r_main.wait_static and before r_main.calculate_dynamic) and walks them LATE
// at the original harvest site (SplitSun::consume, after onMainDynamicEnd and
// before the view commit: init/calculate run once early for the view, never
// run/sync/render/flush). Requires an adapted sun, share_sun off and the
// pinned shadow-target edges, then walks genuine priority-0 pass-0 graphs
// irrespective of camera. Groups order desc SSA then refOrder, leaves sort
// desc SSA with the same ranges::sort comparators as r_dsgraph_render.cpp,
// tree batches count in map order, dynamic matrix items count separately.
// Dense submitted ordinal across regular static leaves, tree batches and
// dynamic model draws (pending singletons consume none). No global last-view
// scratch: the caller-local level_live_bridge::SunInput is the only channel
// into commit(). No D3D11 submissions, loads or readbacks, no waits, no
// exceptions escape; reset_chain is restored as render() does and all
// contexts are released with o.active parked even on failures. Additive
// only: unarmed runs never enter.
//
// Per cascade the LEVELSUN row (emitted by the commit, active streams only)
// carries the pending count: unbatched tree-shader singleton leaves with the
// exact proven non-submission signature (shadow_direct_tree_aref VS +
// shadow_direct_base_aref PS, MT_NORMAL leaf whose stride-32 declaration
// lacks COLOR1..3, of which COLOR1..2 are certainly live in the optimized
// VS, so per the backend source no input layout builds and the backend
// early-outs before any indexed submission; observed as the missing issued
// range in both captures, with no CreateInputLayout HRESULT directly
// observed), counted before ordinary dispatch, never submitted, never
// conflated with treeBatches. All other unbatched tree-shader variants
// reject loudly. Cutout always resolves its
// stage-0 image through the cached gloss lookup with no loads and the live
// ps_r_alphatest_threshold (the LEVELMAT bind threshold differs).
//
// Dynamic models follow the trees of every cascade: the whole pass-0 matrix
// list in map order, one draw per item or a loud failure, ordinals continuing
// the dense static+tree sequence (see level_shadow_model_bridge.h).
//
// Tree batches are derived per group of the selected priority-0 pass-0 map
// in map order, each taking the next dense ordinal right after the group's
// normal leaves: kind from the actual observed VS/PS pair (Trunk, Still,
// Branch; anything else rejected, as are real hull/domain stages), identity
// from the live visuals (generation, type, shader), geometry identity from
// FTreeVisual::tree_geom, the genuine selected window from
// FTreeVisual::treeSelection for the cascade's context rechecked through
// selectTree (single type 7 full range, progressive type 11 selected slide
// window), and the full 16 floats per non-null instance in batch order with
// no stride padding, no mutation and no pointer identity receipts. Only
// Branch reads the pixel base (cached stage-0 plus the live threshold) and
// only Branch carries the vertex-stage wind binding, which must resolve
// through the cached map to the loaded wind image. The stream wind is always
// real on an armed profile: direction/velocity, wind_anim xyz and
// ps_ssfx_wind_trees xyzw copied unchanged from the live environment, with
// the load-time sun wind image.
//
// N7 M4 level receiver (C): the same late consume also fills the
// level_receiver::Stream of the pinned stock sun, with exactly the operations
// and order of accum_direct_cascade (r4_rendertarget_accum_direct.cpp:57-119):
// L_dir is the adapted sun direction through the live Device.mView, normalized
// once; volume[c] is X.D[c].combine * Device.mInvView; shadow[c] is the final
// m_shadow - the per-cascade texel adjust (near depth scale for cascade 0, far
// otherwise, the cascade's real bias as the z translation) applied to that
// combine, then mInvView, and on the far cascade the TSM bias translation along
// L_dir. Rows are copied through the live matrix words only: no D3D call, no
// state change, no readback. Strict replay (not -r5_native_only, whose replays
// follow the player's options) pins these before init: sun quality,
// SSFX_SHADOWS, SSFX_SSS and non-unit sun depth scales fail closed. The
// receiver is filled on the armed playback path only, never unarmed or loading,
// with generation = stream.generation; validate() runs at the producer and
// again at the commit.
//
// Author: Muse Spark 1.3 (Meta, T3 Code)
// receiver by DeepSeek V4.1 Flash (opencode, T3 Code)

#include "level_recover_bridge.h"
#include "../../Include/level_gloss.h"
#include "../xrRender/r5_options.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "../../Include/level_receiver.h" // N7 M4 C level receiver stream
#include "../../Include/level_shadow.h"
#include "../../Include/level_shadow_layout.h" // N7 M2 D pending-singleton layout proof
#include "../../Include/level_texture.h"
#include "../../xr_3da/xr_object.h" // CObject for the model object-id helper
#include "../../xrGame/ImmersionReplay.h"
#include "../xrRender/FTreeVisual.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "render_phase_sun.h"
#include "level_gloss_loader.h"
#include "level_lighting_bridge.h"
#include "level_interactive.h"
#include "level_live_bridge.h"
#include <mutex>
#include <set>
#include <string>

#include "level_shadow_model_bridge.h" // N7 M2 D dynamic model draws

// ps_r__LOD_k lives in xrRender_console.cpp, declared per-TU like the
// dsgraph translation units do; the formula below mirrors the R4 issue path.
extern float ps_r__LOD_k;

namespace level_shadow_bridge
{

namespace detail
{

inline bool nameEq(const char* a, const char* b) noexcept
{
    return a != nullptr && b != nullptr && std::strcmp(a, b) == 0;
}

inline const char* vsName(const SPass* pass) noexcept
{
    const SVS* vs = (pass != nullptr) ? pass->vs._get() : nullptr;
    const char* raw = (vs != nullptr) ? vs->cName.c_str() : nullptr;
    return (raw != nullptr && raw[0] != '\0') ? raw : nullptr;
}

inline const char* psName(const SPass* pass) noexcept
{
    const SPS* ps = (pass != nullptr) ? pass->ps._get() : nullptr;
    const char* raw = (ps != nullptr) ? ps->cName.c_str() : nullptr;
    return (raw != nullptr && raw[0] != '\0') ? raw : nullptr;
}

// Tree-shader VS family (Blender_tree.cpp tvs_s selection): unbatched
// ordinary leaves carrying these are pending singletons, never statics.
inline bool isTreeVs(const char* vsn) noexcept
{
    return nameEq(vsn, "shadow_direct_tree_aref") || nameEq(vsn, "shadow_direct_tree") ||
        nameEq(vsn, "shadow_direct_tree_s_aref") || nameEq(vsn, "shadow_direct_tree_s");
}

// Tree batch kind from the actual observed VS/PS pair of the pass the batch
// was selected under: Trunk (wind, opaque), Still (no wind, opaque), Branch
// (wind plus alpha test, cutout). Any other pair is rejected, never
// defaulted; the caller already rejected passes with a real hull or domain
// stage before any leaf or batch is read.
inline bool treeKind(const char* vsn, const char* psn, level_shadow::TreeMode& kind) noexcept
{
    if (nameEq(vsn, "shadow_direct_tree") && nameEq(psn, "shadow_direct_base"))
    {
        kind = level_shadow::TreeMode::Trunk;
        return true;
    }
    if (nameEq(vsn, "shadow_direct_tree_s") && nameEq(psn, "shadow_direct_base"))
    {
        kind = level_shadow::TreeMode::Still;
        return true;
    }
    if (nameEq(vsn, "shadow_direct_tree_aref") && nameEq(psn, "shadow_direct_base_aref"))
    {
        kind = level_shadow::TreeMode::Branch;
        return true;
    }
    return false;
}

// Gameplay object id for shadow model draws: the same smart_cast<CObject*>
// the render layer's LightTrack uses. Null, failed-cast and 0xFFFF ids
// report unknown; the model producer rejects unknown ids fail-closed.
inline uint32_t shadowObjectId(IRenderable* p) noexcept
{
    if (p == nullptr)
        return 0xFFFFFFFFu;
    const CObject* o = smart_cast<CObject*>(p);
    if (o == nullptr || o->ID() == u16(-1))
        return 0xFFFFFFFFu;
    return static_cast<uint32_t>(o->ID());
}

// True when R4 cannot build an input layout for this leaf
// (level_shadow_layout::isProvenNotIssued): no geometry reaches R4's map.
inline bool r4DrawsNothing(const level_catalog::Catalog& cat, const level_live_bridge::State& live,
    const SPass& pass, const R_dsgraph::_NormalItem& leaf)
{
    const SVS* vs = pass.vs._get();
    const SInputSignature* signature = vs != nullptr ? vs->signature._get() : nullptr;
    const auto found = live.visuals.find(leaf.pVisual);
    if (signature == nullptr || signature->signature == nullptr || found == live.visuals.end())
        return false;
    const level_live_bridge::Binding& b = found->second;
    return level_shadow_layout::isProvenNotIssued(cat, b.visual, b.type, b.shaderId, b.generation, b.normal,
        b.alternate, live.generation, static_cast<uint32_t>(leaf.pVisual->Type), leaf.pVisual->getLevelShaderId(),
        signature->signature->GetBufferPointer(), signature->signature->GetBufferSize(), false, false);
}

} // namespace detail

// N7 M2 shadow graph harvest shared by the sun and local lights (D).
// One cascade of a genuine R4 pass-0 graph walk, exactly as the sun harvest did: later passes rejected,
// groups ordered desc SSA then refOrder, leaves sorted desc SSA, pending singletons counted, tree batches
// in map order with dense ordinals, dynamic models in map order, kc.transform from the caller transform.
// Carries no contexts: never releases, restores or parks; the caller owns every context and releases once
// on false. live, catalog and image count are read here, fresh. Rejects log one bounded row and poison
// the view: LEVELSUNREJECT for the sun, LEVELLOCALREJECT when local.

inline bool collectShadowGraph(R_dsgraph_structure& graph, uint32_t contextId, const Fmatrix& transform,
    uint32_t windImage, uint32_t dev, uint32_t play, bool pip, level_shadow::Cascade& kc,
    uint32_t& pendingCount, bool local, bool soft = false, bool skipTreeBranches = false)
{
    // soft (rain map): a reject drops only the caller's feature, not the run.
    const auto failRun = [soft](const char* token) {
        if (!soft)
            level_live_bridge::fail(token);
    };
    // One bounded diagnostic row for the first failing leaf
    // (family/visual/reason), then poison. At most one row per run: fail()
    // keeps the first token and every failure path returns immediately.
    const char* refused = nullptr;
    bool refusedView = false; // a failed check, not one caster's content
    auto reject = [&](const char* vsn, const char* psn, uint32_t visual, const char* reason,
                      level_recover::Cause cause = level_recover::Cause::content) {
        if (!level_recover::rowDue(reason)) {}
        else if (local)
            Msg("LEVELLOCALREJECT %u %u %s %.64s %.64s %u %s", dev, play, pip ? "pip" : "main",
                vsn != nullptr ? vsn : "null", psn != nullptr ? psn : "null", visual,
                reason != nullptr ? reason : "unknown");
        else
            Msg("LEVELSUNREJECT %u %u %s %.64s %.64s %u %s", dev, play, pip ? "pip" : "main",
                vsn != nullptr ? vsn : "null", psn != nullptr ? psn : "null", visual,
                reason != nullptr ? reason : "unknown");
        refused = reason;
        refusedView = cause != level_recover::Cause::content;
    };
    // M4 1c: leave the one refused caster out; otherwise the run fails as before.
    const auto dropCaster = [&]() -> bool {
        if (!soft && !refusedView && level_recover::dropDraw(local ? "local_caster" : "shadow_caster", refused))
            return true;
        failRun("shadow_leaf_rejected");
        return false;
    };
    const auto refuse = [&](const char* vsn, const char* psn, uint32_t visual, const char* reason) -> bool {
        reject(vsn, psn, visual, reason);
        return dropCaster();
    };

    const level_catalog::Catalog& cat = level_catalog::instance();
    const uint32_t imageCount = static_cast<uint32_t>(level_texture::instance().names.size());
    const level_live_bridge::State& live = level_live_bridge::state();

    for (uint32_t p = 0; p < 2u; ++p)
    {
        for (uint32_t i = 0; i < static_cast<uint32_t>(SHADER_PASSES_MAX); ++i)
        {
            if (p == 0 && i == 0)
                continue;
            if (!graph.mapNormalPasses[p][i].empty() || !graph.mapMatrixPasses[p][i].empty())
            {
                failRun("shadow_later_pass_nonempty");
                return false;
            }
        }
    }

    struct Group
    {
        SPass* pass;
        R_dsgraph::mapNormalItems* items;
    };
    R_dsgraph::mapNormal_T& groups = graph.mapNormalPasses[0][0];
    std::vector<Group> order;
    order.reserve(groups.size());
    for (auto& kv : groups)
    {
        if (kv.first == nullptr || kv.second.items == nullptr || kv.second.trees == nullptr)
        {
            failRun("shadow_null_group");
            return false;
        }
        order.push_back(Group{kv.first, &kv.second});
    }
    std::ranges::sort(order, [](const Group& a, const Group& b) {
        if (a.items->ssa > b.items->ssa)
            return true;
        if (b.items->ssa > a.items->ssa)
            return false;
        return a.items->refOrder < b.items->refOrder;
    });

    uint32_t ordinal = 0;
    for (Group& grp : order)
    {
        R_dsgraph::mapNormalDirect& leaves = *grp.items->items;
        std::ranges::sort(leaves, [](const R_dsgraph::_NormalItem& a, const R_dsgraph::_NormalItem& b) {
            return a.ssa > b.ssa;
        });

        const char* vsn = detail::vsName(grp.pass);
        const char* psn = detail::psName(grp.pass);
        // Real hull/domain stages never belong to a depth pair.
        const SHS* hs = grp.pass->hs._get();
        const SDS* ds = grp.pass->ds._get();
        const bool realHs = (hs != nullptr) && (hs->present);
        const bool realDs = (ds != nullptr) && (ds->present);
        const bool opaquePair = detail::nameEq(vsn, "shadow_direct_base") && detail::nameEq(psn, "dumb");
        const bool terrainPair = detail::nameEq(vsn, "shadow_direct_terrain") &&
            detail::nameEq(psn, "shadow_direct_base");
        const bool cutoutPair = detail::nameEq(vsn, "shadow_direct_base_aref") &&
            detail::nameEq(psn, "shadow_direct_base_aref");

        for (const R_dsgraph::_NormalItem& leaf : leaves)
        {
            const auto one = [&]() -> bool {
            if (leaf.pVisual == nullptr)
            {
                reject(vsn, psn, UINT32_MAX, "null_visual");
                return false;
            }
            if (realHs || realDs)
            {
                reject(vsn, psn, UINT32_MAX, realHs ? "hs_present" : "ds_present");
                return false;
            }
            // Casters R4 cannot draw are counted, like pending singletons.
            if (detail::r4DrawsNothing(cat, live, *grp.pass, leaf))
            {
                ++pendingCount;
                return true;
            }
            // Pending singletons first, by VS family: unbatched
            // tree-shader leaves never dispatch as ordinary types.
            // Only the exact proven non-submission signature stays
            // pending (level_shadow_layout::isProvenPendingSingleton:
            // shadow_direct_tree_aref VS + shadow_direct_base_aref
            // PS, no hull/domain stages, MT_NORMAL leaf whose
            // stride-32 declaration lacks COLOR1..3 so no input
            // layout can satisfy the tree VS signature per the
            // backend source (the observed fact is the missing
            // issued range; no layout HRESULT was directly
            // observed) and the backend early-outs before any
            // indexed submission). Every other tree-shader variant
            // releases contexts and rejects.
            if (detail::isTreeVs(vsn))
            {
                const auto pend = live.visuals.find(leaf.pVisual);
                if (pend == live.visuals.end())
                {
                    reject(vsn, psn, UINT32_MAX, "pending_unmapped_visual");
                    return false;
                }
                if (pend->second.generation != live.generation || live.generation == 0)
                {
                    reject(vsn, psn, pend->second.visual, "identity_mismatch", level_recover::Cause::view);
                    return false;
                }
                const level_live_bridge::Binding& pb = pend->second;
                if (!level_shadow_layout::isProvenPendingSingleton(cat, pb.visual, pb.type, pb.shaderId,
                        pb.generation, pb.normal, pb.alternate, live.generation,
                        static_cast<uint32_t>(leaf.pVisual->Type), leaf.pVisual->getLevelShaderId(),
                        true, vsn, psn, realHs, realDs))
                {
                    reject(vsn, psn, pb.visual, "pending_unproven");
                    return false;
                }
                ++pendingCount;
                return true;
            }
            if (!opaquePair && !terrainPair && !cutoutPair)
            {
                reject(vsn, psn, UINT32_MAX, "unknown_pair");
                return false;
            }
            const auto found = live.visuals.find(leaf.pVisual);
            if (found == live.visuals.end())
            {
                reject(vsn, psn, UINT32_MAX, "unmapped_visual");
                return false;
            }
            const level_live_bridge::Binding& binding = found->second;
            if (binding.generation != live.generation || live.generation == 0)
            {
                reject(vsn, psn, binding.visual, "identity_mismatch", level_recover::Cause::view);
                return false;
            }
            const level_catalog::VisualEntry* entry = cat.findVisual(binding.visual);
            if (entry == nullptr || entry->levelIndex != binding.visual)
            {
                reject(vsn, psn, binding.visual, "catalog_mismatch");
                return false;
            }
            if (entry->shaderId != binding.shaderId || entry->type != binding.type)
            {
                reject(vsn, psn, binding.visual, "meta_mismatch");
                return false;
            }

            // renderLod mirrors the R4 issue path word for word.
            const float lod = calcLOD(leaf.ssa);
            const float renderLod = clampr(1.f - (1.f - lod) * ps_r__LOD_k, 0.01f, 1.f);
            uint32_t image = UINT32_MAX;
            float alphaRef = 0.f;
            level_shadow::Mode mode = level_shadow::Mode::Opaque;
            if (cutoutPair)
            {
                mode = level_shadow::Mode::Cutout;
                uint32_t failStage = 0;
                uint32_t idOut = 0;
                if (!level_gloss_loader::detail::appendStageImage(grp.pass, 0, false, failStage, idOut))
                {
                    reject(vsn, psn, binding.visual, "cutout_stage");
                    return false;
                }
                image = idOut;
                alphaRef = level_gloss::alphaRef(ps_r_alphatest_threshold);
            }
            level_shadow::Static drawn{};
            if (!level_shadow::select(
                    cat, binding.visual, renderLod, mode, image, alphaRef, imageCount, ordinal, drawn))
            {
                reject(vsn, psn, binding.visual, "select_failed");
                return false;
            }
            drawn.lowered = terrainPair && level_interactive::nativeOnly();
            kc.statics.push_back(drawn);
            ++ordinal;
                        return true;
            };
            if (!one() && !dropCaster())
                return false;
        }

        // Tree batches of this group in map order, each taking the
        // next dense ordinal right after the group's normal leaves.
        for (const auto& tb : *grp.items->trees)
        {
            // R4 r_dsgraph_render_graph(0, skip_tree_branches): same flag, same test.
            if (skipTreeBranches && tb.second.pVisual != nullptr &&
                tb.second.pVisual->GetShaderFlags(SE_R2_SHADOW).bTreeBranch)
                continue;
            const auto oneTree = [&]() -> bool {
            level_shadow::TreeMode kind = level_shadow::TreeMode::Trunk;
            if (!detail::treeKind(vsn, psn, kind))
            {
                reject(vsn, psn, UINT32_MAX, "unknown_tree_pair");
                return false;
            }
            if (tb.second.pVisual == nullptr)
            {
                reject(vsn, psn, UINT32_MAX, "null_tree_visual");
                return false;
            }
            FTreeVisual* treeVisual = smart_cast<FTreeVisual*>(tb.second.pVisual);
            if (treeVisual == nullptr)
            {
                reject(vsn, psn, UINT32_MAX, "tree_visual_cast_failed");
                return false;
            }
            const auto foundTree = live.visuals.find(tb.second.pVisual);
            if (foundTree == live.visuals.end())
            {
                reject(vsn, psn, UINT32_MAX, "tree_unmapped_visual");
                return false;
            }
            const level_live_bridge::Binding& treeBinding = foundTree->second;
            if (treeBinding.generation != live.generation || live.generation == 0)
            {
                reject(vsn, psn, treeBinding.visual, "tree_identity_mismatch", level_recover::Cause::view);
                return false;
            }
            // The actual live visual must agree with the cached
            // binding, not just the binding with the catalog.
            if (static_cast<uint32_t>(tb.second.pVisual->Type) != treeBinding.type ||
                tb.second.pVisual->getLevelShaderId() != treeBinding.shaderId)
            {
                reject(vsn, psn, treeBinding.visual, "tree_actual_meta_mismatch");
                return false;
            }
            const level_catalog::VisualEntry* treeEntry = cat.findVisual(treeBinding.visual);
            if (treeEntry == nullptr || treeEntry->levelIndex != treeBinding.visual)
            {
                reject(vsn, psn, treeBinding.visual, "tree_catalog_mismatch");
                return false;
            }
            if (treeEntry->shaderId != treeBinding.shaderId || treeEntry->type != treeBinding.type)
            {
                reject(vsn, psn, treeBinding.visual, "tree_meta_mismatch");
                return false;
            }
            if (treeEntry->type != level_shadow::kTreeTypeSingle &&
                treeEntry->type != level_shadow::kTreeTypeProgressive)
            {
                reject(vsn, psn, treeBinding.visual, "tree_type_unsupported");
                return false;
            }
            // Geometry identity from the actual visual, never an
            // Fvisual cast: tree visuals are FTreeVisual.
            if (!level_view::geometryRefsMatch(treeEntry->normal.ref, treeVisual->tree_geom))
            {
                reject(vsn, psn, treeBinding.visual, "tree_geom_mismatch");
                return false;
            }
            // Genuine selected window from FTreeVisual::treeSelection
            // for this cascade's context; selectTree below rechecks
            // every range against the geometry and slide windows.
            r4level::Selection sel{};
            treeVisual->treeSelection(contextId, sel);
            int32_t lod = -1;
            const level_geometry::GeometryRef& treeRef = treeEntry->normal.ref;
            if (!sel.valid || sel.set != level_geometry::GeomSet::normal)
            {
                reject(vsn, psn, treeBinding.visual, "tree_selection_invalid");
                return false;
            }
            if (treeEntry->type == level_shadow::kTreeTypeSingle)
            {
                if (sel.lodId != -1 || sel.lodCount != 0 || sel.windowOffset != 0 ||
                    sel.windowVerts != 0 || sel.windowTris != 0)
                {
                    reject(vsn, psn, treeBinding.visual, "tree_selection_invalid");
                    return false;
                }
            }
            else
            {
                if (sel.lodCount != treeRef.lodCount)
                {
                    reject(vsn, psn, treeBinding.visual, "tree_lod_count_mismatch");
                    return false;
                }
                if (sel.lodId < 0 || static_cast<uint32_t>(sel.lodId) >= treeRef.lodCount)
                {
                    reject(vsn, psn, treeBinding.visual, "tree_lod_out_of_range");
                    return false;
                }
                uint32_t windowCount = 0;
                const level_catalog::SlideWindow* wins = cat.getWindows(treeEntry->normal, windowCount);
                if (wins == nullptr || windowCount != treeRef.lodCount)
                {
                    reject(vsn, psn, treeBinding.visual, "tree_windows_missing");
                    return false;
                }
                const level_catalog::SlideWindow& win = wins[static_cast<uint32_t>(sel.lodId)];
                if (sel.windowOffset != win.offset || sel.windowVerts != win.num_verts ||
                    sel.windowTris != win.num_tris)
                {
                    reject(vsn, psn, treeBinding.visual, "tree_window_mismatch");
                    return false;
                }
                lod = sel.lodId;
            }
            uint32_t image = UINT32_MAX;
            float alphaRef = 0.f;
            if (kind == level_shadow::TreeMode::Branch)
            {
                // Only Branch reads the pixel base: cached stage-0
                // lookup (never appended here) with the live
                // alphatest threshold, exactly like Cutout statics.
                uint32_t failStage = 0;
                uint32_t idOut = 0;
                if (!level_gloss_loader::detail::appendStageImage(grp.pass, 0, false, failStage, idOut))
                {
                    reject(vsn, psn, treeBinding.visual, "branch_stage");
                    return false;
                }
                image = idOut;
                alphaRef = level_gloss::alphaRef(ps_r_alphatest_threshold);
                // The selected branch pass must carry the wind waves
                // at the actual vertex stage (CTexture::rstVertex,
                // never a guessed pixel slot), and it must be the
                // loaded wind image the stream already carries.
                const STextureList* textures = grp.pass->T._get();
                if (textures == nullptr)
                {
                    reject(vsn, psn, treeBinding.visual, "branch_wind_missing");
                    return false;
                }
                uint32_t vertexHits = 0;
                for (const auto& entry : *textures)
                {
                    if (entry.first < static_cast<uint32_t>(CTexture::rstVertex) ||
                        entry.first >= static_cast<uint32_t>(CTexture::rstGeometry))
                        continue;
                    ++vertexHits;
                    if (vertexHits > 1 ||
                        entry.first != static_cast<uint32_t>(CTexture::rstVertex) ||
                        entry.second._get() == nullptr)
                    {
                        reject(vsn, psn, treeBinding.visual, "branch_wind_missing");
                        return false;
                    }
                }
                if (vertexHits != 1)
                {
                    reject(vsn, psn, treeBinding.visual, "branch_wind_missing");
                    return false;
                }
                uint32_t windId = level_gloss::unused;
                if (!level_gloss_loader::detail::appendStageImage(
                        grp.pass, static_cast<uint32_t>(CTexture::rstVertex), false, failStage, windId) ||
                    windId != windImage)
                {
                    reject(vsn, psn, treeBinding.visual, "branch_wind_mismatch");
                    return false;
                }
            }
            if (tb.second.data.empty())
            {
                reject(vsn, psn, treeBinding.visual, "empty_tree_batch");
                return false;
            }
            // Instance budget before any reserve or scan: the batch
            // must fit the remaining cascade allowance.
            if (static_cast<uint64_t>(tb.second.data.size()) >
                static_cast<uint64_t>(level_shadow::kMaxTreeInstances) - kc.treeInstances)
            {
                reject(vsn, psn, treeBinding.visual, "tree_instance_budget_exceeded");
                return false;
            }
            // Full 16 floats per non-null instance in batch order:
            // no stride padding, no mutation, no pointer receipts.
            level_shadow::Tree tree{};
            tree.kind = kind;
            tree.instances.reserve(tb.second.data.size());
            for (const FloraVertData* instance : tb.second.data)
            {
                if (instance == nullptr)
                {
                    reject(vsn, psn, treeBinding.visual, "null_tree_instance");
                    return false;
                }
                level_shadow::Instance row{};
                static_assert(sizeof(row.data) == 16u * sizeof(float), "tree row must be 16 floats");
                std::memcpy(row.data, instance->data, sizeof(row.data));
                tree.instances.push_back(row);
            }
            level_shadow::Static drawn{};
            if (!level_shadow::selectTree(cat, treeBinding.visual, lod, kind, image, alphaRef, imageCount,
                    ordinal, drawn))
            {
                reject(vsn, psn, treeBinding.visual, "select_tree_failed");
                return false;
            }
            tree.draw = drawn;
            kc.trees.push_back(std::move(tree));
            kc.treeBatches += 1u;
            kc.treeInstances += static_cast<uint32_t>(tb.second.data.size());
            ++ordinal;
                return true;
            };
            if (!oneTree() && !dropCaster())
                return false;
        }
    }

    // N7 M2 D dynamic models: the whole pass-0 matrix list of this
    // cascade, groups in map order (rigidOrder is false on the
    // deferred sun contexts) and items one by one in stored order,
    // each taking the next dense ordinal right after the group's
    // tree batches. Every item yields exactly one model draw or the
    // view fails loudly; the portable validator requires
    // models.size() == dynamic, so the count is derived from the
    // accepted draws, never counted separately.
    const R_dsgraph::mapMatrix_T& dynGroups = graph.mapMatrixPasses[0][0];
    // Diagnostic: group order follows shader object addresses (pass_ptr_less).
    static const bool passOrderToken = r5_diag_gate::has("-r5_pass_order_trace");
    std::string passOrder;
    for (const auto& kv : dynGroups)
    {
        if (kv.first == nullptr || kv.second.items == nullptr)
        {
            reject(nullptr, nullptr, UINT32_MAX, "null_dynamic_group");
            return false;
        }
        if (passOrderToken)
        {
            char row[256];
            std::snprintf(row, sizeof(row), " %s@%p|%s@%p(%zu)",
                kv.first->vs->cName.c_str(), static_cast<const void*>(kv.first->vs._get()),
                kv.first->ps->cName.c_str(), static_cast<const void*>(kv.first->ps._get()),
                kv.second.items->size());
            passOrder += row;
        }
        for (const R_dsgraph::_MatrixItem& item : *kv.second.items)
        {
            const float lod = calcLOD(item.ssa);
            const uint32_t object = detail::shadowObjectId(item.pObject);
            const char* modelReason = nullptr;
            if (!level_shadow_model_bridge::consider(kv.first, item, lod, object,
                    transform, dev, play, pip, kc, ordinal, &modelReason))
            {
                if (!soft && level_recover::dropDraw(local ? "local_caster" : "shadow_caster", modelReason))
                    continue;
                failRun("shadow_model_rejected");
                return false;
            }
        }
    }
    kc.dynamic = static_cast<uint32_t>(kc.models.size());
    if (!passOrder.empty())
    {
        static std::mutex mutex;
        static std::set<std::string> seen;
        const std::lock_guard<std::mutex> lock(mutex);
        if (seen.insert(passOrder).second)
            Msg("PASSORDER frame=%u%s", dev, passOrder.c_str());
    }

    static_assert(sizeof(kc.transform) == 16u * sizeof(float), "cull_xform must be 16 floats");
    std::memcpy(kc.transform, &transform, sizeof(kc.transform));
    return true;
}

// N7 M2 sun (D) SPLIT timing scope. One object lives on the liveStatic
// view's stack in CRender::Render, spanning the early init/calculate site
// (after r_main.wait_static, before r_main.calculate_dynamic) and the
// original post-onMainDynamicEnd harvest site:
//
// - prepare(play) runs early. Loading views replay the 1e8ab6d3b
//   pre-playback verbatim (arm + perspective gates, real init/calculate,
//   immediate restore/release/park, no packets). Playback views run the real
//   init/calculate once and keep the three cascade contexts alive. Every
//   precondition the graphs assume (adapted sun nonnull, which init
//   dereferences; generation; share_sun off; pinned smapsize edges; identity
//   boot skip) is checked before init; the collecting check stays late.
// - consume(play, pip, dev, out) runs at the original harvest site: it walks
//   the kept early-calculated graphs exactly like the late harvest did (the
//   early-stored _MatrixItem.Matrix, ssa and cull xforms are carried in the
//   live graphs; actual palettes and rigid bone transforms are fetched here,
//   fresh), then restores/releases/parks once. A missing prepared run or a
//   closed collection fails closed without submitting.
//
// Noncopyable, no global or thread-local state; the destructor is an
// idempotent noexcept backstop that releases a kept run exactly once and is
// a side-effect-free no-op otherwise, so every failure path (including
// exceptions after init) ends released exactly once. No D3D11 submission, no
// state injection, no
// environment or diagnostic writes beyond the existing fail tokens. Split
// after the early72 pilot (which ran the whole sun block early and read
// stale PiP palettes plus wrong depth pixels): init/calculate moved early,
// the graph walk stayed late.
//
// Author: Muse Spark 1.3 (Meta, T3 Code)
class SplitSun
{
public:
    SplitSun(const SplitSun&) = delete;
    SplitSun& operator=(const SplitSun&) = delete;
    SplitSun(CRender& renderer, render_sun& sun) noexcept : renderer_(renderer), sun_(sun) {}
    ~SplitSun() noexcept { releaseSun(); }

    // Early half: after r_main.wait_static, before r_main.calculate_dynamic.
    // The caller joins particles/bones/sectors first, as the pilot did.
    // Returns true unless the run poisoned; loading preplay keeps nothing.
    bool prepare(uint32_t play)
    {
        const bool loading = (play == level_live::kUnavailablePlay) && !level_lighting_bridge::sunArmed(play);
        if (loading)
        {
            // Loading pre-playback, verbatim 1e8ab6d3b gates: arm live, boot
            // identity skipped, perspective projection proven before traversal.
            if (!(level_lighting_bridge::sun() && level_lighting_bridge::active() &&
                    level_lighting_bridge::state().deferred))
                return true;
            if (level_lighting_bridge::isIdentityProjection(Device.mProject))
                return true;
            if (!projectionValid())
            {
                level_live_bridge::fail("shadow_preplay_projection");
                return false;
            }
            if (smart_cast<light*>(renderer_.Lights.sun_adapted._get()) == nullptr)
            {
                level_live_bridge::fail("shadow_no_adapted_sun");
                return false;
            }
            try
            {
                sun_.init();
                if (!sun_.o.active || sun_.sun == nullptr)
                {
                    sun_.o.active = false;
                    level_live_bridge::fail("shadow_sun_inactive");
                    return false;
                }
                haveContexts_ = true;
                sun_.calculate();
            }
            catch (...)
            {
                releaseSun();
                level_live_bridge::fatal("shadow_preplay_exception");
                return false;
            }
            releaseSun();
            return true;
        }

        // Playback early half: the old harvest call-site gate plus the boot
        // skip. Collecting is still closed here (beginGBuffer runs later), so
        // it is checked only at consume.
        if (!level_lighting_bridge::sunArmed(play))
            return true;
        if (level_lighting_bridge::isIdentityProjection(Device.mProject))
            return true;
        // Armed playback requires a real adapted sun: a null reference
        // poisons instead of publishing a sunless stream.
        if (smart_cast<light*>(renderer_.Lights.sun_adapted._get()) == nullptr)
        {
            level_live_bridge::fail("shadow_no_adapted_sun");
            return false;
        }
        if (level_live_bridge::state().generation == 0)
        {
            level_live_bridge::fail("shadow_no_generation");
            return false;
        }
        // The reference uses fixed edges. Interactive play and native-only
        // replays carry the actual renderer options through allocation,
        // sampling and dumps (lead items 203 and 232).
        if (r5_options::pick(ps_r_3dss_pip_share_sun, 0) != 0)
        {
            level_live_bridge::fail("shadow_share_sun_enabled");
            return false;
        }
        const bool preview = level_interactive::enabled() || r5_options::substitute();
        if (preview)
        {
            sizes_.nearEdge = renderer_.o.sun_cascades_smapsize[0];
            sizes_.farEdge = renderer_.o.sun_cascades_smapsize[2];
        }
        for (uint32_t c = 0; c < 3u; ++c)
        {
            if (!sizes_.valid() || renderer_.o.sun_cascades_smapsize[c] != sizes_.edge(c))
            {
                level_live_bridge::fail("shadow_smapsize_unpinned");
                return false;
            }
        }
        // Interactive quality selection by GPT-6.3 Astra (Codex). Snapshot
        // once per view, before the graph is built. R4-only screen-space
        // passes cannot change the native receiver or poison the level.
        const bool ssfx = ps_r2_ls_flags.test(R2FLAGEXT_SSFX_SHADOWS);
        const bool sss = ps_r2_ls_flags.test(R2FLAGEXT_SSFX_SSS);
        quality_ = ps_r_sun_quality;
        if (!level_receiver::sunSamples(quality_) ||
            (!preview && (quality_ || ssfx || sss)) ||
            r5_options::pick(ps_r2_sun_depth_near_scale, 1.f) != 1.f ||
            r5_options::pick(ps_r2_sun_depth_far_scale, 1.f) != 1.f)
        {
            level_live_bridge::fail("shadow_stock_unpinned");
            return false;
        }
        if (preview)
        {
            const uint32_t options = quality_ | (ssfx ? 8u : 0u) | (sss ? 16u : 0u);
            static uint32_t lastOptions = ~0u; // immediate render thread
            if (lastOptions != options)
            {
                Msg("N7SUN quality=%u taps=%u unsupported_ssfx_shadows=%u unsupported_sss=%u",
                    quality_, level_receiver::sunSamples(quality_), unsigned(ssfx), unsigned(sss));
                lastOptions = options;
            }
        }
        try
        {
            sun_.init();
            if (!sun_.o.active || sun_.sun == nullptr)
            {
                sun_.o.active = false;
                level_live_bridge::fail("shadow_sun_inactive");
                return false;
            }
            haveContexts_ = true;
            // The only graph fill: real cascade build on this thread, never
            // run/sync/render/flush. Graphs stay alive for consume.
            sun_.calculate();
        }
        catch (...)
        {
            releaseSun();
            level_live_bridge::fatal("shadow_exception");
            return false;
        }
        kept_ = true;
        return true;
    }

    // Late half: the original post-onMainDynamicEnd harvest site. Walks the
    // kept graphs, then restores/releases/parks once. The caller passes null
    // to commit on false so the presence check fails before any enqueue,
    // while its existing cleanup still runs.
    bool consume(uint32_t play, bool pip, uint32_t dev, level_live_bridge::SunInput& out)
    {
        out = level_live_bridge::SunInput{};
        if (!level_live_bridge::collecting())
        {
            releaseSun();
            level_live_bridge::fail("shadow_not_collecting");
            return false;
        }
        // Fail closed when the early half never armed this playback view (or
        // already poisoned): never walk without prepared graphs and never
        // release contexts twice.
        if (!kept_ || !haveContexts_)
        {
            releaseSun();
            level_live_bridge::fail("shadow_not_prepared");
            return false;
        }
        return fill(play, pip, dev, out);
    }

private:
    // Idempotent, verbatim 1e8ab6d3b lambda: a never-prepared unarmed or boot
    // view is a no-op with no side effects (o.active untouched); a prepared
    // run restores/releases/parks exactly once, so destructor, catch and
    // failure paths stay safe on re-entry. The inactive-init path parks
    // o.active at its own site, as before.
    void releaseSun() noexcept
    {
        if (!haveContexts_)
            return;
        haveContexts_ = false;
        kept_ = false;
        // Restored exactly as render() does, then every context released and
        // the phase parked, on success and on every failure alike.
        if (sun_.need_to_render_sunshafts)
            sun_.m_sun_cascades[R__NUM_SUN_CASCADES - 1u].reset_chain =
                sun_.last_cascade_chain_mode;
        for (uint32_t c = 0; c < R__NUM_SUN_CASCADES; ++c)
            renderer_.release_context(sun_.contexts_ids[c]);
        sun_.o.active = false;
    }

    // N7 M4 level receiver (C): the pinned stock sun matrices of this view,
    // computed with exactly the operations and order of accum_direct_cascade
    // (r4_rendertarget_accum_direct.cpp:57-119). L_dir is the adapted sun
    // direction through the live Device.mView, normalized once; X.D[c].combine
    // is the adapted sun's own cascade combine, already written by the early
    // calculate of this view. volume[c] is that combine times Device.mInvView;
    // shadow[c] is the final m_shadow: the per-cascade texel adjust (near depth
    // scale for cascade 0, far otherwise, the cascade's real bias as the z
    // translation) applied to the combine, then mInvView, and on the far
    // cascade (SE_SUN_FAR) the TSM bias translation along L_dir. Rows are copied
    // through the live matrix words only: no D3D call, no state change, no
    // readback. The caller poisons when this returns false.
    bool fillReceiver(uint32_t generation, level_receiver::Stream& receiver)
    {
        static_assert(sizeof(receiver.volume[0]) == 16u * sizeof(float), "receiver volume row must copy 16 floats");
        static_assert(sizeof(receiver.shadow[0]) == 16u * sizeof(float), "receiver shadow row must copy 16 floats");
        static_assert(R__NUM_SUN_CASCADES == 3u, "receiver rows cover exactly 3 cascades");

        light* sun = smart_cast<light*>(renderer_.Lights.sun_adapted._get());
        if (sun == nullptr)
            return false;

        Fvector L_dir;
        Device.mView.transform_dir(L_dir, sun->direction);
        L_dir.normalize();

        for (uint32_t c = 0; c < R__NUM_SUN_CASCADES; ++c)
        {
            const float fRange = r5_options::pick(
                (c == 0u) ? ps_r2_sun_depth_near_scale : ps_r2_sun_depth_far_scale, 1.f);
            const float fBias = sun_.m_sun_cascades[c].bias;
            const Fmatrix m_TexelAdjust = {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f,
                0.0f, 0.0f, fRange, 0.0f, 0.5f, 0.5f, fBias, 1.0f};
            const Fmatrix& combine = sun->X.D[c].combine;

            Fmatrix volume;
            volume.mul(combine, Device.mInvView);

            Fmatrix xf_project;
            xf_project.mul(m_TexelAdjust, combine);
            Fmatrix m_shadow;
            m_shadow.mul(xf_project, Device.mInvView);
            if (c == 2u)
            {
                // SE_SUN_FAR tsm-bias, verbatim accum_direct_cascade 111-119.
                Fvector bias;
                bias.mul(L_dir, ps_r2_sun_tsm_bias);
                Fmatrix bias_t;
                bias_t.translate(bias);
                m_shadow.mulB_44(bias_t);
            }

            std::memcpy(receiver.volume[c], &volume.m[0][0], sizeof(receiver.volume[c]));
            std::memcpy(receiver.shadow[c], &m_shadow.m[0][0], sizeof(receiver.shadow[c]));
        }

        receiver.active = true;
        receiver.quality = quality_;
        receiver.generation = generation;
        return receiver.generation != 0u && level_receiver::validate(receiver);
    }

    // Perspective gate for the loading pre-playback, verbatim 1e8ab6d3b.
    static bool projectionValid() noexcept
    {
        float proj[16];
        static_assert(sizeof(proj) == sizeof(Device.mProject), "pre-playback sun copies the full projection");
        std::memcpy(proj, &Device.mProject, sizeof(proj));
        for (uint32_t i = 0; i < 16u; ++i)
        {
            if (!std::isfinite(proj[i]))
                return false;
        }
        return std::fabs(static_cast<double>(proj[11]) - 1.0) <=
                level_lighting::detail::kUnitTolerance &&
            proj[15] == 0.0f && proj[0] > 0.0f && proj[5] > 0.0f && proj[14] < 0.0f;
    }

    // Late graph walk, exactly like the late harvest did. The early-stored
    // _MatrixItem.Matrix, ssa and cull xforms are carried in the live graphs;
    // actual palettes and rigid bone transforms are fetched here, fresh.
    bool fill(uint32_t play, bool pip, uint32_t dev, level_live_bridge::SunInput& out)
    {
        static_assert(R__NUM_SUN_CASCADES == 3u, "sun harvest walks exactly 3 cascades");
        // Local aliases so the walk below stays verbatim.
        CRender& renderer = renderer_;
        render_sun& sun = sun_;
        const uint32_t liveGen = level_live_bridge::state().generation;

        try
        {

        level_shadow::Stream stream{};
        stream.active = true;
        stream.generation = liveGen;
        stream.sizes = sizes_;
        stream.emptyCascades = HW.nativeOnly;
        uint32_t pending[3] = {};

        // The stream wind is always real on an armed profile, copied
        // unchanged from the live environment exactly as the R4 recorder
        // binds it (wind_direction/wind_velocity, wind_anim xyz,
        // ps_ssfx_wind_trees xyzw). The image is the load-time sun wind
        // append resolved through the gloss name map, never a hardcoded
        // index or asset name. A missing environment or an unarmed gloss
        // wind map fails closed before any cascade is read.
        {
            const level_gloss_loader::State& gloss = level_gloss_loader::state();
            if (!gloss.windNone && (!gloss.windArmed || gloss.windImage == level_gloss::unused))
            {
                releaseSun();
                level_live_bridge::fail("shadow_wind_not_loaded");
                return false;
            }
            if (g_pGamePersistent == nullptr || g_pGamePersistent->Environment().CurrentEnv == nullptr)
            {
                releaseSun();
                level_live_bridge::fail("shadow_null_environment");
                return false;
            }
            const CEnvDescriptorMixer& env = *g_pGamePersistent->Environment().CurrentEnv;
            stream.wind.image = gloss.windImage;
            stream.wind.none = gloss.windNone;
            stream.wind.direction = env.wind_direction;
            stream.wind.velocity = env.wind_velocity;
            stream.wind.anim[0] = g_pGamePersistent->Environment().wind_anim.x;
            stream.wind.anim[1] = g_pGamePersistent->Environment().wind_anim.y;
            stream.wind.anim[2] = g_pGamePersistent->Environment().wind_anim.z;
            stream.wind.setup[0] = ps_ssfx_wind_trees.x;
            stream.wind.setup[1] = ps_ssfx_wind_trees.y;
            stream.wind.setup[2] = ps_ssfx_wind_trees.z;
            stream.wind.setup[3] = ps_ssfx_wind_trees.w;
        }

        for (uint32_t c = 0; c < 3u; ++c)
        {
            level_shadow::Cascade& kc = stream.cascades[c];
            R_dsgraph_structure& graph = renderer.get_context(sun.contexts_ids[c]);

            if (!collectShadowGraph(graph, sun.contexts_ids[c], sun.m_sun_cascades[c].cull_xform,
                    stream.wind.image, dev, play, pip, kc, pending[c], false))
            {
                releaseSun();
                return false;
            }
        }

        // N7 M4 level receiver (C): the pinned stock matrices of the same
        // adapted sun, filled after the genuine cascades were calculated and
        // before the release, generation = stream.generation.
        level_receiver::Stream receiver{};
        if (!fillReceiver(stream.generation, receiver))
        {
            releaseSun();
            level_live_bridge::fail("shadow_receiver_invalid");
            return false;
        }

        releaseSun();
        out.stream = std::move(stream);
        out.pending[0] = pending[0];
        out.pending[1] = pending[1];
        out.pending[2] = pending[2];
        out.receiver = receiver;
        return true;
    }
    catch (...)
    {
        releaseSun();
        level_live_bridge::fatal("shadow_exception");
        return false;
    }
    }

    CRender& renderer_;
    render_sun& sun_;
    level_shadow::SunSizes sizes_{};
    uint32_t quality_ = 0;
    bool haveContexts_ = false;
    bool kept_ = false;
}; // class SplitSun

} // namespace level_shadow_bridge
