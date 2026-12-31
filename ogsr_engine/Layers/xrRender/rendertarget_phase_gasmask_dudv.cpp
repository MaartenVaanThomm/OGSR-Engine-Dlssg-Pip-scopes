#include "stdafx.h"

void CRenderTarget::phase_gasmask_dudv(CBackend& cmd_list)
{
    PIX_EVENT(phase_gasmask_dudv);

    // x - condition, y - drops of water in the corners
    const Fvector4 params{shader_exports.get_actor_params().y, 1.f, static_cast<float>(ps_r2_ls_flags_ext.test(R2FLAGEXT_VISOR_REFL_CONTROL) && ps_r2_ls_flags_ext.test(R2FLAGEXT_VISOR_REFL)),
                          static_cast<float>(ps_r2_ls_flags_ext.test(R2FLAGEXT_MASK_CONTROL) && ps_r2_ls_flags_ext.test(R2FLAGEXT_MASK))};

    RenderScreenTriangle(cmd_list, rt_Generic_combine, s_gasmask_dudv->E[0], [&]() {
        cmd_list.set_c("mask_control", params);
        cmd_list.set_c("addon_VControl", ps_r2_visor_refl_intensity, ps_r2_visor_refl_radius, 0.f, 1.f);
    });
    HW.get_context(cmd_list.context_id)->CopyResource(rt_Postprocess_0->pSurface, rt_Generic_combine->pSurface);

    RenderScreenTriangle(cmd_list, rt_mask_drops_blur, s_gasmask_dudv->E[1]);

    RenderScreenTriangle(cmd_list, rt_Generic_combine, s_gasmask_dudv->E[2]);
    HW.get_context(cmd_list.context_id)->CopyResource(rt_Postprocess_0->pSurface, rt_Generic_combine->pSurface);
}

// The glass of the helmet on the actor's head, docs/HELMET_GLASS.md
void CRenderTarget::phase_helmet_glass(CBackend& cmd_list)
{
    enum
    {
        no_helmet = 0,
        steel_helmet = 2, // Only shade, no glass
        dome = 5,
    };
    const Fvector2& glass = shader_exports.get_helmet_glass();
    const int kind = iFloor(glass.x);

    static float water{};
    if (kind == no_helmet)
    {
        water = 0.f;
        return;
    }

    PIX_EVENT(phase_helmet_glass);

    if (kind != dome)
    {
        RenderScreenTriangle(cmd_list, rt_Generic_combine, s_helmet_glass->E[0], [&]() { cmd_list.set_c("helmet_glass", glass.x, ps_r_helmet_glass_power, ps_r_helmet_tint / 100.f, s_helmet_nv && shader_exports.get_night_vision() ? 1.f : 0.f); });
        HW.get_context(cmd_list.context_id)->CopyResource(rt_Postprocess_0->pSurface, rt_Generic_combine->pSurface);
    }

    // Drops of water gather in the corners in rain and mist within 1.5 minutes, under a roof they dry up within 3 minutes
    const auto& env = *g_pGamePersistent->Environment().CurrentEnv;
    const float wet = IGame_Persistent::IsActorInHideout() ? 0.f : _max(env.rain_density, env.near_fog);
    water = water < wet ? _min(water + Device.fTimeDelta / 90.f, wet) : _max(water - Device.fTimeDelta / 180.f, wet);

    extern bool Is3dssZoomed;
    if (Is3dssZoomed || kind == steel_helmet || (kind != dome && water <= 0.f && glass.y > 0.9f))
        return;

    // Cracks and drops, for the dome also its haze and reflections. The textures for a condition under 0.3 have holes in the glass and are not used
    const float is_dome = kind == dome ? 1.f : 0.f;
    RenderScreenTriangle(cmd_list, rt_Generic_combine, s_gasmask_dudv->E[0], [&]() {
        cmd_list.set_c("mask_control", _max(glass.y, 0.35f), water, is_dome, 1.f);
        cmd_list.set_c("addon_VControl", ps_r2_visor_refl_intensity * ps_r_helmet_glass_power, ps_r2_visor_refl_radius, 1.f - is_dome, ps_r_helmet_glass_power);
    });
    HW.get_context(cmd_list.context_id)->CopyResource(rt_Postprocess_0->pSurface, rt_Generic_combine->pSurface);
}
