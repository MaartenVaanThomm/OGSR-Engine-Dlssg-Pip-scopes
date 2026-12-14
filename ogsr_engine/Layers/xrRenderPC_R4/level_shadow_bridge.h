#pragma once
// N7 M2 sun static shadow caster producer (D). Included from R4 translation
// units after stdafx.h / r4.h only: harvests the genuine R4 sun cascade
// graphs into a portable level_shadow::Stream, once per armed playback view.
// Never include from a backend header.
//
// Scope: the exact once-only -level_sun arm is parsed in
// level_lighting_bridge.h (duplicate or no -level_deferred fails loudly).
// On an armed playback view CRender::Render calls harvest() LATE in the
// liveStatic branch, after onMainDynamicEnd and before the view commit: it
// runs the real r_sun.init()/calculate() once for the view (never
// run/sync/render/flush), requires an adapted sun, share_sun off and the
// pinned shadow-target edges, then walks genuine priority-0 pass-0 graphs
// irrespective of camera. Groups order desc SSA then refOrder, leaves sort
// desc SSA with the same ranges::sort comparators as r_dsgraph_render.cpp,
// tree batches count in map order, dynamic matrix items count separately.
// Dense submitted ordinal across regular static leaves AND tree batches
// (dynamics and pending singletons consume none). No global last-view
// scratch: the caller-local level_live_bridge::SunInput is the only channel
// into commit(). No D3D11 submissions, loads or readbacks, no waits, no
// exceptions escape; reset_chain is restored as render() does and all
// contexts are released with o.active parked even on failures. Additive
// only: unarmed runs never enter.
//
// Per cascade the LEVELSUN row (emitted by the commit, active streams only)
// carries the pending count: unbatched tree-shader singleton leaves, counted
// by VS family before ordinary dispatch (observed MT_NORMAL extras), never
// submitted, never conflated with treeBatches. Cutout always resolves its
// stage-0 image through the cached gloss lookup with no loads and the live
// ps_r_alphatest_threshold (the LEVELMAT bind threshold differs).
//
// Author: Muse Spark 1.3 (Meta, T3 Code)

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "../../Include/level_shadow.h"
#include "../../Include/level_texture.h"
#include "../../xrGame/ImmersionReplay.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "render_phase_sun.h"
#include "level_gloss_loader.h"
#include "level_lighting_bridge.h"
#include "level_live_bridge.h"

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

} // namespace detail

