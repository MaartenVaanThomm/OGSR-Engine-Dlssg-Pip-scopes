#include "stdafx.h"
#include "../xrRender/r5_options.h"
#include "../../Include/r5_audit.h"
#include "../../Include/r5_timing.h"
#include "../../xr_3da/environment.h"
#include "../../xr_3da/Rain.h"
#include "../../xrGame/ImmersionReplay.h"
#include "r4_draw_capture.h"
#include "level_view_bridge.h"
#include "level_live_bridge.h"
#include "level_opaque_control.h"
#include "level_rigid_bridge.h"
#include "level_hands_bridge.h" // N6 M3 first-person hand producer entry
#include "level_lighting_bridge.h" // N7 M1 lighting input producer entry
#include "level_shadow_bridge.h" // N7 M2 sun shadow caster producer entry
#include "level_dynamic_wallmark_bridge.h"
#include "level_wallmark_bridge.h" // N7 M4 fx level wallmark producer entry
#include "level_particle_bridge.h" // N7 M4 fx particle producer entry
#include "level_forward_bridge.h" // N7 M4 fx priority-one static forward producer entry
#include "level_emissive_bridge.h" // N7 M4 fx lamp/emissive deferred producer entry
#include "level_transparent_bridge.h" // N7 M4 fx transparent producer entry
#include "level_meadow_bridge.h" // N7 M4 fx meadow lod/grass producer entry
#include "level_local_bridge.h" // N7 M4 fx local-light receiver producer entry
#include "level_wet_bridge.h" // native-only rain occlusion map and wet surfaces
#include "r4_rigid_issue.h" // N6 M1 independent R4 issue observer hooks
#include "../xrRenderDX10/level_live_mode.h"
#include <cstring>
#include "r4_attachment.h"
#include "r4_twin.h"
#include "r4_density.h"
#include "r4_pass_inventory_frame.h"
#include "../../xr_3da/igame_persistent.h"
#include "../xrRender/FBasicVisual.h"
#include "../../xr_3da/customhud.h"
#include "../../xr_3da/xr_object.h"

#include "../xrRender/QueryHelper.h"

#include "FidelityFX/host/ffx_fsr3.h"

#include "pip_tracy_zones.h"

IC bool pred_sp_sort(ISpatial* _1, ISpatial* _2)
{
    const float d1 = _1->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
    const float d2 = _2->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
    return d1 < d2;
}

constexpr float PUDDLES_RENDER_RANGE_SQR{_sqr(150.f)};
constexpr float BASE_FOV{67.f};

// Aproximate, adjusted by fov, distance from camera to position (For right work when looking though binoculars and scopes)

IC float GetDistFromCamera(const Fvector& from_position)
{
    const float distance = Device.vCameraPosition.distance_to(from_position);
    const float fov_K = BASE_FOV / Device.fFOV;
    const float adjusted_distane = distance / fov_K;

    return adjusted_distane;
}

bool CRender::InFieldOfViewR(Fvector pos, float max_dist, bool check_direction)
{
    const float dist = GetDistFromCamera(pos);

    if (dist > max_dist)
        return false;

    //if (check_direction)
    //{
    //    Fvector toObject;
    //    toObject.sub(pos, Device.vCameraPosition);
    //    toObject.normalize();

    //    const Fvector cameraDirection = Device.vCameraDirection;
    //    const float dotProduct = cameraDirection.dotproduct(toObject);
    //    if (dotProduct < 0 && dist > 2)
    //        return false;
    //}

    return true;
}

bool RESET_SECTORS_HACK{}; //После загрузки сейва на той же локе, пока не двинешься с места, сектор не хочет меняться

