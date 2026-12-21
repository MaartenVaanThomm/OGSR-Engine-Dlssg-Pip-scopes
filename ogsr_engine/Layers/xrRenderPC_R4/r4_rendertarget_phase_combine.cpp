#include "stdafx.h"
#include "../../xr_3da/igame_persistent.h"
#include "../../xr_3da/environment.h"
#include "../../xr_3da/xr_efflensflare.h"
#include "../../xr_3da/CustomHUD.h"
#include "../xrRender/dxEnvironmentRender.h"
#include "../xrRenderDX10/dx11_dlssg_bridge.h"
#include <cstring>

#include "pip_tracy_zones.h"
#include "r4_draw_capture.h"
#include "r4_attachment_dump.h"
#include "../../Include/level_post_dof.h"

extern bool Is3dssZoomed;

bool r4_pp_trace_enabled()
{
    static const bool enabled = []() {
        int argc = 0;
        auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        bool found = false;
        if (argv)
        {
            for (int i = 1; i < argc; ++i)
                if (!std::wcscmp(argv[i], L"-r4_pp_trace")) { found = true; break; }
            LocalFree(argv);
        }
        return found;
    }();
    return enabled;
}

namespace level_live_bridge
{
level_post_dof::Inputs capturePostDof(const CRenderTarget* target, bool pip, int pnvMode)
{
    const auto& params = shader_exports.get_dof_params();
    level_post_dof::Inputs inputs{};
    inputs.params = {params.x, params.y, params.z, params.w};
    inputs.peripheral = ps_ssfx_wpn_dof_2;
    inputs.projection = {Device.mProjectSaved._43, Device.mProjectSaved._33,
        Device.mProject_hud._43, Device.mProject_hud._33};
    if (!pip)
    {
        inputs.screenWidth = target ? target->GetDisplayWidth() : Device.dwWidth;
        inputs.screenHeight = target ? target->GetDisplayHeight() : Device.dwHeight;
        inputs.depthWidth = target ? target->GetRenderWidth() : Device.dwWidth;
        inputs.depthHeight = target ? target->GetRenderHeight() : Device.dwHeight;
    }
    inputs.pnvMode = pnvMode;
    inputs.zero = {fis_zero(params.x) != 0, fis_zero(params.y) != 0,
        fis_zero(params.z) != 0, fis_zero(params.w) != 0};
    inputs.reason = level_post_dof::r4Decision(pip, pnvMode, inputs.zero);
    return inputs;
}

void logPostDof(const level_post_dof::Inputs& inputs, bool native, bool pip,
    std::uint32_t frame, int play, bool sampled)
{
    struct LogState
    {
        level_post_dof::Inputs previous;
        bool seen = false;
        bool equipped = false;
        bool seenEquipped = false;
        unsigned zoomStage = 0;
        bool zoom3dss = false;
        unsigned stateRows = 0, valueRows = 0, sampleCount = 0;
        std::array<int, 16> samplePlays{}; // Both existing frame lists allow at most 16.
    };
    static LogState history[2][2];
    auto& state = history[native][pip];

    bool sample = sampled && state.sampleCount < state.samplePlays.size();
    for (unsigned i = 0; sample && i < state.sampleCount; ++i)
        sample = state.samplePlays[i] != play;
    if (sample)
        state.samplePlays[state.sampleCount++] = play;

    // Actor::UpdateCL exports zero HUD params without an active weapon.
    // The rotation word witnesses the aim transition, including iron sights.
    const auto& hud = shader_exports.get_hud_params();
    const bool equipped = hud.x != 0.f || hud.y != 0.f || hud.z != 0.f || hud.w != 0.f;
    const unsigned zoomStage = hud.x <= 0.f ? 0u : (hud.x >= 1.f ? 2u : 1u);
    const bool zoom3dss = ::Is3dssZoomed;
    const bool firstEquipped = equipped && !state.seenEquipped;
    const auto& previous = state.previous;
    const bool stateChanged = !state.seen || equipped != state.equipped ||
        zoomStage != state.zoomStage || zoom3dss != state.zoom3dss ||
        inputs.pnvMode != previous.pnvMode || inputs.zero != previous.zero ||
        inputs.reason != previous.reason;
    const bool valuesChanged = inputs.params != previous.params ||
        inputs.peripheral != previous.peripheral || inputs.projection != previous.projection ||
        inputs.screenWidth != previous.screenWidth || inputs.screenHeight != previous.screenHeight ||
        inputs.depthWidth != previous.depthWidth || inputs.depthHeight != previous.depthHeight;
    state.previous = inputs;
    state.seen = true;
    state.equipped = equipped;
    state.seenEquipped |= equipped;
    state.zoomStage = zoomStage;
    state.zoom3dss = zoom3dss;

    // Keep samples and first equip independent of the two change budgets.
    const bool stateRow = stateChanged && state.stateRows < 64;
    const bool valueRow = valuesChanged && state.valueRows < 32;
    if (!sample && !firstEquipped && !stateRow && !valueRow)
        return;
    if (!sample && !firstEquipped)
    {
        state.stateRows += stateRow;
        state.valueRows += valueRow && !stateRow;
    }
    Msg("LEVELDOF path=%s frame=%u play=%d view=%s sample=%d first_equip=%d "
        "state_change=%d values_change=%d weapon_hud=%d zoom_stage=%u zoom_rotation=%.9g zoom_3dss=%d "
        "pnv_mode=%d heatvision=%d fis_zero=%d,%d,%d,%d reason=%s "
        "dof1=%.9g,%.9g,%.9g,%.9g dof2=%.9g,0 dev_mProject=%.9g,%.9g,%.9g,%.9g "
        "screen=%ux%u r4_depth_extent=%ux%u",
        native ? "native" : "r4", frame, play, pip ? "pip" : "main",
        sample, firstEquipped, stateChanged, valuesChanged, equipped, zoomStage, hud.x, zoom3dss,
        inputs.pnvMode, level_post_dof::isHeatvision(inputs.pnvMode),
        inputs.zero[0], inputs.zero[1], inputs.zero[2], inputs.zero[3],
        level_post_dof::reasonName(inputs.reason), inputs.params[0], inputs.params[1],
        inputs.params[2], inputs.params[3], inputs.peripheral, inputs.projection[0],
        inputs.projection[1], inputs.projection[2], inputs.projection[3],
        inputs.screenWidth, inputs.screenHeight, inputs.depthWidth, inputs.depthHeight);
}
} // namespace level_live_bridge

