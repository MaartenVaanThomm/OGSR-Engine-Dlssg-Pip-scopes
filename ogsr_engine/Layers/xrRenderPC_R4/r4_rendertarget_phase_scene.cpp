#include "stdafx.h"

// startup
void CRenderTarget::phase_scene_prepare()
{
    PIX_EVENT(phase_scene_prepare);

    // Thx to K.D.
    // We need to clean up G-buffer every frame to avoid "ghosting" on sky
    {
        const Fcolor color{}; // black

        // PiP: outside thermal modes nothing reads rt_heat in the scope pass (thermal
        // phase_heatvision needs it, so it keeps the clear and the binding); the main pass
        // clears rt_heat again anyway.
        const bool pip_skip_heat = RImplementation.IsRenderingPipScope() && ps_r_3dss_pip_opt_mrt_trim && ps_pnv_mode != 2 && ps_pnv_mode != 3;

        RCache.ClearRT(rt_Position->pRT, color);
        RCache.ClearRT(rt_Color->pRT, color);
        RCache.ClearRT(rt_Accumulator->pRT, color);
        if (!pip_skip_heat)
            RCache.ClearRT(rt_heat->pRT, color);

        //очистка Z-буфера перенесена на этап до начала рендера неба
        //RCache.ClearZB(get_base_zb(), 1.0f, 0);
    }

    //	Igor: for volumetric lights
    m_bHasActiveVolumetric = false;
    //	Clear later if try to draw volumetric
}

// begin
void CRenderTarget::phase_scene_begin(CBackend& cmd_list)
{
    // Targets, use accumulator for temporary storage
    {
        // PiP: leave rt_Velocity unbound always (only TAA/DLSS/FSR3/DLSS-G read it, and the
        // main pass clears and rewrites it) and rt_heat outside thermal modes. Unbound MRT
        // slots discard pixel shader writes; the slot order of the remaining targets is kept.
        const bool pip_mrt_trim = RImplementation.IsRenderingPipScope() && ps_r_3dss_pip_opt_mrt_trim;
        const bool pip_skip_heat = pip_mrt_trim && ps_pnv_mode != 2 && ps_pnv_mode != 3;

        u_setrt(cmd_list, rt_Position, rt_Color, pip_mrt_trim && !pipAA.active ? ref_rt{} : rt_Velocity, pip_skip_heat ? ref_rt{} : rt_heat, rt_Base_Depth->pZRT[cmd_list.context_id]);
    }

    // Stencil - write 0x1 at pixel pos
    cmd_list.set_Stencil(TRUE, D3DCMP_ALWAYS, 0x01, 0xff, 0x7f, D3DSTENCILOP_KEEP, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP);

    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_ColorWriteEnable();
}
