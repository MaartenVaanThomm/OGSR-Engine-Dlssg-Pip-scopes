#include "stdafx.h"
#include "../../xr_3da/ps_instance.h"
#include "../../xr_3da/customhud.h"
#include "../xrRender/FBasicVisual.h"
#include "../../xr_3da/XR_IOConsole.h"
#include "../../xr_3da/xr_ioc_cmd.h"
#include "../../xr_3da/environment.h"
#include "../../xrGame/pip_bench.h" // SPipBenchSnapshot (shared with the bench in xrGame\pip_bench.cpp)

float g_fSCREEN;

// [pip_bench] R5: per-rendered-frame snapshot, read by the bench per-frame update in
// xrGame\pip_bench.cpp to pair each fTimeDeltaReal sample with the frame it measures.
// Frame-order relation (xr_3da/device.cpp, CRenderDevice::on_idle): FrameMove() increments
// dwFrame, samples fTimeDeltaReal and runs seqFrame; the render (seqRender -> CLevel::OnRender
// -> CRender::Calculate -> RenderPipScopePass) runs afterwards in the same on_idle iteration
// and stamps snap.frame = dwFrame. Hence the fTimeDeltaReal sampled at dwFrame == F measures
// the frame rendered with dwFrame == F-1, and the bench pairs a sample with the snapshot
// stamped F-1 (written during the previous iteration's render). A skipped render (window
// inactive, no level) leaves an older stamp and the bench marks the sample snap_ok=0.
SPipBenchSnapshot g_pip_bench_snap{};

// [pip_bench] R10: unbind the back buffer before Render->Screenshot() (a resource bound as
// RTV must not be a copy source). Lives here because HW.h does not compile in xrGame TUs.
void PipBench_UnbindRenderTargets() { HW.get_context(CHW::IMM_CTX_ID)->OMSetRenderTargets(0, nullptr, nullptr); }

extern float r_dtex_paralax_range;
extern float r_ssaDISCARD;
extern float r_ssaLOD_A;
extern float r_ssaLOD_B;
extern float r_ssaGLOD_start, r_ssaGLOD_end;

void render_main::init()
{
}

void render_main::calculate_static()
{
    static_calc_frame = Device.dwFrame;

    static_waiter = TTAPI->submit([] {
        ZoneScoped;

        if (!RImplementation.IsRenderingPipScope())
        RImplementation.HOM.DispatchRender();

        auto& dsgraph_main = RImplementation.get_imm_context();

        Device.Statistic->RenderCALC.Begin();
        dsgraph_main.r_pmask(true, true, true); // enable priority "0,1",+ capture wmarks

        dsgraph_main.main_pass = true;
        dsgraph_main.phase = CRender::PHASE_NORMAL;
        dsgraph_main.marker++;

        RImplementation.main_pass_static(dsgraph_main);
    });
}

void render_main::ensure_calculate_static()
{
    if (static_calc_frame != Device.dwFrame)
    {
        calculate_static();
    }
}

void render_main::calculate_dynamic()
{
    dynamic_waiter = TTAPI->submit([] {
        ZoneScoped;

        // ждем партиклы тут
        RImplementation.calculate_particles_wait();

        // ждем кости тут же
        RImplementation.calculate_bones_wait();

        auto& dsgraph_main = RImplementation.get_imm_context();

        RImplementation.main_pass_dynamic(dsgraph_main, true);

        Device.Statistic->RenderCALC.End();
    });
}

void render_main::wait_static() const
{
    if (static_waiter.valid())
        static_waiter.wait();
}

void render_main::wait_dynamic() const
{
    if (dynamic_waiter.valid())
        dynamic_waiter.wait();
}

void render_main::sync() const
{
    // just to be safe

    wait_static();

    wait_dynamic();
}


// IC bool pred_sp_sort(ISpatial* _1, ISpatial* _2)
//{
//     float d1 = _1->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
//     float d2 = _2->spatial.sphere.P.distance_to_sqr(Device.vCameraPosition);
//     return d1 < d2;
// }

constexpr u32 batch_size = 5;

