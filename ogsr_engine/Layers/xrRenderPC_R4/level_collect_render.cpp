// The CPU scene collection branch of DX12's CRender::Render (2f2ca804c,
// r4_R_render.cpp, the liveStatic path) with the D3D11 target calls removed.
// Author of this adaptation: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#include "stdafx.h"
#include "../../xrGame/ImmersionReplay.h"
#include "../../xr_3da/igame_persistent.h"
#include "../xrRender/FBasicVisual.h"
#include "../../xr_3da/customhud.h"
#include "../../xr_3da/xr_object.h"
#include "level_live_bridge.h"
#include "level_rigid_bridge.h"
#include "level_hands_bridge.h"
#include "level_lighting_bridge.h"
#include "level_shadow_bridge.h"
#include "level_wallmark_bridge.h"
#include "level_particle_bridge.h"
#include "level_forward_bridge.h"
#include "level_emissive_bridge.h"
#include "level_transparent_bridge.h"
#include "level_meadow_bridge.h"
#include "level_local_bridge.h"
#include "level_collect_load.h"
#include "level_scope_lens.h"
#include "../../Include/vk_game_api.h"
#include "../../Include/vk_refused_settings.h"
#include "../../xr_3da/vk_startup.h"
#include "vk_level_backend.h"
#include <cstring>

void level_collect_load::updateSun(CRender& renderer) { level_lighting_bridge::updateSun(renderer, true, false); }

// DX12 empties the dsgraph contexts in CRender::End(). The harvesters only read
// the forward, sorted, distort, emissive and wallmark maps, so without this the
// maps grow every frame (particle_draw_limit, duplicated draws).
void CRender::EndCollectFrame()
{
    r_main.sync(); // Render may have returned before joining Calculate's job
    cleanup_contexts();
    // A poisoned collector never produces another picture. Stop at this
    // frame boundary instead of leaving the last loading screen on display.
    const auto& live = level_live_bridge::state();
    if (live.failed && vk_game::live && !vk_game::failed)
    {
        vk_game::failed = true;
        Msg("! R5VK scene collection stopped: %s", live.firstFailure);
        std::snprintf(vk_startup::collectionError, sizeof(vk_startup::collectionError),
            "Vulkan could not draw this level (%s). The game will close. "
            "The game log contains the rejected draw or setting.", live.firstFailure);
    }
}

