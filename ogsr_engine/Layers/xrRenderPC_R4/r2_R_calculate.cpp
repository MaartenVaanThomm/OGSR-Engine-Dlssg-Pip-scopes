#include "stdafx.h"
#include "../../xrGame/ImmersionReplay.h"
#include "../../xr_3da/ps_instance.h"
#include "../../xr_3da/customhud.h"
#include "../xrRender/FBasicVisual.h"
#include "../../xr_3da/XR_IOConsole.h"
#include "../../xr_3da/xr_ioc_cmd.h"
#include "../../xr_3da/environment.h"
#include "../../xrGame/pip_bench.h" // SPipBenchSnapshot (shared with the bench in xrGame\pip_bench.cpp)
#include "../../Include/pip_dlssg_math.h" // PipLensTight / PipLensSetSteady (r_3dss_pip_opt_lens_bounds)
#include "../xrRender/PipEyecup.h" // PipLensPrevDiscs: previous frame's lens registration
#include "r4_attachment.h"
#include "../../xr_3da/vk_startup.h" // N6.1 -r4_rigid_control task selection (Claude Sonnet 5.5)
#include "../../Include/level_backend.h"
#include "level_collect_load.h"
#include "vk_lighting_bridge.h" // [N7 M1] -level_light_inputs pinned sun gate (Mistral Vibe, mistral-large-4-0, 14 December 2026)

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

extern std::uint64_t g_pip_lens_weapon_key; // Weapon.cpp: last weapon seen by PipScope_UpdateFrame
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