void CRender::calculate_particles_async()
{
    if (!ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_PARTICLES))
    {
        CFrustum v{};
        v.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

        g_SpatialSpace->q_frustum(lstParticlesCalculation, 0, STYPE_RENDERABLE | STYPE_PARTICLE, v);

        //Msg("Particles calculation: %d objects", lstParticlesCalculation.size());

        auto calculate_particles = [this] {
            ZoneScoped;

            CTimer t_total;

            t_total.Start();

            // (almost) Exact sorting order (front-to-back)
            // std::sort(lstParticlesCalculation.begin(), lstParticlesCalculation.end(), pred_sp_sort);

            xr_vector<CPS_Instance*> batch;

            // Traverse
            for (const auto& spatial : lstParticlesCalculation)
            {
                if (const auto ps = smart_cast<CPS_Instance*>(spatial))
                {
                    // is it correct ???

                    // vis_data& v_orig = ps->renderable.visual->getVisData();

                    // Fvector pos;
                    // ps->renderable.xform.transform_tiny(pos, v_orig.sphere.P);

                    // if (!ps->renderable.visual->ignore_optimization && !InFieldOfViewR(pos, ps_r__opt_dist, false))
                    //    continue;

                    batch.emplace_back(ps);

                    if (batch.size() > batch_size)
                    {
                        const xr_vector<CPS_Instance*> t = batch;

                        batch.clear();

                        particles_pool.submit_detach([](const xr_vector<CPS_Instance*>& l) {
                            for (CPS_Instance* instance : l)
                            {
                                instance->PerformFrame();   
                            }
                        }, t);
                    }
                }
            }

            if (!batch.empty())
            {
                const xr_vector<CPS_Instance*> t = batch;

                batch.clear();

                particles_pool.submit_detach(
                    [](const xr_vector<CPS_Instance*>& l) {
                        for (CPS_Instance* instance : l)
                        {
                            instance->PerformFrame();
                        }
                    },
                    t);
            }

            particles_pool.wait_for_tasks();

            if (t_total.GetElapsed_ms() > 5)
            {
                MsgDbg("Long PerformAllTheWork !!! duration [%d]ms. updated: %d objects!", t_total.GetElapsed_ms(), lstParticlesCalculation.size());
            }
        };

        if (ps_r2_ls_flags.test(R2FLAG_EXP_MT_PARTICLES))
        {
            particles_async_awaiter = TTAPI->submit(calculate_particles);
        }
        else
        {
            calculate_particles();
        }
    }
}

void CRender::calculate_particles_wait()
{
    if (particles_async_awaiter.valid())
    {
        particles_async_awaiter.wait();
    }
}

#include "../../Include/xrRender/Kinematics.h"

void CRender::calculate_bones_async()
{
    if (ps_r2_ls_flags.test(R2FLAG_EXP_MT_BONES))
    {
        CFrustum v{};
        v.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

        g_SpatialSpace->q_frustum(lstBonesCalculation, 0, STYPE_RENDERABLE, v);

        auto calculate_bones = [this] {
            ZoneScoped;

            // (almost) Exact sorting order (front-to-back)
            // std::sort(lstBonesCalculation.begin(), lstBonesCalculation.end(), pred_sp_sort);
#pragma todo("Simp: Раскомментировать когда будет новый TTP")
            /*if (lstBonesCalculation.size() > 12)
            {
                 poolstl::for_each_chunk(poolstl::par.on(*TTAPI)
                    , lstBonesCalculation.begin()
                    , lstBonesCalculation.end(), [](auto spatial) 
                    {
                        if (IRenderable* renderable = spatial->dcast_Renderable())
                        {
                            if (renderable->renderable.visual && renderable->renderable.visual->dcast_PKinematics())
                                if (IKinematics* pKin = renderable->renderable.visual->dcast_PKinematics())
                                {
                                    pKin->CalculateBones(TRUE);
                                }
                        }
                    });
            }
            else*/
            {
                // Traverse frustums
                for (auto spatial : lstBonesCalculation)
                {
                    if (IRenderable* renderable = spatial->dcast_Renderable())
                    {
                        if (!renderable->renderable.visual)
                            continue;
                        if (!renderable->renderable.visual->dcast_PKinematics())
                            continue;

                        if (IKinematics* pKin = renderable->renderable.visual->dcast_PKinematics())
                        {
                            pKin->CalculateBones(TRUE);
                        }
                    }
                }
            }
        };

        bones_async_awaiter = TTAPI->submit(calculate_bones);
    }
}