void CRenderTarget::phase_combine(CBackend& cmd_list)
{
    ZoneScoped;
    const bool dofSample = r4dump::selected();
    if (dofSample)
    {
        const bool dumpPip = RImplementation.IsRenderingPipScope();
        const u32 dumpCtx = cmd_list.context_id;
        // Snapshot this view's sizes and TAA/jitter state before the first record. The pending history
        // reset is only meaningful for the main view (PiP has no history: -1).
        r4dump::noteView(dumpPip, dumpPip ? -1 : (m_resetTemporalHistory ? 1 : 0), GetRenderWidth(), GetRenderHeight(), GetDisplayWidth(), GetDisplayHeight());
        r4dump::rt(dumpCtx, "gbuffer", "position", rt_Position, dumpPip);
        r4dump::rt(dumpCtx, "gbuffer", "color", rt_Color, dumpPip);
        r4dump::rt(dumpCtx, "gbuffer", "depth", rt_Base_Depth, dumpPip);
        // PiP leaves the velocity slot unbound and uncleared only with r_3dss_pip_opt_mrt_trim (default 1,
        // see phase_scene.cpp); otherwise it is bound and written (never consumed), so dump it.
        if (dumpPip && ps_r_3dss_pip_opt_mrt_trim)
            r4dump::errorRecord("gbuffer", "velocity", true, "velocity_unbound_pip");
        else
            r4dump::rt(dumpCtx, "gbuffer", "velocity", rt_Velocity, dumpPip);
    }
    {
        RR_PIP_GPU_ZONE("rr_gpu_combine");

        //*** exposure-pipeline
        {
            // if (t_LUM_src != rt_LUM_pool[0]->pTexture)
                t_LUM_src->surface_set(rt_LUM_pool[0]->pSurface);
            // if (t_LUM_dest != rt_LUM_pool[1]->pTexture)
                t_LUM_dest->surface_set(rt_LUM_pool[1]->pSurface);
        }
    
        u_setrt(cmd_list, rt_Generic_0, nullptr, nullptr, nullptr, rt_Base_Depth->pZRT[cmd_list.context_id]);
        cmd_list.set_CullMode(CULL_NONE);
        cmd_list.set_Stencil(FALSE);
    
        {
            PIX_EVENT(CLOUDS_RENDER);
    
            g_pGamePersistent->Environment().RenderClouds(cmd_list);
        }
    
        cmd_list.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1
    
        // Draw full-screen quad textured with our scene image
        {
            PIX_EVENT(combine_1);
    
            // Compute params
            CEnvDescriptorMixer& envdesc = *g_pGamePersistent->Environment().CurrentEnv;
            const float minamb = ps_pnv_mode == 1 ? 0.005f : 0.001f;
            Fvector4 ambclr = {std::max(envdesc.ambient.x * 2, minamb), std::max(envdesc.ambient.y * 2, minamb), std::max(envdesc.ambient.z * 2, minamb), 0};
            ambclr.mul(ps_r2_sun_lumscale_amb);
    
            Fvector4 envclr;
    
            if (g_pGamePersistent->Environment().USED_COP_WEATHER)
                envclr = {envdesc.hemi_color_unmodded.x * 2 + EPS, envdesc.hemi_color_unmodded.y * 2 + EPS, envdesc.hemi_color_unmodded.z * 2 + EPS, envdesc.weight};
            else
                envclr = {envdesc.sky_color.x * 2 + EPS, envdesc.sky_color.y * 2 + EPS, envdesc.sky_color.z * 2 + EPS, envdesc.weight};
    
            Fvector4 fogclr = {envdesc.fog_color.x, envdesc.fog_color.y, envdesc.fog_color.z, 0};
            envclr.x *= 2 * ps_r2_sun_lumscale_hemi;
            envclr.y *= 2 * ps_r2_sun_lumscale_hemi;
            envclr.z *= 2 * ps_r2_sun_lumscale_hemi;
            Fvector4 sunclr, sundir;
    
            // sun-params
            {
                light* fuckingsun = smart_cast<light*>(RImplementation.Lights.sun_adapted._get());
                Fvector L_dir, L_clr;
                float L_spec;
                L_clr.set(fuckingsun->color.r, fuckingsun->color.g, fuckingsun->color.b);
                L_spec = u_diffuse2s(L_clr);
                Device.mView.transform_dir(L_dir, fuckingsun->direction);
                L_dir.normalize();
    
                sunclr.set(L_clr.x, L_clr.y, L_clr.z, L_spec);
                sundir.set(L_dir.x, L_dir.y, L_dir.z, 0);
            }
    
            dxEnvDescriptorMixerRender& envdescren = *smart_cast<dxEnvDescriptorMixerRender*>(&*envdesc.m_pDescriptorMixer);
    
            // Setup textures
            ID3DBaseTexture* e0 = envdescren.sky_r_textures_env[0].second->surface_get();
            ID3DBaseTexture* e1 = envdescren.sky_r_textures_env[1].second->surface_get();
            t_envmap_0->surface_set(e0);
            t_envmap_1->surface_set(e1);
    
            // Draw
            cmd_list.set_Element(s_combine->E[0]);
            cmd_list.set_Geometry(TriangleGeom);
    
            cmd_list.set_c("m_inv_v", Device.mInvView);
    
            cmd_list.set_c("m_v2w", Device.mInvView);
            cmd_list.set_c("L_ambient", ambclr);
    
            cmd_list.set_c("Ldynamic_color", sunclr);
            cmd_list.set_c("Ldynamic_dir", sundir);
    
            cmd_list.set_c("env_color", envclr);
            cmd_list.set_c("fog_color", fogclr);
    
            r4draw::armLight(cmd_list.context_id == CHW::IMM_CTX_ID);
            cmd_list.Render(D3DPT_TRIANGLELIST, 0, 0, 3, 0, 1);
            r4draw::disarmLight();
        }
    
        // Copy rt_Generic_0 to new RT
        HW.get_context(cmd_list.context_id)->CopyResource(rt_Generic_0_temp->pSurface, rt_Generic_0->pSurface);
    
        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SSLR) && !fis_zero(g_pGamePersistent->Environment().wetness_factor))
        {
            PIX_EVENT(PHASE_SSR_BLUR);
    
            if (RImplementation.IsRenderingPipScope())
            {
                // Zero temporal weight (z = 0) so PiP puddles never read/pollute main 68-deg rt_ssr1 or m_saved_viewproj
                Fvector4 pip_ssr_setup = ps_ssfx_ssr_1;
                pip_ssr_setup.z = 0.0f;
    
                RImplementation.ApplyPipScissorScaled(cmd_list, pip_ssr_setup.x);
                RenderScreenTriangle(cmd_list, rt_ssr2, s_ssr->E[0], [&]() {
                    cmd_list.set_c("ssr_setup", pip_ssr_setup);
                    cmd_list.set_c("ssfx_ssr_2", ps_ssfx_ssr_2);
                    cmd_list.set_c("m_current", Device.mProject);
                    cmd_list.set_c("m_previous", Device.mProject);
                });
    
                RImplementation.ApplyPipScissor(cmd_list, true);
                RenderScreenTriangle(cmd_list, rt_Generic_scene_scratch, s_ssr->E[1], [&]() {
                    cmd_list.set_c("ssr_setup", pip_ssr_setup);
                    cmd_list.set_c("ssfx_ssr_2", ps_ssfx_ssr_2);
                });
    
                HW.get_context(CHW::IMM_CTX_ID)->CopyResource(rt_Generic_0->pSurface, rt_Generic_scene_scratch->pSurface);
            }
            else
            {
            Fmatrix m_previous{}, m_current{};
            {
                static Fmatrix m_saved_viewproj;
    
                m_previous.mul(m_saved_viewproj, Device.mInvView);
                m_current.set(Device.mProject);
                m_saved_viewproj.set(Device.mFullTransform);
            }
    
            RenderScreenTriangle(cmd_list, rt_ssr2, s_ssr->E[0], [&]() {
                cmd_list.set_c("ssr_setup", ps_ssfx_ssr_1);
                cmd_list.set_c("ssfx_ssr_2", ps_ssfx_ssr_2);
                cmd_list.set_c("m_current", m_current);
                cmd_list.set_c("m_previous", m_previous);
            });
    
            HW.get_context(CHW::IMM_CTX_ID)->CopyResource(rt_ssr1->pSurface, rt_ssr2->pSurface);
    
            RenderScreenTriangle(cmd_list, rt_Generic_scene_scratch, s_ssr->E[1], [&]() {
                cmd_list.set_c("ssr_setup", ps_ssfx_ssr_1);
                cmd_list.set_c("ssfx_ssr_2", ps_ssfx_ssr_2);
            });
    
            HW.get_context(CHW::IMM_CTX_ID)->CopyResource(rt_Generic_0->pSurface, rt_Generic_scene_scratch->pSurface);
        }
        }
    
        // Forward rendering
        {
            PIX_EVENT(render_forward);
    
            // PiP: outside thermal modes nothing reads rt_heat in the scope pass
            // (phase_heatvision needs it and keeps it bound); the main pass clears and
            // rewrites rt_heat itself. Unbound MRT slots discard pixel shader writes.
            const bool pip_forward_skip_heat = RImplementation.IsRenderingPipScope() && ps_r_3dss_pip_opt_mrt_trim && ps_pnv_mode != 2 && ps_pnv_mode != 3;

            u_setrt(cmd_list, rt_Generic_0, pip_forward_skip_heat ? ref_rt{} : rt_heat, nullptr, nullptr, rt_Base_Depth->pZRT[cmd_list.context_id]); // LDR RT
    
            cmd_list.set_CullMode(CULL_CCW);
            cmd_list.set_Stencil(FALSE);
            cmd_list.set_ColorWriteEnable();
    
            RImplementation.render_forward();
        }
    
        auto& dsgraph = RImplementation.get_imm_context();
    
        if (!RImplementation.IsRenderingPipScope() && g_hud && g_hud->RenderActiveItemUIQuery())
            dsgraph.r_dsgraph_render_hud_ui();
    
        //	Igor: for volumetric lights
        //	combine light volume here
        if (m_bHasActiveVolumetric)
            phase_combine_volumetric(cmd_list);
    
        // Distortion filter
        if (RImplementation.o.distortion_enabled && !dsgraph.mapDistort.empty())
        {
            {
                PIX_EVENT(render_distort_objects);
                u_setrt(cmd_list, rt_Generic_1, nullptr, nullptr, nullptr, rt_Base_Depth->pZRT[cmd_list.context_id]); // Now RT is a distortion mask
                cmd_list.ClearRT(rt_Generic_1, color_rgba(127, 127, 0, 127));
                cmd_list.set_CullMode(CULL_CCW);
                cmd_list.set_Stencil(FALSE);
                cmd_list.set_ColorWriteEnable();
                dsgraph.r_dsgraph_render_distort();
            }
    
            {
                PIX_EVENT(combine_distort);
                RenderScreenTriangle(cmd_list, rt_Generic_scene_scratch, s_combine->E[1]);
                HW.get_context(cmd_list.context_id)->CopyResource(rt_Generic_0->pSurface, rt_Generic_scene_scratch->pSurface);
            }
        }
    
        {
            // PiP: rt_Bloom_1 has no reader inside the scope pass (combine_tonemap does not
            // sample it, the lens shader does not, and the main pass re-runs phase_bloom
            // before combine_2_naa reads it), so with the cvar the pass skips it entirely.
            const bool skip_pip_bloom = RImplementation.IsRenderingPipScope() && ps_r_3dss_pip_opt_skip_dead;

            cmd_list.set_Stencil(FALSE);

            if (!skip_pip_bloom)
            {
                if (RImplementation.IsRenderingPipScope())
                    RImplementation.ApplyPipScissor(cmd_list, false);

                // Perform blooming filter and distortion if needed
                phase_bloom(cmd_list); // HDR RT invalidated here

                if (RImplementation.IsRenderingPipScope())
                    RImplementation.ApplyPipScissor(cmd_list, true);
            }
        }
    
        // PiP fast path: tonemap and bullets render straight into rt_Generic_combine_scope,
        // skipping both full-screen RGBA16F copies (rt_Generic_0 <- scratch and
        // rt_Generic_combine_scope <- rt_Generic_0). Only when the scope target is a drop-in
        // replacement for rt_Generic_0 and nothing in between needs rt_Generic_0: heatvision
        // post-processes it, PiP SMAA filters it, the dims-mismatch path resolves from it.
        // It also requires item 1's tight path this frame: pixels outside the scissor keep the
        // previous PiP frame, which is safe only when the padded rect bounds every lens sample
        // (formula frames and engine-zoom scopes can sample outside it -> copy path).
        const bool pip_combine_direct = RImplementation.IsRenderingPipScope() && ps_r_3dss_pip_opt_combine_direct
            && RImplementation.IsPipTightLensBounds()
            && ps_pnv_mode != 2 && ps_pnv_mode != 3
            && !(ps_r_3dss_pip_smaa && GetRenderWidth() == Device.dwWidth && GetRenderHeight() == Device.dwHeight)
            && rt_Generic_combine_scope && rt_Generic_combine_scope->fmt == rt_Generic_0->fmt
            && rt_Generic_combine_scope->dwWidth == rt_Generic_0->dwWidth && rt_Generic_combine_scope->dwHeight == rt_Generic_0->dwHeight;

        if (!pip_combine_direct)
        {
            PIX_EVENT(combine_tonemap);
            RenderScreenTriangle(cmd_list, rt_Generic_scene_scratch, s_combine->E[2]);
            HW.get_context(cmd_list.context_id)->CopyResource(rt_Generic_0->pSurface, rt_Generic_scene_scratch->pSurface);
        }
    
        const int pnvMode = ps_pnv_mode;
        const bool need_heatvision = level_post_dof::isHeatvision(pnvMode);
        const bool need_3dss = !dsgraph.mapScopeHUDSorted.empty();
    
        // Stable false-color at render resolution so DLSS/FSR can reconstruct heat shapes.
        if (need_heatvision)
            phase_heatvision(cmd_list);
    
        if (RImplementation.IsRenderingPipScope())
        {
            if (pip_combine_direct)
            {
                // Tonemap straight into the scope target through the inherited pip scissor
                // (the same rect the copy-path tonemap draws through). Pixels outside the
                // rect keep the previous PiP frame's content instead of the stale scratch
                // pixels the removed copies used to carry there; that is safe only because
                // the lens shader samples stay inside the padded scissor rect
                // (r_3dss_pip_opt_lens_bounds). It also keeps the tonemap cost proportional
                // to the rect instead of shading the full frame.
                PIX_EVENT(combine_tonemap);
                r4draw::armSource(Device.dwFrame);
                RenderScreenTriangle(cmd_list, rt_Generic_combine_scope, s_combine->E[2]);
                r4draw::disarmSource();
                RImplementation.MarkPipScopeTargetWritten(); // J3: direct combine feeds the lens
            }

            {
                PIX_EVENT(PiP_Bullets);
                u_setrt(cmd_list, pip_combine_direct ? rt_Generic_combine_scope : rt_Generic_0, nullptr, nullptr, nullptr, rt_Base_Depth->pZRT[cmd_list.context_id]);
                RImplementation.rmNormal(cmd_list);
                cmd_list.set_xform_world(Fidentity);
                cmd_list.set_xform_view(Device.mView);
                cmd_list.set_xform_project(Device.mProject);
                cmd_list.set_Stencil(FALSE);
                cmd_list.set_ColorWriteEnable();
                extern void RenderPipBullets();
                RenderPipBullets();
            }

            if (!pip_combine_direct && ps_r_3dss_pip_smaa && GetRenderWidth() == Device.dwWidth && GetRenderHeight() == Device.dwHeight)
            {
                ProcessSMAA(cmd_list);
            }

            RImplementation.ApplyPipScissor(cmd_list, false);

            if (!pip_combine_direct && rt_Generic_combine_scope)
            {
                if (rt_Generic_combine_scope->dwWidth == rt_Generic_0->dwWidth && rt_Generic_combine_scope->dwHeight == rt_Generic_0->dwHeight)
                {
                    HW.get_context(cmd_list.context_id)->CopyResource(rt_Generic_combine_scope->pSurface, rt_Generic_0->pSurface);
                    RImplementation.MarkPipScopeTargetWritten(); // J3: copy feeds the lens
                }
                else
                {
                    u_setrt(cmd_list, rt_Generic_combine_scope, nullptr, nullptr, nullptr, nullptr);
                    RImplementation.rmNormal(cmd_list);
                    RenderScreenTriangle(cmd_list, rt_Generic_combine_scope, s_temporal_resolve->E[0]);
                    RImplementation.MarkPipScopeTargetWritten(); // J3: resolve feeds the lens
                }
            }
    
            if (r4dump::selected())
                r4dump::rt(cmd_list.context_id, "pip_out", "scope_color", rt_Generic_combine_scope, true);

            if (r4dump::state().on)
                level_live_bridge::logPostDof(level_live_bridge::capturePostDof(this, true, pnvMode),
                    false, true, Device.dwFrame, ImmersionReplay::PlayFrameIndex(), dofSample);

            t_LUM_src->surface_set(nullptr);
            t_LUM_dest->surface_set(nullptr);
            EndTemporalUpscaleInput();
            return;
        }
    
        if (dofSample && r4_pp_trace_enabled())
        {
            Msg("R4_PP_TRACE frame=%u correction_exposure=%.9g gamma=%.9g saturation=%.9g grading=%.9g,%.9g,%.9g "
                "lut_call=%d lut_values=%.9g,%.9g,%.9g,%.9g lut_draw=%d pnv_mode=%d heatvision=%d "
                "shafts_call=%d mask_call=%d nightvision_call=%d rain_call=%d flare_old_style_arg=%d",
                Device.dwFrame, ps_r2_img_exposure, ps_r2_img_gamma, ps_r2_img_saturation,
                ps_r2_img_cg.x, ps_r2_img_cg.y, ps_r2_img_cg.z,
                !need_heatvision, ps_ssfx_lut.x, ps_ssfx_lut.y, ps_ssfx_lut.z, ps_ssfx_lut.w,
                !need_heatvision && !fis_zero(ps_ssfx_lut.x), pnvMode, need_heatvision,
                !need_heatvision,
                (!Is3dssZoomed || ps_r_3dss_pip) &&
                    ((ps_r2_ls_flags_ext.test(R2FLAGEXT_VISOR_REFL_CONTROL) && ps_r2_ls_flags_ext.test(R2FLAGEXT_VISOR_REFL)) ||
                     (ps_r2_ls_flags_ext.test(R2FLAGEXT_MASK_CONTROL) && ps_r2_ls_flags_ext.test(R2FLAGEXT_MASK))),
                ps_pnv_mode == 1, ps_r2_ls_flags_ext.test(R2FLAGEXT_RAIN_DROPS),
                ps_r2_ls_flags_ext.test(R2FLAGEXT_LENS_FLARE) && r_lens_flare_mode == old_style_flare);
        }

        const bool pip_ready = RImplementation.IsPipScopeReady();
        const bool upscaled_3dss = pip_ready || (need_3dss && Phase3DSSUpscale(cmd_list));
    
        const bool dumpPostBounds = r4dump::selected() && []() {
            static const bool enabled = []() {
                int argc = 0;
                auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
                bool found = false;
                if (argv)
                {
                    for (int i = 1; i < argc; ++i)
                        if (!std::wcscmp(argv[i], L"-r4_post_bounds")) { found = true; break; }
                    LocalFree(argv);
                }
                return found;
            }();
            return enabled;
        }();

        bool temporalOutput{false};
        if (r4dump::selected())
        {
            const u32 dumpCtx = cmd_list.context_id;
            r4dump::noteTemporal(m_resetTemporalHistory, GetRenderWidth(), GetRenderHeight(), GetDisplayWidth(), GetDisplayHeight());
            r4dump::rt(dumpCtx, "pre_aa", "scene_color", rt_Generic_0, false);
            r4dump::rt(dumpCtx, "pre_aa", "taa_history_in", rt_Generic_0_prev, false);
            r4dump::rt(dumpCtx, "pre_aa", "velocity", rt_Velocity, false);
            r4dump::rt(dumpCtx, "pre_aa", "depth", rt_Base_Depth, false);
        }
        if (ps_r_pp_aa_mode) // должно быть перед 3DSS
        {
            temporalOutput = PhaseAA(cmd_list); // anti - aliasing
        }
        else
        {
            EndTemporalUpscaleInput();
            RImplementation.rmNormal(cmd_list);
            BeginPostprocess(cmd_list, false);
        }
    
        //Костыль для 3DSS. Там юзается текстура из rt_Generic_combine, а она приходит из DLSS/FSR, а если они выключены, то изображение брать не откуда.
        if (need_3dss && !upscaled_3dss && !temporalOutput)
        {
            HW.get_context(cmd_list.context_id)->CopyResource(rt_Generic_combine->pSurface, rt_Postprocess_0->pSurface);
        }
    
        // Sensor noise / lens after temporal upscaling. Before 3DSS so the reticle is not thermal-tinted.
        if (need_heatvision)
            phase_heatvision_overlay(cmd_list);
    
        if (!need_heatvision) // должны быть до 3DSS
        { // Screen space sunshafts
    #pragma todo("Simp: Ощущение что есть микроподергивания лучей (из-за TAA jitter?)")
            PIX_EVENT(phase_ss_ss);
            if (dumpPostBounds)
                r4dump::rt(cmd_list.context_id, "pre_ssss", "color", rt_Postprocess_0, false);
            PhaseSSSS(cmd_list);
            if (dumpPostBounds)
                r4dump::rt(cmd_list.context_id, "post_ssss", "color", rt_Postprocess_0, false);
        }
    
        if (pip_ready)
        {
            PIX_EVENT(Main_Bullets_Before_PiP);
            u_setrt(cmd_list, rt_Postprocess_0, nullptr, nullptr, nullptr, nullptr);
            RImplementation.rmNormal(cmd_list);
            cmd_list.set_xform_world(Fidentity);
            cmd_list.set_xform_view(Device.mView);
            cmd_list.set_xform_project(Device.mProject);
            cmd_list.set_Stencil(FALSE);
            cmd_list.set_ColorWriteEnable();
            extern void RenderPipBullets();
            extern bool g_3dss_pip_bullets_rendered;
            RenderPipBullets();
            g_3dss_pip_bullets_rendered = true;
        }
    
        if (need_3dss)
        {
            PIX_EVENT(phase_3DSSReticle);
    
            // The reticle is composited after temporal upscaling. Scene depth is
            // render-sized and cannot be bound with this display-sized color RT.
            u_setrt(cmd_list, rt_Postprocess_0, nullptr, nullptr, nullptr, nullptr);
            RImplementation.rmNormal(cmd_list);
    
            cmd_list.set_CullMode(CULL_CCW);
            cmd_list.set_Stencil(FALSE);
            cmd_list.set_ColorWriteEnable();

            const bool dumpLens = pip_ready && r4dump::selected() && []() {
                static const bool enabled = []() {
                    int argc = 0;
                    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
                    bool found = false;
                    if (argv)
                    {
                        for (int i = 1; i < argc; ++i)
                            if (!std::wcscmp(argv[i], L"-r4_lens_bounds")) { found = true; break; }
                        LocalFree(argv);
                    }
                    return found;
                }();
                return enabled;
            }();
            if (dumpLens)
                r4dump::rt(cmd_list.context_id, "lens_pre", "color", rt_Postprocess_0, false);
            r4draw::beginLens(Device.dwFrame);
            dsgraph.r_dsgraph_render_scope_sorted(upscaled_3dss);
            r4draw::endLens();
            if (dumpLens)
                r4dump::rt(cmd_list.context_id, "lens_post", "color", rt_Postprocess_0, false);
        }
    
        // Compute blur textures
        phase_blur(cmd_list);
    
    #pragma todo("Simp: Если отключить новый блум, то старый, который рендерится до прицела, багует, потому что рендрится очень рано. Пока запретил отключение нового блума.")
        if (ps_r2_ls_flags.test(R2FLAG_SSFX_BLOOM))
            phase_ssfx_bloom(cmd_list);
    
        if (r4dump::state().on)
            level_live_bridge::logPostDof(level_live_bridge::capturePostDof(this, false, pnvMode),
                false, false, Device.dwFrame, ImmersionReplay::PlayFrameIndex(), dofSample);
        if (!need_heatvision)
            phase_dof(cmd_list);
    
        if (!need_heatvision)
            phase_lut(cmd_list);
    
    /*
        if (scope_fake_radius > 0.f)
            phase_fakescope(cmd_list); // crookr
    */
    
    #pragma todo("Simp: эффект шлема багует в прицеле, надо бы придумать решение получше")
        if ((!Is3dssZoomed || ps_r_3dss_pip) &&
            ((ps_r2_ls_flags_ext.test(R2FLAGEXT_VISOR_REFL_CONTROL) && ps_r2_ls_flags_ext.test(R2FLAGEXT_VISOR_REFL)) ||
             (ps_r2_ls_flags_ext.test(R2FLAGEXT_MASK_CONTROL) && ps_r2_ls_flags_ext.test(R2FLAGEXT_MASK))))
        {
            phase_gasmask_dudv(cmd_list);
        }
    
        if (ps_pnv_mode == 1) // должен быть после дофа и после шлема
            phase_nightvision(cmd_list);
    
        // Rain droplets on screen
        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_RAIN_DROPS))
            phase_rain_drops(cmd_list);
    
        if (dumpPostBounds)
            r4dump::rt(cmd_list.context_id, "pre_combine2", "color", rt_Postprocess_0, false);
        {
            PIX_EVENT(combine_2);
    
            Fmatrix m_previous{}, m_current{};
    
            static Fmatrix m_saved_viewproj;
    
            // (new-camera) -> (world) -> (old_viewproj)
            m_previous.mul(m_saved_viewproj, Device.mInvView);
            m_current.set(Device.mProject);
            m_saved_viewproj.set(Device.mFullTransform);
    
            Fvector2 m_blur_scale{};
            if (!Is3dssZoomed)
            {
                const float scale = ps_r2_mblur / 2.f;
                m_blur_scale.set(scale, -scale).div(12.f);
            }
    
            RenderScreenTriangle(cmd_list, rt_Generic_combine, s_combine->E[3], [&]() {
                cmd_list.set_c("m_current", m_current);
                cmd_list.set_c("m_previous", m_previous);
                cmd_list.set_c("m_blur", m_blur_scale.x, m_blur_scale.y, 0, 0);
            });
    
            HW.get_context(cmd_list.context_id)->CopyResource(rt_Postprocess_0->pSurface, rt_Generic_combine->pSurface);
        }
        if (r4dump::selected())
            r4dump::rt(cmd_list.context_id, "post_combine2", "display_color", rt_Postprocess_0, false);
    
        {
            PIX_EVENT(RenderFlares);
            cmd_list.set_Stencil(FALSE);
            g_pGamePersistent->Environment().RenderFlares(cmd_list, FALSE, ps_r2_ls_flags_ext.test(R2FLAGEXT_LENS_FLARE) && r_lens_flare_mode == old_style_flare, TRUE);
        }
    
        if (dumpPostBounds)
            r4dump::rt(cmd_list.context_id, "post_flares", "color", rt_Postprocess_0, false);
        //	PP-if required
        {
            PIX_EVENT(phase_pp);
            phase_pp(cmd_list);
        }
        if (r4dump::selected())
            // phase_pp draws into get_base_rt() (swap-chain-sized R8G8B8A8), not rt_Postprocess_0.
            r4dump::baseRt(cmd_list.context_id, "post_pp", "base_color", get_base_rt(), HW.m_dlssgBridge.IsActive());
    
        {
            //	Re-adapt luminance
            cmd_list.set_Stencil(FALSE);
    
            //*** exposure-pipeline-clear
            {
                std::swap(rt_LUM_pool[0], rt_LUM_pool[1]);
    
                t_LUM_src->surface_set(nullptr);
                t_LUM_dest->surface_set(nullptr);
            }
        }
    
        phase_flares(cmd_list);
    
        u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, get_base_rt(), nullptr, nullptr, nullptr);
        RImplementation.rmNormal(cmd_list);
    
        // Export main-pass Depth, Motion Vectors & Camera matrices to DLSS-G Bridge
        if (HW.m_dlssgBridge.IsActive())
        {
            HW.m_dlssgBridge.SetFrameGenMode(ps_r_dlssg_mode);
    
            static bool s_prevZoomed = false;
            static u32 s_lastDlssgFrame = 0;
            static Fvector s_prevCamPos = {0.f, 0.f, 0.f};
            static Fvector s_prevCamDir = {0.f, 0.f, 1.f};
            static Fmatrix s_prevFullTransform = Fidentity;
            static Fmatrix s_prevInvFullTransform = Fidentity;
    
            const bool zoomChanged = (Is3dssZoomed != s_prevZoomed);
            s_prevZoomed = Is3dssZoomed;
    
            const bool discontinuous = (s_lastDlssgFrame == 0) || (Device.dwFrame != s_lastDlssgFrame + 1);
            s_lastDlssgFrame = Device.dwFrame;
    
            constexpr float kCameraCutDistSqr = 25.0f; // 5.0m teleport / load cut
            constexpr float kCameraCutDirDot = 0.25f;
            const bool cameraCut =
                discontinuous ||
                (Device.vCameraPosition.distance_to_sqr(s_prevCamPos) > kCameraCutDistSqr) ||
                (Device.vCameraDirection.dotproduct(s_prevCamDir) < kCameraCutDirDot);
    
            s_prevCamPos = Device.vCameraPosition;
            s_prevCamDir = Device.vCameraDirection;
    
            const Fmatrix currFull = Device.mFullTransform;
            Fmatrix currInvFull{};
            currInvFull.invert_44(currFull);
    
            if (!Device.Paused() && ps_r_dlssg_mode != DLSSG_MODE_OFF && rt_zbuffer && rt_Velocity)
            {
                const bool resetNow = zoomChanged || cameraCut;
    
                Fmatrix invProj{};
                invProj.invert_44(Device.mProject);
    
                Fmatrix clipToPrev{}, prevToClip{};
                if (resetNow)
                {
                    clipToPrev.identity();
                    prevToClip.identity();
                }
                else
                {
                    clipToPrev.mul(s_prevFullTransform, currInvFull);
                    prevToClip.mul(currFull, s_prevInvFullTransform);
                }
    
                DlssGCameraData cam{};
                std::memcpy(cam.viewToClip, Device.mProject.m, sizeof(cam.viewToClip));
                std::memcpy(cam.clipToView, invProj.m, sizeof(cam.clipToView));
                std::memcpy(cam.clipToPrevClip, clipToPrev.m, sizeof(cam.clipToPrevClip));
                std::memcpy(cam.prevClipToClip, prevToClip.m, sizeof(cam.prevClipToClip));
    
                // NGX expects jitter in render-target pixels (same as DLSS SR / FSR3), not NDC.
                cam.jitterOffset[0] = (ps_r_taa_jitter.z >= 0.0f) ? ps_r_taa_jitter_full.x : 0.0f;
                cam.jitterOffset[1] = (ps_r_taa_jitter.z >= 0.0f) ? ps_r_taa_jitter_full.y : 0.0f;
                cam.mvecScale[0] = -0.5f;
                cam.mvecScale[1] = 0.5f;
    
                cam.cameraPos[0] = Device.vCameraPosition.x;
                cam.cameraPos[1] = Device.vCameraPosition.y;
                cam.cameraPos[2] = Device.vCameraPosition.z;
    
                cam.cameraUp[0] = Device.vCameraTop.x;
                cam.cameraUp[1] = Device.vCameraTop.y;
                cam.cameraUp[2] = Device.vCameraTop.z;
    
                cam.cameraRight[0] = Device.vCameraRight.x;
                cam.cameraRight[1] = Device.vCameraRight.y;
                cam.cameraRight[2] = Device.vCameraRight.z;
    
                cam.cameraFwd[0] = Device.vCameraDirection.x;
                cam.cameraFwd[1] = Device.vCameraDirection.y;
                cam.cameraFwd[2] = Device.vCameraDirection.z;
    
                cam.cameraNear = VIEWPORT_NEAR;
                cam.cameraFar = (g_pGamePersistent && g_pGamePersistent->Environment().CurrentEnv)
                    ? g_pGamePersistent->Environment().CurrentEnv->far_plane
                    : 1000.0f;
                cam.cameraFovRad = deg2rad(Device.fFOV);
                // X-Ray's fASPECT is height / width (see Fmatrix::build_projection_HAT); NGX wants width / height.
                cam.cameraAspect = (Device.fASPECT > EPS) ? 1.0f / Device.fASPECT : 1.0f;
                cam.resetHistory = resetNow;
                cam.depthInverted = false;
    
                HW.m_dlssgBridge.CaptureSceneInputs(rt_zbuffer->pSurface, rt_Velocity->pSurface, cam);
            }
    
            s_prevFullTransform = currFull;
            s_prevInvFullTransform = currInvFull;
        }
    
    #ifdef DEBUG
        cmd_list.set_CullMode(CULL_CCW);
        static xr_vector<Fplane> saved_dbg_planes;
        if (bDebug)
            saved_dbg_planes = dbg_planes;
        else
            dbg_planes = saved_dbg_planes;
        if (1)
            for (u32 it = 0; it < dbg_planes.size(); it++)
            {
                Fplane& P = dbg_planes[it];
                Fvector zero;
                zero.mul(P.n, P.d);
    
                Fvector L_dir, L_up = P.n, L_right;
                L_dir.set(0, 0, 1);
                if (_abs(L_up.dotproduct(L_dir)) > .99f)
                    L_dir.set(1, 0, 0);
                L_right.crossproduct(L_up, L_dir);
                L_right.normalize();
                L_dir.crossproduct(L_right, L_up);
                L_dir.normalize();
    
                Fvector p0, p1, p2, p3;
                float sz = 100.f;
                p0.mad(zero, L_right, sz).mad(L_dir, sz);
                p1.mad(zero, L_right, sz).mad(L_dir, -sz);
                p2.mad(zero, L_right, -sz).mad(L_dir, -sz);
                p3.mad(zero, L_right, -sz).mad(L_dir, +sz);
                cmd_list.dbg_DrawTRI(Fidentity, p0, p1, p2, 0xffffffff);
                cmd_list.dbg_DrawTRI(Fidentity, p2, p3, p0, 0xffffffff);
            }
    
        static xr_vector<dbg_line_t> saved_dbg_lines;
        if (bDebug)
            saved_dbg_lines = dbg_lines;
        else
            dbg_lines = saved_dbg_lines;
        if (1)
            for (u32 it = 0; it < dbg_lines.size(); it++)
            {
                cmd_list.dbg_DrawLINE(Fidentity, dbg_lines[it].P0, dbg_lines[it].P1, dbg_lines[it].color);
            }
    #endif
    
    #ifdef DEBUG
        dbg_lines.clear();
        dbg_planes.clear();
    #endif
    }
}