namespace
{
// The pure set helpers assume the same disc limit as the registration (PipEyecup.h).
static_assert(pipdlssg::kPipLensMaxDiscs == kPipMaxLensDiscs, "lens disc limit mismatch");
// Tight PiP scissor/cull from the projected scope-lens discs (r_3dss_pip_opt_lens_bounds).
// The PiP pass runs before this frame's HUD registration, so the discs come from the previous
// frame and are projected with the current HUD matrices. Every valid observation is recorded
// before the tight/formula decision (PipLensSetRecord), the union center is predicted one
// observed shift ahead, and the pad grows by that shift. Any 3DSS lens registers (eyecup or
// not); an eyecup calibration only upgrades its own visual inside the union. The shader read
// footprint on top of the base pad: NVG blur (also the thick-glass tangential jitter),
// the RT_SPECTER x shift (0.20 screen UV, s3ds_param_3.y) and the chromatic spread
// (s3ds_param_3.w when the ST_CHROMATISM setting bit in s3ds_param_4.w is set).
// The per-disc scale below also folds in the GS-expansion multiplier (H5): the drawn
// lens is the GS-scaled mesh, not the bind disc.
// True optical zoom only: there the lens shader reads scope_tc = (screen_tc - 0.5) * rs + 0.5
// (zoom 1, no parallax shift). allowTight is false when the caller already knows this frame
// must use the formula (not fully aimed, engine zoom, weapon not settled); the observation
// is still recorded so the next allowed frame can go tight without a restart frame.
// Returns false to use the formula path below; fills sc/cull/rect on success.
bool PipTryTightLensBounds(bool allowTight, float rs, float pip_fov, float scope_tan, float& sc_hx, float& sc_hy,
    float& cull_tan_y, float& cull_tan_x, pipdlssg::PipLensUvRect& tight_rect)
{
    using namespace pipdlssg;
    // Return path of this call, for the Tracy plot pip_lens_bounds_reason.
    auto leave = [](PipLensReason reason) {
        TracyPlot("pip_lens_bounds_reason", double(reason));
        return reason == PipLensReason::Tight;
    };
    SPipLensDisc discs[kPipMaxLensDiscs]{};
    PipLensFrameStatus frameStatus = PipLensFrameStatus::None;
    const u32 disc_count = PipLensPrevDiscs(discs, frameStatus);
    TracyPlot("pip_lens_bounds_discs", double(disc_count));
    if (frameStatus == PipLensFrameStatus::Overflow)
        return leave(PipLensReason::Overflow); // > 4 PiP-sampling meshes: formula, never a shrunk rect
    if (frameStatus == PipLensFrameStatus::Invalid)
        return leave(PipLensReason::InvalidFit); // a lens could not be bounded (bad fit, skinned apart)
    if (frameStatus == PipLensFrameStatus::EyecupMismatch)
        return leave(PipLensReason::EyecupMismatch); // fresh eyecup calibration matches no registered disc
    if (frameStatus != PipLensFrameStatus::Ready || !disc_count)
        return leave(PipLensReason::NoRegistration); // nothing registered yet, or only 2D overlays

    // Previous-frame disc in HUD world space, current-frame camera. Project the center and
    // the disc's perimeter points with the full matrix: camera/weapon roll makes the old
    // diagonal-only radii (r * H._11 / w, r * H._22 / w) shrink, the perimeter bounds cannot.
    const Fmatrix& H = Device.mFullTransform_hud;
    auto project = [&H](const Fvector& p, float& u, float& v, float& w) {
        w = p.x * H._14 + p.y * H._24 + p.z * H._34 + H._44;
        if (!(w > 1e-4f))
            return false;
        u = 0.5f + 0.5f * (p.x * H._11 + p.y * H._21 + p.z * H._31 + H._41) / w;
        v = 0.5f - 0.5f * (p.x * H._12 + p.y * H._22 + p.z * H._32 + H._42) / w;
        return std::isfinite(u) && std::isfinite(v);
    };
    // Union center: motion prediction only, never the steadiness test (per-disc extents below).
    Fvector center{};
    const u32 disc_frame = discs[0].frame;
    for (u32 d = 0; d < disc_count; ++d)
        center.add(discs[d].center);
    center.div(float(disc_count));
    float cu = 0.f, cv = 0.f, w = 0.f;
    if (!project(center, cu, cv, w))
        return leave(PipLensReason::Behind); // lens center behind the camera: no valid observation this frame

    // Perimeter of every scaled glass disc in its lens plane (axes carry the lens scale),
    // tracked per disc: a visibility-only change or opposite disc shifts must not slip
    // through a mean-center test.
    float dx0[kPipMaxLensDiscs], dx1[kPipMaxLensDiscs], dy0[kPipMaxLensDiscs], dy1[kPipMaxLensDiscs];
    for (u32 d = 0; d < disc_count; ++d)
    {
        const SPipLensDisc& disc = discs[d];
        const float s = 0.5f * disc.scaleK * disc.fit * disc.expMul; // H5: GS expansion
        // J1: conservative 3D envelope. The expanded extent is a 3D radius around the
        // center (off-plane vertices included), and an expanded vertex nearer the camera
        // projects outside the flat in-plane ring, so project the bounding sphere of the
        // drawn glass (exact in-plane ellipse radius, near side included) instead of
        // ring samples. A sphere the projection cannot bound falls back to the formula.
        // Fix round 10 (L1): slab first. The GA PSO lens is planar and faces the
        // camera, so its depth extent is near zero and the sphere inflates the rect;
        // the slab keeps the same in-plane disc and adds only the fit-time off-plane
        // half-thickness. Missing thickness or a degenerate lens plane keeps the
        // sphere; an unboundable envelope falls back to the formula.
        const float eMax = PipLensEllipseMax(
            disc.axisU.square_magnitude(), disc.axisV.square_magnitude(), disc.axisU.dotproduct(disc.axisV));
        PipLensSphereUv sb;
        bool bound = false;
        if (eMax > 0.f)
            bound = PipLensProjectSlab(H._11, H._21, H._31, H._41, H._12, H._22, H._32, H._42,
                H._14, H._24, H._34, H._44,
                disc.center.x, disc.center.y, disc.center.z, s * eMax, disc.thick,
                disc.axisU.x, disc.axisU.y, disc.axisU.z,
                disc.axisV.x, disc.axisV.y, disc.axisV.z, sb);
        if (!bound &&
            (!(eMax > 0.f) ||
                !PipLensProjectSphere(H._11, H._21, H._31, H._41, H._12, H._22, H._32, H._42,
                    H._14, H._24, H._34, H._44,
                    disc.center.x, disc.center.y, disc.center.z, s * eMax, sb)))
            return leave(PipLensReason::NearPlane); // envelope crosses the near plane: projection unbounded, fall back
        dx0[d] = sb.u0;
        dx1[d] = sb.u1;
        dy0[d] = sb.v0;
        dy1[d] = sb.v1;
    }

    // Same weapon, same active lens set: visual pointers in stored order plus the weapon key
    // (HUD visuals are per weapon instance; the key is belt and braces for weapon switches).
    std::uint64_t ids[kPipMaxLensDiscs]{};
    for (u32 d = 0; d < disc_count; ++d)
        ids[d] = std::uint64_t(std::uintptr_t(discs[d].visual));
    const std::uint64_t sig = PipLensSetSignature(disc_count, ids, g_pip_lens_weapon_key);

    static PipLensSetPrev s_prev; // last valid observation (recorded every frame, see header)
    static int s_set_hold = 0; // formula hold-off after a set change (kPipHudHoldFrames frames)
    const u32 frame = Device.dwFrame;
    const bool sigSame = s_prev.hasObs && s_prev.sig == sig && s_prev.count == disc_count;
    const bool extentsSame = s_prev.hasObs && PipLensSetExtentsSame(s_prev, disc_count, ids, dx0, dx1, dy0, dy1);
    const bool steady = PipLensSetSteady(disc_frame, frame, s_prev, sig, disc_count, ids, dx0, dx1, dy0, dy1, scope_tan, rs);
    float shift = 0.f;
    if (s_prev.hasObs && s_prev.frame + 1 == frame)
    {
        const float du = cu - s_prev.centerU, dv = cv - s_prev.centerV;
        shift = sqrtf(du * du + dv * dv);
    }
    float predU = cu, predV = cv;
    if (steady)
        PipLensSetPredict(s_prev, cu, cv, predU, predV);
    PipLensSetRecord(s_prev, frame, sig, disc_count, ids, dx0, dx1, dy0, dy1, cu, cv, scope_tan, rs); // before deciding: fallback keeps history
    if (!steady)
    {
        if (!sigSame || !extentsSame)
        {
            s_set_hold = kPipHudHoldFrames; // changed set: formula until it proves still
            return leave(PipLensReason::SetChanged);
        }
        return leave(PipLensReason::Unsteady); // gap, zoom/res change, or fast motion: no hold, recovers next frame
    }
    if (s_set_hold > 0)
    {
        --s_set_hold;
        return leave(PipLensReason::SetChanged); // hold-off after an earlier change
    }
    if (!allowTight)
        return leave(PipLensReason::NotAllowed); // observation recorded above; this frame uses the formula

    const float du = predU - cu, dv = predV - cv; // predicted motion shifts every disc
    PipLensTightInput in;
    in.projU0 = dx0[0] + du; // union of the shifted per-disc extents (PipLensTight clips to the screen)
    in.projU1 = dx1[0] + du;
    in.projV0 = dy0[0] + dv;
    in.projV1 = dy1[0] + dv;
    for (u32 d = 1; d < disc_count; ++d)
    {
        in.projU0 = _min(in.projU0, dx0[d] + du);
        in.projU1 = _max(in.projU1, dx1[d] + du);
        in.projV0 = _min(in.projV0, dy0[d] + dv);
        in.projV1 = _max(in.projV1, dy1[d] + dv);
    }
    in.centerU = predU;
    in.centerV = predV;
    in.clipW = w;
    // s3ds_param_3.w is the shader's CHROMA_POWER (0 when its ST_CHROMATISM setting is off);
    // s3ds_param_4.w carries that setting bit (ST_CHROMATISM = 4 in 3dss_reticle.ps).
    // Non-finite values pad (fail safe, like the Specter type); the RT spread is divided by
    // resScale back into the screen-space pad (PipLensTight expands it in RT again).
    // Device.fFOV here is still the main-view FOV (the PiP projection is set below): the
    // same value the shader reads as ogse_c_screen.x for its zoom multiplier, including
    // the power-0 FOV term.
    const Fvector4& p3 = shader_exports.get_custom_params("s3ds_param_3");
    const Fvector4& p4 = shader_exports.get_custom_params("s3ds_param_4");
    constexpr int kChromatismBit = 1 << 4;
    const bool chromaOn = std::isfinite(p4.w) ? ((int(p4.w) & kChromatismBit) != 0) : true;
    const float chromaP = std::isfinite(p3.w) ? p3.w : 1.f;
    const float chromaRt = chromaOn ? PipLensChromaPadRt(chromaP, Device.fFOV) : 0.f;
    in.padUv = kPipLensPadUv + _min(shift, kPipLensMaxShiftUv) + chromaRt / rs;
    // s3ds_param_3.y is the lens shader's RETICLE_TYPE: only RT_SPECTER shifts the sample in x.
    in.padUvX = in.padUv + PipLensSpecterPad(p3.y);
    in.resScale = rs;
    // Tangents of the actual PiP projection used for the pass (Device.mProject is built from
    // pip_fov and Device.fASPECT below; fASPECT is height/width, so tanX = tanY / fASPECT).
    const float pip_tan_y = tanf(deg2rad(pip_fov) * 0.5f);
    in.pipTanHalfY = pip_tan_y;
    in.pipTanHalfX = pip_tan_y / _max(Device.fASPECT, 0.01f);
    in.maxCullTanY = cull_tan_y; // formula values: the tight cull must stay inside them
    in.maxCullTanX = cull_tan_x;
    in.steady = steady;

    PipLensTightResult out;
    if (!PipLensTight(in, out))
        return leave(PipLensReason::Rejected); // steady here: degenerate, off-screen, or cull wider than formula
    sc_hx = out.scHx;
    sc_hy = out.scHy;
    cull_tan_y = out.cullTanY;
    cull_tan_x = out.cullTanX;
    tight_rect = out.rectUv;
    return leave(PipLensReason::Tight);
}
} // namespace