void CRender::calculate_bones_wait()
{
    if (bones_async_awaiter.valid())
    {
        bones_async_awaiter.wait();
    }
}

bool CRender::ShouldSkipRender()
{
    IMainMenu* pMainMenu = g_pGamePersistent ? g_pGamePersistent->m_pMainMenu : nullptr;
    const bool bMenu = pMainMenu ? pMainMenu->CanSkipSceneRendering() : false;

    if (!(g_pGameLevel && g_hud) || bMenu /*|| (!ps_r2_ls_flags_ext.test(R2FLAGEXT_RENDER_ON_PREFETCH) && Device.dwPrecacheFrame > 0)*/)
    {
        return true;
    }
    return false;
}

void CRender::ExportLights()
{
    ZoneScoped;

    g_SpatialSpace->q_sphere(lstLights, 0, STYPE_LIGHTSOURCE, Device.vCameraPosition, EPS_L);

    for (const auto& spatial : lstLights)
    {
        update_sector(light_sectors_xrc, spatial);

        const auto& sector_id = spatial->spatial.sector_id;
        if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
        {
            continue; // disassociated from S/P structure
        }

        VERIFY(spatial->spatial.type & STYPE_LIGHTSOURCE);

        // lightsource
        light* L = smart_cast<light*>(spatial->dcast_Light());
        R_ASSERT(L);

        //const float lod = L->get_LOD();
        //if (lod > EPS_L)
        {
            Lights.add_light(L);
        }
    }

    g_SpatialSpace->q_frustum(lstLights, 0, STYPE_LIGHTSOURCE, ViewBase);

    // Traverse frustums
    for (auto spatial : lstLights)
    {
        // lightsource
        light* L = smart_cast<light*>(spatial->dcast_Light());
        R_ASSERT(L);

        const u32 light_frame = m_bRenderingPipScope ? (Device.dwFrame | 0x80000000u) : Device.dwFrame;
        if (light_frame == L->frame_render)
            continue;

        update_sector(light_sectors_xrc, spatial);

        const auto& sector_id = spatial->spatial.sector_id;
        if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
        {
            continue; // disassociated from S/P structure
        }

        const float lod = L->get_LOD();
        if (lod > EPS_L)
        {
            bool can_add = true;

            if (HOM.Allowed())
            {
                vis_data& vis = L->get_homdata();
                can_add = HOM.visible(vis);
            }

            if (can_add)
                Lights.add_light(L);
        }
    }
}

void CRender::UpdateSectors()
{
    ZoneScoped;

    static CFrustum v{};
    v.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    g_SpatialSpace->q_frustum(lstUpdateSector, 0, STYPE_RENDERABLE, v);

    // (almost) Exact sorting order (front-to-back)
    // std::sort(lstParticlesCalculation.begin(), lstParticlesCalculation.end(), pred_sp_sort);

#pragma todo("Simp: Раскомментировать когда будет новый TTP")
    /*if (lstUpdateSector.size() > 16)
    {
        poolstl::for_each_chunk(poolstl::par.on(*TTAPI)
                    , lstUpdateSector.begin()
                    , lstUpdateSector.end(), [this](auto spatial) 
                    {
                        update_sector(renderable_sectors_xrc, spatial);
                    });
    }
    else*/
    {
        // Traverse frustums
        for (auto spatial : lstUpdateSector)
        {
            update_sector(renderable_sectors_xrc, spatial);
        }
    }
}

void CRender::ApplyPipScissor(CBackend& cmd_list, bool enable) const
{
    if (enable && ps_r_3dss_pip_scissor)
    {
        Irect r = m_PipScissorRect;
        cmd_list.set_Scissor(&r);
        cmd_list.StateManager.OverrideScissoring(true, TRUE);
    }
    else
    {
        cmd_list.StateManager.OverrideScissoring(false, FALSE);
        cmd_list.set_Scissor(nullptr);
    }
}