// Harvests one view's static shadow casters. The caller runs it only when
// level_lighting_bridge::sunArmed(play) holds. Returns true with out holding
// the active stream; returns false after poisoning when the run can no
// longer stay silent (a missing or inactive adapted sun fails too: armed
// playback requires all three real sun cascades).
// The caller passes null to commit on false so the presence check fails
// before any enqueue, while its existing cleanup still runs.
inline bool harvest(
    CRender& renderer,
    render_sun& sun,
    bool pip,
    uint32_t dev,
    uint32_t play,
    level_live_bridge::SunInput& out)
{
    out = level_live_bridge::SunInput{};
    static_assert(R__NUM_SUN_CASCADES == 3u, "sun harvest walks exactly 3 cascades");

    // Armed playback requires a real adapted sun: a null reference poisons
    // instead of publishing a sunless stream. Disabled streams stay legal
    // only on unarmed or non-playback views, which never reach this call.
    light* adapted = smart_cast<light*>(renderer.Lights.sun_adapted._get());
    if (adapted == nullptr)
    {
        level_live_bridge::fail("shadow_no_adapted_sun");
        return false;
    }
    if (!level_live_bridge::collecting())
    {
        level_live_bridge::fail("shadow_not_collecting");
        return false;
    }
    const uint32_t liveGen = level_live_bridge::state().generation;
    if (liveGen == 0)
    {
        level_live_bridge::fail("shadow_no_generation");
        return false;
    }
    // Coordinator configuration: deterministic harvest needs share_sun off
    // and the pinned shadow-target edges. Portable constants matching the
    // verified current r5::native::ShadowTargets::edge API (2048/2048/1024);
    // the R4 TU stays free of D3D12 backend headers.
    if (ps_r_3dss_pip_share_sun != 0)
    {
        level_live_bridge::fail("shadow_share_sun_enabled");
        return false;
    }
    constexpr uint32_t kPinnedSunEdges[3] = {2048u, 2048u, 1024u};
    for (uint32_t c = 0; c < 3u; ++c)
    {
        if (renderer.o.sun_cascades_smapsize[c] != kPinnedSunEdges[c])
        {
            level_live_bridge::fail("shadow_smapsize_unpinned");
            return false;
        }
    }

    bool haveContexts = false;
    auto releaseSun = [&]() {
        if (!haveContexts)
            return;
        haveContexts = false;
        // Restored exactly as render() does, then every context released and
        // the phase parked, on success and on every failure alike.
        if (sun.need_to_render_sunshafts)
            sun.m_sun_cascades[R__NUM_SUN_CASCADES - 1u].reset_chain =
                sun.last_cascade_chain_mode;
        for (uint32_t c = 0; c < R__NUM_SUN_CASCADES; ++c)
            renderer.release_context(sun.contexts_ids[c]);
        sun.o.active = false;
    };

    // One bounded diagnostic row for the first failing leaf
    // (family/visual/reason), then poison. At most one row per run: fail()
    // keeps the first token and every failure path returns immediately.
    auto reject = [&](const char* vsn, const char* psn, uint32_t visual, const char* reason) {
        Msg("LEVELSUNREJECT %u %u %s %.64s %.64s %u %s", dev, play, pip ? "pip" : "main",
            vsn != nullptr ? vsn : "null", psn != nullptr ? psn : "null", visual,
            reason != nullptr ? reason : "unknown");
        level_live_bridge::fail("shadow_leaf_rejected");
    };

    try
    {
        sun.init();
        if (!sun.o.active || sun.sun == nullptr)
        {
            sun.o.active = false;
            level_live_bridge::fail("shadow_sun_inactive");
            return false;
        }
        haveContexts = true;
        // The only graph fill: real cascade build on this thread, never
        // run/sync/render/flush. Graphs are read below, then released.
        sun.calculate();

        const level_catalog::Catalog& cat = level_catalog::instance();
        const uint32_t imageCount = static_cast<uint32_t>(level_texture::instance().names.size());
        const level_live_bridge::State& live = level_live_bridge::state();

        level_shadow::Stream stream{};
        stream.active = true;
        stream.generation = liveGen;
        uint32_t pending[3] = {};

        for (uint32_t c = 0; c < 3u; ++c)
        {
            level_shadow::Cascade& kc = stream.cascades[c];
            R_dsgraph_structure& graph = renderer.get_context(sun.contexts_ids[c]);

            for (uint32_t p = 0; p < 2u; ++p)
            {
                for (uint32_t i = 0; i < static_cast<uint32_t>(SHADER_PASSES_MAX); ++i)
                {
                    if (p == 0 && i == 0)
                        continue;
                    if (!graph.mapNormalPasses[p][i].empty() || !graph.mapMatrixPasses[p][i].empty())
                    {
                        releaseSun();
                        level_live_bridge::fail("shadow_later_pass_nonempty");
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
                    releaseSun();
                    level_live_bridge::fail("shadow_null_group");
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
                const bool realHs = (hs != nullptr) && (hs->sh != nullptr);
                const bool realDs = (ds != nullptr) && (ds->sh != nullptr);
                const bool opaquePair = detail::nameEq(vsn, "shadow_direct_base") && detail::nameEq(psn, "dumb");
                const bool cutoutPair = detail::nameEq(vsn, "shadow_direct_base_aref") &&
                    detail::nameEq(psn, "shadow_direct_base_aref");

                for (const R_dsgraph::_NormalItem& leaf : leaves)
                {
                    if (leaf.pVisual == nullptr)
                    {
                        releaseSun();
                        reject(vsn, psn, UINT32_MAX, "null_visual");
                        return false;
                    }
                    if (realHs || realDs)
                    {
                        releaseSun();
                        reject(vsn, psn, UINT32_MAX, realHs ? "hs_present" : "ds_present");
                        return false;
                    }
                    // Pending singletons first, by VS family: unbatched
                    // tree-shader leaves never dispatch as ordinary types.
                    if (detail::isTreeVs(vsn))
                    {
                        const auto pend = live.visuals.find(leaf.pVisual);
                        if (pend == live.visuals.end() || pend->second.generation != live.generation ||
                            live.generation == 0)
                        {
                            releaseSun();
                            reject(vsn, psn, UINT32_MAX, "pending_unmapped_visual");
                            return false;
                        }
                        ++pending[c];
                        continue;
                    }
                    if (!opaquePair && !cutoutPair)
                    {
                        releaseSun();
                        reject(vsn, psn, UINT32_MAX, "unknown_pair");
                        return false;
                    }
                    const auto found = live.visuals.find(leaf.pVisual);
                    if (found == live.visuals.end())
                    {
                        releaseSun();
                        reject(vsn, psn, UINT32_MAX, "unmapped_visual");
                        return false;
                    }
                    const level_live_bridge::Binding& binding = found->second;
                    if (binding.generation != live.generation || live.generation == 0)
                    {
                        releaseSun();
                        reject(vsn, psn, binding.visual, "identity_mismatch");
                        return false;
                    }
                    const level_catalog::VisualEntry* entry = cat.findVisual(binding.visual);
                    if (entry == nullptr || entry->levelIndex != binding.visual)
                    {
                        releaseSun();
                        reject(vsn, psn, binding.visual, "catalog_mismatch");
                        return false;
                    }
                    if (entry->shaderId != binding.shaderId || entry->type != binding.type)
                    {
                        releaseSun();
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
                            releaseSun();
                            reject(vsn, psn, binding.visual, "cutout_stage");
                            return false;
                        }
                        image = idOut;
                        alphaRef = ps_r_alphatest_threshold;
                    }
                    level_shadow::Static drawn{};
                    if (!level_shadow::select(
                            cat, binding.visual, renderLod, mode, image, alphaRef, imageCount, ordinal, drawn))
                    {
                        releaseSun();
                        reject(vsn, psn, binding.visual, "select_failed");
                        return false;
                    }
                    kc.statics.push_back(drawn);
                    ++ordinal;
                }

                for (const auto& tb : *grp.items->trees)
                {
                    kc.treeBatches += 1u;
                    kc.treeInstances += static_cast<uint32_t>(tb.second.data.size());
                    ++ordinal;
                }
            }

            const R_dsgraph::mapMatrix_T& dynGroups = graph.mapMatrixPasses[0][0];
            for (const auto& kv : dynGroups)
            {
                if (kv.second.items != nullptr)
                    kc.dynamic += static_cast<uint32_t>(kv.second.items->size());
            }

            static_assert(sizeof(kc.transform) == 16u * sizeof(float), "cull_xform must be 16 floats");
            std::memcpy(kc.transform, &sun.m_sun_cascades[c].cull_xform, sizeof(kc.transform));
        }

        releaseSun();
        out.stream = std::move(stream);
        out.pending[0] = pending[0];
        out.pending[1] = pending[1];
        out.pending[2] = pending[2];
        return true;
    }
    catch (...)
    {
        releaseSun();
        level_live_bridge::fail("shadow_exception");
        return false;
    }
}

} // namespace level_shadow_bridge
