#include "stdafx.h"
#include "r4_draw_capture.h"
#include "r4_attachment.h"
#include "r4_twin.h"
#include "../../Include/level_backend.h"
#include "../../xr_3da/vk_startup.h"
#include "../../xrGame/ImmersionReplay.h"
#include "cordon_live.h"
#include "cordon_rigid.h" // N6.1 dynamic rigid harvest (Claude Sonnet 5.5)
// N7 M1 -level_light_inputs beginView/ExportLights/cancel wiring on both diagnostic paths by Mistral Vibe (mistral-large-4-0), 14 December 2026;
// matched R4 premature cancel removal by Gemini 4 Hydrogen (Medium), 14 December 2026.
#include "r4_pass_inventory_frame.h"
#include "../../xr_3da/igame_persistent.h"
#include "../xrRender/FBasicVisual.h"
#include "../../xr_3da/customhud.h"
#include "../../xr_3da/xr_object.h"

#include "../xrRender/QueryHelper.h"

#include "FidelityFX/host/ffx_fsr3.h"

#include "pip_tracy_zones.h"
#include "r4_draw_counts.h"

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

    cordon_live::begin();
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
                    cordon_live::visit(r_sector->unique_id, static_cast<u32>(r_sector->r_frustums.size()));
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
            cordon_live::visit(r_sector->unique_id, 1);
            dsgraph.add_static(r_sector->root(), ViewBase, ViewBase.getMask());
        }
    }
    cordon_live::finish(last_sector_id);
}

void CRender::main_pass_dynamic(R_dsgraph_structure& dsgraph, bool fill_lights)
{
    ZoneScoped;

    // [N6.1] -r4_rigid: harvest the main view's immediate normal-phase dynamic
    // leaves. Shadow, light and PiP walks of the same function cost nothing.
    const cordon_rigid::DynamicScope rigidScope(cordon_rigid::control() && !m_bRenderingPipScope &&
                                                dsgraph.context_id == CHW::IMM_CTX_ID && dsgraph.phase == PHASE_NORMAL);
    // [N6.1] -r4_rigid_control: the matched control walks exactly what the
    // CPU-only Vulkan walk (main_pass_dynamic_cpu) walks. The ROS / light
    // tracking updates and the HUD walk below are outside that task set.
    const bool matchedControl = cordon_rigid::matched();

    // Matched control: the sector update runs here, synchronously and before the
    // spatial query, like the Vulkan walk. The normal path runs it as an
    // asynchronous job started in CalculateInternal and waits for it below.
    if (matchedControl)
        UpdateSectors();

    // Calculate sector(s) and their objects

    // Traverse object database
    g_SpatialSpace->q_frustum(lstRenderables, 0, STYPE_RENDERABLE, ViewBase);

    // (almost) Exact sorting order (front-to-back)
    std::sort(lstRenderables.begin(), lstRenderables.end(), pred_sp_sort);

    // Determine visibility for dynamic part of scene
    if (dsgraph.phase == PHASE_NORMAL && !m_bRenderingPipScope && !matchedControl)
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
    if (!matchedControl)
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
                continue; // exit loop on frustums

            if (!renderable->renderable.visual->ignore_optimization)
            {
                Fvector pos;
                renderable->renderable.xform.transform_tiny(pos, v_orig.sphere.P);
                const float distance = Device.vCameraPosition.distance_to(pos);

                if (dsgraph.PortalTraverser.frame() == Device.dwFrame && distance > 15.f)
                {
                    auto* sector = dsgraph.sector_portals_structure.Sectors[sector_id];

                    if (dsgraph.PortalTraverser.marker() != sector->r_marker)
                        continue; // inactive (untouched) sector
                }

                if (!InFieldOfViewR(pos, ps_r__opt_dist, true))
                    continue;
            }

            //for (auto& view : sector->r_frustums)
            {
                //if (!view.testSphere_dirty(spatial->spatial.sphere.P, spatial->spatial.sphere.R))
                //    continue;

                // Rendering
                renderable->renderable_Render(dsgraph.context_id, renderable);

                //break; // exit loop on frustums
            }
        }
    }

    // [N6.3] -level_hands: the matched control restores exactly this HUD walk, and
    // only it (the ROS and light tracking above stay skipped), because the real
    // mapHUD it fills is the hand source of the control pass (see
    // cordon_hands::onMainDynamicEnd). Without the switch the matched control
    // keeps skipping the HUD.
    if (g_pGameLevel && g_hud && !m_bRenderingPipScope && (!matchedControl || cordon_hands::healthy()))
    {
        if (dsgraph.phase == PHASE_NORMAL)
        {
            g_hud->Render_MAIN(dsgraph.context_id);
        }
    }
}

