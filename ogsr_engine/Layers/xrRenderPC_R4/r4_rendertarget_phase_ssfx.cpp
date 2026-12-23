#include "stdafx.h"

// Ambient occlusion, indirect light and fog scattering in the pass order of Screen Space Shaders 24 (see docs/SSFX_AO_IL_FOG.md).
// The shaders are not part of this repository: without ssfx_ao.s / ssfx_fog_scattering.s in gamedata nothing here is created or run.

// Packs position with HUD, without HUD (saved in rt_Accumulator before the HUD is drawn) and a material id into one target
void CRenderTarget::phase_ssfx_special_pos(CBackend& cmd_list)
{
    PIX_EVENT(phase_ssfx_special_pos);

    cmd_list.set_ColorWriteEnable();
    RenderScreenTriangle(cmd_list, rt_ssfx_pos_special, s_ssfx_ao->E[6]);
}

void CRenderTarget::phase_ssfx_ao_il(CBackend& cmd_list)
{
    PIX_EVENT(phase_ssfx_ao_il);

    auto* context = HW.get_context(cmd_list.context_id);
    const float w = static_cast<float>(GetRenderWidth()), h = static_cast<float>(GetRenderHeight());

    // Previous view space -> current view space
    Fmatrix prev_to_curr;
    prev_to_curr.mul_43(Device.mView, m_ssfx_prev_inv_view);
    m_ssfx_prev_inv_view = Device.mInvView;

    // combine_1 reads both results also when a stage is off: this value has no effect there
    const Fcolor neutral{0.f, 0.f, 0.f, 1.f};
    cmd_list.ClearRT(rt_ssfx_temp->pRT, neutral);
    cmd_list.ClearRT(rt_ssfx_temp2->pRT, neutral);

    cmd_list.set_ColorWriteEnable();

    if (ps_ssfx_ao.y > 0.f)
    {
        const float scale = ps_ssfx_ao.x;

        RenderScreenTriangle(
            cmd_list, rt_ssfx_temp, s_ssfx_ao->E[0],
            [&]() {
                cmd_list.set_c("ao_setup", ps_ssfx_ao);
                cmd_list.set_c("ssfx_ao_setup2", ps_ssfx_ao_setup1);
                cmd_list.set_c("ssfx_timedelta", Device.fTimeDelta, static_cast<float>(Device.dwFrame), 0.f, 0.f);
                cmd_list.set_c("m_prev_to_curr", prev_to_curr);
            },
            scale);

        context->CopyResource(rt_ssfx_ao->pSurface, rt_ssfx_temp->pSurface);

        for (u32 i = 0; i < 4; i++)
        {
            RenderScreenTriangle(cmd_list, i & 1 ? rt_ssfx_temp : rt_ssfx_temp3, s_ssfx_ao->E[1 + (i & 1)], [&]() {
                cmd_list.set_c("blur_setup", i ? 1.f : scale, 0.25f * (i + 1), w / scale, h / scale);
                cmd_list.set_c("ao_setup", ps_ssfx_ao);
            });
        }
    }

    if (ps_ssfx_il.y > 0.f)
    {
        const float scale = ps_ssfx_il.x;

        RenderScreenTriangle(
            cmd_list, rt_ssfx_temp2, s_ssfx_ao->E[3],
            [&]() {
                cmd_list.set_c("ao_setup", ps_ssfx_il);
                cmd_list.set_c("ssfx_il_setup2", ps_ssfx_il_setup1);
            },
            scale);

        context->CopyResource(rt_ssfx_il->pSurface, rt_ssfx_temp2->pSurface);

        for (u32 i = 0; i < 4; i++)
        {
            RenderScreenTriangle(
                cmd_list, i & 1 ? rt_ssfx_temp2 : rt_ssfx_temp3, s_ssfx_ao->E[4 + (i & 1)],
                [&]() {
                    cmd_list.set_c("blur_setup", 1.f, 0.25f * (i + 1), w / scale, h / scale);
                    cmd_list.set_c("ao_setup", ps_ssfx_il);
                },
                scale);
        }
    }

    // The passes above may leave a scaled viewport, and nothing before combine_1 resets it when there are no clouds
    RImplementation.rmNormal(cmd_list);

    context->CopyResource(rt_ssfx_prev_pos->pSurface, rt_Position->pSurface);
}

void CRenderTarget::phase_ssfx_fog_scattering(CBackend& cmd_list)
{
    PIX_EVENT(phase_ssfx_fog_scattering);

    // phase_blur() overwrites both blur targets later in the frame
    RenderScreenTriangle(cmd_list, rt_blur_h_4, s_ssfx_fog_scattering->E[0],
                         [&]() { cmd_list.set_c("blur_setup", static_cast<float>(rt_blur_h_4->dwWidth), static_cast<float>(rt_blur_h_4->dwHeight), 0.f, 0.f); });
    RenderScreenTriangle(cmd_list, rt_blur_h_2, s_ssfx_fog_scattering->E[1],
                         [&]() { cmd_list.set_c("blur_setup", static_cast<float>(rt_blur_h_2->dwWidth), static_cast<float>(rt_blur_h_2->dwHeight), 0.f, 0.f); });
    RenderScreenTriangle(cmd_list, rt_Generic_scene_scratch, s_ssfx_fog_scattering->E[2],
                         [&]() { cmd_list.set_c("ssfx_scattering_setup", ps_ssfx_fog_scattering, 0.f, 0.f, 0.f); });

    HW.get_context(cmd_list.context_id)->CopyResource(rt_Generic_0->pSurface, rt_Generic_scene_scratch->pSurface);
}