// Independent, exact command-line opt-in for per-invocation transition diagnostics.
static bool PipLensTraceEnabled()
{
    static const bool enabled = [] {
        int argc = 0;
        auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        bool found = false;
        if (argv) {
            for (int i = 1; i < argc; ++i)
                if (!std::wcscmp(argv[i], L"-r4_lens_trace")) found = true;
            LocalFree(argv);
        }
        return found;
    }();
    return enabled;
}

void CRender::RenderPipScopePass()
{
    // [N6.1] -r4_rigid_control: the CPU-only Vulkan route has no scope lens pass.
    // It would visit and update dynamic objects through the lens frustum before
    // the main view, so the matched control leaves it out.
    if (vk_startup::options.matchedRigidControl())
        return;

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
    m_bPipScopeTargetWritten = false; // J3: set only where the scope target is written
    m_bPipSunShadowsReady = false;
    m_bPipRainReady = false;
    m_bPipTightSunFrustum = false;
    m_bPipLightFrustum = false;
    g_3dss_pip_res_scale_eff = 1.f;
    // H2: the clamp is inactive until a completed tight pass publishes its rect below,
    // so a skipped pass (early-outs) can never feed the lens a stale rect.
    g_pip_lens_clamp_rect_rt.set(0.f, 0.f, -1.f, -1.f);

    const bool lensTrace = PipLensTraceEnabled();
    const auto traceSkip = [&](const char* reason) {
        if (lensTrace)
            Msg("R4LENSTRACE %u %u %.9g %s 0 %.9g 0 0 0 0 0 0 0",
                Device.dwFrame, Is3dssZoomed ? 1u : 0u, double(g_3dss_pip_aim_k),
                reason, double(ps_r_3dss_pip_res_scale));
    };
    if (!ps_r_3dss_pip || !Is3dssZoomed || g_3dss_pip_fov <= 1.f)
    {
        traceSkip("inactive");
        return;
    }

    if (!g_pGameLevel || m_bFirstFrameAfterReset || Device.dwPrecacheFrame || ShouldSkipRender())
    {
        traceSkip("unavailable");
        return;
    }

    if (!g_pGamePersistent || !g_pGamePersistent->Environment().CurrentEnv)
    {
        traceSkip("unavailable");
        return;
    }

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
    float sc_hy = _min(0.50f, base_hy * rs + 0.03f);
    float sc_hx = _min(0.50f, base_hx * rs + 0.03f);
    // Formula cull tangents; the tight path below may only narrow them, never widen.
    float cull_tan_y = scope_tan * _min(1.0f, base_hy * 2.2f);
    float cull_tan_x = (scope_tan / _max(Device.fASPECT, 0.1f)) * _min(1.0f, base_hx * 2.2f);

    // r_3dss_pip_opt_lens_bounds: scissor + cull from the projected lens disc instead of the
    // fixed formula above. Engine-zoom scopes keep the formula: their lens-shader parallax
    // shift is not covered by the pad, and a firing/reloading weapon kicks the lens by an
    // amount the previous frame cannot predict. With the cvar at 0 this block never runs.
    extern bool g_3dss_pip_optical; // true optical zoom: shader reads (screen_tc - 0.5) * rs + 0.5
    extern bool g_3dss_pip_weapon_settled; // Weapon.cpp: aimed and idle (no fire/reload kick)
    bool pip_tight_bounds = false;
    pipdlssg::PipLensUvRect pip_tight_rect;
    if (ps_r_3dss_pip_opt_lens_bounds != 0)
    {
        // Called even on formula frames (not aimed / engine zoom / weapon not settled) so
        // PipTryTightLensBounds records the observation and the next allowed frame can go
        // tight at once; allowTight carries those gates.
        // H3: the tight rect is published in source-RT (render-size) UV but the lens reads
        // the scope target, so on the dims-mismatch resolve path (upscaling render scale,
        // r_3dss_scale_factor > 1) boundary texels mix fresh and stale source pixels: the
        // tight path is off there (clamp inactive, combine_direct off with it). With
        // r_3dss_pip_scissor 0 no scissor is applied at all, so the nominal rect means
        // nothing: tight off as well.
        const bool pip_scope_same_dims = Target->rt_Generic_combine_scope &&
            Target->rt_Generic_combine_scope->dwWidth == Target->rt_Generic_0->dwWidth &&
            Target->rt_Generic_combine_scope->dwHeight == Target->rt_Generic_0->dwHeight;
        // H6: a non-finite chroma power or setting word is unboundable (formula path).
        const Fvector4& p3c = shader_exports.get_custom_params("s3ds_param_3");
        const Fvector4& p4c = shader_exports.get_custom_params("s3ds_param_4");
        const bool chromaFinite = std::isfinite(p3c.w) && std::isfinite(p4c.w);
        const bool allow_tight = g_3dss_pip_aim_k >= 0.999f && g_3dss_pip_optical && g_3dss_pip_weapon_settled &&
            ps_r_3dss_pip_scissor != 0 && pip_scope_same_dims && chromaFinite;
        pip_tight_bounds = PipTryTightLensBounds(allow_tight, rs, pip_fov, scope_tan, sc_hx, sc_hy, cull_tan_y, cull_tan_x, pip_tight_rect);
        TracyPlot("pip_gate_optical", g_3dss_pip_optical ? 1.0 : 0.0);
    }

    const u32 rw = Target->GetRenderWidth();
    const u32 rh = Target->GetRenderHeight();
    if (!pip_tight_bounds)
    {
        m_PipScissorRect.x1 = _max<int>(0, iFloor((0.5f - sc_hx) * float(rw)));
        m_PipScissorRect.y1 = _max<int>(0, iFloor((0.5f - sc_hy) * float(rh)));
        m_PipScissorRect.x2 = _min<int>(int(rw), iCeil((0.5f + sc_hx) * float(rw)));
        m_PipScissorRect.y2 = _min<int>(int(rh), iCeil((0.5f + sc_hy) * float(rh)));
    }
    else
    {
        m_PipScissorRect.x1 = _max<int>(0, iFloor(((pip_tight_rect.u0 - 0.5f) * rs + 0.5f) * float(rw)));
        m_PipScissorRect.y1 = _max<int>(0, iFloor(((pip_tight_rect.v0 - 0.5f) * rs + 0.5f) * float(rh)));
        m_PipScissorRect.x2 = _min<int>(int(rw), iCeil(((pip_tight_rect.u1 - 0.5f) * rs + 0.5f) * float(rw)));
        m_PipScissorRect.y2 = _min<int>(int(rh), iCeil(((pip_tight_rect.v1 - 0.5f) * rs + 0.5f) * float(rh)));
    }
    if (lensTrace)
        Msg("R4LENSTRACE %u %u %.9g %s %.9g %.9g %u %u %d %d %d %d %u",
            Device.dwFrame, Is3dssZoomed ? 1u : 0u, double(g_3dss_pip_aim_k),
            ps_r_3dss_pip_scissor == 0 ? "disabled" : (pip_tight_bounds ? "tight" : "formula"),
            double(rs), double(ps_r_3dss_pip_res_scale), rw, rh, m_PipScissorRect.x1,
            m_PipScissorRect.y1, m_PipScissorRect.x2, m_PipScissorRect.y2,
            ps_r_3dss_pip_scissor != 0 ? 1u : 0u);
    if (r4attach::twinEnabled(Device.dwFrame))
        Msg("R4LENS %u %.9g %.9g %s %u %u %u %d %d %d %d %.9g %.9g",
            Device.dwFrame, double(rs), double(ps_r_3dss_pip_res_scale), pip_tight_bounds ? "tight" : "formula",
            ps_r_3dss_pip_scissor != 0 ? 1u : 0u, rw, rh, m_PipScissorRect.x1, m_PipScissorRect.y1,
            m_PipScissorRect.x2, m_PipScissorRect.y2, double(cull_tan_x), double(cull_tan_y));
    TracyPlot("pip_lens_bounds_w", float(m_PipScissorRect.x2 - m_PipScissorRect.x1) / float(rw));
    TracyPlot("pip_lens_bounds_h", float(m_PipScissorRect.y2 - m_PipScissorRect.y1) / float(rh));
    TracyPlot("pip_lens_bounds_fallback", pip_tight_bounds ? 0.f : 1.f);

    // J3: the clamp rect is published at the end of the pass (see below), only after
    // the scope target was actually written. The H2 sentinel above stays until then.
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
    // (cull_tan_* are the formula values above, or the tight ones when r_3dss_pip_opt_lens_bounds is on)
    const float cull_fovy = 2.f * atanf(cull_tan_y);
    const float cull_aspect = cull_tan_y / _max(cull_tan_x, 1e-4f);
    Fmatrix cull_proj{}, cull_full{};
    cull_proj.build_projection(cull_fovy, cull_aspect, VIEWPORT_NEAR, far_plane);
    cull_full.mul(cull_proj, Device.mView);
    ViewBase.CreateFromMatrix(cull_full, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    // r_3dss_pip_opt_sun_frustum: sun caster culling from the tight PiP view. Only when
    // item 1's tight path was taken; otherwise the sun code keeps today's full-projection path.
    m_bPipTightSunFrustum = pip_tight_bounds;
    if (pip_tight_bounds)
        m_mPipTightSunInvFull.invert_44(cull_full);

    // r_3dss_pip_opt_light_faces: frustum covering the whole scissor rect plus the sampled
    // margin, for point-light face tests (the light pass shades the scissor, which can
    // extend past ViewBase). Set only during this pass and only while scissoring is on;
    // the light code skips its face cull when this is not available. Not built at all with
    // the cvar at 0 (m_bPipLightFrustum stays false, set at the top of the pass).
    m_bPipLightFrustum = ps_r_3dss_pip_opt_light_faces != 0 && ps_r_3dss_pip_scissor != 0;
    if (m_bPipLightFrustum)
    {
        const float tan_y = 1.f / _max(Device.mProject._22, 1e-6f); // actual PiP projection
        const float tan_x = 1.f / _max(Device.mProject._11, 1e-6f);
        const float ex = _max(_abs(2.f * float(m_PipScissorRect.x1) / float(rw) - 1.f),
            _abs(2.f * float(m_PipScissorRect.x2) / float(rw) - 1.f));
        const float ey = _max(_abs(2.f * float(m_PipScissorRect.y1) / float(rh) - 1.f),
            _abs(2.f * float(m_PipScissorRect.y2) / float(rh) - 1.f));
        const float lt_y = pipdlssg::PipScissorCullTan(ey, tan_y, 0.05f, 0.02f);
        const float lt_x = pipdlssg::PipScissorCullTan(ex, tan_x, 0.05f, 0.02f);
        Fmatrix light_proj{}, light_full{};
        light_proj.build_projection(2.f * atanf(lt_y), lt_y / _max(lt_x, 1e-4f), VIEWPORT_NEAR, far_plane);
        light_full.mul(light_proj, Device.mView);
        m_PipLightFrustum.CreateFromMatrix(light_full, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
    }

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
    m_bPipLightFrustum = false;
    // J3: publish the clamp rect and the readiness only after the scope target has
    // actually been written this frame (flag set in phase_combine at the copy / direct
    // combine that feeds the lens). A Render() early return in between (ShouldSkipRender,
    // first frame after reset) leaves the sentinel (clamp off) and PiP not ready.
    // H2: the clamp rect is published only on completed tight passes; otherwise the
    // sentinel stays and the shader samples exactly as before the clamp existed.
    if (m_bPipScopeTargetWritten)
    {
        if (ps_r_3dss_pip_opt_lens_bounds != 0 && pip_tight_bounds)
        {
            const float rwF = float(rw), rhF = float(rh);
            const pipdlssg::PipLensUvRect clampRect = pipdlssg::PipLensClampInset(
                float(m_PipScissorRect.x1) / rwF, float(m_PipScissorRect.y1) / rhF,
                float(m_PipScissorRect.x2) / rwF, float(m_PipScissorRect.y2) / rhF, rwF, rhF);
            g_pip_lens_clamp_rect_rt.set(clampRect.u0, clampRect.v0, clampRect.u1, clampRect.v1);
        }
        m_bPipScopeReady = true;
    }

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

// -vk_collect: the module draws at the client size, so the CPU-only render target and the
// device dimensions follow a resized window before the frame is calculated.
static void followClientSize(CRenderTarget& target)
{
    // Test only: OGSR_VK_RESIZE_AT=<play> shrinks the window once to three quarters.
    static const int resizeAt = [] {
        char value[16]{};
        const DWORD length = GetEnvironmentVariableA("OGSR_VK_RESIZE_AT", value, sizeof(value));
        return length > 0 && length < sizeof(value) ? atoi(value) : -1;
    }();
    static bool resized = false;
    if (!resized && resizeAt >= 0 && ImmersionReplay::PlayFrameIndex() == resizeAt)
    {
        resized = true;
        Msg("TEST resize at play=%d", resizeAt);
        SetWindowPos(Device.m_hWnd, nullptr, 0, 0, Device.dwWidth * 3 / 4, Device.dwHeight * 3 / 4,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    RECT client{};
    if (!GetClientRect(Device.m_hWnd, &client) || client.right <= 0 || client.bottom <= 0)
        return; // minimised
    const u32 width = client.right, height = client.bottom;
    if (width == target.GetDisplayWidth() && height == target.GetDisplayHeight())
        return;
    Msg("R5VK resize targets %ux%u -> %ux%u", target.GetDisplayWidth(), target.GetDisplayHeight(), width, height);
    // A console reset already notified listeners. A window resize has not.
    const bool deviceChanged = Device.dwWidth != width || Device.dwHeight != height;
    Device.dwWidth = width;
    Device.dwHeight = height;
    Device.fWidth_2 = static_cast<float>(width) / 2.f;
    Device.fHeight_2 = static_cast<float>(height) / 2.f;
    target.SetTemporalRenderSize(width, height, width, height);
    target.reset_target_dimensions();
    if (deviceChanged)
        Device.seqResolutionChanged.Process(rp_ScreenResolutionChanged);
}

void CRender::Calculate()
{
    if (!g_pGameLevel)
        return;

    if (HW.noLegacy)
        followClientSize(*Target);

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

    // [N7 M1] -level_light_inputs: an armed diagnostic view pins its own sun
    // update exactly once per view here, ahead of the early returns, because the
    // diagnostic modes skip the regular CLight_DB::UpdateSun() below. The gate
    // is dead for every unarmed run and for the full R4 path, which keeps its
    // original call untouched. No D3D is involved: UpdateSun only adapts the
    // CPU light database.
    const bool nativeLightSite = vk_startup::options.rigid && vk_startup::options.world;
    vk_lighting_bridge::updateSun(*this, nativeLightSite, vk_startup::options.matchedRigidControl());

    // -vk_collect: the task selection of DX12's liveStatic path. RenderCollect
    // runs r_sun and ExportLights itself, and no D3D11 shadow or rain work may start.
    const bool collect = level_backend::collecting();
    if (collect)
        level_collect_load::updateSun(*this);

    if (m_bFirstFrameAfterReset)
        return;

    // [N6.1] -r4_rigid_control: the matched control schedules only what the
    // CPU-only Vulkan route does (a synchronous sector update inside the dynamic
    // walk). No sun, light export, weather or shadow workers and no asynchronous
    // bone or particle jobs: the bones are computed by the main walk itself.
    const bool matchedControl = vk_startup::options.matchedRigidControl();

    // Update sun only once per frame when sharing sun shadowmaps; otherwise full native sun per pass
    const bool reuse_pip_sun = (!m_bRenderingPipScope && ps_r_3dss_pip_share_sun && m_bPipSunShadowsReady);
    if (!collect && !reuse_pip_sun && !matchedControl && !(vk_lighting_bridge::armed() && nativeLightSite))
    Lights.UpdateSun();

    // Clear selection
    Lights.package.clear();

    if (ShouldSkipRender())
    {
        return;
    }

    if (!m_bRenderingPipScope && !matchedControl)
    {
    calculate_particles_async();
    calculate_bones_async();
    }

    // Matched control: no sector job. The dynamic walk updates the sectors itself,
    // after the static pass, exactly like the Vulkan walk (main_pass_dynamic_cpu).
    if (matchedControl)
        return;
    update_sectors_awaiter = TTAPI->submit([this] { UpdateSectors(); });
    if (collect)
        return;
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