// [N6.1] CPU-only dynamic walk for -vk_rigid. Mirrors the candidate filters of
// main_pass_dynamic (sector association, DISABLE_DYNAMIC, HOM, optimisation
// distance and field-of-view rules, front-to-back order) and renders through
// the object's own renderable_Render, which reaches the same add_Visual ->
// add_leafs_dynamic -> r_dsgraph_insert_dynamic path as R4. It omits only what
// the Vulkan route has no use for: the ROS and light tracking updates, the
// asynchronous particle and bone workers (add_leafs_dynamic computes the bones
// itself) and the HUD walk. Sectors are updated synchronously first, since the
// R4 sector job is not scheduled on this route. Returns false and fails the
// producer when the walk could not run; the caller has opened a DynamicScope.
bool CRender::main_pass_dynamic_cpu(R_dsgraph_structure& dsgraph)
{
    if (!cordon_rigid::collecting || dsgraph.context_id != CHW::IMM_CTX_ID || dsgraph.phase != PHASE_NORMAL)
        return false;

    UpdateSectors();

    // [N7 M1] -level_light_inputs (CPU-only Vulkan route): open the armed main
    // view and run the REAL ExportLights() exactly once for it, synchronously
    // on this render thread after the synchronous sector update and before the
    // dynamic walk - no D3D device, context, query or submission is involved,
    // ExportLights only walks the spatial space into Lights.package. The
    // package is captured by vk_lighting_bridge::prepare in cordon_rigid::commit.
    if (vk_lighting_bridge::beginView(Device.dwFrame, false))
        ExportLights();

    g_SpatialSpace->q_frustum(lstRenderables, 0, STYPE_RENDERABLE, ViewBase);
    std::sort(lstRenderables.begin(), lstRenderables.end(), pred_sp_sort);

    for (auto spatial : lstRenderables)
    {
        const auto& sector_id = spatial->spatial.sector_id;
        if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
            continue; // disassociated from S/P structure

        if (!(spatial->spatial.type & STYPE_RENDERABLE) || ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_DYNAMIC))
            continue;

        IRenderable* renderable = spatial->dcast_Renderable();
        R_ASSERT(renderable);
        if (!renderable->renderable.visual)
            continue;

        // Occlusion
        vis_data& v_orig = renderable->renderable.visual->getVisData();
        vis_data v_copy = v_orig;
        v_copy.box.xform(renderable->renderable.xform);
        const BOOL bVisible = HOM.visible(v_copy);
        v_orig.hom_frame = v_copy.hom_frame;
        v_orig.hom_tested = v_copy.hom_tested;
        if (!bVisible)
            continue;

        if (!renderable->renderable.visual->ignore_optimization)
        {
            Fvector pos;
            renderable->renderable.xform.transform_tiny(pos, v_orig.sphere.P);
            const float distance = Device.vCameraPosition.distance_to(pos);

            if (dsgraph.PortalTraverser.frame() == Device.dwFrame && distance > 15.f)
            {
                auto* sector = dsgraph.sector_portals_structure.Sectors[sector_id];
                if (dsgraph.PortalTraverser.marker() != sector->r_marker)
                    continue; // inactive (untouched) sector
            }

            if (!InFieldOfViewR(pos, ps_r__opt_dist, true))
                continue;
        }

        renderable->renderable_Render(dsgraph.context_id, renderable);
    }
    // [N6.3] -level_hands: the HUD walk of main_pass_dynamic, nothing else of it.
    // It runs inside the same dynamic scope, so every arm leaf stops at the rigid
    // harvest before any shader selection and lands in the hand-only list, which
    // is then offered in its raw order (no D3D renderer, shader or RCache). A view
    // that cannot walk the HUD fails closed: the frame never publishes a hand-free
    // stream.
    if (cordon_hands::healthy())
    {
        if (!(g_pGameLevel && g_hud))
        {
            cordon_hands::fail("hands_hud_unavailable");
            return false;
        }
        g_hud->Render_MAIN(dsgraph.context_id);
        if (!cordon_hands::harvestList())
            return false;
    }
    return !cordon_rigid::g.failed;
}

