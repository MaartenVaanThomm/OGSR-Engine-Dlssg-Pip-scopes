// N5.2 in-process save reload lifecycle by Gemini 4 Hydrogen (Medium) (Antigravity), 14 December 2026.
// N5.3 minimized window suspension by Gemini 4 Hydrogen Medium (Antigravity), 14 December 2026.
// N6.1 pose-timing join for rigid reference comparisons by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.3 -level_ui Vulkan flat UI frame (real HUD / paused menu draws before the single flat submit) by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
#include "stdafx.h"
#include "../xrGame/ImmersionReplay.h"
#include "../xrGame/ReferenceRng.h"
#include "../Include/immersion_sim_clock.h"
#include "../Include/vk_game_api.h"
#include "../Include/window_mode.h"
#include "../Include/vk_walk_telemetry.h"
#include "vk_startup.h"
#include "../Layers/xrRenderPC_R4/vk_flat_bridge.h"

#include "x_ray.h"
#include "render.h"
#include "xr_input.h"
#include "igame_persistent.h"
#include "imgui.h"
#include "..\Layers\xrRenderDX10\imgui_impl_dx11.h"
#include "..\Layers\xrRenderDX10\imgui_impl_win32.h"
#include "igame_level.h"
#include "splash.h"
#include <mmsystem.h>
#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"
#include "../xrGame/embedded_editor/embedded_editor_main.h"

//#define LOG_SECOND_THREAD_STATS

extern void DlssGBridge_WaitBeforeInput();
void StartVkLevelLoading();
void FinishVkLevelLoading();

ENGINE_API CRenderDevice Device;
ENGINE_API CLoadScreenRenderer load_screen_renderer;

ENGINE_API BOOL g_bRendering = FALSE;

extern ENGINE_API float psHUD_FOV;

u32 g_dwFPSlimit{};

BOOL g_bLoaded = FALSE;

bool is_editor_active{};

namespace
{
bool g_vkLiveSuspended = false;

struct VkWindowGeometry
{
    bool suspended = false;
    bool iconic = false;
    long width = 0;
    long height = 0;
};

VkWindowGeometry QueryVkLiveWindowGeometry(HWND hwnd)
{
    VkWindowGeometry geom{};
    if (!vk_game::live || !hwnd || !IsWindow(hwnd))
        return geom;

    geom.iconic = IsIconic(hwnd) != FALSE;
    RECT client{};
    if (GetClientRect(hwnd, &client))
    {
        geom.width = client.right - client.left;
        geom.height = client.bottom - client.top;
    }
    geom.suspended = geom.iconic || geom.width <= 0 || geom.height <= 0;
    return geom;
}

bool UpdateVkLiveSuspension(HWND hwnd, u32 frame)
{
    const VkWindowGeometry geom = QueryVkLiveWindowGeometry(hwnd);
    if (geom.suspended != g_vkLiveSuspended)
    {
        g_vkLiveSuspended = geom.suspended;
        Msg("R5VK live %s frame=%u iconic=%d client=%ldx%ld",
            geom.suspended ? "suspended" : "resumed",
            frame,
            geom.iconic ? 1 : 0,
            geom.width,
            geom.height);
    }
    return geom.suspended;
}
}

BOOL CRenderDevice::Begin()
{
    switch (m_pRender->GetDeviceState())
    {
    case IRenderDeviceRender::dsOK: break;

    case IRenderDeviceRender::dsLost:
        // If the device was lost, do not render until we get it back
        Sleep(33);
        return FALSE;
        break;

    case IRenderDeviceRender::dsNeedReset:
        // Check if the device is ready to be reset
        Reset();
        break;

    default: R_ASSERT(0);
    }

    
    ::Render->Begin();
    if (vk_game::selected && !vk_game::frameOpen)
        return FALSE;

    R_ASSERT(g_bRendering == FALSE, "Something Strange");

    g_bRendering = TRUE;

    return TRUE;
}

void CRenderDevice::Clear() { ::Render->Clear(); }

