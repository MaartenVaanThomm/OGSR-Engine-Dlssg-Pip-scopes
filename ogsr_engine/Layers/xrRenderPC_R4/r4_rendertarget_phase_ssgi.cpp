#include "stdafx.h"

// Screen space global illumination: light that surfaces on the screen throw on each other, and the sky light they block.
// Works at half resolution, the result is added in combine_1 (see docs/SSGI.md)
void CRenderTarget::phase_ssgi(CBackend& cmd_list)
{
    PIX_EVENT(phase_ssgi);

    auto* context = HW.get_context(cmd_list.context_id);
    const auto setup = [&]() {
        cmd_list.set_c("ssgi_setup", ps_r_ssgi, ps_r_ssgi_distance, static_cast<float>(Device.dwFrame % 1024), ps_r_ssgi_occlusion);
        cmd_list.set_c("leaf_depth", ps_r_leaf_depth, 0.f, 0.f, 0.f);
    };

    cmd_list.set_ColorWriteEnable();

    RenderScreenTriangle(cmd_list, rt_ssgi_pos, s_ssgi->E[0]);

    // rt_Generic_0_temp still holds the lit scene of the previous frame here
    RenderScreenTriangle(cmd_list, rt_ssgi_temp, s_ssgi->E[1], setup);
    RenderScreenTriangle(cmd_list, rt_ssgi, s_ssgi->E[2], setup);

    context->CopyResource(rt_ssgi_history->pSurface, rt_ssgi->pSurface);
    context->CopyResource(rt_ssgi_prev_pos->pSurface, rt_ssgi_pos->pSurface);

    const auto blur = [&](const float x, const float y) {
        cmd_list.set_c("blur_setup", x, y, 0.f, 0.f);
        cmd_list.set_c("leaf_depth", ps_r_leaf_depth, 0.f, 0.f, 0.f);
    };
    RenderScreenTriangle(cmd_list, rt_ssgi_temp, s_ssgi->E[3], [&]() { blur(1.f, 0.f); });
    RenderScreenTriangle(cmd_list, rt_ssgi, s_ssgi->E[4], [&]() { blur(0.f, 1.f); });

    // Back to the viewport of the full resolution
    RImplementation.rmNormal(cmd_list);
}