void CRender::Render()
{
    if (level_backend::collecting())
    {
        RenderCollect();
        return;
    }

    // [N6.1] -r4_rigid_control (matched opaque control, diagnostic only): real R4
    // priority 0 opaque setup, submission and observer, then an early return
    // before the light tail. Reports an invalid reference once and never falls
    // back to the full path.
    const bool matchedControl = cordon_rigid::checkMatchedRender();
    r4draw::begin(Device.dwFrame, m_bRenderingPipScope);
    const r4pass::ViewGuard passView(m_bRenderingPipScope); // -r4_pass_inventory view tag; restored on every return
    ZoneScoped;

    TracyD3D11Zone(HW.profiler_ctx, "Render");

    auto& dsgraph = get_imm_context();
    auto& cmd_list = dsgraph.cmd_list;

    PIX_EVENT(CRender_Render);

    VERIFY(0 == mapDistort.size());

    Target->BeginTemporalUpscaleInput();
    Target->u_setrt(cmd_list, Target->GetRenderWidth(), Target->GetRenderHeight(), nullptr, nullptr, nullptr, nullptr);
    rmNormal(cmd_list);

    if (ShouldSkipRender())
    {
        Target->ResetTemporalHistory();
        Target->EndTemporalUpscaleInput();
        Target->u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, Target->get_base_rt(), nullptr, nullptr, nullptr);
        rmNormal(cmd_list);
        r4draw::cancel();
        return;
    }

    if (m_bFirstFrameAfterReset)
    {
        m_bFirstFrameAfterReset = false;
        Target->EndTemporalUpscaleInput();
        Target->u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, Target->get_base_rt(), nullptr, nullptr, nullptr);
        rmNormal(cmd_list);
        r4draw::cancel();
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

            // Reference replay only: the walk changes muzzle lights that the
            // export task copies, so finish the export first.
            if (!matchedControl && ImmersionReplay::ReferenceActive() && light_waiter.valid())
                light_waiter.wait();
            r_main.calculate_dynamic();
            // The matched control settles the dynamic list BEFORE any static
            // draw, like the Vulkan route (static pass, then dynamic walk, then
            // submission). No worker traverses while the static graph issues.
            if (matchedControl)
            {
                r_main.wait_dynamic();
                // [N7 M1] -level_light_inputs (matched R4 opaque control): open the
                // armed view and run the REAL ExportLights() exactly once for it,
                // synchronously after the dynamic wait and before the static graph.
                if (vk_lighting_bridge::beginView(Device.dwFrame, m_bRenderingPipScope))
                    ExportLights();
            }

            Target->phase_scene_begin(cmd_list);
            const bool twin = r4attach::twinEnabled(Device.dwFrame);
            if (twin) r4twin::begin(cmd_list.context_id, Device.dwFrame, m_bRenderingPipScope, -1);
            r4draw::graph(false);
            dsgraph.r_dsgraph_render_graph_static(0);
            r4draw::endGraph();

            if (!matchedControl)
                r_main.wait_dynamic();

            r4draw::graph(true);
            dsgraph.r_dsgraph_render_graph_dynamic(0);
            r4draw::endGraph();
            if (twin) { r4twin::seal(cmd_list.context_id); r4twin::compare(cmd_list.context_id); }
            r4attach::gbuffer(Device.dwFrame, m_bRenderingPipScope);

            // Matched control return: everything above is the unchanged real
            // priority 0 opaque work. Skip the light tail (light export, occlusion
            // queries, part 1, wall marks, rain, sun, lights, combine) and restore
            // the base target the way the other early returns of this function do.
            // The harvest commits and the observer closes in CRender::End.
            if (matchedControl)
            {
                // [N6.3] -level_hands (main view only): harvest the real mapHUD and
                // issue the real arm draws after the dynamic graph, its rigid
                // observer, the twin seal and the attachment snapshot have closed,
                // so the world draws and their snapshots are never perturbed.
                if (!m_bRenderingPipScope && cordon_hands::armed())
                    cordon_hands::onMainDynamicEnd(dsgraph);
                if (!m_bRenderingPipScope)
                    cordon_rigid::markMatchedView();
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
            r4counts::list(r4counts::List::hud, dsgraph.mapHUD, dsgraph.context_id);
            r4counts::list(r4counts::List::scopeHud, dsgraph.mapScopeHUD, dsgraph.context_id);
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
        if (!m_bRenderingPipScope && ps_r_3dss_pip_share_sun && m_bPipSunShadowsReady)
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
                m_bPipSunShadowsReady = (ps_r_3dss_pip_share_sun != 0) && r_sun.last_active;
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

        r4counts::list(r4counts::List::emissive, dsgraph.mapEmissive, dsgraph.context_id);
        r4counts::list(r4counts::List::hudEmissiveList, dsgraph.mapHUDEmissive, dsgraph.context_id);

        // -r4_no_emissive: same targets and clears, no emissive draws.
        const bool noEmissive = vk_startup::options.r4NoEmissive;
        if (!m_bRenderingPipScope && ps_r2_ls_flags.test(R2FLAG_SSFX_BLOOM))
        {
            if (!noEmissive)
                dsgraph.r_dsgraph_render_emissive(false);

            // Render Emissive on `rt_ssfx_bloom_emissive`
            cmd_list.ClearRT(Target->rt_ssfx_bloom_emissive->pRT, {}); // black
            Target->u_setrt(cmd_list, Target->rt_ssfx_bloom_emissive, nullptr, nullptr, nullptr, Target->rt_Base_Depth->pZRT[cmd_list.context_id]);
            if (!noEmissive)
                dsgraph.r_dsgraph_render_emissive(true);
        }
        else if (!noEmissive)
        {
            dsgraph.r_dsgraph_render_emissive(true);
        }
        if (noEmissive)
        {
            dsgraph.mapEmissive.clear();
            dsgraph.mapHUDEmissive.clear();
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

        r4counts::forwardGraph(dsgraph);
        r4counts::list(r4counts::List::sorted, dsgraph.mapSorted, dsgraph.context_id);
        r4counts::list(r4counts::List::hudSorted, dsgraph.mapHUDSorted, dsgraph.context_id);
        dsgraph.r_dsgraph_render_graph(1); // normal level, secondary priority
        r4counts::add(r4counts::fadedPortals, static_cast<unsigned>(dsgraph.PortalTraverser.faded_count()));
        dsgraph.PortalTraverser.fade_render(cmd_list); // faded-portals
        dsgraph.r_dsgraph_render_sorted(); // strict-sorted geoms
    }
}