void CRender::main_pass_static(R_dsgraph_structure& dsgraph)
{
    ZoneScoped;

    bool sectors_added = false;

    if (!ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_SECTORS))
    {
        // Detect camera-sector
        if (RESET_SECTORS_HACK || !Device.vCameraPositionSaved.similar(Device.vCameraPosition, EPS_L))
        {
            //if (RESET_SECTORS_HACK)
            //    Msg("~~Reset sectors after game load!");
            RESET_SECTORS_HACK = false;

            const auto sector_id = detect_sector(main_xrc, Device.vCameraPosition);
            if (sector_id != IRender_Sector::INVALID_SECTOR_ID)
            {
                if (sector_id != last_sector_id)
                {
                    g_pGamePersistent->OnSectorChanged(sector_id);

                    MsgDbg("~ Actor Sector changed! id=%d", sector_id);
                }

                last_sector_id = sector_id;
            }
            else
                MsgDbg("! detect_sector return INVALID_SECTOR_ID!");
        }

        // Save and build new frustum, disable HOM
        if (rmPortals)
        {
            // Check if camera is too near to some portal - if so force DualRender
            constexpr float eps = 1.f;

            Fvector box_radius;
            box_radius.set(eps, eps, eps);

            main_xrc.box_query(CDB::OPT_FULL_TEST, rmPortals, Device.vCameraPosition, box_radius);
            if (main_xrc.r_count() > 0)
            {
                MsgDbg("~ Enable dual render.");

                for (size_t K = 0; K < main_xrc.r_count(); K++)
                {
                    const int id = main_xrc.r_begin()[K].id;
                    const size_t portal_id = rmPortals->get_tris()[id].dummy;

                    CPortal* pPortal = dsgraph.sector_portals_structure.Portals[portal_id];
                    pPortal->bDualRender = TRUE; // this should be set on each frame as PortalTraverser will reset it
                }
            }
        }

        // Calculate sector(s) and their objects
        if (last_sector_id != IRender_Sector::INVALID_SECTOR_ID
            && last_sector_id != largest_sector_id)
        {
            constexpr int options = CPortalTraverser::VQ_HOM + CPortalTraverser::VQ_SSA + CPortalTraverser::VQ_FADE;

            // Traverse sector/portal structure
            CSector* root_sector = dsgraph.sector_portals_structure.Sectors.at(last_sector_id);
            dsgraph.PortalTraverser.traverse(root_sector, ViewBase, Device.vCameraPosition, Device.mFullTransform, options);

            xr_vector<CSector*>& sectors = dsgraph.PortalTraverser.r_sectors;

            static size_t cnt = 0;
            if (cnt != sectors.size())
            {
                MsgDbg("~ PortalTraverser Sector cnt changed = %d", cnt);
                cnt = sectors.size();
            }

            if (!sectors.empty())
            {
                // Determine visibility for static geometry hierrarhy
                for (const auto& r_sector : sectors)
                {
                    dxRender_Visual* root = r_sector->root();
                    for (u32 v_it = 0; v_it < r_sector->r_frustums.size(); v_it++)
                    {
                        const auto& view = r_sector->r_frustums[v_it];
                        dsgraph.add_static(root, view, view.getMask());
                    }
                }

                sectors_added = true;
            }
        }
    }

    if (!sectors_added)
    {
        for (const auto& r_sector : dsgraph.sector_portals_structure.Sectors)
        {
            dsgraph.add_static(r_sector->root(), ViewBase, ViewBase.getMask());
        }
    }
}

void CRender::main_pass_dynamic(R_dsgraph_structure& dsgraph, bool fill_lights)
{
    ZoneScoped;

    // Calculate sector(s) and their objects

    // Traverse object database
    g_SpatialSpace->q_frustum(lstRenderables, 0, STYPE_RENDERABLE, ViewBase);

    // (almost) Exact sorting order (front-to-back)
    std::sort(lstRenderables.begin(), lstRenderables.end(), pred_sp_sort);

    // Determine visibility for dynamic part of scene
    if (dsgraph.phase == PHASE_NORMAL && !m_bRenderingPipScope)
    {
        // update light-vis for current entity / actor
        CObject* O = g_pGameLevel->CurrentViewEntity();
        if (O && !O->getDestroy())
        {
            if (CROS_impl* R = smart_cast<CROS_impl*>(O->ROS()))
                R->update(O);
        }

        if (!lstRenderables.empty())
        {
            uLastLTRACK++;

            u32 uID_LTRACK = uLastLTRACK % lstRenderables.size();

            // track lighting environment
            if (IRenderable* renderable = lstRenderables[uID_LTRACK]->dcast_Renderable())
            {
                // track lighting environment
                if (CROS_impl* T = smart_cast<CROS_impl*>(renderable->renderable_ROS()))
                    T->update(renderable);
            }
        }
    }

    // ждем обновление сектора тут же
    update_sectors_awaiter.wait();

    // Traverse frustums
    for (auto spatial : lstRenderables)
    {
        const auto& sector_id = spatial->spatial.sector_id;
        if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
        {
            continue; // disassociated from S/P structure
        }

        if ((spatial->spatial.type & STYPE_RENDERABLE) && !ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_DYNAMIC))
        {
            // renderable
            IRenderable* renderable = spatial->dcast_Renderable();
            R_ASSERT(renderable);

            // Occlusion
            //	casting is faster then using getVis method
            vis_data& v_orig = renderable->renderable.visual->getVisData();
            vis_data v_copy = v_orig;
            v_copy.box.xform(renderable->renderable.xform);
            BOOL bVisible = HOM.visible(v_copy);
            v_orig.hom_frame = v_copy.hom_frame;
            v_orig.hom_tested = v_copy.hom_tested;
            if (!bVisible)
            {
                if (visdigest::mode())
                    dsgraph.vis_reject("hom", sector_id, renderable);
                continue; // exit loop on frustums
            }

            if (!renderable->renderable.visual->ignore_optimization)
            {
                Fvector pos;
                renderable->renderable.xform.transform_tiny(pos, v_orig.sphere.P);
                const float distance = Device.vCameraPosition.distance_to(pos);

                if (dsgraph.PortalTraverser.frame() == Device.dwFrame && distance > 15.f)
                {
                    auto* sector = dsgraph.sector_portals_structure.Sectors[sector_id];

                    if (dsgraph.PortalTraverser.marker() != sector->r_marker)
                    {
                        if (visdigest::mode())
                            dsgraph.vis_reject("unreached_far", sector_id, renderable);
                        continue; // inactive (untouched) sector
                    }
                }

                if (!InFieldOfViewR(pos, ps_r__opt_dist, true))
                {
                    if (visdigest::mode())
                        dsgraph.vis_reject("out_of_view", sector_id, renderable);
                    continue;
                }
            }

            //for (auto& view : sector->r_frustums)
            {
                //if (!view.testSphere_dirty(spatial->spatial.sphere.P, spatial->spatial.sphere.R))
                //    continue;

                // Rendering
                if (visdigest::mode())
                    dsgraph.vis_at(sector_id, renderable);
                renderable->renderable_Render(dsgraph.context_id, renderable);
                dsgraph.vis_walk = {};

                //break; // exit loop on frustums
            }
        }
    }

    if (g_pGameLevel && g_hud && !m_bRenderingPipScope)
    {
        if (dsgraph.phase == PHASE_NORMAL)
        {
            g_hud->Render_MAIN(dsgraph.context_id);
        }
    }
}