void CRender::RenderCollect()
{
    ZoneScoped;
    auto& dsgraph = get_imm_context();

    if (ShouldSkipRender())
        return;
    if (m_bFirstFrameAfterReset)
    {
        m_bFirstFrameAfterReset = false;
        return;
    }

        r_main.ensure_calculate_static();
        r_main.wait_static();

        // Loaded parallax changes both terrain and shadow passes. Refuse
        // before any harvest, including the first frame after a level load.
        // Join the same outstanding scene jobs as the normal main walk.
        if (vk_refused::terrainHighLoaded)
        {
            if (update_sectors_awaiter.valid())
                update_sectors_awaiter.wait();
            r_main.calculate_dynamic();
            r_main.wait_dynamic();
            const int play = level_lighting_bridge::renderFrameIndex();
            VkRefuseLoadedTerrain(m_bRenderingPipScope,
                play < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(play));
            return;
        }

        // N7 M2 sun (D) SPLIT, early half: on an armed deferred view (loading
        // or playback, boot identity skipped) join the dynamic dependencies
        // as the early72 pilot did, then run the real r_sun.init/calculate
        // once on this thread, never run/sync/render/flush. An unarmed loading
        // view restores/parks immediately with no packets; armed views keep the
        // calculated contexts alive in splitSun until the original harvest
        // site below. Unarmed runs never enter. No beginGBuffer or camera
        // work moves here.
        // Split after the early72 pilot by Muse Spark (Meta MSL, T3 Code).
        level_shadow_bridge::SplitSun splitSun(*this, r_sun);
        {
            const int sunPlayIdx = level_lighting_bridge::renderFrameIndex();
            const uint32_t sunPlay =
                sunPlayIdx < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(sunPlayIdx);
            if ((sunPlay == level_live::kUnavailablePlay || level_lighting_bridge::sunArmed(sunPlay)) &&
                level_lighting_bridge::sun() && level_lighting_bridge::active() &&
                level_lighting_bridge::state().deferred)
            {
                calculate_particles_wait();
                calculate_bones_wait();
                if (update_sectors_awaiter.valid())
                    update_sectors_awaiter.wait();
                splitSun.prepare(sunPlay);
                // N7 M4 meadow grass (D): on an unarmed loading view under the
                // exact -level_fx arm, reconcile the sibling's pending async
                // grass load only - no stream, no harvest. Playback and
                // unarmed runs never enter.
                if (sunPlay == level_live::kUnavailablePlay && level_lighting_bridge::fx() &&
                    !level_lighting_bridge::sunArmed(sunPlay))
                    (void)level_grass_bridge::join(Details);
            }
        }

        // N7 M1 lighting: the armed native view exports the real light package
        // exactly once per view, synchronously on this thread after the sector
        // update and before the dynamic walk - no new async worker, no D3D11
        // submission and no occlusion query. The walk moves and dims muzzle
        // lights (CShootingObject::RenderLight) and export_to copies them into
        // the shadow faces, so exporting first gives R4's previous-tick values.
        // The candidates join the
        // view inside level_live_bridge::commit. Unarmed runs never enter the
        // gate and keep the original no-ExportLights behavior of this mode.
        if (update_sectors_awaiter.valid())
            update_sectors_awaiter.wait();
        if (level_lighting_bridge::beginLightView(Device.dwFrame, m_bRenderingPipScope, true))
            ExportLights();

        r_main.calculate_dynamic();
        r_main.wait_dynamic();

        {
            level_live_bridge::beginGBuffer();
            dsgraph.collect_graph_static();
        }

        // N6 M1 rigid: the same view also harvests its pass-0 dynamic list in
        // the original order, without issuing any D3D11 call. The stream joins
        // the view inside level_live_bridge::commit, which dispatches it. The
        // graph is only entered after the producer opened the view, so a
        // producer that refuses can never fall through to D3D11 here.
        const bool rigidArmed = level_rigid_bridge::native() && level_live_bridge::collecting();
        if (rigidArmed && level_rigid_bridge::beginView(Device.dwFrame, m_bRenderingPipScope))
            dsgraph.collect_graph_dynamic();

        // Scope lens entries of this view: the HUD scope list is never harvested; the
        // mapHUD and distortion skips add to these where they happen.
        if (!m_bRenderingPipScope)
        {
            level_scope_lens::hud = level_scope_lens::distort = 0;
            level_hud_parts::collected.clear();
            dsgraph.mapScopeHUD.traverse_left_right(dsgraph.context_id, level_scope_lens::hudEntry);
        }

        // N6 M3 hands: main view only, at the end of that same immediate
        // priority-0 normal dynamic traversal and before the view commit. The
        // native path issues no D3D11 call here: it harvests the frame's main
        // mapHUD and replays only the CPU-observable side effects of the hand
        // leaves.
        if (!m_bRenderingPipScope)
            level_hands_bridge::onMainDynamicEnd(dsgraph, false);

        // N7 M2 sun (D) SPLIT, late half at the original harvest site: armed
        // playback views consume the early-calculated cascade graphs kept
        // alive in splitSun, walking them exactly like the late harvest did
        // (actual palettes and rigid bone transforms are fetched here, fresh;
        // early-stored matrices, ssa and cull xforms are carried in the live
        // graphs), then restore/release/park once. Unarmed runs skip this; a
        // poisoned or missing prepared run passes null so commit fails the
        // presence check and skips enqueue, with the cleanup below still
        // running. An unarmed loading view already ran early; nothing reruns here.
        level_live_bridge::SunInput sunInput{};
        level_live_bridge::SunInput* sunArg = nullptr;
        {
            const int sunPlayIdx = level_lighting_bridge::renderFrameIndex();
            const uint32_t sunPlay =
                sunPlayIdx < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(sunPlayIdx);
            if (level_lighting_bridge::sunArmed(sunPlay))
            {
                sunArg = &sunInput;
                if (!splitSun.consume(sunPlay, m_bRenderingPipScope, Device.dwFrame, sunInput))
                    sunArg = nullptr;
            }
        }

        // N7 M4 fx wallmarks (D): on the exact -level_fx arm, passively
        // harvest this view's immediate mapWmark in its real front-to-back
        // order after the sun consume and before this commit - strictly
        // read-only, nothing is cleared or rendered here. The stream joins
        // the view inside level_live_bridge::commit. Unarmed runs never
        // enter this gate and keep the original behavior.
        if (level_lighting_bridge::fx() && sunArg != nullptr)
            level_wallmark_bridge::harvest(dsgraph, sunInput);
        if (level_lighting_bridge::fx() && sunArg != nullptr)
            level_particle_bridge::harvest(dsgraph, sunInput);
        if (level_lighting_bridge::fx() && sunArg != nullptr)
            level_forward_bridge::harvest(dsgraph, sunInput);
        // N7 M4 emissive (D): on the exact -level_fx arm, passively harvest
        // this view's immediate mapEmissive in its real front-to-back order
        // after the forward harvest and before this commit - strictly
        // read-only, nothing is cleared or rendered here. The stream joins
        // the view inside level_live_bridge::commit. Unarmed runs never
        // enter this gate and keep the original behavior.
        if (level_lighting_bridge::fx() && sunArg != nullptr)
        {
            const int emitPlayIdx = level_lighting_bridge::renderFrameIndex();
            const uint32_t emitPlay =
                emitPlayIdx < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(emitPlayIdx);
            level_emissive_bridge::harvest(dsgraph, sunInput, Device.dwFrame, emitPlay, m_bRenderingPipScope);
        }
        // N7 M4 transparent (D): on the exact -level_fx arm, passively
        // harvest this view's immediate mapSorted and mapDistort in their
        // real render order after the emissive harvest and before this
        // commit - strictly read-only, nothing is cleared or rendered here.
        // The stream joins the view inside level_live_bridge::commit. Unarmed
        // runs never enter this gate and keep the original behavior.
        if (level_lighting_bridge::fx() && sunArg != nullptr)
        {
            const int transPlayIdx = level_lighting_bridge::renderFrameIndex();
            const uint32_t transPlay =
                transPlayIdx < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(transPlayIdx);
            level_transparent_bridge::harvest(dsgraph, sunInput, Device.dwFrame, transPlay, m_bRenderingPipScope);
        }
        // N7 M4 meadow (D): on the exact -level_fx arm, passively harvest
        // this view's live lstLODs plus the sibling grass batches after the
        // transparent harvest and before this commit - strictly read-only,
        // nothing is cleared or rendered here. The stream joins the view
        // inside level_live_bridge::commit. Unarmed runs never enter this
        // gate and keep the original behavior.
        if (level_lighting_bridge::fx() && sunArg != nullptr)
        {
            const int meadowPlayIdx = level_lighting_bridge::renderFrameIndex();
            const uint32_t meadowPlay =
                meadowPlayIdx < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(meadowPlayIdx);
            level_meadow_bridge::harvest(dsgraph, sunInput, Details, Device.dwFrame, meadowPlay, m_bRenderingPipScope);
        }
        // N7 M4 local lights (D): on the exact -level_fx arm, harvest one
        // volume per shadowed local light of this view after the meadow
        // harvest and before this commit. The harvest calls the CPU light
        // optimization (optimize_smap_size) and the shadow-graph build
        // (collectShadowGraph) on a copied light package; it does no D3D
        // submission and no draining of camera lists. The stream joins the
        // view inside level_live_bridge::commit. Unarmed runs never enter
        // this gate and keep the original behavior.
        if (level_lighting_bridge::fx() && sunArg != nullptr)
        {
            const int localPlayIdx = level_lighting_bridge::renderFrameIndex();
            const uint32_t localPlay =
                localPlayIdx < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(localPlayIdx);
            level_local_bridge::harvest(*this, dsgraph, sunInput, Device.dwFrame, localPlay, m_bRenderingPipScope);
        }

        float liveVp[16];
        static_assert(sizeof(liveVp) == sizeof(Device.mFullTransform), "live VP must copy the full camera matrix");
        std::memcpy(liveVp, &Device.mFullTransform, sizeof(liveVp));
        const int64_t liveSector = last_sector_id == IRender_Sector::INVALID_SECTOR_ID
            ? level_live::kUnknownSector
            : static_cast<int64_t>(last_sector_id);
        level_live_bridge::commit(*this, m_bRenderingPipScope, Device.dwFrame,
            Target->GetRenderWidth(), Target->GetRenderHeight(), liveVp, liveSector, sunArg);
        // A live view that bailed before handing the stream over leaves the
        // rigid request closed here; a producer failure keeps it so commit
        // above failed instead of publishing a static-only view.
        if (level_rigid_bridge::requested())
            level_rigid_bridge::cancel();
        if (level_hands_bridge::requested())
            level_hands_bridge::cancel();
        if (level_lighting_bridge::requested())
            level_lighting_bridge::cancel();

        // Bypass skips phase_combine and scope depth/sorted draws; retire the
        // main-view scope HUD maps after commit (and reticle harvest) so stale
        // entries never cross frames or zoom reentry.
        if (!m_bRenderingPipScope)
        {
            dsgraph.mapScopeHUD.clear();
            dsgraph.mapScopeHUDSorted.clear();
            dsgraph.mapScopeHUDSorted2.clear();
        }

}
