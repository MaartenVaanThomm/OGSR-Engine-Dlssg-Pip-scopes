#include "stdafx.h"
#include "../../Include/pip_dlssg_math.h" // PipSsgiHistory

// Screen space global illumination: light that surfaces on the screen throw on each other, and the sky light they block.
// Works at half resolution, the result is added in combine_1 (see docs/SSGI.md).
// The view through the scope has its own previous frames. It has no motion vectors, so these are found with the camera of its last frame
void CRenderTarget::phase_ssgi(CBackend& cmd_list)
{
    PIX_EVENT(phase_ssgi);

    const bool pip = RImplementation.IsRenderingPipScope();

    Fmatrix scope_prev{};
    float scope_history{}, scope_color{};
    if (pip)
    {
        static Fmatrix prev_transform{};
        static u32 prev_frame{}, frames{};

        frames = prev_frame + 1 == Device.dwFrame ? frames + 1 : 0;
        scope_prev.mul(prev_transform, Device.mInvView);
        // The first frame has no light to throw yet and does not count. Then a plain average until there are enough frames, so the light comes with the weapon
        scope_history = pipdlssg::PipSsgiHistory(frames, 0.96f);

        scope_color = frames ? 1.f : 0.f;

        prev_transform = Device.mFullTransform;
        prev_frame = Device.dwFrame;
    }

    auto* context = HW.get_context(cmd_list.context_id);
    const auto setup = [&]() {
        cmd_list.set_c("ssgi_setup", ps_r_ssgi, ps_r_ssgi_distance, static_cast<float>(Device.dwFrame % 1024), ps_r_ssgi_occlusion);
        cmd_list.set_c("leaf_depth", ps_r_leaf_depth, 0.f, 0.f, 0.f);
        cmd_list.set_c("m_ssgi_prev", scope_prev);
        cmd_list.set_c("ssgi_scope", scope_history, scope_color, 0.f, 0.f);
    };

    cmd_list.set_ColorWriteEnable();

    // Positions for the whole screen: rays leave the rectangle of the lens, what the main view left there must not stop them
    if (pip)
        RImplementation.ApplyPipScissor(cmd_list, false);
    RenderScreenTriangle(cmd_list, rt_ssgi_pos, s_ssgi->E[0]);
    if (pip)
        RImplementation.ApplyPipScissorScaled(cmd_list, 2.f);

    ref_rt& history = pip ? rt_ssgi_history_pip : rt_ssgi_history;
    ref_rt& prev_pos = pip ? rt_ssgi_prev_pos_pip : rt_ssgi_prev_pos;

    RenderScreenTriangle(cmd_list, rt_ssgi_temp, pip ? s_ssgi_pip->E[0] : s_ssgi->E[1], setup);
    RenderScreenTriangle(cmd_list, rt_ssgi, pip ? s_ssgi_pip->E[1] : s_ssgi->E[2], setup);

    context->CopyResource(history->pSurface, rt_ssgi->pSurface);
    context->CopyResource(prev_pos->pSurface, rt_ssgi_pos->pSurface);

    const auto blur = [&](const float x, const float y) {
        cmd_list.set_c("blur_setup", x, y, 0.f, 0.f);
        cmd_list.set_c("leaf_depth", ps_r_leaf_depth, 0.f, 0.f, 0.f);
    };
    RenderScreenTriangle(cmd_list, rt_ssgi_temp, s_ssgi->E[3], [&]() { blur(1.f, 0.f); });
    RenderScreenTriangle(cmd_list, rt_ssgi, s_ssgi->E[4], [&]() { blur(0.f, 1.f); });

    if (pip)
        RImplementation.ApplyPipScissor(cmd_list, true);
}

// After combine_1: the lit scene for the rays of the next frame. rt_Generic_0_temp can not wait for them, the view through the scope draws over it
void CRenderTarget::phase_ssgi_color(CBackend& cmd_list)
{
    PIX_EVENT(phase_ssgi_color);

    const bool pip = RImplementation.IsRenderingPipScope();

    if (pip)
        RImplementation.ApplyPipScissorScaled(cmd_list, 2.f);
    RenderScreenTriangle(cmd_list, pip ? rt_ssgi_color_pip : rt_ssgi_color, s_ssgi->E[5]);
    if (pip)
        RImplementation.ApplyPipScissor(cmd_list, true);

    u_setrt(cmd_list, rt_Generic_0, nullptr, nullptr, nullptr, rt_Base_Depth->pZRT[cmd_list.context_id]);
    RImplementation.rmNormal(cmd_list);
}