void CRenderTarget::phase_wallmarks(CBackend& cmd_list)
{
    // Targets
    u_setrt(cmd_list, rt_Color, nullptr, nullptr, nullptr, rt_Base_Depth->pZRT[cmd_list.context_id]);
    // Stencil	- draw only where stencil >= 0x1
    cmd_list.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00);
    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_ColorWriteEnable(D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
}

void CRenderTarget::phase_combine_volumetric(CBackend& cmd_list)
{
    PIX_EVENT(phase_combine_volumetric);

    u_setrt(cmd_list, rt_Generic_0, nullptr, nullptr, nullptr, rt_Base_Depth->pZRT[cmd_list.context_id]);

    //	Sets limits to both render targets
    cmd_list.set_ColorWriteEnable(D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);

    // Draw
    cmd_list.set_Element(s_combine_volumetric->E[0]);
    cmd_list.set_Geometry(TriangleGeom);
    cmd_list.Render(D3DPT_TRIANGLELIST, 0, 0, 3, 0, 1);
    cmd_list.set_ColorWriteEnable();
}

void CRenderTarget::phase_flares(CBackend& cmd_list)
{
    if (!rt_flares)
        return;

    // clear
    // Flares are generated after temporal upscaling and consumed by the
    // display-sized combine pass. Keep their target and viewport in the
    // display domain; the flare shader performs its own depth lookup.
    u_setrt(cmd_list, rt_flares, nullptr, nullptr, nullptr, nullptr);
    RImplementation.rmNormal(cmd_list);

    // Targets
    if (dwFlareClearMark != Device.dwFrame)
    {
        // initial setup
        dwFlareClearMark = Device.dwFrame;

        cmd_list.ClearRT(rt_flares->pRT, {});            
    }
}