void CRender::ApplyPipScissorScaled(CBackend& cmd_list, float divisor) const
{
    if (!ps_r_3dss_pip_scissor)
        return;

    const float div = _max(1.f, divisor);
    const int rw = int(Target->GetRenderWidth());
    const int rh = int(Target->GetRenderHeight());
    Irect r{};
    r.x1 = _max<int>(0, iFloor(float(m_PipScissorRect.x1) / div) - 4);
    r.y1 = _max<int>(0, iFloor(float(m_PipScissorRect.y1) / div) - 4);
    r.x2 = _min<int>(rw, iCeil(float(m_PipScissorRect.x2) / div) + 4);
    r.y2 = _min<int>(rh, iCeil(float(m_PipScissorRect.y2) / div) + 4);
    cmd_list.set_Scissor(&r);
    cmd_list.StateManager.OverrideScissoring(true, TRUE);
}

void CRender::RenderPipScopePass()
{
    extern bool Is3dssZoomed;
    extern float g_3dss_pip_fov;
    extern float g_3dss_pip_aim_k;
    extern float g_3dss_pip_res_scale_eff;

    // [pip_bench] R5: entry snapshot of the frame being rendered (see g_pip_bench_snap above);
    // written on every call, also on the early-outs below (ran stays false, cpuMs 0)
    g_pip_bench_snap.frame = Device.dwFrame;
    g_pip_bench_snap.pipCvar = ps_r_3dss_pip != 0;
    g_pip_bench_snap.zoomed = Is3dssZoomed;
    g_pip_bench_snap.aimK = g_3dss_pip_aim_k;
    g_pip_bench_snap.ran = false;
    g_pip_bench_snap.cpuMs = 0.f;
    g_pip_bench_snap.fov = g_3dss_pip_fov;

    m_bPipScopeReady = false;
    m_bPipSunShadowsReady = false;
    m_bPipRainReady = false;
    g_3dss_pip_res_scale_eff = 1.f;

    if (!ps_r_3dss_pip || !Is3dssZoomed || g_3dss_pip_fov <= 1.f)
        return;

    if (!g_pGameLevel || m_bFirstFrameAfterReset || Device.dwPrecacheFrame || ShouldSkipRender())
        return;

    if (!g_pGamePersistent || !g_pGamePersistent->Environment().CurrentEnv)
        return;

    // [pip_bench] QPC timer around the whole pass (always compiled, not Tracy-only)
    CTimer pip_pass_timer;
    pip_pass_timer.Start();

    ZoneScopedN("pip_scope_pass");

    const float saved_fov = Device.fFOV;
    const Fmatrix saved_proj = Device.mProject;
    const Fmatrix saved_full = Device.mFullTransform;
    const Fmatrix saved_inv_full = Device.mInvFullTransform;
    const CFrustum saved_viewbase = ViewBase;

    // Preserve exact old-frame view/proj matrices currently cached in RCache before PiP touches contexts
    Fmatrix saved_v_old = RCache.xforms.m_v_old;
    Fmatrix saved_p_old = RCache.xforms.m_p_old;

    m_mPipSunInvFull = saved_inv_full;
    m_fPipSavedFov = saved_fov;

    // Resolution scale inside the scope via FOV-scaling + matching UV zoom in 3dss_reticle.ps
    float rs = ps_r_3dss_pip_res_scale;
    clamp(rs, 0.35f, 1.0f);
    const float scope_tan = tanf(deg2rad(g_3dss_pip_fov) * 0.5f);
    float pip_fov = 2.f * atanf(scope_tan / rs) * (180.f / PI);
    if (pip_fov > 110.f)
    {
        pip_fov = 110.f;
        rs = scope_tan / tanf(deg2rad(pip_fov) * 0.5f);
    }
    g_3dss_pip_res_scale_eff = rs;
    TracyPlot("pip_res_scale", rs);

    // Tight scissor rect & culling frustum around the scope glass (scales automatically with r_3dss_pip_lens_scale)
    extern float g_3dss_pip_lens_scale_eff; // [PiP okular v3] konsola albo config broni, z narastaniem
    const float ls = ps_r_3dss_pip_3d_body ? clampr(g_3dss_pip_lens_scale_eff, 1.0f, 2.5f) : 1.0f;
    float base_hy = (ps_r_3dss_pip_hud_fov > 1.f)
        ? (0.17f * ls + 0.13f)
        : (0.38f * ps_r_3dss_pip_scope_size * ls + 0.08f);
    clamp(base_hy, 0.24f, 0.50f);
    // [PiP okular v4] w trakcie ruchu broni do oka szklo nie jest jeszcze na srodku ekranu: pelny zakres PiP
    TracyPlot("pip_aim_k", g_3dss_pip_aim_k);
    if (g_3dss_pip_aim_k < 0.999f)
        base_hy = 0.50f;
    const float base_hx = _min(0.50f, base_hy * Device.fASPECT + 0.06f);
    const float sc_hy = _min(0.50f, base_hy * rs + 0.03f);
    const float sc_hx = _min(0.50f, base_hx * rs + 0.03f);

    const u32 rw = Target->GetRenderWidth();
    const u32 rh = Target->GetRenderHeight();
    m_PipScissorRect.x1 = _max<int>(0, iFloor((0.5f - sc_hx) * float(rw)));
    m_PipScissorRect.y1 = _max<int>(0, iFloor((0.5f - sc_hy) * float(rh)));
    m_PipScissorRect.x2 = _min<int>(int(rw), iCeil((0.5f + sc_hx) * float(rw)));
    m_PipScissorRect.y2 = _min<int>(int(rh), iCeil((0.5f + sc_hy) * float(rh)));

    r_main.sync();
    r_main.reset_static_frame();
    HW.get_context(CHW::IMM_CTX_ID)->ClearState();
    cleanup_contexts();
    Target->ResetPipFrameMarks();

    m_bRenderingPipScope = true;

    const float far_plane = g_pGamePersistent->Environment().CurrentEnv->far_plane;
    Device.fFOV = pip_fov;
    Device.mProject.build_projection(deg2rad(Device.fFOV), Device.fASPECT, VIEWPORT_NEAR, far_plane);
    Device.mFullTransform.mul(Device.mProject, Device.mView);
    Device.mInvFullTransform.invert_44(Device.mFullTransform);

    // Tight culling frustum (ViewBase) matching only the scope lens cone instead of full 16:9
    const float cull_tan_y = scope_tan * _min(1.0f, base_hy * 2.2f);
    const float cull_tan_x = (scope_tan / _max(Device.fASPECT, 0.1f)) * _min(1.0f, base_hx * 2.2f);
    const float cull_fovy = 2.f * atanf(cull_tan_y);
    const float cull_aspect = cull_tan_y / _max(cull_tan_x, 1e-4f);
    Fmatrix cull_proj{}, cull_full{};
    cull_proj.build_projection(cull_fovy, cull_aspect, VIEWPORT_NEAR, far_plane);
    cull_full.mul(cull_proj, Device.mView);
    ViewBase.CreateFromMatrix(cull_full, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    SetCacheXform(Device.mView, Device.mProject);
    SetCacheXformOld(saved_v_old, saved_p_old);
    for (auto& ctx : contexts_pool)
    {
        ctx.cmd_list.set_xform_world(Fidentity);
        ctx.cmd_list.set_xform_world_old(Fidentity);
    }
    Target->reset_target_dimensions();

    {
        ZoneScopedN("pip_inner_scene");

        CalculateInternal();
        {
            TracyD3D11Zone(HW.profiler_ctx, "pip_render");
            Render();
        }
    }

    ApplyPipScissor(get_imm_context().cmd_list, false);
    r_main.sync();
    r_main.reset_static_frame();
    HW.get_context(CHW::IMM_CTX_ID)->ClearState();
    cleanup_contexts();
    Target->ResetPipFrameMarks();

    if (ps_r_3dss_pip_share_sun && m_bPipSunShadowsReady)
        r_sun.o.active = true;

    m_bRenderingPipScope = false;
    m_bPipScopeReady = true;

    Device.fFOV = saved_fov;
    Device.mProject = saved_proj;
    Device.mFullTransform = saved_full;
    Device.mInvFullTransform = saved_inv_full;
    ViewBase = saved_viewbase;
    SetCacheXform(Device.mView, Device.mProject);
    SetCacheXformOld(saved_v_old, saved_p_old);
    for (auto& ctx : contexts_pool)
    {
        ctx.cmd_list.set_xform_world(Fidentity);
        ctx.cmd_list.set_xform_world_old(Fidentity);
    }
    Target->reset_target_dimensions();

    // Static pass for the main view is started by Render() -> ensure_calculate_static(), after
    // CalculateInternal() has restored g_fSCREEN / r_ssa* for the main FOV. Launching it here
    // would race with CalculateInternal() and cull/LOD the main view with PiP thresholds.

    // [pip_bench] R5: the pass actually ran - record it with its QPC CPU time (the timer below
    // covers the pass body, from after the early-outs to the end of the function)
    g_pip_bench_snap.ran = true;
    g_pip_bench_snap.cpuMs = pip_pass_timer.GetElapsed_ms_total();
}

void CRender::Calculate()
{
    if (!g_pGameLevel)
        return;

    if (!m_bFirstFrameAfterReset)
    {
        std::copy(std::begin(grass_shader_data.pos), std::end(grass_shader_data.pos), std::begin(grass_shader_data_old.pos));
        std::copy(std::begin(grass_shader_data.dir), std::end(grass_shader_data.dir), std::begin(grass_shader_data_old.dir));
    }

    RenderPipScopePass();
    CalculateInternal();
}

void CRender::CalculateInternal()
{
    if (!g_pGameLevel)
        return;

    ui_is_rendering = false;

    ZoneScopedN("r2_calculate");

    //IMainMenu* pMainMenu = g_pGamePersistent ? g_pGamePersistent->m_pMainMenu : 0;
    //bool bMenu = pMainMenu ? pMainMenu->CanSkipSceneRendering() : false;

    //if (!(g_pGameLevel && g_hud) || bMenu)
    //{
    //    return;
    //}

    // Transfer to global space to avoid deep pointer access
    IRender_Target* T = getTarget();
    const float fov_factor = _sqr(90.f / Device.fFOV);
    g_fSCREEN = float(T->get_width(RCache) * T->get_height(RCache)) * fov_factor * (EPS_S + ps_r__LOD);

    r_ssaDISCARD = _sqr(ps_r__ssaDISCARD) / g_fSCREEN;

    r_ssaLOD_A = _sqr(ps_r2_ssaLOD_A / 3) / g_fSCREEN;
    r_ssaLOD_B = _sqr(ps_r2_ssaLOD_B / 3) / g_fSCREEN;

    r_ssaGLOD_start = _sqr(ps_r__GLOD_ssa_start / 3) / g_fSCREEN;
    r_ssaGLOD_end = _sqr(ps_r__GLOD_ssa_end / 3) / g_fSCREEN;

    r_dtex_paralax_range = ps_r2_df_parallax_range * g_fSCREEN / (1024.f * 768.f);

    o.distortion = o.distortion_enabled;

    if (m_bFirstFrameAfterReset)
        return;

    // Update sun only once per frame when sharing sun shadowmaps; otherwise full native sun per pass
    const bool reuse_pip_sun = (!m_bRenderingPipScope && ps_r_3dss_pip_share_sun && m_bPipSunShadowsReady);
    if (!reuse_pip_sun)
    Lights.UpdateSun();

    // Clear selection
    Lights.package.clear();

    if (ShouldSkipRender())
    {
        return;
    }

    if (!m_bRenderingPipScope)
    {
    calculate_particles_async();
    calculate_bones_async();
    }

    update_sectors_awaiter = TTAPI->submit([this] { UpdateSectors(); });
    light_waiter = TTAPI->submit([this] { ExportLights(); });

    if ((m_bRenderingPipScope || !m_bPipScopeReady) && ps_r2_ls_flags.test(R2FLAG_EXP_MT_RAIN))
    {
        g_pGamePersistent->Environment().StartCalculateAsync();
    }

    if (!reuse_pip_sun)
    {
    r_sun.init();
        r_sun.run();
    }

    const bool reuse_pip_rain = (!m_bRenderingPipScope && ps_r_3dss_pip_share_rain && m_bPipRainReady);
    if (!reuse_pip_rain)
    {
    r_rain.init();

    r_rain.run();
    }
}


IRender_Sector::sector_id_t CRender::detect_sector(xrXRC& Sectors_xrc, const Fvector& P) const
{
    Fvector dir{0, -1, 0};
    auto sector = detect_sector(Sectors_xrc, P, dir);
    if (sector == IRender_Sector::INVALID_SECTOR_ID)
    {
        dir = {.x = 0, .y = 1, .z = 0};
        sector = detect_sector(Sectors_xrc, P, dir);
    }
    return sector;
}

IRender_Sector::sector_id_t CRender::detect_sector(xrXRC& Sectors_xrc, const Fvector& P, const Fvector& dir) const
{
    // Portals model
    int id1 = -1;
    float range1 = 500.f;
    if (RImplementation.rmPortals)
    {
        Sectors_xrc.ray_query(CDB::OPT_ONLYNEAREST, RImplementation.rmPortals, P, dir, range1);
        if (Sectors_xrc.r_count())
        {
            const CDB::RESULT* RP1 = Sectors_xrc.r_begin();
            id1 = RP1->id;
            range1 = RP1->range;
        }
    }

    // Geometry model
    int id2 = -1;
    float range2 = range1;
    Sectors_xrc.ray_query(CDB::OPT_ONLYNEAREST, g_pGameLevel->ObjectSpace.GetStaticModel(), P, dir, range2);
    if (Sectors_xrc.r_count())
    {
        const CDB::RESULT* RP2 = Sectors_xrc.r_begin();
        id2 = RP2->id;
        range2 = RP2->range;
    }

    // Select ID
    int ID;
    if (id1 >= 0)
    {
        if (id2 >= 0)
            ID = (range1 <= range2 + EPS_L) ? id1 : id2; // both was found
        else
            ID = id1; // only id1 found
    }
    else if (id2 >= 0)
        ID = id2; // only id2 found
    else
        return IRender_Sector::INVALID_SECTOR_ID;

    if (ID == id1)
    {
        __try
        {
            // Take sector, facing to our point from portal
            const CDB::TRI* pTri = RImplementation.rmPortals->get_tris() + ID;
            if (!pTri)
            {
                Msg("!![%s] nullptr pTri detected! tris ID: [%d]", __FUNCTION__, ID);
                return IRender_Sector::INVALID_SECTOR_ID;
            }

            const auto& Portals = sector_portals_structure.Portals;
            if (pTri->dummy >= Portals.size())
            {
                Msg("!![%s] out of range detected! tris ID: [%d], pTri->dummy: [%u], Portals.size(): [%u]", __FUNCTION__, ID, pTri->dummy, Portals.size());
                return IRender_Sector::INVALID_SECTOR_ID;
            }

            const CPortal* pPortal = Portals.at(pTri->dummy);
            if (!pPortal)
            {
                Msg("!![%s] nullptr pPortal detected! tris ID: [%d], pTri->dummy: [%u]", __FUNCTION__, ID, pTri->dummy);
                return IRender_Sector::INVALID_SECTOR_ID;
            }

            return pPortal->getSectorFacing(P)->unique_id;
        }
        __except (ExceptStackTrace("Exception catched in " __FUNCTION__))
        {
            Msg("!![%s] possible bad tris ID: [%d]", __FUNCTION__, ID);

            { // Отключаем сектора до перезапуска двига без сохранения этого отключения в юзере
                auto it = Console->Commands.find("r2_disable_sectors");
                if (it != Console->Commands.end())
                {
                    auto* cmd = it->second;
                    cmd->SetCanSave(false);
                    cmd->Execute("on");
                }
            }

            return IRender_Sector::INVALID_SECTOR_ID;
        }
    }

    // Take triangle at ID and use it's Sector
    const CDB::TRI* pTri = g_pGameLevel->ObjectSpace.GetStaticTris() + ID;
    return pTri->sector;
}

void CRender::update_sector(xrXRC& Sectors_xrc, ISpatial* S) const
{
    if (S->spatial.type & STYPEFLAG_INVALIDSECTOR)
    {
        const auto& entity_pos = S->spatial_sector_point();
        const auto sector_id = detect_sector(Sectors_xrc, entity_pos);
        S->spatial_updatesector(sector_id);
    }
}