void CRender::Render()
{
    const r5_audit::ViewScope auditView(m_bRenderingPipScope ? r5_audit::View::Pip : r5_audit::View::Main);
    struct VisFlush // every exit of a rendered view writes its -r5_vis_digest lines
    {
        CRender& renderer;
        ~VisFlush()
        {
            if (!visdigest::mode())
                return;
            renderer.r_main.sync();
            visdigest::flush(renderer.get_imm_context().vis, ImmersionReplay::PlayFrameIndex(), Device.dwFrame,
                renderer.IsRenderingPipScope() ? "pip" : "main", [](const char* line) { Msg("%s", line); });
        }
    } visFlush{*this};
    const bool liveStatic = r5::liveStaticMode();
    // N6 M1 opaque control (diagnostic only): exact-flag R4 path that issues
    // the real priority-0 opaque work and returns before light_waiter.wait().
    // Render-time gate: reports a misconfigured request loudly, once.
    const bool opaqueControl = level_opaque_control::checkRender();
    if (!liveStatic)
        r4draw::begin(Device.dwFrame, m_bRenderingPipScope);
    const r4pass::ViewGuard passView(m_bRenderingPipScope); // -r4_pass_inventory view tag; restored on every return
    ZoneScoped;

    if (!HW.nativeOnly)
    {
        TracyD3D11Zone(HW.profiler_ctx, "Render");
    }

    auto& dsgraph = get_imm_context();
    auto& cmd_list = dsgraph.cmd_list;

    PIX_EVENT(CRender_Render);

    VERIFY(0 == mapDistort.size());

    Target->BeginTemporalUpscaleInput();
    if (!HW.nativeOnly)
    {
        Target->u_setrt(cmd_list, Target->GetRenderWidth(), Target->GetRenderHeight(), nullptr, nullptr, nullptr, nullptr);
        rmNormal(cmd_list);
    }

    if (ShouldSkipRender())
    {
        Target->ResetTemporalHistory();
        if (HW.nativeOnly)
            level_live_bridge::dropHistory();
        Target->EndTemporalUpscaleInput();
        if (!HW.nativeOnly)
        {
            Target->u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, Target->get_base_rt(), nullptr, nullptr, nullptr);
            rmNormal(cmd_list);
        }
        if (!liveStatic)
            r4draw::cancel();
        return;
    }

    if (m_bFirstFrameAfterReset)
    {
        m_bFirstFrameAfterReset = false;
        if (HW.nativeOnly)
            level_live_bridge::dropHistory();
        Target->EndTemporalUpscaleInput();
        if (!HW.nativeOnly)
        {
            Target->u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, Target->get_base_rt(), nullptr, nullptr, nullptr);
            rmNormal(cmd_list);
        }
        if (!liveStatic)
            r4draw::cancel();
        return;
    }

    if (liveStatic)
    {
        r5_timing::Steps step("r_static_wait");
        r_main.ensure_calculate_static();
        r_main.wait_static();

        // N7 M2 sun (D) SPLIT, early half: on an armed deferred view (loading
        // or playback, boot identity skipped) join the dynamic dependencies
        // as the early72 pilot did, then run the real r_sun.init/calculate
        // once on this thread, never run/sync/render/flush. Loading preplay
        // restores/parks immediately with no packets; playback keeps the
        // calculated contexts alive in splitSun until the original harvest
        // site below. Unarmed runs never enter. No beginGBuffer or camera
        // work moves here.
        // Split after the early72 pilot by Muse Spark (Meta MSL, T3 Code).
        step.next("r_sun_prepare");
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
                // N7 M4 meadow grass (D): on a loading preplay view under the
                // exact -level_fx arm, reconcile the sibling's pending async
                // grass load only - no stream, no harvest. Playback and
                // unarmed runs never enter.
                if (sunPlay == level_live::kUnavailablePlay && level_lighting_bridge::fx() &&
                    !level_lighting_bridge::sunArmed(sunPlay))
                    (void)level_grass_bridge::join(Details);
            }
        }

        step.next("r_dynamic");
        r_main.calculate_dynamic();
        r_main.wait_dynamic();

        step.next("r_lights");
        // N7 M1 lighting: the armed native view exports the real light package
        // exactly once per view, synchronously on this thread after the
        // dynamic wait and before the static graph - no new async worker, no
        // D3D11 submission and no occlusion query. The candidates join the
        // view inside level_live_bridge::commit. Unarmed runs never enter the
        // gate and keep the original no-ExportLights behavior of this mode.
        if (level_lighting_bridge::beginLightView(Device.dwFrame, m_bRenderingPipScope, true))
            ExportLights();

        step.next("r_graph");
        {
            r4density::Scope density(Device.dwFrame, m_bRenderingPipScope, -1);
            level_live_bridge::beginGBuffer();
            dsgraph.r_dsgraph_render_graph_static(0);
        }

        // N6 M1 rigid: the same view also harvests its pass-0 dynamic list in
        // the original order, without issuing any D3D11 call. The stream joins
        // the view inside level_live_bridge::commit, which dispatches it. The
        // graph is only entered after the producer opened the view, so a
        // producer that refuses can never fall through to D3D11 here.
        const bool rigidArmed = level_rigid_bridge::native() && level_live_bridge::collecting();
        if (rigidArmed && level_rigid_bridge::beginView(Device.dwFrame, m_bRenderingPipScope))
            dsgraph.r_dsgraph_render_graph_dynamic(0);

        step.next("r_hands");
        // N6 M3 hands: main view only, at the end of that same immediate
        // priority-0 normal dynamic traversal and before the view commit. The
        // native path issues no D3D11 call here: it harvests the frame's main
        // mapHUD and replays only the CPU-observable side effects of the hand
        // leaves.
        if (!m_bRenderingPipScope)
            level_hands_bridge::onMainDynamicEnd(dsgraph, false);

        step.next("r_sun_consume");
        // N7 M2 sun (D) SPLIT, late half at the original harvest site: armed
        // playback views consume the early-calculated cascade graphs kept
        // alive in splitSun, walking them exactly like the late harvest did
        // (actual palettes and rigid bone transforms are fetched here, fresh;
        // early-stored matrices, ssa and cull xforms are carried in the live
        // graphs), then restore/release/park once. Unarmed runs skip this; a
        // poisoned or missing prepared run passes null so commit fails the
        // presence check and skips enqueue, with the cleanup below still
        // running. Loading preplay already ran early; nothing reruns here.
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

        step.next("r_harvest");
        // N7 M4 fx wallmarks (D): on the exact -level_fx arm, passively
        // harvest this view's immediate mapWmark in its real front-to-back
        // order after the sun consume and before this commit - strictly
        // read-only, nothing is cleared or rendered here. The stream joins
        // the view inside level_live_bridge::commit. Unarmed runs never
        // enter this gate and keep the original behavior.
        if (level_lighting_bridge::fx() && sunArg != nullptr)
            level_wallmark_bridge::harvest(dsgraph, sunInput);
        // N8 M3: engine wallmarks, native-only. R4 ages them inside Render,
        // which this path never reaches.
        if (HW.nativeOnly && Wallmarks)
            level_dynamic_wallmark_bridge::harvest(
                *Wallmarks, static_cast<u32>(level_lighting_bridge::renderFrameIndex()), m_bRenderingPipScope);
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
        if (HW.nativeOnly && level_lighting_bridge::fx() && sunArg != nullptr)
        {
            const int wetPlayIdx = level_lighting_bridge::renderFrameIndex();
            const uint32_t wetPlay =
                wetPlayIdx < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(wetPlayIdx);
            level_wet_bridge::harvest(*this, r_rain, Device.dwFrame, wetPlay, m_bRenderingPipScope);
            level_wet_bridge::harvestPuddles(current_level_puddles, ViewBase, PUDDLES_RENDER_RANGE_SQR,
                Device.dwFrame, wetPlay, m_bRenderingPipScope);
        }
        step.next("r_local_lights");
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

        step.next("r_commit");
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

            // Named limit: hybrid draws no weather effects; native-only draws them. Log once.
            static bool rainOmissionLogged = false;
            auto& weather = g_pGamePersistent->Environment();
            if (!HW.nativeOnly && !rainOmissionLogged && weather.CurrentEnv &&
                (weather.CurrentEnv->rain_density > 0.f || weather.wetness_factor > 0.f ||
                    weather.CurrentEnv->tb_id.size() != 0))
            {
                rainOmissionLogged = true;
                Msg("R5OMIT %u weather not_drawn=rain_streaks,rain_splashes,thunderbolts,wet_surfaces,puddles "
                    "rain=%.3f wetness=%.3f thunderbolt=%s",
                    Device.dwFrame, weather.CurrentEnv->rain_density, weather.wetness_factor,
                    weather.CurrentEnv->tb_id.size() != 0 ? weather.CurrentEnv->tb_id.c_str() : "-");
            }
        }

        Target->EndTemporalUpscaleInput();
        if (!HW.nativeOnly)
        {
            Target->u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, Target->get_base_rt(), nullptr, nullptr, nullptr);
            rmNormal(cmd_list);
        }
        return;
    }

    constexpr float temporalCameraCutDistance = 5.f;
    constexpr float temporalCameraCutDirectionDot = 0.25f;
    if (m_bRenderingPipScope)
        ApplyPipScissor(cmd_list, true);

    if (!m_bRenderingPipScope &&
        (Device.vCameraPosition.distance_to_sqr(Device.vCameraPositionSaved) > _sqr(temporalCameraCutDistance) ||
         Device.vCameraDirection.dotproduct(Device.vCameraDirectionSaved) < temporalCameraCutDirectionDot))
    {
        Target->ResetTemporalHistory();
    }

    if (!m_bRenderingPipScope && (ps_r_pp_aa_mode == DLSS || ps_r_pp_aa_mode == FSR3 || ps_r_pp_aa_mode == TAA || ps_r2_ls_flags.test(R2FLAG_DBG_TAA_JITTER_ENABLE)))
    {
        const u32 renderWidth = Target->GetRenderWidth();
        const u32 renderHeight = Target->GetRenderHeight();
        auto jitterPhaseCount = ffxFsr3UpscalerGetJitterPhaseCount(static_cast<int32_t>(renderWidth), static_cast<int32_t>(Target->GetDisplayWidth()));
        ffxFsr3UpscalerGetJitterOffset(&ps_r_taa_jitter_full.x, &ps_r_taa_jitter_full.y, Device.dwFrame, jitterPhaseCount);

        ps_r_taa_jitter.x = 2.0f * ps_r_taa_jitter_full.x / renderWidth;
        ps_r_taa_jitter.y = -2.0f * ps_r_taa_jitter_full.y / renderHeight;
        ps_r_taa_jitter.z = static_cast<float>(Device.dwFrame % jitterPhaseCount) / static_cast<float>(jitterPhaseCount) + EPS;
    }
    else
    {
        ps_r_taa_jitter.set(0.f, 0.f, -1.f);
        ps_r_taa_jitter_full.set(0.f, 0.f);
    }

    {
        RR_PIP_ZONE("rr_sky");
        PIX_EVENT(SKY_RENDER);

        cmd_list.ClearZB(Target->get_base_zb(), 1.0f, 0);

        const Fcolor color{}; // black

        // PiP: motion vectors written into rt_Velocity are only consumed by TAA/DLSS/FSR3/
        // DLSS-G, which never run in the scope pass, and the main pass clears and rewrites
        // rt_Velocity itself. Leave the slot unbound and skip the clear (unbound MRT slots
        // discard pixel shader writes).
        const bool pip_mrt_trim = m_bRenderingPipScope && ps_r_3dss_pip_opt_mrt_trim;

        cmd_list.ClearRT(Target->rt_Generic_0->pRT, color);
        if (!pip_mrt_trim)
            cmd_list.ClearRT(Target->rt_Velocity->pRT, color);

        Target->u_setrt(cmd_list, Target->rt_Generic_0, pip_mrt_trim ? ref_rt{} : Target->rt_Velocity, nullptr, nullptr, Target->rt_Base_Depth->pZRT[cmd_list.context_id]);

        cmd_list.set_CullMode(CULL_NONE);
        cmd_list.set_Stencil(FALSE);

        g_pGamePersistent->Environment().RenderSky(cmd_list);
    }

    const Fcolor& sun_color = smart_cast<light*>(Lights.sun_adapted._get())->color;
    const BOOL bSUN = ps_r2_ls_flags.test(R2FLAG_SUN) && (u_diffuse2s(sun_color.r, sun_color.g, sun_color.b) > EPS);

    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_world_old(Fidentity);

    // Main calc start
    // r_main.sync();
    // Main calc end

    {
        RR_PIP_ZONE("rr_gbuffer");

        Target->phase_scene_prepare();

        {
            RR_PIP_GPU_ZONE("rr_gpu_gbuffer");

            PIX_EVENT(DEFER_PART0_SPLIT);

            r_main.ensure_calculate_static();
            r_main.wait_static();

            r_main.calculate_dynamic();
            // Opaque control settles the dynamic list BEFORE the static graph
            // (native live order); the full control waits after it instead.
            if (opaqueControl)
            {
                r_main.wait_dynamic();
                // N7 M1 lighting: the armed control view exports the real
                // light package exactly once per view, synchronously after
                // the dynamic wait and before the static graph, exactly like
                // the native path - no new async worker, no D3D11 submission
                // and no occlusion query. The full control path is untouched.
                if (level_lighting_bridge::beginLightView(Device.dwFrame, m_bRenderingPipScope, false))
                    ExportLights();
            }

            Target->phase_scene_begin(cmd_list);
            const bool twin = r4attach::twinEnabled(Device.dwFrame);
            if (twin) r4twin::begin(cmd_list.context_id, Device.dwFrame, m_bRenderingPipScope, -1);
            r4draw::graph(false);
            {
                r4density::Scope density(Device.dwFrame, m_bRenderingPipScope, -1);
                level_live_bridge::beginGBuffer();
                dsgraph.r_dsgraph_render_graph_static(0);
            }
            r4draw::endGraph();
            float liveVp[16];
            static_assert(sizeof(liveVp) == sizeof(Device.mFullTransform), "live VP must copy the full camera matrix");
            std::memcpy(liveVp, &Device.mFullTransform, sizeof(liveVp));
            const int64_t liveSector = last_sector_id == IRender_Sector::INVALID_SECTOR_ID
                ? level_live::kUnknownSector
                : static_cast<int64_t>(last_sector_id);
            // N6 M1 rigid control: the rigid stream is harvested from the same
            // view's dynamic graph, so the live view is committed after it.
            // Without the switch this stays the original order.
            const bool rigidArmed = level_rigid_bridge::control() && level_live_bridge::collecting();
            if (!rigidArmed)
            {
                level_live_bridge::commit(*this, m_bRenderingPipScope, Device.dwFrame,
                    Target->GetRenderWidth(), Target->GetRenderHeight(), liveVp, liveSector);
            }
            level_view_bridge::onStaticGraphEnd(*this, m_bRenderingPipScope, Device.dwFrame,
                Target->GetRenderWidth(), Target->GetRenderHeight(), Device.mFullTransform);

            if (!opaqueControl)
                r_main.wait_dynamic();

            r4draw::graph(true);
            bool rigidView = false;
            if (rigidArmed)
            {
                // Pass-0 hook window of the independent R4 issue observer.
                rigidView = level_rigid_bridge::beginView(Device.dwFrame, m_bRenderingPipScope);
                if (rigidView)
                    r4rigid::begin(Device.dwFrame, m_bRenderingPipScope);
            }
            dsgraph.r_dsgraph_render_graph_dynamic(0);
            if (rigidView)
                r4rigid::end();
            r4draw::endGraph();
            // N6 M3 hands: opaque control only, main view only, at the end of
            // that same immediate priority-0 normal dynamic traversal (after
            // r4rigid::end and r4draw::endGraph) and before the view commit.
            // The real hand leaves of this frame's mapHUD are issued here under
            // CHUDTransformHelper(true, true) and rmNear, inside the r4hands
            // bracket; the producer's world session is untouched.
            if (opaqueControl && !m_bRenderingPipScope)
                level_hands_bridge::onMainDynamicEnd(dsgraph, true);
            if (rigidArmed)
            {
                level_live_bridge::commit(*this, m_bRenderingPipScope, Device.dwFrame,
                    Target->GetRenderWidth(), Target->GetRenderHeight(), liveVp, liveSector);
                // A live view that bailed before handing the stream over leaves
                // the rigid request closed here; a producer failure keeps it so
                // commit above failed instead of publishing a static-only view.
                if (level_rigid_bridge::requested())
                    level_rigid_bridge::cancel();
            }
            if (level_hands_bridge::requested())
                level_hands_bridge::cancel();
            if (level_lighting_bridge::requested())
                level_lighting_bridge::cancel();
            if (twin) { r4twin::seal(cmd_list.context_id); r4twin::compare(cmd_list.context_id); }
            r4attach::gbuffer(Device.dwFrame, m_bRenderingPipScope);

            // Opaque control return (diagnostic only): the real priority-0
            // opaque work above is unchanged from the full R4 control block.
            // Skip the light tail (light_waiter, occq, part 1, wallmarks,
            // rain/sun, lights, combine) and restore the base target exactly
            // like the native path. No TAA work is issued or reported here.
            if (opaqueControl)
            {
                // Bypass skips phase_combine and scope depth/sorted draws;
                // retire the main-view scope HUD maps after commit (and reticle
                // harvest) so stale entries never cross frames or zoom reentry.
                if (!m_bRenderingPipScope)
                {
                    dsgraph.mapScopeHUD.clear();
                    dsgraph.mapScopeHUDSorted.clear();
                    dsgraph.mapScopeHUDSorted2.clear();
                }
                level_opaque_control::markFirstView();
                Target->EndTemporalUpscaleInput();
                Target->u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, Target->get_base_rt(), nullptr, nullptr, nullptr);
                rmNormal(cmd_list);
                r4draw::finish();
                return;
            }
        }
    }

    // wait light export
    {
        RR_PIP_ZONE("rr_light_wait");
        light_waiter.wait();
    }

    const light_Package& LP_normal = Lights.package;

    if (!m_bRenderingPipScope)
    {
        RR_PIP_ZONE("rr_occq");
        PIX_EVENT(DEFER_TEST_LIGHT_VIS);

        //******* Occlusion testing of volume-limited light-sources
        Target->phase_occq(cmd_list);

        // stats
        stats.l_shadowed = LP_normal.v_shadowed.size();
        stats.l_unshadowed = LP_normal.v_point.size() + LP_normal.v_spot.size();
        stats.l_total = stats.l_shadowed + stats.l_unshadowed;

        // perform tests
        LP_normal.vis_prepare(cmd_list);
    }

    //******* Main render :: PART-1 (second)
    {
        RR_PIP_ZONE("rr_scene_part1");
        PIX_EVENT(DEFER_PART1_SPLIT);

        // level
        Target->phase_scene_begin(cmd_list);
        dsgraph.r_dsgraph_render_lods();
        if (Details && (!m_bRenderingPipScope || ps_r_3dss_pip_details))
            Details->Render(cmd_list);
        if (!m_bRenderingPipScope)
        {
            {
                PIX_EVENT(copy_zbuffer_scope);

                ID3D11Resource* res{};
                Target->get_base_zb()->GetResource(&res);
                HW.get_context(cmd_list.context_id)->CopyResource(Target->rt_tempzb->pSurface, res);
                _RELEASE(res);
            }
            dsgraph.r_dsgraph_render_hud();
            {
                PIX_EVENT(copy_zbuffer_scope_depth);

                ID3D11Resource* res{};
                Target->get_base_zb()->GetResource(&res);
                HW.get_context(cmd_list.context_id)->CopyResource(Target->rt_tempzb_dof->pSurface, res);
                _RELEASE(res);
            }
            dsgraph.r_dsgraph_render_hud_scope_depth();
        }
    }

    {
        RR_PIP_ZONE("rr_copy_zbuffer");
        PIX_EVENT(copy_zbuffer);

        // PiP: the copied depth is only read inside the scope pass by the puddle shader
        // (SSLR, wet weather). Skip when no puddle can draw this pass - same conditions as
        // the puddle loop in render_forward(). The main pass always needs the copy (TAA /
        // DLSS / FSR3 input depth, DLSS-G capture), so it is untouched.
        bool copy_zbuffer_needed = !m_bRenderingPipScope || !ps_r_3dss_pip_opt_skip_dead;
        if (!copy_zbuffer_needed && ps_r2_ls_flags_ext.test(R2FLAGEXT_SSLR) && !fis_zero(g_pGamePersistent->Environment().wetness_factor))
        {
            const Fvector& cam_pos = Device.vCameraPositionSaved;
            for (const auto& puddle : current_level_puddles)
            {
                if (cam_pos.distance_to_sqr(puddle.xform.c) <= PUDDLES_RENDER_RANGE_SQR && ViewBase.testSphere_dirty(puddle.xform.c, puddle.radius))
                {
                    copy_zbuffer_needed = true;
                    break;
                }
            }
        }

        if (copy_zbuffer_needed)
        {
            ID3D11Resource* res{};
            Target->get_base_zb()->GetResource(&res);
            HW.get_context(cmd_list.context_id)->CopyResource(Target->rt_zbuffer->pSurface, res);
            _RELEASE(res);
        }
    }

    // Wall marks
    if (Wallmarks)
    {
        RR_PIP_ZONE("rr_wallmarks");
        PIX_EVENT(DEFER_WALLMARKS);

        Target->phase_wallmarks(cmd_list);
        Wallmarks->Render(); // wallmarks has priority as normal geometry
    }

    {
        //	Default: independent native r_rain.sync() per pass (4x sharper roof occlusion in PiP, 100% vanilla in main)
        RR_PIP_ZONE("rr_rain");
        PIX_EVENT(DEFER_RAIN);
        if (!m_bRenderingPipScope && ps_r_3dss_pip_share_rain && m_bPipRainReady)
        {
            r_rain.apply_only(cmd_list);
            m_bPipRainReady = false;
        }
        else
        {
        r_rain.sync();
            if (m_bRenderingPipScope)
            {
                m_bPipRainReady = (ps_r_3dss_pip_share_rain != 0) && r_rain.last_active;
                ApplyPipScissor(cmd_list, true);
            }
        }
    }

    // Directional light - fucking sun (default: independent native r_sun.sync() per pass for rock-solid global lighting)
    if (bSUN)
    {
        RR_PIP_ZONE("rr_sun");
        PIX_EVENT(DEFER_SUN);
        stats.l_visible++;
        if (!m_bRenderingPipScope && r5_options::pick(ps_r_3dss_pip_share_sun, 0) && m_bPipSunShadowsReady)
        {
            r_sun.accumulate_only(cmd_list);
            r_sun.o.active = false;
            m_bPipSunShadowsReady = false;
        }
        else
        {
            r_sun.sync();
            if (m_bRenderingPipScope)
            {
                m_bPipSunShadowsReady = (r5_options::pick(ps_r_3dss_pip_share_sun, 0) != 0) && r_sun.last_active;
                ApplyPipScissor(cmd_list, true);
            }
        }
        Target->accum_direct_blend(cmd_list);
    }

    {
        RR_PIP_ZONE("rr_emissive");
        PIX_EVENT(DEFER_SELF_ILLUM);
        Target->phase_accumulator(cmd_list);

        // Render emissive geometry, stencil - write 0x0 at pixel pos
        cmd_list.set_xform_project(Device.mProject);
        cmd_list.set_xform_view(Device.mView);

        // Stencil - write 0x1 at pixel pos -
        cmd_list.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0xff, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);

        cmd_list.set_CullMode(CULL_CCW);
        cmd_list.set_ColorWriteEnable();

        if (!m_bRenderingPipScope && ps_r2_ls_flags.test(R2FLAG_SSFX_BLOOM))
        {
            dsgraph.r_dsgraph_render_emissive(false);

            // Render Emissive on `rt_ssfx_bloom_emissive`
            cmd_list.ClearRT(Target->rt_ssfx_bloom_emissive->pRT, {}); // black
            Target->u_setrt(cmd_list, Target->rt_ssfx_bloom_emissive, nullptr, nullptr, nullptr, Target->rt_Base_Depth->pZRT[cmd_list.context_id]);
            dsgraph.r_dsgraph_render_emissive(true);
        }
        else
        {
            dsgraph.r_dsgraph_render_emissive(true);
        }
    }

    // Update incremental shadowmap-visibility solver (only in main pass!)
    if (!m_bRenderingPipScope && !Lights_LastFrame.empty() && !ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_SMAPVIS))
    {
        ZoneScopedN("Lights_LastFrame/flushoccq");

        PIX_EVENT(DEFER_FLUSH_OCCLUSION);
        for (const auto& it : Lights_LastFrame)
        {
            if (nullptr == it)
                continue;
            // try
            //{
            for (int id = 0; id < R__NUM_CONTEXTS; ++id)
                it->svis[id].flush();
            /*}
            catch (...)
            {
                Msg("! Failed to flush-OCCq on light [%d] %X", it, *(u32*)(&Lights_LastFrame[it]));
            }*/
        }
        Lights_LastFrame.clear();
    }

    // Lighting
    {
        RR_PIP_ZONE("rr_lights");
        {
            RR_PIP_GPU_ZONE("rr_gpu_lights");

            PIX_EVENT(DEFER_LIGHT);

            light_Package LP_normal_copy = LP_normal;

            //LP_normal_copy.vis_update();
            LP_normal_copy.sort();

            Target->phase_accumulator(cmd_list); // init accum here
            render_lights(LP_normal_copy);
        }
    }

    // Postprocess
    {
        RR_PIP_ZONE("rr_combine");
        PIX_EVENT(DEFER_COMBINE);
        Target->phase_combine(cmd_list); // calls CRender::render_forward()
    }

    {
        RR_PIP_ZONE("rr_tail");

        if (Details)
            Details->Clear();

        // wait occ results for next frame lights (only in main 68-deg pass!)
        if (!m_bRenderingPipScope)
        {
        LP_normal.vis_update();
        m_bPipScopeReady = false;
        m_bPipSunShadowsReady = false;
        m_bPipRainReady = false;
        }
    }

    VERIFY(0 == mapDistort.size());
    r4draw::finish();
}