void CRenderTarget::render_flare(CBackend& cmd_list, light* L)
{
    if (!rt_flares)
        return;

    Fvector vLightDir{}, vecY{};
    vLightDir.sub(L->position, Device.vCameraPosition);

    // Calculate the point directly in front of us, on the far clip plane
    float fDistance = vLightDir.magnitude();

    Fmatrix matEffCamPos;
    matEffCamPos.identity();

    // Calculate our position and direction
    matEffCamPos.i.set(Device.vCameraRight);
    matEffCamPos.j.set(Device.vCameraTop);
    matEffCamPos.k.set(Device.vCameraDirection);

    Fvector vecDir = {0.0f, 0.0f, 1.0f};
    matEffCamPos.transform_dir(vecDir);
    vecDir.normalize();

    // Figure out if light is behind something else
    Fvector vecX = {1.0f, 0.0f, 0.0f};
    matEffCamPos.transform_dir(vecX);
    vecX.normalize();
    vecY.crossproduct(vecX, vecDir);
    vLightDir.normalize();

    // Figure out of light (or flare) might be visible
    float fDot = vLightDir.dotproduct(vecDir);
    if (fDot <= 0.01f)
    {
        L->fBlend = 0.f;
        return;
    }

    float cur_dist = fDistance;
    {
        L->FlareRayPick.RayPickSubmit(Device.vCameraPosition, vLightDir, cur_dist, collide::rqtBoth, g_pGameLevel->CurrentViewEntity());

        collide::rq_result RQ;
        if (L->FlareRayPick.Ready(RQ))
        {
            cur_dist = RQ.range;
        }
    }
    bool hide = (fDistance - cur_dist) > 0.2f;

    blend_lerp(L->fBlend, hide ? 0.0f : 1.0f, hide ? 8.0f : 4.0f, Device.fTimeDelta);
    clamp(L->fBlend, 0.0f, 1.0f);

    if (L->fBlend <= EPS_L)
    {
        return;
    }

    phase_flares(cmd_list);

    Fvector vecLight = L->position;

    Fvector scr_pos{};
    Device.mFullTransform.transform(scr_pos, vecLight);

    scr_pos.y *= -1.0f;

    const float sun_blend = 0.5f;
    const float sun_max = 2.5f;

    Fvector2 kXY{1.f, 1.f};
    if (_abs(scr_pos.x) > sun_blend)
        kXY.x = (sun_max - _abs(scr_pos.x)) / (sun_max - sun_blend);
    if (_abs(scr_pos.y) > sun_blend)
        kXY.y = (sun_max - _abs(scr_pos.y)) / (sun_max - sun_blend);

    float fGradientValue = 0;
    if (!((_abs(scr_pos.x) > sun_max) || (_abs(scr_pos.y) > sun_max)))
        fGradientValue = kXY.x * kXY.y * L->fBlend;

    Fvector vecSx{}, vecSy{};
    vecSx.mul(vecX, fGradientValue * (1.f + 0.02f * fDistance) * 3.f);
    vecSy.mul(vecY, fGradientValue * (1.f + 0.02f * fDistance) * 3.f);

    Fcolor color = L->color;
    color.normalize_rgb();
    color.mul_rgba(fGradientValue /* * L->fBlend*/);
    u32 c = color.get();

    u32 VS_Offset;
    FVF::LIT* pv = (FVF::LIT*)RImplementation.Vertex.Lock(4, g_flare.stride(), VS_Offset);

    pv->set(vecLight.x + vecSx.x - vecSy.x, vecLight.y + vecSx.y - vecSy.y, vecLight.z + vecSx.z - vecSy.z, c, 0, 0);
    pv++;
    pv->set(vecLight.x + vecSx.x + vecSy.x, vecLight.y + vecSx.y + vecSy.y, vecLight.z + vecSx.z + vecSy.z, c, 0, 1);
    pv++;
    pv->set(vecLight.x - vecSx.x - vecSy.x, vecLight.y - vecSx.y - vecSy.y, vecLight.z - vecSx.z - vecSy.z, c, 1, 0);
    pv++;
    pv->set(vecLight.x - vecSx.x + vecSy.x, vecLight.y - vecSx.y + vecSy.y, vecLight.z - vecSx.z + vecSy.z, c, 1, 1);
    pv++;

    RImplementation.Vertex.Unlock(4, g_flare.stride());

    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_Geometry(g_flare);
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Shader(s_flare);

    float intensity_invert;

    if (cur_dist > 5.0f)
        intensity_invert = std::lerp(0.0f, 1.0f, cur_dist / 100.f);
    else
        intensity_invert = 1 - std::lerp(0.0f, 1.0f, cur_dist / 5.f);


    cmd_list.set_c("flare_params", intensity_invert, L->flags.bFlare ? 1.f : 0.f, 0.f, 0.f);
    cmd_list.set_c("flare_color", L->color.r, L->color.g, L->color.b, L->color.a);


    cmd_list.Render(D3DPT_TRIANGLELIST, VS_Offset, 0, 4, 0, 2);
}