extern ENGINE_API void (*g_level_collect_flush)();

void CRenderDevice::End()
{
    if (dwPrecacheFrame)
    {
        ::Sound->set_master_volume(0.f);

        dwPrecacheFrame--;

        if (!load_screen_renderer.b_registered)
        {
            ::Render->ClearTarget();

            if (0 == dwPrecacheFrame)
            {
                ::Sound->set_master_volume(1.f);
            }
        }        

        if (0 == dwPrecacheFrame)
        {
            ::Sound->set_master_volume(1.f);

            //Memory.mem_compact();

            Msg("* MEMORY USAGE: %d K", Memory.mem_usage() / 1024);
            Msg("* End of synchronization A[%d] R[%d]", b_is_Active, b_is_Ready);
        }
    }

    g_bRendering = FALSE;

    extern BOOL g_appLoaded;

    if (!vk_game::selected && g_appLoaded && is_editor_active)
    {
        ImGui::Render();

        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    // A live world pass already submitted and presented its own frame.
    if (!vk_game::live || vk_game::frameOpen)
        ::Render->End();

    vCameraPositionSaved = vCameraPosition;
    vCameraDirectionSaved = vCameraDirection;
    vCameraTopSaved = vCameraTop;
    vCameraRightSaved = vCameraRight;

    mFullTransformSaved = mFullTransform;
    mViewSaved = mView;
    mProjectSaved = mProject;
}

void CRenderDevice::PreCache(u32 amount, bool b_draw_loadscreen, bool b_wait_user_input)
{
    dwPrecacheFrame = dwPrecacheTotal = amount;

    if (amount && b_draw_loadscreen && load_screen_renderer.b_registered == false)
    {
        load_screen_renderer.start(b_wait_user_input);
    }
}

ENGINE_API xr_list<fastdelegate::FastDelegate<bool()>> g_loading_events;

void CRenderDevice::OnCameraUpdated(bool from_actor)
{
    static u32 frame{u32(-1)};
    if (frame == dwFrame)
        return;

    frame = dwFrame;

    // Precache
    if (dwPrecacheFrame)
    {
        float factor = float(dwPrecacheFrame) / float(dwPrecacheTotal);
        float angle = PI_MUL_2 * factor;

        vCameraDirection.set(_sin(angle), 0, _cos(angle));
        vCameraDirection.normalize();

        vCameraTop.set(0, 1, 0);
        vCameraRight.crossproduct(vCameraTop, vCameraDirection);

        mView.build_camera_dir(vCameraPosition, vCameraDirection, vCameraTop);
    }

    // Matrices
    mInvView.invert(mView);
    mFullTransform.mul(mProject, mView);
    mInvFullTransform.invert_44(mFullTransform);

    ::Render->OnCameraUpdated(from_actor);

    ::Render->SetCacheXform(mView, mProject);

    mView_hud_old = mView_hud;
    mView_hud_old2 = mView_hud2;
    mProject_hud_old = mProject_hud;
    mProject_hud_old2 = mProject_hud2;
    mFullTransform_hud_old = mFullTransform_hud;
    mFullTransform_hud_old2 = mFullTransform_hud2;

    mView_old = mViewSaved;
    mProject_old = mProjectSaved;
    mFullTransform_old = mFullTransformSaved;

    ::Render->SetCacheXformOld(mView_old, mProject_old);

    mView_hud.build_camera_dir(Fvector{}, vCameraDirection, vCameraTop);
    mProject_hud.build_projection(deg2rad(psHUD_FOV <= 1.f ? psHUD_FOV * Device.fFOV : psHUD_FOV), fASPECT, HUD_VIEWPORT_NEAR,
                                  g_pGamePersistent->Environment().CurrentEnv->far_plane);
    mFullTransform_hud.mul(mProject_hud, mView_hud);

    mView_hud2.set(mView);
    mProject_hud2.build_projection(deg2rad(psHUD_FOV <= 1.f ? psHUD_FOV * Device.fFOV : psHUD_FOV), fASPECT, HUD_VIEWPORT_NEAR,
                                   g_pGamePersistent->Environment().CurrentEnv->far_plane);
    mFullTransform_hud2.mul(mProject_hud2, mView_hud2);
}

struct _SoundProcessor : public pureFrame
{
    void OnFrame() override
    {
        ZoneScopedN("_SoundProcessor");

        Device.Statistic->Sound.Begin();
        ::Sound->update(Device.vCameraPosition, Device.vCameraDirection, Device.vCameraTop /*, Device.Paused()*/);
        Device.Statistic->Sound.End();
    }
} g_sound_update;

#pragma todo("SIMP: для этого кода нужны переделки в xrSound")
/*
struct _SoundRender : public pureFrame
{
    virtual void OnFrame()
    {
        ZoneScopedN("_SoundRender");

        // Msg							("------------- sound: %d [%3.2f,%3.2f,%3.2f]",u32(Device.dwFrame),VPUSH(Device.vCameraPosition));
        Device.Statistic->Sound.Begin();
        ::Sound->render();
        Device.Statistic->Sound.End();
    }
} g_sound_render;
*/

void CRenderDevice::on_idle()
{
    is_editor_active = !vk_game::selected && CImGuiEditor::Get().IsEditorShouldOpen();

    if (!b_is_Ready)
    {
        Sleep(100);
        return;
    }

    if (UpdateVkLiveSuspension(m_hWnd, dwFrame))
        return;

    if (!g_loading_events.empty())
    {
        if (g_loading_events.front()())
            g_loading_events.pop_front();

        pApp->LoadDraw();

        return;
    }

    if (vk_game::selected && !vk_game::live)
    {
        Msg("! R5VK game loading events finished before Render->level_Load");
        vk_game::failed = true;
        return;
    }

    {
        ZoneScoped;

#ifdef LOG_SECOND_THREAD_STATS
        const auto FrameStartTime = std::chrono::high_resolution_clock::now();
#endif

        if (psDeviceFlags.test(rsStatistic))
            g_bEnableStatGather = TRUE;
        else
            g_bEnableStatGather = FALSE;

        if (is_editor_active)
        {
            ImGui_ImplDX11_NewFrame(); // должно быть перед FrameMove
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();
        }

        // if (b_is_Active)
        {
            FrameMove();
        }
        ImmersionReplay::StepReferenceSkeletons(); // bones before the particles that follow them
        ImmersionReplay::StepReferenceParticles(); // after the game update, before any render work

        if (!g_loading_events.empty()) // that is to avoid loading screen flickering
        {
            pApp->LoadDraw();

            return;
        }

        OnCameraUpdated(false);

        const auto SecondThreadStartTime = std::chrono::high_resolution_clock::now();

        // allow secondary thread to do its job
        auto awaiter = TTAPI->submit([this] {
            ZoneScoped;

            const auto SecondThreadTasksStartTime = std::chrono::high_resolution_clock::now();

            g_sound_update.OnFrame();

            // add_to_awaiters(TTAPI->submit([]() { g_sound_render.OnFrame(); }));

            {
                ZoneScopedN("seqParallel");

                auto size = seqParallel.size();
                while (size > 0)
                {
                    {
                        // Reference replay: which worker runs this task varies, so each entry draws from a per tick stream.
                        const CReferenceRng ref_rng(immersion_sim::ReferenceSeqParallelSeed + ImmersionReplay::ReferenceTick());
                        seqParallel.front()();
                    }
                    seqParallel.pop_front();

                    size--;
                }
            }

            if (g_pGameLevel && ps_lua_gc_method == gc_timeout)
            {
                const auto GCTime = (SecondThreadFreeTimeLast.count() / 2.0) * 1000.0;
                psLUA_GCTIMEOUT = std::max(psLUA_GCTIMEOUT_MIN, static_cast<int>(GCTime));
                add_to_awaiters(TTAPI->submit([] { g_pGameLevel->script_gc(); }));
            }

            {
                ZoneScopedN("seqFrameMT");

                const CReferenceRng ref_rng(immersion_sim::ReferenceSeqFrameSeed + ImmersionReplay::ReferenceTick());
                seqFrameMT.Process(rp_Frame); // only PHWorld and NetProcessor
            }

            const auto SecondThreadTasksEndTime = std::chrono::high_resolution_clock::now();
            SecondThreadTasksElapsedTime = SecondThreadTasksEndTime - SecondThreadTasksStartTime;
        });

        // N6.1 rigid reference comparison only: seqFrameMT (PHWorld and the net processor) runs on the
        // worker in parallel with Render, so R4 and Vulkan can sample dynamic poses at different times.
        // Join the frame awaiter once here so both backends render the post-physics pose. std::future::wait()
        // does not consume the future: the later awaiter.valid()/wait() stays valid and returns at once.
        // The job only touches second_tasks from inside itself, so it is complete after this join.
        // Not taken in normal play: Render then overlaps the worker as before.
        if ((vk_startup::options.pinsReferencePose() || vk_startup::options.matchedRigidControl() || (vk_startup::options.rigid && vk_startup::options.mode != vk_startup::Mode::r4)) && ImmersionReplay::ReferenceActive() && awaiter.valid())
            awaiter.wait();

        Statistic->RenderTOTAL_Real.FrameStart();
        Statistic->RenderTOTAL_Real.Begin();

        if (b_is_Active)
        {
            ZoneScopedN("DoRender");

            if (vk_game::live)
            {
                if (!vk_game::failed && !vk_game::closing && g_loading_events.empty() &&
                    (vk_game::reachedLevel || (vk_startup::options.interactive && !g_pGameLevel && IsMainMenuActive()))
                    && !UpdateVkLiveSuspension(m_hWnd, dwFrame))
                {
                    // N3 submits one static pass on the actor camera. Keep the
                    // normal precache countdown and previous camera updates.
                    R_ASSERT(!g_bRendering && !vk_game::frameOpen);
                    g_bRendering = TRUE;
                    // [N6.3] -level_ui: the Vulkan path bypasses seqRender, so the real UI draws are
                    // invoked here, once per device frame, and only for flat runs. The capture opens
                    // before the real HUD (game) or dialog (paused menu) draws and closes at the single
                    // flat submit: world.frame() submits the game frame, the menu submits here. A menu
                    // frame never reaches the world pass. Ordinary runs take the unchanged Render().
                    bool flatMenu = false;
                    // -vk_collect: R4's CLevel::OnRender order, Calculate then Render then
                    // the real UI, so replays see the same state at each step.
                    const bool collect = vk_startup::options.collect && !(vk_startup::options.flat && IsMainMenuActive());
                    if (collect)
                    {
                        ::Render->Calculate();
                        if (!vk_game::failed)
                            ::Render->Render();
                    }
                    if (vk_startup::options.flat && !vk_game::failed)
                    {
                        flatMenu = IsMainMenuActive();
                        if (flatMenu)
                        {
                            g_pGamePersistent->m_pMainMenu->RenderFlatMenu();
                            if (!vk_flat::submitNative(nullptr))
                                vk_game::failed = true;
                        }
                        else if (g_pGameLevel)
                            g_pGameLevel->OnRenderFlatUi();
                        else
                        {
                            Msg("LEVELUI error missing_level");
                            vk_game::failed = true;
                        }
                    }
                    if (!collect && !flatMenu && !vk_game::failed)
                        ::Render->Render();
                    if (collect && g_level_collect_flush)
                        g_level_collect_flush(); // the collected frame plus its UI
                    if (!vk_game::failed)
                    {
                        ImmersionReplay::OnPresentedFrame();
                        if (vk_startup::options.walk)
                            vk_walk::OnPresentedFrame();
                    }
                    End();
                }
            }
            else if (Begin())
            {
                {
                    ZoneScopedN("Render process");
                    seqRender.Process(rp_Render);
                }

                if (is_editor_active || CImGuiEditor::Get().IsEditorShouldOpenOnNextFrame())
                {
                    ::Render->CaptureMainRTTexture();
                }

                {
                    ZoneScopedN("DoRender End");
                    End();
                }
            }
        }

        if (is_editor_active)
        {
            ImGui::EndFrame();
        }

        Statistic->RenderTOTAL_Real.End();
        Statistic->RenderTOTAL_Real.FrameEnd();

        Statistic->RenderTOTAL.accum = Statistic->RenderTOTAL_Real.accum;

#ifdef LOG_SECOND_THREAD_STATS
        const auto FrameEndTime = std::chrono::high_resolution_clock::now();
        const std::chrono::duration<double, std::milli> FrameElapsedTime = FrameEndTime - FrameStartTime;
#endif

        {
            ZoneScopedN("WaitSecondThread");

            const auto SecondThreadEndTime = std::chrono::high_resolution_clock::now();

#ifdef LOG_SECOND_THREAD_STATS
            bool show_stats{};
            if (awaiter.wait_for(FrameElapsedTime) == std::future_status::timeout)
                show_stats = true;
#else
            if (awaiter.valid())
#endif
            awaiter.wait();

            while (!second_tasks.empty())
            {
                if (second_tasks.back().valid())
                    second_tasks.back().wait();
                second_tasks.pop_back();
            }

            const std::chrono::duration<double, std::milli> SecondThreadElapsedTime = SecondThreadEndTime - SecondThreadStartTime;
            SecondThreadFreeTimeLast = SecondThreadElapsedTime - SecondThreadTasksElapsedTime;

#ifdef LOG_SECOND_THREAD_STATS
            if (show_stats && dwPrecacheFrame == 0)
            {
                Msg("##[%s] Second thread work time is too long! Avail: [%f]ms, used: [%f]ms, free: [%f]ms", __FUNCTION__, SecondThreadElapsedTime.count(),
                    SecondThreadTasksElapsedTime.count(), SecondThreadFreeTimeLast.count());
            }
#endif
        }

        extern void LogD3D11DebugMessages();
        LogD3D11DebugMessages();

        FrameMark;
    }

    if (!b_is_Active)
        Sleep(1);
}

void CRenderDevice::message_loop()
{
    MSG msg{};

    const auto vkLoadingDone = [] { return vk_game::selected && (vk_game::failed || (vk_game::reachedLevel && !vk_game::live) || vk_game::closing); };
    while (msg.message != WM_QUIT && !vkLoadingDone())
    {
        // Just-in-time frame pacing & GPU queue cap BEFORE sampling Windows/DirectInput mouse events
        if (!vk_game::selected)
            DlssGBridge_WaitBeforeInput();

        // Разбираем всю очередь сообщений за кадр, а не по одному - иначе ввод (WM_MOUSEMOVE и т.п.) отстаёт на N кадров
        while (PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);

            if (msg.message == WM_QUIT)
                break;
        }

        if (!vk_game::selected || (msg.message != WM_QUIT && !vkLoadingDone()))
            on_idle();

        if (g_vkLiveSuspended && msg.message != WM_QUIT && !vkLoadingDone())
            MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}

void CRenderDevice::ShowMainWindow()
{
    if (window_mode::background())
    {
        const auto& position = window_mode::position();
        if (!position.valid || !SetWindowPos(m_hWnd, HWND_NOTOPMOST, position.x, position.y, 0, 0,
            SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW))
        {
            FATAL("bg_window requires a valid window position");
            return;
        }
        if (!b_is_Active)
        {
            b_is_Active = TRUE;
            seqAppActivate.Process(rp_AppActivate);
        }
        return;
    }
    ShowWindow(m_hWnd, SW_SHOWNORMAL);
    SetForegroundWindow(m_hWnd);
}

void CRenderDevice::Run()
{
    //	DUMP_PHASE;
    g_bLoaded = FALSE;

    Log("Starting engine...");

    set_current_thread_name("X-RAY Primary thread");
    mainThreadId = std::this_thread::get_id();
    Msg("Main thread id: [%u]", _Thrd_id());

    // Startup timers and calculate timer delta
    dwTimeGlobal = 0;
    Timer_MM_Delta = 0;
    {
        u32 time_mm = timeGetTime();
        while (timeGetTime() == time_mm)
            ; // wait for next tick
        u32 time_system = timeGetTime();
        u32 time_local = TimerAsync();
        Timer_MM_Delta = time_system - time_local;
    }

    // Message cycle
    seqAppStart.Process(rp_AppStart);

    ::Render->ClearTarget();

    // Destroy LOGO
    HideSplash();

    ShowMainWindow();

    if (vk_game::selected)
    {
        if (!vk_game::failed && !vk_game::closing)
        {
            // N5.1: allow normal keyboard/mouse player control when live without immersion replay flags.
            if (vk_game::live && !ImmersionReplay::ReferenceActive() && !strstr(Core.Params, "-immersion_") && !strstr(Core.Params, "-bg_window"))
                pInput->clip_cursor(true);
            // Reference replay: R4 starts the simulated clock in the first FrameMove, before the
            // start command runs. Here the level starts before any FrameMove, so the server latched
            // game time on the wall clock and the jump to the clock base added about 100 game seconds
            // (another sun direction). No level exists yet: the clock starts and holds, without a tick.
            if (vk_startup::options.collect && ImmersionReplay::ReferenceActive())
                ImmersionReplay::OnFrame();
            StartVkLevelLoading();
        }
    }
    else
        pInput->clip_cursor(true);

    Memory.mem_compact();

    g_bLoaded = TRUE;
    g_vkLiveSuspended = false;

    message_loop();

    g_vkLiveSuspended = false;
    g_bLoaded = FALSE;
    if (vk_game::selected)
    {
        // MessageBox pumps activation events. Wait until rendering and frame jobs are done.
        if (vk_game::failed && vk_startup::collectionError[0] && !window_mode::background() &&
            GetForegroundWindow() == m_hWnd)
            MessageBoxA(m_hWnd, vk_startup::collectionError, "Vulkan rendering error", MB_OK | MB_ICONERROR);
        FinishVkLevelLoading();
    }
    seqAppEnd.Process(rp_AppEnd);
}

u32 app_inactive_time = 0;
u32 app_inactive_time_start = 0;

void CRenderDevice::FrameMove()
{
    ZoneScoped;

    dwFrame++;

    u32 _old_continual = dwTimeContinual;
    dwTimeContinual = TimerMM.GetElapsed_ms() - app_inactive_time;
    dwTimeDeltaContinual = dwTimeContinual - _old_continual;

    fTimeDeltaReal = Timer.GetElapsed_sec();
    fTimeDeltaRealMS = static_cast<float>(Timer.GetElapsed_ms());
    if (!_valid(fTimeDeltaReal))
        fTimeDeltaReal = EPS_S + EPS_S;
    Timer.Start(); // previous frame

    {
        if (Paused())
            fTimeDelta = 0.0f;
        else
        {
            fTimeDelta = 0.1f * fTimeDelta + 0.9f * fTimeDeltaReal; // smooth random system activity - worst case ~7% error
            clamp(fTimeDelta, EPS_S + EPS_S, .1f); // limit to 10fps minimum
        }
        fTimeGlobal = TimerGlobal.GetElapsed_sec();

        u32 _old_global = dwTimeGlobal;
        dwTimeGlobal = TimerGlobal.GetElapsed_ms();
        dwTimeDelta = dwTimeGlobal - _old_global;
    }

    // Frame move
    Statistic->EngineTOTAL.Begin();

    ImmersionReplay::OnFrame();
    Device.seqFrame.Process(rp_Frame);

    Statistic->EngineTOTAL.End();
}

ENGINE_API BOOL bShowPauseString = TRUE;

void CRenderDevice::Pause(BOOL bOn, BOOL bTimer, BOOL bSound, LPCSTR reason)
{
    static int snd_emitters_ = -1;

#ifdef DEBUG
//	Msg("pause [%s] timer=[%s] sound=[%s] reason=%s",bOn?"ON":"OFF", bTimer?"ON":"OFF", bSound?"ON":"OFF", reason);
#endif // DEBUG


    if (bOn)
    {
        if (!Paused())
            bShowPauseString =
#ifdef DEBUG
                !xr_strcmp(reason, "li_pause_key_no_clip") ? FALSE :
#endif // DEBUG
                                                             TRUE;

        if (bTimer)
        {
            g_pauseMngr->Pause(TRUE);
#ifdef DEBUG
            if (!xr_strcmp(reason, "li_pause_key_no_clip"))
                TimerGlobal.Pause(FALSE);
#endif // DEBUG
        }

        if (bSound && ::Sound)
        {
            snd_emitters_ = ::Sound->pause_emitters(true);
#ifdef DEBUG
//			Log("snd_emitters_[true]",snd_emitters_);
#endif // DEBUG
        }
    }
    else
    {
        if (bTimer && g_pauseMngr->Paused())
        {
            fTimeDelta = EPS_S + EPS_S;

            g_pauseMngr->Pause(FALSE);
        }

        if (bSound)
        {
            if (snd_emitters_ > 0) // avoid crash
            {
                snd_emitters_ = ::Sound->pause_emitters(false);
#ifdef DEBUG
//				Log("snd_emitters_[false]",snd_emitters_);
#endif // DEBUG
            }
            else
            {
#ifdef DEBUG
                Log("Sound->pause_emitters underflow");
#endif // DEBUG
            }
        }
    }

}

BOOL CRenderDevice::Paused() { return g_pauseMngr->Paused(); }

void CRenderDevice::OnWM_Activate(WPARAM wParam, LPARAM lParam)
{
    const u16 fActive = LOWORD(wParam);
    const BOOL fMinimized = (BOOL)HIWORD(wParam);
    const BOOL bWndActive = (fActive != WA_INACTIVE) && !fMinimized ? TRUE : FALSE;

    const BOOL isGameActive = (window_mode::background() || !g_loading_events.empty() || psDeviceFlags.is(rsAlwaysActive) || bWndActive) ? TRUE : FALSE;

    if (g_bLoaded && !strstr(Core.Params, "-bg_window") && (!vk_game::selected || (vk_game::live && !ImmersionReplay::ReferenceActive() && !ImmersionReplay::Recording() && !strstr(Core.Params, "-immersion_"))))
        pInput->clip_cursor(fActive != WA_INACTIVE);

    if (isGameActive != b_is_Active)
    {
        b_is_Active = isGameActive;

        if (b_is_Active)
        {
            seqAppActivate.Process(rp_AppActivate);
            app_inactive_time += TimerMM.GetElapsed_ms() - app_inactive_time_start;
        }
        else
        {
            app_inactive_time_start = TimerMM.GetElapsed_ms();
            seqAppDeactivate.Process(rp_AppDeactivate);
        }
    }
}

void CRenderDevice::SetAltScopeActive(bool bState)
{
    m_AltScopeActive = bState;
}

CLoadScreenRenderer::CLoadScreenRenderer() : b_registered(false) {}

void CLoadScreenRenderer::start(bool b_user_input)
{
    Device.seqRender.Add(this);
    b_registered = true;
    b_need_user_input = b_user_input;
}

void CLoadScreenRenderer::stop()
{
    if (!b_registered)
        return;

    Device.seqRender.Remove(this);
    pApp->DestroyLoadingScreen();
    b_registered = false;
    b_need_user_input = false;
}

void CLoadScreenRenderer::OnRender() { pApp->load_draw_internal(); }

void CRenderDevice::time_factor(const float& time_factor)
{
    Timer.time_factor(time_factor);
    TimerGlobal.time_factor(time_factor);
    psSoundTimeFactor = time_factor; //--#SM+#--
}

bool OnMainThread() { return Device.OnMainThread(); } // for core
