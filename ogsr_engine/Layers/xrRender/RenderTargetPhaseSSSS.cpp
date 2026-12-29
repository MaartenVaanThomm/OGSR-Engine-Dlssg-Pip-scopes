#include "stdafx.h"
#include "../../Include/r5_diag_gate.h"
#include "../xrRenderPC_R4/r4_attachment_dump.h"

#include <wrl/client.h>

namespace
{
void LogOgseJitterSrvs(u32 contextId, const ref_selement& element)
{
    using Microsoft::WRL::ComPtr;

    const int frame = r4dump::state().curPlay;
    auto* context = HW.get_context(contextId);
    if (!context || context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
    {
        Msg("R4DUMP %d main post_ssss E4 jitter PS state unavailable (context=%u)", frame, contextId);
        return;
    }

    // RenderScreenTriangle binds pass zero. Use its PS reflection to resolve the SRV slots.
    const auto& pass = element->passes[0];
    ComPtr<ID3D11PixelShader> currentPs;
    context->PSGetShader(currentPs.GetAddressOf(), nullptr, nullptr);
    if (!pass->ps || !currentPs.Get() || currentPs.Get() != pass->ps->sh)
    {
        Msg("R4DUMP %d main post_ssss E4 jitter PS state unavailable (E4 pixel shader is not current)", frame);
        return;
    }

    for (const char* name : {"jitter0", "jitter1", "jitter_hq"})
    {
        const auto binding = pass->ps->constants.get(name);
        if (!binding || binding->type != RC_dx10texture || binding->destination != RC_dest_sampler ||
            binding->samp.index >= CTexture::rstPixel + D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT)
        {
            Msg("R4DUMP %d main post_ssss E4 %s slot=unknown (no reflected PS texture binding)", frame, name);
            continue;
        }

        const UINT slot = binding->samp.index - CTexture::rstPixel;
        ComPtr<ID3D11ShaderResourceView> view;
        context->PSGetShaderResources(slot, 1, view.GetAddressOf());
        if (!view.Get())
        {
            Msg("R4DUMP %d main post_ssss E4 %s slot=%u srv=null format=none extent=none", frame, name, slot);
            continue;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
        view->GetDesc(&viewDesc);

        ComPtr<ID3D11Resource> resource;
        view->GetResource(resource.GetAddressOf());
        ComPtr<ID3D11Texture2D> texture;
        if (viewDesc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || !resource.Get() || FAILED(resource.As(&texture)))
        {
            Msg("R4DUMP %d main post_ssss E4 %s slot=%u srv=bound format=%u extent=unknown view_dimension=%u",
                frame, name, slot, unsigned(viewDesc.Format), unsigned(viewDesc.ViewDimension));
            continue;
        }

        D3D11_TEXTURE2D_DESC textureDesc{};
        texture->GetDesc(&textureDesc);
        const UINT mip = viewDesc.Texture2D.MostDetailedMip;
        const UINT width = (std::max)(1u, textureDesc.Width >> mip);
        const UINT height = (std::max)(1u, textureDesc.Height >> mip);
        Msg("R4DUMP %d main post_ssss E4 %s slot=%u srv=bound format=%u extent=%ux%u mip=%u",
            frame, name, slot, unsigned(viewDesc.Format), width, height, mip);
    }
}
}

// Screen Space Sun Shafts
void CRenderTarget::PhaseSSSS(CBackend& cmd_list)
{
    // Эти рендертаргеты используются в шейдере флар, потому очищать их необходимо.
    cmd_list.ClearRT(rt_sunshafts_1->pRT, {});
    cmd_list.ClearRT(rt_SunShaftsMaskSmoothed->pRT, {});

    if (!need_to_render_sunshafts())
        return;

    // Домножаем, т.к. интенсивность плоских саншафтов примерно соответствует объемным как 1 к 0.3. А конфиги погоды рассчитаны на объемные лучи же.
    const float intensity = g_pGamePersistent->Environment().CurrentEnv->m_fSunShaftsIntensity * 3.3f;
    const u32 mode = ps_r_sunshafts_mode & SS_SS_MASK;

    if (mode == SS_SS_MANOWAR)
    {
        PIX_EVENT(phase_SS_SS_MANOWAR);

        // Mask
        RenderScreenTriangle(cmd_list, rt_SunShaftsMask, s_ssss_mrmnwar->E[0]);

        // Smoothed mask
        RenderScreenTriangle(cmd_list, rt_SunShaftsMaskSmoothed, s_ssss_mrmnwar->E[1]);

        // Pass 0
        RenderScreenTriangle(cmd_list, rt_SunShaftsPass0, s_ssss_mrmnwar->E[2],
                             [&]() { cmd_list.set_c("ssss_params", ps_r_prop_ss_sample_step_phase0, ps_r_prop_ss_radius, 0.0f, 0.0f); });

        // Pass 1
        RenderScreenTriangle(cmd_list, rt_SunShaftsMaskSmoothed, s_ssss_mrmnwar->E[3],
                             [&]() { cmd_list.set_c("ssss_params", ps_r_prop_ss_sample_step_phase1, ps_r_prop_ss_radius, 0.0f, 0.0f); });

        // Combine
        RenderScreenTriangle(cmd_list, rt_Generic_combine, s_ssss_mrmnwar->E[4], [&]() { cmd_list.set_c("ssss_params", intensity, ps_r_prop_ss_blend, 0.0f, 0.0f); });

        HW.get_context(cmd_list.context_id)->CopyResource(rt_Postprocess_0->pSurface, rt_Generic_combine->pSurface);
    }
    else if (mode == SS_SS_OGSE)
    {
        PIX_EVENT(phase_SS_SS_OGSE);

        // ***MASK GENERATION***
        // In this pass generates geometry mask
        RenderScreenTriangle(cmd_list, rt_sunshafts_0, s_ssss_ogse->E[0]);
        bool dumpPostBounds = false;
        if (!RImplementation.IsRenderingPipScope() && r4dump::selected())
        {
            static const bool hasPostBoundsArg = []() {
                int argc = 0;
                auto argv = r5_diag_gate::argv(&argc);
                if (!argv)
                    return false;
                bool found = false;
                for (int i = 1; i < argc; ++i)
                {
                    if (std::wcscmp(argv[i], L"-r4_post_bounds") == 0)
                    {
                        found = true;
                        break;
                    }
                }
                LocalFree(argv);
                return found;
            }();
            dumpPostBounds = hasPostBoundsArg;
        }
        if (dumpPostBounds)
            r4dump::rt(cmd_list.context_id, "post_ssss_mask", "mask", rt_sunshafts_0, false);

        // ***FIRST PASS***
        // First blurring pass
        RenderScreenTriangle(cmd_list, rt_sunshafts_1, s_ssss_ogse->E[1],
                             [&]() { cmd_list.set_c("ssss_params", intensity, ps_r_ss_sunshafts_length, 1.0f, ps_r_ss_sunshafts_radius); });
        if (dumpPostBounds)
            r4dump::rt(cmd_list.context_id, "post_ssss_blur1", "color", rt_sunshafts_1, false);

        //***SECOND PASS***
        // Second blurring pass
        RenderScreenTriangle(cmd_list, rt_sunshafts_0, s_ssss_ogse->E[2],
                             [&]() { cmd_list.set_c("ssss_params", intensity, ps_r_ss_sunshafts_length, 0.7f, ps_r_ss_sunshafts_radius); });
        if (dumpPostBounds)
            r4dump::rt(cmd_list.context_id, "post_ssss_blur2", "color", rt_sunshafts_0, false);

        //***THIRD PASS***
        // Third blurring pass
        RenderScreenTriangle(cmd_list, rt_sunshafts_1, s_ssss_ogse->E[3],
                             [&]() { cmd_list.set_c("ssss_params", intensity, ps_r_ss_sunshafts_length, 0.3f, ps_r_ss_sunshafts_radius); });
        if (dumpPostBounds)
            r4dump::rt(cmd_list.context_id, "post_ssss_blur3", "color", rt_sunshafts_1, false);

        //***BLEND PASS***
        // Combining sunshafts texture and image for further processing
        RenderScreenTriangle(cmd_list, rt_Generic_combine, s_ssss_ogse->E[4],
                             [&]() { cmd_list.set_c("ssss_params", intensity, ps_r_ss_sunshafts_length, 0.0f, ps_r_ss_sunshafts_radius); });
        if (dumpPostBounds)
            LogOgseJitterSrvs(cmd_list.context_id, s_ssss_ogse->E[4]);

        HW.get_context(cmd_list.context_id)->CopyResource(rt_Postprocess_0->pSurface, rt_Generic_combine->pSurface);
    }
}