void CRender::render_forward()
{
    ZoneScoped;

    auto& dsgraph = get_imm_context();
    CBackend& cmd_list = dsgraph.cmd_list;

    VERIFY(0 == mapDistort.size());

    //******* Main render - second order geometry (the one, that doesn't support deffering)
    //.todo: should be done inside "combine" with estimation of of luminance, tone-mapping, etc.
    {
        //	Igor: we don't want to render old lods on next frame.
        dsgraph.lstLODs.clear();

        auto& Env = g_pGamePersistent->Environment();
        if (!Env.async_started && Env.eff_Rain) // RenderLast calculates inline
            Env.eff_Rain->m_refPip = m_bRenderingPipScope;
        Env.RenderLast(cmd_list); // rain/thunder-bolts

        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SSLR) && !fis_zero(Env.wetness_factor))
        {
            const Fvector& cam_pos = Device.vCameraPositionSaved;
            for (const auto& puddle : current_level_puddles)
            {
                if (cam_pos.distance_to_sqr(puddle.xform.c) > PUDDLES_RENDER_RANGE_SQR || !ViewBase.testSphere_dirty(puddle.xform.c, puddle.radius))
                    continue;

                cmd_list.set_Shader(Target->s_puddles);
                cmd_list.set_xform_world(puddle.xform);
                cmd_list.set_c("puddle_height", Env.wetness_factor * puddle.height);

                cmd_list.Render(6);
            }
        }

        dsgraph.r_dsgraph_render_graph(1); // normal level, secondary priority
        dsgraph.PortalTraverser.fade_render(cmd_list); // faded-portals
        dsgraph.r_dsgraph_render_sorted(); // strict-sorted geoms
    }
}
