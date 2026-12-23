#include "stdafx.h"

using namespace DirectX;

// Only sun && rain
void CRenderTarget::phase_smap_direct(CBackend& cmd_list, light* L, u32 sub_phase)
{
    if (sub_phase == SE_SUN_RAIN_SMAP)
    {
        u_setrt(cmd_list, nullptr, nullptr, nullptr, nullptr, rt_smap_rain->pZRT[cmd_list.context_id]);
        cmd_list.ClearZB(rt_smap_rain, 1.0f);
        cmd_list.SetViewport({0, 0, rt_smap_rain->dwWidth, rt_smap_rain->dwHeight, 0.0, 1.0});
    }
    else
    {
        u_setrt(cmd_list, nullptr, nullptr, nullptr, nullptr, rt_smap_sun_cascade[sub_phase]->pZRT[cmd_list.context_id]);
        cmd_list.ClearZB(rt_smap_sun_cascade[sub_phase], 1.0f);
        cmd_list.SetViewport({0, 0, rt_smap_sun_cascade[sub_phase]->dwWidth, rt_smap_sun_cascade[sub_phase]->dwHeight, 0.0, 1.0});
    }

    // Stencil	- disable
    cmd_list.set_Stencil(FALSE);
}

// The sun cascades do not hold the weapon and hands: these are drawn with their own FOV around a camera at the origin. This map does, 0.9 mm a texel
void CRenderTarget::phase_smap_hud(CBackend& cmd_list)
{
    constexpr float box_size = 1.8f; // m, centred box_forward in front of the camera
    constexpr float box_forward = 0.6f;
    constexpr float light_distance = 2.f;

    u_setrt(cmd_list, nullptr, nullptr, nullptr, nullptr, rt_smap_hud->pZRT[cmd_list.context_id]);
    cmd_list.ClearZB(rt_smap_hud, 1.0f);
    cmd_list.SetViewport({0, 0, float(rt_smap_hud->dwWidth), float(rt_smap_hud->dwHeight), 0.0, 1.0});
    cmd_list.set_Stencil(FALSE);

    Fvector L_dir, L_up, L_right, L_pos;
    L_dir.set(smart_cast<light*>(RImplementation.Lights.sun_adapted._get())->direction).normalize();
    L_right.set(1, 0, 0);
    if (_abs(L_right.dotproduct(L_dir)) > .99f)
        L_right.set(0, 0, 1);
    L_up.crossproduct(L_dir, L_right).normalize();
    L_pos.mul(Device.vCameraDirection, box_forward).mad(L_dir, -light_distance);

    Fmatrix light_view, light_project;
    light_view.build_camera_dir(L_pos, L_dir, L_up);
    XMStoreFloat4x4((XMFLOAT4X4*)&light_project, XMMatrixOrthographicLH(box_size, box_size, 0.f, light_distance * 2.f));

    cmd_list.set_xform_view(light_view);
    cmd_list.set_xform_project(light_project);
    cmd_list.StateManager.OverrideDepthBias(true, 2.f, 0.001f);

    // The gbuffer position is restored with the FOV of the scene: undo it, then camera space of the weapon -> world axes -> light
    const Fmatrix m_TexelAdjust = {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f, 0.0f, 1.0f};
    Fmatrix view_inv, fov;
    view_inv.invert(Device.mView_hud);
    fov.scale(Device.mProject._11 / Device.mProject_hud._11, Device.mProject._22 / Device.mProject_hud._22, 1.f);

    m_smap_hud.mul(m_TexelAdjust, light_project);
    m_smap_hud.mulB_44(light_view);
    m_smap_hud.mulB_44(view_inv);
    m_smap_hud.mulB_44(fov);
}

void CRenderTarget::phase_smap_hud_end(CBackend& cmd_list) const
{
    cmd_list.StateManager.OverrideDepthBias(false);

    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_view(Device.mView);
    cmd_list.set_xform_project(Device.mProject);
}
