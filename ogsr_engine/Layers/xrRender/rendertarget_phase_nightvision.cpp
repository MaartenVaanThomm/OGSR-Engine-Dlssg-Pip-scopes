#include "stdafx.h"

void CRenderTarget::phase_nightvision(CBackend& cmd_list)
{
    PIX_EVENT(phase_nightvision);

    RenderScreenTriangle(cmd_list, rt_Generic_combine, s_nightvision->E[0]);
    HW.get_context(cmd_list.context_id)->CopyResource(rt_Postprocess_0->pSurface, rt_Generic_combine->pSurface);
}

// Night vision of helmets, docs/NIGHT_VISION.md
// The infrared lamp of the device, before temporal upscaling
void CRenderTarget::phase_helmet_nv_light(CBackend& cmd_list)
{
    const int generation = shader_exports.get_night_vision();

    // The device starts within 0.5 s and goes out within 0.1 s
    helmet_nv.y = generation ? _min(helmet_nv.y + Device.fTimeDelta / 0.5f, 1.f) : _max(helmet_nv.y - Device.fTimeDelta / 0.1f, 0.f);
    if (generation)
        helmet_nv.x = float(generation);
    if (helmet_nv.y <= 0.f)
        return;

    PIX_EVENT(phase_helmet_nv_light);

    RenderScreenTriangle(cmd_list, rt_Generic_scene_scratch, s_helmet_nv->E[0], [&]() { cmd_list.set_c("nv_setup", helmet_nv.x, helmet_nv.y, 0.f, 0.f); });
    HW.get_context(cmd_list.context_id)->CopyResource(rt_Generic_0->pSurface, rt_Generic_scene_scratch->pSurface);
}

// The picture of the device
void CRenderTarget::phase_helmet_nv(CBackend& cmd_list)
{
    if (helmet_nv.y <= 0.f)
        return;

    PIX_EVENT(phase_helmet_nv);

    // The flares were drawn over rt_Generic_combine, phase_pp reads it
    HW.get_context(cmd_list.context_id)->CopyResource(rt_Postprocess_0->pSurface, rt_Generic_combine->pSurface);
    RenderScreenTriangle(cmd_list, rt_Generic_combine, s_helmet_nv->E[1], [&]() {
        cmd_list.set_c("nv_setup", helmet_nv.x, helmet_nv.y, ps_r_nv_blur, shader_exports.get_helmet_glass().x);
        cmd_list.set_c("nv_depth", Device.mProject._43, Device.mProject._33, ps_r_nv_edge / 100.f, 0.f);
    });
}
