#include "stdafx.h"
#include "../Include/vk_game_api.h"
#include "../xrGame/ImmersionReplay.h"
#include "vk_startup.h"

#include "../Include/xrRender/DrawUtils.h"
#include "render.h"
#include "IGame_Persistent.h"
#include "xr_IOConsole.h"
#include "xr_input.h"

void CRenderDevice::_Destroy(BOOL bKeepTextures)
{
    if (!vk_game::selected)
        DU->OnDeviceDestroy();

    // before destroy
    b_is_Ready = FALSE;
    if (!vk_game::selected)
        Statistic->OnDeviceDestroy();
    ::Render->destroy();
    m_pRender->OnDeviceDestroy(bKeepTextures);

    Memory.mem_compact();
}

void CRenderDevice::Destroy(void)
{
    if (!b_is_Ready)
        return;

    ZoneScoped;

    Log(vk_game::selected ? "Destroying Vulkan..." : "Destroying Direct3D...");

    if (pInput)
        pInput->clip_cursor(false);

    _Destroy(FALSE);

    // real destroy
    m_pRender->Destroy();

    // xr_delete					(Resources);
    // HW.DestroyDevice			();

    seqRender.R.clear();
    seqAppActivate.R.clear();
    seqAppDeactivate.R.clear();
    seqAppStart.R.clear();
    seqAppEnd.R.clear();
    seqFrame.R.clear();
    seqFrameMT.R.clear();
    seqDeviceReset.R.clear();
    seqParallel.clear();

    RenderFactory->DestroyRenderDeviceRender(m_pRender);
    m_pRender = nullptr;
    xr_delete(Statistic);
}

extern bool use_reshade;
extern bool init_reshade();
extern void unregister_reshade();

void CRenderDevice::Reset(bool precache)
{
    ZoneScoped;

    if (vk_game::live && vk_startup::options.collect)
    {
        // vid_restart can run after the actor camera update. Vulkan only
        // resizes the swapchain. _SetupStates would replace the live projection
        // with identity, and PreCache would rotate the camera for 20 frames.
        const u32 oldWidth = dwWidth, oldHeight = dwHeight;
        m_pRender->Reset(m_hWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);
        seqDeviceReset.Process(rp_DeviceReset);
        if (oldWidth != dwWidth || oldHeight != dwHeight)
        {
            seqResolutionChanged.Process(rp_ScreenResolutionChanged);
            if (GetForegroundWindow() == m_hWnd && !ImmersionReplay::ReferenceActive() &&
                !strstr(Core.Params, "-immersion_") && !strstr(Core.Params, "-bg_window"))
                pInput->clip_cursor(true);
        }
        return;
    }

    if (use_reshade) // отключим решейд если он был
        unregister_reshade();

    u32 dwWidth_before = dwWidth;
    u32 dwHeight_before = dwHeight;

    pInput->clip_cursor(false);

    u32 tm_start = TimerAsync();

    m_pRender->Reset(m_hWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);

    if (g_pGamePersistent)
    {
        g_pGamePersistent->Environment().bNeed_re_create_env = TRUE;
    }

    _SetupStates();

    if (precache)
        PreCache(20, false, false);

    u32 tm_end = TimerAsync();

    Msg("*** RESET [%d ms]", tm_end - tm_start);

    if (use_reshade) // основа попробуем включить решейд если он был
        use_reshade = init_reshade();

    pInput->clip_cursor(true);

    seqDeviceReset.Process(rp_DeviceReset);

    if (dwWidth_before != dwWidth || dwHeight_before != dwHeight)
    {
        seqResolutionChanged.Process(rp_ScreenResolutionChanged);
    }
}
