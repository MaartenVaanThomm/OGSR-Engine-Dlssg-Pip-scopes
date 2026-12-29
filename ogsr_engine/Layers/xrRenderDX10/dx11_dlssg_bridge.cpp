#include "stdafx.h"
#include "../../Include/r5_audit.h"
#include "../../xrGame/ImmersionReplay.h"

#include "dx11_dlssg_bridge.h"
#include "../xrRender/HW.h"
#include "../../Include/pip_dlssg_math.h"
#include "../../../3rd_party/Src/reshade/reshade_api.hpp"

#include <d3d11_4.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <mmsystem.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include "../../Include/r5_shader.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "winmm.lib")

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

// Console variables (xrRender_console.cpp)
extern float ps_r_dlssg_fps;            // r_dlssg_fps            - output frame rate target (base = half); 0 = auto (~97% of monitor refresh)
extern float ps_r_dlssg_latency_margin; // r_dlssg_latency_margin - ms of safety between "frame ready" and its display slot
extern int ps_r_dlssg_limit;            // r_dlssg_limit          - 1 = just-in-time frame start (base frame cap), 0 = off
extern int ps_r_dlssg_log;              // r_dlssg_log            - 1 = write $logs$\dlssg_pacing.csv

namespace
{
template <typename T>
void SafeReleaseCom(T*& ptr)
{
    if (ptr)
    {
        ptr->Release();
        ptr = nullptr;
    }
}

void SafeCloseKernelHandle(HANDLE& h)
{
    if (h)
    {
        CloseHandle(h);
        h = nullptr;
    }
}

// Logs only the FIRST ignored fence Wait/Signal failure (site name + hr); later ones stay silent.
std::atomic<bool> s_fenceHrWarned{false};

void CheckFenceHr(HRESULT hr, const char* what)
{
    if (SUCCEEDED(hr) || s_fenceHrWarned.exchange(true, std::memory_order_relaxed))
        return;
    Msg("! [DLSS-G Bridge] Fence operation failed (ignored): %s (hr=0x%08X).",
        what, static_cast<unsigned int>(hr));
}

DXGI_FORMAT GetDepthSrvFormat(DXGI_FORMAT texFormat)
{
    switch (texFormat)
    {
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
        return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_D16_UNORM:
        return DXGI_FORMAT_R16_UNORM;
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT:
    default:
        return DXGI_FORMAT_R32_FLOAT;
    }
}

DXGI_FORMAT GetDepthTypelessFormat(DXGI_FORMAT texFormat)
{
    switch (texFormat)
    {
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
    case DXGI_FORMAT_R24G8_TYPELESS:
        return DXGI_FORMAT_R24G8_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
    case DXGI_FORMAT_R32G8X24_TYPELESS:
        return DXGI_FORMAT_R32G8X24_TYPELESS;
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_TYPELESS:
        return DXGI_FORMAT_R16_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R32_TYPELESS:
        return DXGI_FORMAT_R32_TYPELESS;
    default:
        return texFormat;
    }
}

D3D12_RESOURCE_BARRIER MakeTransition(
    ID3D12Resource* pRes,
    D3D12_RESOURCE_STATES before,
    D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    b.Transition.pResource = pRes;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    return b;
}

int64_t QueryQpcNow()
{
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

// Waits for a D3D12 fence value without an event object (used on threads that must not share
// the fence wait events owned by other threads).
void SpinWaitFence(ID3D12Fence* pFence, UINT64 value)
{
    while (pFence && pFence->GetCompletedValue() < value)
        Sleep(1);
}

// Non-zero while this thread holds PacerState::presentMutex. ReShade addon callbacks
// (init/destroy_effect_runtime) re-enter the bridge from inside Present()/render_effects(),
// which run with presentMutex held by the calling thread; those callbacks must not lock it again.
thread_local int t_presentMutexDepth = 0;

struct PresentMutexScopeGuard
{
    PresentMutexScopeGuard() { ++t_presentMutexDepth; }
    ~PresentMutexScopeGuard() { --t_presentMutexDepth; }
};
} // namespace

// One rendered frame handed to the pacer: present Interp, then (half a period later) Real.
struct QueuedBatch
{
    UINT slotIdx{};
    uint64_t batchId{};
    UINT64 evalDoneFence{};      // WORK fence value: DLSSG output + Real copy finished
    bool hasInterp{};            // false on history reset / failed evaluation -> Real only
    bool suppressReShade{};      // ReShade already ran mid-frame for this frame
    UINT syncInterval{};
    UINT presentFlags{};
    int64_t frameStartQpc{};     // when the main thread started this frame (input sampled right after)
    int64_t midFrameWaitQpc{};   // time the main thread waited for the ReShade ordering rule
    int64_t submitQpc{};         // when Present() handed it over
};

struct CDx11DlssGBridge::PacerState
{
    std::mutex queueMutex;           // queue, slot usage, published timeline
    std::condition_variable workCv;  // main -> pacer: new batch
    std::condition_variable doneCv;  // pacer -> main: slot released / Real submitted / queue empty
    std::mutex presentMutex;         // everything on the PRESENT queue and every ReShade runtime call
    std::deque<QueuedBatch> queue;
    std::atomic<bool> expedite{false};
    bool busy{};
    bool stop{};

    // Published timeline (queueMutex)
    uint64_t lastRealBatchId{};          // batch whose Real frame was scheduled most recently
    int64_t lastRealTargetQpc{};         // its display slot
    uint64_t lastRealSubmittedBatchId{}; // batch whose Real frame Present() has already been called
    double framePeriodQpc{};             // smoothed period between rendered frames (>= target)
    double workQpc{};                    // smoothed frame work time: start -> evaluation done

    // Pacer private
    int64_t lastEvalDoneQpc{};
    int64_t prevRealTargetQpc{};

    uint64_t reshadeRtvHandles[MAX_SWAPCHAIN_BUFFERS]{};
    uint64_t reshadeRtvSrgbHandles[MAX_SWAPCHAIN_BUFFERS]{};
    HANDLE hTimer{};
    HANDLE hWakeEvent{};
    HANDLE hEvalEvent{};
    std::thread worker;
};

// Global C++ hooks called by ogsr_engine\xr_3da\ReShadeCompat.cpp & device.cpp
bool DlssGBridge_IsActive()
{
    return HW.m_dlssgBridge.IsActive();
}

void DlssGBridge_WaitBeforeInput()
{
    HW.m_dlssgBridge.OnBeforeInputWait();
}

void DlssGBridge_OnInitEffectRuntime(reshade::api::effect_runtime* runtime)
{
    HW.m_dlssgBridge.OnInitReShadeRuntime(runtime);
}

void DlssGBridge_OnDestroyEffectRuntime(reshade::api::effect_runtime* runtime)
{
    HW.m_dlssgBridge.OnDestroyReShadeRuntime(runtime);
}

void DlssGBridge_SetEffectsState(reshade::api::effect_runtime* runtime, bool state)
{
    HW.m_dlssgBridge.SetEffectsState(runtime, state);
}

bool DlssGBridge_RenderReShadeEffects(reshade::api::effect_runtime* runtime)
{
    return HW.m_dlssgBridge.RenderReShadeEffectsAndCaptureHudless(runtime);
}

CDx11DlssGBridge::~CDx11DlssGBridge()
{
    Destroy();
}

// ------------------------------------------------------------------------------------------------
// Timing helpers
// ------------------------------------------------------------------------------------------------

void CDx11DlssGBridge::UpdateMonitorRefreshRate()
{
    UINT detectedHz = 120;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);

    HMONITOR hMon = m_hWnd ? MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST) : nullptr;
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);

    if (hMon && GetMonitorInfoW(hMon, &mi) &&
        EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 30)
    {
        detectedHz = dm.dmDisplayFrequency;
    }
    else if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 30)
    {
        detectedHz = dm.dmDisplayFrequency;
    }

    m_monitorRefreshHz.store(detectedHz, std::memory_order_relaxed);

    float resolvedFps = ps_r_dlssg_fps;
    if (resolvedFps <= 0.0f)
    {
        resolvedFps = pipdlssg::AutoOutputFps(detectedHz);
        Msg("* [DLSS-G Bridge] r_dlssg_fps=0 (auto): using %.0f fps (~97%% of refresh).", resolvedFps);
    }

    Msg("* [DLSS-G Bridge] Display Refresh=%u Hz, output target r_dlssg_fps=%.1f (base %.1f).",
        detectedHz, resolvedFps, resolvedFps * 0.5f);
}

int64_t CDx11DlssGBridge::TargetFramePeriodQpc() const
{
    const UINT hz = m_monitorRefreshHz.load(std::memory_order_relaxed);
    return pipdlssg::RenderedFramePeriodQpc(m_qpcFreq, pipdlssg::ResolveOutputFps(ps_r_dlssg_fps, hz));
}

void CDx11DlssGBridge::PrecisionWaitUntilQpc(HANDLE hTimer, HANDLE hWakeEvent, int64_t targetQpc) const
{
    const int64_t maxWaitTicks = m_qpcFreq / 10; // 100 ms safety cap per step
    const int64_t spinMarginTicks = (m_qpcFreq * 600) / 1000000;

    while (true)
    {
        const int64_t now = QueryQpcNow();
        int64_t remTicks = targetQpc - now;
        if (remTicks <= 0)
            return;

        if (remTicks > maxWaitTicks)
            remTicks = maxWaitTicks;

        if (hTimer && remTicks > spinMarginTicks)
        {
            const int64_t sleepTicks = remTicks - spinMarginTicks;
            const int64_t wait100ns = (sleepTicks * 10000000ll) / m_qpcFreq;
            if (wait100ns > 1000ll)
            {
                LARGE_INTEGER due{};
                due.QuadPart = -static_cast<LONGLONG>(wait100ns);
                if (SetWaitableTimer(hTimer, &due, 0, nullptr, nullptr, FALSE))
                {
                    HANDLE handles[2] = {hTimer, hWakeEvent};
                    const DWORD count = hWakeEvent ? 2u : 1u;
                    const DWORD res = WaitForMultipleObjects(count, handles, FALSE, 120);
                    if (hWakeEvent && res == WAIT_OBJECT_0 + 1)
                        return; // expedite
                    continue;
                }
            }
        }
        YieldProcessor();
    }
}

void CDx11DlssGBridge::WaitCpuForFence(ID3D12Fence* pFence, UINT64 value, HANDLE hEvent, DWORD timeoutMs) const
{
    if (!pFence || value == 0)
        return;
    if (pFence->GetCompletedValue() >= value)
        return;
    if (hEvent && SUCCEEDED(pFence->SetEventOnCompletion(value, hEvent)))
    {
        WaitForSingleObject(hEvent, timeoutMs);
    }
}

// ------------------------------------------------------------------------------------------------
// CSV log (pacer thread only)
// ------------------------------------------------------------------------------------------------

void CDx11DlssGBridge::LogOpenIfNeeded()
{
    if (ps_r_dlssg_log && !m_pLogFile)
    {
        string_path path{};
        FS.update_path(path, "$logs$", "dlssg_pacing.csv");
        m_pLogFile = std::fopen(path, "w");
        if (m_pLogFile)
        {
            std::fprintf(m_pLogFile,
                "batch,slot,interp,frame_start_ms,eval_done_ms,work_ms,period_ms,"
                "interp_target_ms,interp_call_ms,interp_ret_ms,real_target_ms,real_call_ms,real_ret_ms,"
                "reshade_wait_ms,queue_len\n");
            m_logStartQpc = QueryQpcNow();
            m_logLinesSinceFlush = 0;
            Msg("* [DLSS-G Bridge] Pacing log: %s", path);
        }
    }
    else if (!ps_r_dlssg_log && m_pLogFile)
    {
        LogClose();
    }
}

void CDx11DlssGBridge::LogClose()
{
    if (m_pLogFile)
    {
        std::fflush(m_pLogFile);
        std::fclose(m_pLogFile);
        m_pLogFile = nullptr;
    }
}

// ------------------------------------------------------------------------------------------------
// Pacer thread
// ------------------------------------------------------------------------------------------------

void CDx11DlssGBridge::PacerThreadMain(CDx11DlssGBridge* self)
{
    PacerState* pacer = self->m_pPacer;
    if (!pacer)
        return;

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

    const int64_t oneMsQpc = self->m_qpcFreq / 1000;

    while (true)
    {
        QueuedBatch b{};
        size_t queueLen = 0;
        {
            std::unique_lock<std::mutex> lock(pacer->queueMutex);
            pacer->workCv.wait(lock, [pacer] { return pacer->stop || !pacer->queue.empty(); });
            if (pacer->stop && pacer->queue.empty())
                break;

            b = pacer->queue.front();
            pacer->queue.pop_front();
            queueLen = pacer->queue.size();
            pacer->busy = true;
        }

        self->LogOpenIfNeeded();

        FgOutputSlot& slot = self->m_fgSlots[b.slotIdx];
        const bool expedite = pacer->expedite.load(std::memory_order_acquire);

        // 1. Wait (CPU) until DLSSG output + Real copy of this frame are finished on the WORK queue.
        self->WaitCpuForFence(self->m_pWorkFence12, b.evalDoneFence, pacer->hEvalEvent, 250);
        const int64_t evalDoneQpc = QueryQpcNow();

        // 2. Update the smoothed rendered-frame period and frame work time.
        const double targetPeriod = static_cast<double>(self->TargetFramePeriodQpc());
        double period = targetPeriod;
        {
            std::lock_guard<std::mutex> lock(pacer->queueMutex);

            if (pacer->framePeriodQpc <= 0.0)
                pacer->framePeriodQpc = targetPeriod;

            if (pacer->lastEvalDoneQpc != 0)
            {
                const double interval = static_cast<double>(evalDoneQpc - pacer->lastEvalDoneQpc);
                if (interval > 0.0 && interval < static_cast<double>(self->m_qpcFreq) * 0.25)
                {
                    // Frames that arrive in time follow the target cadence. Only a late frame
                    // (rendering cannot keep up) stretches the period. Measuring the interval of
                    // on-time frames would just echo our own schedule back and ratchet the period up.
                    const int64_t toleranceQpc = self->m_qpcFreq / 2000; // 0.5 ms
                    const bool late = pacer->prevRealTargetQpc != 0 &&
                        evalDoneQpc > pacer->prevRealTargetQpc + static_cast<int64_t>(targetPeriod * 0.5) + toleranceQpc;
                    const double sample = late ? interval : targetPeriod;
                    pacer->framePeriodQpc += (sample - pacer->framePeriodQpc) * 0.25;
                }
                else
                {
                    pacer->framePeriodQpc = targetPeriod; // pipeline (re)started
                }
            }
            if (pacer->framePeriodQpc < targetPeriod)
                pacer->framePeriodQpc = targetPeriod;
            pacer->lastEvalDoneQpc = evalDoneQpc;

            if (b.frameStartQpc != 0)
            {
                const double w = static_cast<double>(evalDoneQpc - b.frameStartQpc - b.midFrameWaitQpc);
                if (w > 0.0 && w < static_cast<double>(self->m_qpcFreq) * 0.25)
                {
                    if (pacer->workQpc <= 0.0)
                        pacer->workQpc = w;
                    else
                        pacer->workQpc += (w - pacer->workQpc) * ((w > pacer->workQpc) ? 0.5 : 0.05);
                }
            }

            period = pacer->framePeriodQpc;
        }

        const int64_t half = static_cast<int64_t>(period * 0.5 + 0.5);

        // 3. Schedule: Interp as soon as possible but not earlier than half a period after the
        //    previous Real; Real half a period after Interp.
        int64_t interpTarget = 0, interpCall = 0, interpRet = 0;
        int64_t realTarget = 0, realCall = 0, realRet = 0;

        if (b.hasInterp)
        {
            interpTarget = evalDoneQpc;
            if (pacer->prevRealTargetQpc != 0)
                interpTarget = std::max(interpTarget, pacer->prevRealTargetQpc + half);

            if (!expedite)
                self->PrecisionWaitUntilQpc(pacer->hTimer, pacer->hWakeEvent, interpTarget);

            if (self->m_hWaitableLatencyObj)
                WaitForSingleObject(self->m_hWaitableLatencyObj, 20);

            {
                std::lock_guard<std::mutex> presentLock(pacer->presentMutex);
                // GPU-side dependency: the PRESENT-queue copies must not run before the WORK queue finished
                // this batch (the CPU wait above may have timed out).
                CheckFenceHr(self->m_pPresentQueue12->Wait(self->m_pWorkFence12, b.evalDoneFence), "PresentQueue.Wait(evalDone)");
                interpCall = QueryQpcNow();
                self->PresentTextureLocked(slot.pInterp, b.syncInterval, b.presentFlags, b.suppressReShade, nullptr);
                interpRet = QueryQpcNow();
            }

            // Anchor on the target (no drift) unless the Present really went out late.
            const int64_t interpAnchor = (interpCall - interpTarget < oneMsQpc) ? interpTarget : interpCall;
            realTarget = interpAnchor + half;
        }
        else
        {
            realTarget = evalDoneQpc;
            if (pacer->prevRealTargetQpc != 0)
                realTarget = std::max(realTarget, pacer->prevRealTargetQpc + half);
        }

        {
            std::lock_guard<std::mutex> lock(pacer->queueMutex);
            pacer->lastRealBatchId = b.batchId;
            pacer->lastRealTargetQpc = realTarget;
        }

        if (!pacer->expedite.load(std::memory_order_acquire))
            self->PrecisionWaitUntilQpc(pacer->hTimer, pacer->hWakeEvent, realTarget);

        if (self->m_hWaitableLatencyObj)
            WaitForSingleObject(self->m_hWaitableLatencyObj, 20);

        UINT64 realPresentFence = 0;
        {
            std::lock_guard<std::mutex> presentLock(pacer->presentMutex);
            if (!b.hasInterp)
                CheckFenceHr(self->m_pPresentQueue12->Wait(self->m_pWorkFence12, b.evalDoneFence), "PresentQueue.Wait(evalDone)");
            realCall = QueryQpcNow();
            self->PresentTextureLocked(slot.pReal, b.syncInterval, b.presentFlags, b.suppressReShade, &realPresentFence);
            realRet = QueryQpcNow();
        }

        pacer->prevRealTargetQpc = (realCall - realTarget < oneMsQpc) ? realTarget : realCall;

        // 4. Release the slot back to the main thread.
        {
            std::lock_guard<std::mutex> lock(pacer->queueMutex);
            slot.presentDoneFenceValue = realPresentFence;
            slot.inUseByPacer = false;
            pacer->lastRealSubmittedBatchId = b.batchId;
            pacer->lastRealTargetQpc = pacer->prevRealTargetQpc;
            if (pacer->queue.empty())
                pacer->busy = false;
        }
        pacer->doneCv.notify_all();

        // 5. Optional CSV line
        if (self->m_pLogFile)
        {
            const double toMs = 1000.0 / static_cast<double>(self->m_qpcFreq);
            auto rel = [&](int64_t q) { return q ? static_cast<double>(q - self->m_logStartQpc) * toMs : -1.0; };
            double workMs = 0.0;
            {
                std::lock_guard<std::mutex> lock(pacer->queueMutex);
                workMs = pacer->workQpc * toMs;
            }
            std::fprintf(self->m_pLogFile,
                "%llu,%u,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%u\n",
                static_cast<unsigned long long>(b.batchId), b.slotIdx, b.hasInterp ? 1 : 0,
                rel(b.frameStartQpc), rel(evalDoneQpc), workMs, period * toMs,
                rel(interpTarget), rel(interpCall), rel(interpRet),
                rel(realTarget), rel(realCall), rel(realRet),
                static_cast<double>(b.midFrameWaitQpc) * toMs, static_cast<unsigned>(queueLen));
            if (++self->m_logLinesSinceFlush >= 120)
            {
                std::fflush(self->m_pLogFile);
                self->m_logLinesSinceFlush = 0;
            }
        }
    }

    self->LogClose();
}

void CDx11DlssGBridge::DrainPendingPresents(bool expedite)
{
    if (!m_pPacer)
        return;

    // Never wait for the pacer from the pacer thread itself (ReShade runtime teardown re-enters
    // here from inside PresentTextureLocked): it would block forever.
    if (m_pPacer->worker.get_id() == std::this_thread::get_id())
        return;

    if (expedite)
    {
        m_pPacer->expedite.store(true, std::memory_order_release);
        if (m_pPacer->hWakeEvent)
            SetEvent(m_pPacer->hWakeEvent);
    }

    {
        std::unique_lock<std::mutex> lock(m_pPacer->queueMutex);
        // Wait until the queue is empty AND no batch is in flight (or the pacer is stopped):
        // callers (ResizeBuffers/PreSwapChainRelease/WaitForGpuIdle) release resources the
        // pacer still uses, so giving up after a timeout would race with it.
        const auto drainStart = std::chrono::steady_clock::now();
        bool drainWarned = false;
        while (!(m_pPacer->queue.empty() && !m_pPacer->busy) && !m_pPacer->stop)
        {
            if (m_pPacer->doneCv.wait_for(lock, std::chrono::milliseconds(50)) == std::cv_status::no_timeout)
                continue;
            if (!drainWarned && std::chrono::steady_clock::now() - drainStart >= std::chrono::seconds(1))
            {
                Msg("! [DLSS-G Bridge] DrainPendingPresents: pacer still busy after 1 s, waiting (queue=%u, busy=%d).",
                    static_cast<unsigned>(m_pPacer->queue.size()), m_pPacer->busy ? 1 : 0);
                drainWarned = true;
            }
            // Callers free resources the pacer still uses: continuing past this wait would be a
            // use-after-free, so after 5 s the only safe way out is a fatal error.
            if (std::chrono::steady_clock::now() - drainStart >= std::chrono::seconds(5))
            {
                const unsigned queueSize = static_cast<unsigned>(m_pPacer->queue.size());
                const int busy = m_pPacer->busy ? 1 : 0;
                lock.unlock(); // queueMutex must be released before the fatal error
                FATAL("[DLSS-G Bridge] DrainPendingPresents: pacer did not become idle within 5 s (queue=%u, busy=%d).",
                    queueSize, busy);
            }
        }
        m_pPacer->prevRealTargetQpc = 0;
        m_pPacer->lastRealBatchId = 0;
        m_pPacer->lastRealTargetQpc = 0;
        m_pPacer->lastEvalDoneQpc = 0;
    }

    if (expedite)
    {
        m_pPacer->expedite.store(false, std::memory_order_release);
        if (m_pPacer->hWakeEvent)
            ResetEvent(m_pPacer->hWakeEvent);
    }
}

// Called at the top of the message loop, BEFORE Windows/DirectInput input is read.
void CDx11DlssGBridge::OnBeforeInputWait()
{
    m_midFrameWaitQpc = 0;

    if (!m_bActive || !m_pPacer || m_fgMode == 0 || !m_bLastFrameUsedFg)
    {
        m_frameStartQpc = QueryQpcNow();
        return;
    }

    uint64_t lastRealBatch = 0;
    int64_t lastRealTarget = 0;
    double period = 0.0;
    double work = 0.0;
    {
        // 1. The slot this frame will use must be free (pacer finished presenting it).
        std::unique_lock<std::mutex> lock(m_pPacer->queueMutex);
        const UINT targetSlot = m_nextSlotIdx;
        m_pPacer->doneCv.wait_for(lock, std::chrono::milliseconds(200), [this, targetSlot] {
            return !m_fgSlots[targetSlot].inUseByPacer || m_pPacer->stop;
        });
        lastRealBatch = m_pPacer->lastRealBatchId;
        lastRealTarget = m_pPacer->lastRealTargetQpc;
        period = m_pPacer->framePeriodQpc;
        work = m_pPacer->workQpc;
    }

    // 2. Just-in-time start: begin the frame so that it is ready right before its display slot.
    if (ps_r_dlssg_limit && lastRealBatch != 0 && lastRealTarget != 0 && period > 0.0)
    {
        const uint64_t nextBatch = m_batchCounter + 1;
        if (nextBatch > lastRealBatch)
        {
            const int64_t framesAhead = static_cast<int64_t>(nextBatch - 1 - lastRealBatch);
            if (framesAhead <= 3)
            {
                const int64_t periodQ = static_cast<int64_t>(period + 0.5);
                const int64_t interpDue = lastRealTarget + periodQ / 2 + framesAhead * periodQ;
                const float marginMs = std::clamp(ps_r_dlssg_latency_margin, 0.0f, 20.0f);
                const int64_t marginQ = static_cast<int64_t>(static_cast<double>(m_qpcFreq) * marginMs / 1000.0);
                const int64_t startTarget = interpDue - static_cast<int64_t>(work) - marginQ;
                const int64_t now = QueryQpcNow();
                if (startTarget > now && (startTarget - now) < m_qpcFreq / 10)
                {
                    PrecisionWaitUntilQpc(m_hMainWaitTimer, nullptr, startTarget);
                }
            }
        }
    }

    m_frameStartQpc = QueryQpcNow();
}

void CDx11DlssGBridge::OnFrameEndWait()
{
    // Non-blocking: pacing happens in OnBeforeInputWait (frame start) and on the pacer thread
}

// Render thread only (immediate context). Called right before D3D11 writes the shared backbuffer
// or the shared Depth/MVecs: inserts the deferred GPU wait for the previous DLSSG evaluation.
void CDx11DlssGBridge::BeforeBackbufferWrite()
{
    if (m_pendingD3D11WaitFence == 0 || !m_pContext11_4 || !m_pWorkFence11)
        return;

    CheckFenceHr(m_pContext11_4->Wait(m_pWorkFence11, m_pendingD3D11WaitFence), "Context11.Wait(pendingWork)");
    m_pendingD3D11WaitFence = 0;
}

// ------------------------------------------------------------------------------------------------
// Init
// ------------------------------------------------------------------------------------------------

bool CDx11DlssGBridge::InitDepthConvertShader()
{
    if (m_pDepthConvertCS11)
        return true;

    static const char* kDepthCsHlsl =
        "Texture2D<float> SrcDepth : register(t0);\n"
        "RWTexture2D<float> DstDepth : register(u0);\n"
        "[numthreads(8, 8, 1)]\n"
        "void main(uint3 dtid : SV_DispatchThreadID)\n"
        "{\n"
        "    uint w, h;\n"
        "    DstDepth.GetDimensions(w, h);\n"
        "    if (dtid.x < w && dtid.y < h)\n"
        "    {\n"
        "        DstDepth[dtid.xy] = SrcDepth.Load(int3(dtid.xy, 0));\n"
        "    }\n"
        "}\n";

    ID3DBlob* pCsBlob = nullptr;
    ID3DBlob* pErrBlob = nullptr;
    const HRESULT hr = r5_shader::compile(
        kDepthCsHlsl,
        std::strlen(kDepthCsHlsl),
        "DlssGDepthConvertCS",
        nullptr,
        nullptr,
        "main",
        "cs_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,
        0,
        &pCsBlob,
        &pErrBlob);

    if (FAILED(hr) || !pCsBlob)
    {
        if (pErrBlob)
        {
            Msg("!![DLSS-G Bridge] Depth CS compile error: %s", static_cast<const char*>(pErrBlob->GetBufferPointer()));
        }
        SafeReleaseCom(pErrBlob);
        SafeReleaseCom(pCsBlob);
        return false;
    }
    SafeReleaseCom(pErrBlob);

    const HRESULT hrCreate = m_pDevice11->CreateComputeShader(
        pCsBlob->GetBufferPointer(), pCsBlob->GetBufferSize(), nullptr, &m_pDepthConvertCS11);
    SafeReleaseCom(pCsBlob);

    if (FAILED(hrCreate) || !m_pDepthConvertCS11)
    {
        Msg("!![DLSS-G Bridge] CreateComputeShader(DepthConvert) failed (hr=0x%08X).", static_cast<unsigned int>(hrCreate));
        return false;
    }

    return true;
}

bool CDx11DlssGBridge::CreateSharedFence(ID3D12Fence** ppFence12, HANDLE* pHandle, ID3D11Fence** ppFence11)
{
    HRESULT hr = m_pDevice12->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(ppFence12));
    if (FAILED(hr) || !*ppFence12)
        return false;

    hr = m_pDevice12->CreateSharedHandle(*ppFence12, nullptr, GENERIC_ALL, nullptr, pHandle);
    if (FAILED(hr) || !*pHandle)
        return false;

    hr = m_pDevice11_5->OpenSharedFence(*pHandle, IID_PPV_ARGS(ppFence11));
    if (FAILED(hr) || !*ppFence11)
        return false;

    return true;
}

bool CDx11DlssGBridge::InitDevice(IDXGIAdapter1* pAdapter, ID3D11Device* pDevice11, ID3D11DeviceContext* pImmCtx11)
{
    Destroy();

    if (strstr(Core.Params, "-nodlssg"))
    {
        Msg("* [DLSS-G Bridge] Disabled via -nodlssg switch (using native D3D11 SwapChain).");
        return false;
    }

    if (!pAdapter || !pDevice11 || !pImmCtx11)
    {
        Msg("!![DLSS-G Bridge] InitDevice received null adapter/device/context.");
        return false;
    }

    if (timeBeginPeriod(1) == TIMERR_NOERROR)
    {
        m_bTimerPeriodActive = true;
    }

    LARGE_INTEGER freq{};
    QueryPerformanceFrequency(&freq);
    m_qpcFreq = std::max<int64_t>(freq.QuadPart, 1ll);
    m_frameStartQpc = 0;
    m_midFrameWaitQpc = 0;

    m_hMainWaitTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!m_hMainWaitTimer)
    {
        m_hMainWaitTimer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    }

    m_pDevice11 = pDevice11;
    m_pImmCtx11 = pImmCtx11;

    HRESULT hr = pDevice11->QueryInterface(IID_PPV_ARGS(&m_pDevice11_5));
    if (FAILED(hr) || !m_pDevice11_5)
    {
        Msg("!![DLSS-G Bridge] Failed to query ID3D11Device5 (hr=0x%08X).", static_cast<unsigned int>(hr));
        Destroy();
        return false;
    }

    hr = pImmCtx11->QueryInterface(IID_PPV_ARGS(&m_pContext11_4));
    if (FAILED(hr) || !m_pContext11_4)
    {
        Msg("!![DLSS-G Bridge] Failed to query ID3D11DeviceContext4 (hr=0x%08X).", static_cast<unsigned int>(hr));
        Destroy();
        return false;
    }

    if (!InitDepthConvertShader())
    {
        Destroy();
        return false;
    }

    if (strstr(Core.Params, "-dx12dbg"))
    {
        ID3D12Debug* pDebug12 = nullptr;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&pDebug12))) && pDebug12)
        {
            pDebug12->EnableDebugLayer();
            SafeReleaseCom(pDebug12);
            Msg("* [DLSS-G Bridge] D3D12 Debug Layer enabled (-dx12dbg).");
        }
    }

    hr = D3D12CreateDevice(pAdapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&m_pDevice12));
    if (FAILED(hr) || !m_pDevice12)
    {
        Msg("!![DLSS-G Bridge] D3D12CreateDevice(FL_12_0) failed (hr=0x%08X).", static_cast<unsigned int>(hr));
        Destroy();
        return false;
    }

    DXGI_ADAPTER_DESC1 adapterDesc{};
    pAdapter->GetDesc1(&adapterDesc);
    const LUID d3d12Luid = m_pDevice12->GetAdapterLuid();
    if (d3d12Luid.LowPart != adapterDesc.AdapterLuid.LowPart || d3d12Luid.HighPart != adapterDesc.AdapterLuid.HighPart)
    {
        Msg("!![DLSS-G Bridge] Adapter LUID mismatch between D3D11 and D3D12!");
        Destroy();
        return false;
    }

    // PRESENT queue (swapchain): high priority so frame copies + Present are never stuck behind work.
    D3D12_COMMAND_QUEUE_DESC qDesc{};
    qDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    qDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
    qDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    qDesc.NodeMask = 0;

    hr = m_pDevice12->CreateCommandQueue(&qDesc, IID_PPV_ARGS(&m_pPresentQueue12));
    if (FAILED(hr) || !m_pPresentQueue12)
    {
        qDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
        hr = m_pDevice12->CreateCommandQueue(&qDesc, IID_PPV_ARGS(&m_pPresentQueue12));
        if (FAILED(hr) || !m_pPresentQueue12)
        {
            Msg("!![DLSS-G Bridge] CreateCommandQueue(PRESENT) failed (hr=0x%08X).", static_cast<unsigned int>(hr));
            Destroy();
            return false;
        }
    }

    // WORK queue: GPU waits for D3D11 + DLSSG evaluation.
    qDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    hr = m_pDevice12->CreateCommandQueue(&qDesc, IID_PPV_ARGS(&m_pWorkQueue12));
    if (FAILED(hr) || !m_pWorkQueue12)
    {
        Msg("!![DLSS-G Bridge] CreateCommandQueue(WORK) failed (hr=0x%08X).", static_cast<unsigned int>(hr));
        Destroy();
        return false;
    }

    if (!CreateSharedFence(&m_pFence11To12_12, &m_hFence11To12, &m_pFence11To12_11) ||
        !CreateSharedFence(&m_pWorkFence12, &m_hWorkFence, &m_pWorkFence11) ||
        !CreateSharedFence(&m_pPresentFence12, &m_hPresentFence, &m_pPresentFence11))
    {
        Msg("!![DLSS-G Bridge] Shared fence creation failed.");
        Destroy();
        return false;
    }

    m_hWorkFenceEventMain = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    m_hPresentFenceEventAlloc = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    m_hPresentFenceEventMain = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_hWorkFenceEventMain || !m_hPresentFenceEventAlloc || !m_hPresentFenceEventMain)
    {
        Destroy();
        return false;
    }

    m_pPacer = new PacerState();
    m_pPacer->hTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!m_pPacer->hTimer)
    {
        m_pPacer->hTimer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    }
    m_pPacer->hWakeEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr); // manual reset (expedite)
    m_pPacer->hEvalEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    m_pPacer->worker = std::thread(&CDx11DlssGBridge::PacerThreadMain, this);

    Msg("* [DLSS-G Bridge] v2 initialized: D3D11.4 <-> D3D12 interop, PRESENT + WORK queues, GPU LUID [%08lX:%08X]",
        d3d12Luid.HighPart, static_cast<unsigned int>(d3d12Luid.LowPart));
    return true;
}

bool CDx11DlssGBridge::CreateSwapChain(
    IDXGIFactory2* pFactory2,
    HWND hWnd,
    const DXGI_SWAP_CHAIN_DESC1& baseDesc,
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC& fsDesc,
    IDXGISwapChain2** ppOutSwapChain,
    DXGI_SWAP_CHAIN_DESC* pOutChainDesc)
{
    if (!pFactory2 || !m_pPresentQueue12 || !ppOutSwapChain || !pOutChainDesc)
        return false;

    *ppOutSwapChain = nullptr;
    m_hWnd = hWnd;

    UpdateMonitorRefreshRate();

    BOOL tearingSupported = FALSE;
    IDXGIFactory5* pFactory5 = nullptr;
    if (SUCCEEDED(pFactory2->QueryInterface(IID_PPV_ARGS(&pFactory5))) && pFactory5)
    {
        if (FAILED(pFactory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearingSupported, sizeof(tearingSupported))))
            tearingSupported = FALSE;
        SafeReleaseCom(pFactory5);
    }

    DXGI_SWAP_CHAIN_DESC1 scDesc = baseDesc;
    if (scDesc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD && scDesc.BufferCount < 4)
        scDesc.BufferCount = 4;

    if (!tearingSupported)
        scDesc.Flags &= ~DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;

    m_bAllowTearing = (scDesc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0;
    m_swapChainFlags = scDesc.Flags;

    IDXGISwapChain1* pSwapChain1 = nullptr;
    HRESULT hr = [&] {
        r5_audit::SwapchainScope swapchainCall;
        return pFactory2->CreateSwapChainForHwnd(m_pPresentQueue12, hWnd, &scDesc, &fsDesc, nullptr, &pSwapChain1);
    }();
    if (FAILED(hr) || !pSwapChain1)
    {
        Msg("!![DLSS-G Bridge] CreateSwapChainForHwnd(D3D12 PRESENT queue) failed (hr=0x%08X).", static_cast<unsigned int>(hr));
        return false;
    }

    hr = pSwapChain1->GetDesc(pOutChainDesc);
    if (FAILED(hr))
    {
        SafeReleaseCom(pSwapChain1);
        return false;
    }

    hr = pSwapChain1->QueryInterface(IID_PPV_ARGS(&m_pSwapChain3));
    if (FAILED(hr) || !m_pSwapChain3)
    {
        SafeReleaseCom(pSwapChain1);
        return false;
    }

    hr = pSwapChain1->QueryInterface(IID_PPV_ARGS(ppOutSwapChain));
    SafeReleaseCom(pSwapChain1);
    if (FAILED(hr) || !(*ppOutSwapChain))
    {
        SafeReleaseCom(m_pSwapChain3);
        return false;
    }

    (*ppOutSwapChain)->SetMaximumFrameLatency(2);
    m_hWaitableLatencyObj = (*ppOutSwapChain)->GetFrameLatencyWaitableObject();

    if (!AcquireSwapChainBuffersAndCreateProxy())
    {
        SafeCloseKernelHandle(m_hWaitableLatencyObj);
        SafeReleaseCom(*ppOutSwapChain);
        SafeReleaseCom(m_pSwapChain3);
        return false;
    }

    m_ngxDlssG.Initialize(m_pDevice12);

    if (!m_ngxDlssG.IsSupported() && !strstr(Core.Params, "-forcedlssgbridge"))
    {
        Msg("* [DLSS-G Bridge] Frame generation not supported on this GPU, using native D3D11 path.");
        SafeCloseKernelHandle(m_hWaitableLatencyObj);
        SafeReleaseCom(*ppOutSwapChain);
        SafeReleaseCom(m_pSwapChain3);
        return false; // caller runs Destroy(), which releases the rest (incl. pacer thread)
    }

    m_bActive = true;
    m_bForceResetNextEval = true;
    m_bRecreateFeatureRequested = true;
    Msg("* [DLSS-G Bridge] D3D12 SwapChain active (Tearing=%d, Buffers=%u, Format=%d, DLSSG_Ready=%d).",
        m_bAllowTearing ? 1 : 0, m_bufferCount, static_cast<int>(m_backbufferFormat), m_ngxDlssG.IsSupported() ? 1 : 0);
    return true;
}

bool CDx11DlssGBridge::AcquireSwapChainBuffersAndCreateProxy()
{
    if (!m_pSwapChain3 || !m_pDevice12 || !m_pDevice11)
        return false;

    DXGI_SWAP_CHAIN_DESC1 scDesc1{};
    HRESULT hr = m_pSwapChain3->GetDesc1(&scDesc1);
    if (FAILED(hr))
        return false;

    m_bufferCount = std::min<UINT>(scDesc1.BufferCount, MAX_SWAPCHAIN_BUFFERS);
    if (m_bufferCount == 0)
        return false;

    for (UINT i = 0; i < m_bufferCount; ++i)
    {
        hr = m_pSwapChain3->GetBuffer(i, IID_PPV_ARGS(&m_swapChainBuffers12[i]));
        if (FAILED(hr) || !m_swapChainBuffers12[i])
        {
            ReleaseSwapChainBuffersAndProxy();
            return false;
        }
    }

    for (UINT i = 0; i < NUM_WORK_ALLOCATORS; ++i)
    {
        m_workAllocFenceValues[i] = 0;
        if (!m_workAllocators12[i])
        {
            hr = m_pDevice12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_workAllocators12[i]));
            if (FAILED(hr) || !m_workAllocators12[i])
            {
                ReleaseSwapChainBuffersAndProxy();
                return false;
            }
        }
    }

    if (!m_pWorkCmdList12)
    {
        hr = m_pDevice12->CreateCommandList(
            0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_workAllocators12[0], nullptr, IID_PPV_ARGS(&m_pWorkCmdList12));
        if (FAILED(hr) || !m_pWorkCmdList12)
        {
            ReleaseSwapChainBuffersAndProxy();
            return false;
        }
        m_pWorkCmdList12->Close();
    }

    for (UINT i = 0; i < NUM_PRESENT_ALLOCATORS; ++i)
    {
        m_presentAllocFenceValues[i] = 0;
        if (!m_presentAllocators12[i])
        {
            hr = m_pDevice12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_presentAllocators12[i]));
            if (FAILED(hr) || !m_presentAllocators12[i])
            {
                ReleaseSwapChainBuffersAndProxy();
                return false;
            }
        }
    }

    if (!m_pPresentCmdList12)
    {
        hr = m_pDevice12->CreateCommandList(
            0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_presentAllocators12[0], nullptr, IID_PPV_ARGS(&m_pPresentCmdList12));
        if (FAILED(hr) || !m_pPresentCmdList12)
        {
            ReleaseSwapChainBuffersAndProxy();
            return false;
        }
        m_pPresentCmdList12->Close();
    }

    const D3D12_RESOURCE_DESC actualBufDesc = m_swapChainBuffers12[0]->GetDesc();
    m_backbufferFormat = actualBufDesc.Format;
    m_proxyWidth = static_cast<UINT>(actualBufDesc.Width);
    m_proxyHeight = actualBufDesc.Height;

    D3D11_TEXTURE2D_DESC proxyDesc{};
    proxyDesc.Width = m_proxyWidth;
    proxyDesc.Height = m_proxyHeight;
    proxyDesc.MipLevels = 1;
    proxyDesc.ArraySize = 1;
    proxyDesc.Format = actualBufDesc.Format;
    proxyDesc.SampleDesc.Count = 1;
    proxyDesc.Usage = D3D11_USAGE_DEFAULT;
    proxyDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    proxyDesc.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED;

    hr = m_pDevice11->CreateTexture2D(&proxyDesc, nullptr, &m_pSharedBackbuffer11);
    if (FAILED(hr) || !m_pSharedBackbuffer11)
    {
        ReleaseSwapChainBuffersAndProxy();
        return false;
    }

    IDXGIResource1* pDxgiRes1 = nullptr;
    hr = m_pSharedBackbuffer11->QueryInterface(IID_PPV_ARGS(&pDxgiRes1));
    if (FAILED(hr) || !pDxgiRes1)
    {
        ReleaseSwapChainBuffersAndProxy();
        return false;
    }

    hr = pDxgiRes1->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &m_hSharedBackbuffer);
    SafeReleaseCom(pDxgiRes1);
    if (FAILED(hr) || !m_hSharedBackbuffer)
    {
        ReleaseSwapChainBuffersAndProxy();
        return false;
    }

    hr = m_pDevice12->OpenSharedHandle(m_hSharedBackbuffer, IID_PPV_ARGS(&m_pSharedBackbuffer12));
    if (FAILED(hr) || !m_pSharedBackbuffer12)
    {
        ReleaseSwapChainBuffersAndProxy();
        return false;
    }

    D3D12_HEAP_PROPERTIES defaultHeap{};
    defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    defaultHeap.CreationNodeMask = 1;
    defaultHeap.VisibleNodeMask = 1;

    D3D12_RESOURCE_DESC colorDesc12{};
    colorDesc12.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    colorDesc12.Width = actualBufDesc.Width;
    colorDesc12.Height = actualBufDesc.Height;
    colorDesc12.DepthOrArraySize = 1;
    colorDesc12.MipLevels = 1;
    colorDesc12.Format = actualBufDesc.Format;
    colorDesc12.SampleDesc.Count = 1;
    colorDesc12.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    colorDesc12.Flags = D3D12_RESOURCE_FLAG_NONE;

    hr = m_pDevice12->CreateCommittedResource(
        &defaultHeap, D3D12_HEAP_FLAG_NONE, &colorDesc12, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&m_pDlssgHudless12));
    if (FAILED(hr) || !m_pDlssgHudless12)
    {
        ReleaseSwapChainBuffersAndProxy();
        return false;
    }

    D3D12_RESOURCE_DESC interpDesc12 = colorDesc12;
    interpDesc12.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

    for (UINT s = 0; s < NUM_FG_SLOTS; ++s)
    {
        m_fgSlots[s].presentDoneFenceValue = 0;
        m_fgSlots[s].inUseByPacer = false;

        hr = m_pDevice12->CreateCommittedResource(
            &defaultHeap, D3D12_HEAP_FLAG_NONE, &colorDesc12, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&m_fgSlots[s].pReal));
        if (FAILED(hr) || !m_fgSlots[s].pReal)
        {
            ReleaseSwapChainBuffersAndProxy();
            return false;
        }

        hr = m_pDevice12->CreateCommittedResource(
            &defaultHeap, D3D12_HEAP_FLAG_NONE, &interpDesc12, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&m_fgSlots[s].pInterp));
        if (FAILED(hr) || !m_fgSlots[s].pInterp)
        {
            ReleaseSwapChainBuffersAndProxy();
            return false;
        }
    }

    m_nextSlotIdx = 0;
    Msg("* [DLSS-G Bridge] Display targets ready: %ux%u (DXGI_FORMAT=%d, SwapChainBuffers=%u)",
        proxyDesc.Width, proxyDesc.Height, static_cast<int>(proxyDesc.Format), m_bufferCount);
    return true;
}

void CDx11DlssGBridge::ReleaseSwapChainBuffersAndProxy()
{
    ReleaseReShadeResources();

    for (UINT s = 0; s < NUM_FG_SLOTS; ++s)
    {
        SafeReleaseCom(m_fgSlots[s].pInterp);
        SafeReleaseCom(m_fgSlots[s].pReal);
        m_fgSlots[s].presentDoneFenceValue = 0;
        m_fgSlots[s].inUseByPacer = false;
    }
    m_nextSlotIdx = 0;

    SafeReleaseCom(m_pDlssgHudless12);

    SafeReleaseCom(m_pSharedBackbuffer12);
    SafeCloseKernelHandle(m_hSharedBackbuffer);
    SafeReleaseCom(m_pSharedBackbuffer11);

    for (UINT i = 0; i < MAX_SWAPCHAIN_BUFFERS; ++i)
    {
        SafeReleaseCom(m_swapChainBuffers12[i]);
    }
    for (UINT i = 0; i < NUM_WORK_ALLOCATORS; ++i)
    {
        m_workAllocFenceValues[i] = 0;
    }
    for (UINT i = 0; i < NUM_PRESENT_ALLOCATORS; ++i)
    {
        m_presentAllocFenceValues[i] = 0;
    }
    m_bufferCount = 0;
    m_proxyWidth = 0;
    m_proxyHeight = 0;
}

// ------------------------------------------------------------------------------------------------
// Scene inputs (Depth + MVecs), unchanged from v1
// ------------------------------------------------------------------------------------------------

bool CDx11DlssGBridge::EnsureSharedSceneBuffers(UINT renderW, UINT renderH, DXGI_FORMAT srcDepthFormat)
{
    if (renderW == 0 || renderH == 0 || !m_pDevice11 || !m_pDevice12)
        return false;

    const DXGI_FORMAT typelessDepthFmt = GetDepthTypelessFormat(srcDepthFormat);
    if (m_pSharedDepth12 &&
        m_pSharedMVecs12 &&
        m_pDepthInputSRV11 &&
        m_pDepthScratchUAV11 &&
        m_sharedRenderW == renderW &&
        m_sharedRenderH == renderH &&
        m_depthInputFormat == typelessDepthFmt)
    {
        return true;
    }

    WaitForGpuIdle();
    ReleaseSharedSceneBuffers();

    D3D11_TEXTURE2D_DESC depthInDesc{};
    depthInDesc.Width = renderW;
    depthInDesc.Height = renderH;
    depthInDesc.MipLevels = 1;
    depthInDesc.ArraySize = 1;
    depthInDesc.Format = typelessDepthFmt;
    depthInDesc.SampleDesc.Count = 1;
    depthInDesc.Usage = D3D11_USAGE_DEFAULT;
    depthInDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    HRESULT hr = m_pDevice11->CreateTexture2D(&depthInDesc, nullptr, &m_pDepthInputCopy11);
    if (FAILED(hr) || !m_pDepthInputCopy11)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = GetDepthSrvFormat(srcDepthFormat);
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MostDetailedMip = 0;
    srvDesc.Texture2D.MipLevels = 1;

    hr = m_pDevice11->CreateShaderResourceView(m_pDepthInputCopy11, &srvDesc, &m_pDepthInputSRV11);
    if (FAILED(hr) || !m_pDepthInputSRV11)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    D3D11_TEXTURE2D_DESC scratchDesc{};
    scratchDesc.Width = renderW;
    scratchDesc.Height = renderH;
    scratchDesc.MipLevels = 1;
    scratchDesc.ArraySize = 1;
    scratchDesc.Format = DXGI_FORMAT_R32_FLOAT;
    scratchDesc.SampleDesc.Count = 1;
    scratchDesc.Usage = D3D11_USAGE_DEFAULT;
    scratchDesc.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;

    hr = m_pDevice11->CreateTexture2D(&scratchDesc, nullptr, &m_pDepthScratch11);
    if (FAILED(hr) || !m_pDepthScratch11)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    D3D11_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
    uavDesc.Format = DXGI_FORMAT_R32_FLOAT;
    uavDesc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
    uavDesc.Texture2D.MipSlice = 0;

    hr = m_pDevice11->CreateUnorderedAccessView(m_pDepthScratch11, &uavDesc, &m_pDepthScratchUAV11);
    if (FAILED(hr) || !m_pDepthScratchUAV11)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    D3D11_TEXTURE2D_DESC sharedDepthDesc{};
    sharedDepthDesc.Width = renderW;
    sharedDepthDesc.Height = renderH;
    sharedDepthDesc.MipLevels = 1;
    sharedDepthDesc.ArraySize = 1;
    sharedDepthDesc.Format = DXGI_FORMAT_R32_FLOAT;
    sharedDepthDesc.SampleDesc.Count = 1;
    sharedDepthDesc.Usage = D3D11_USAGE_DEFAULT;
    sharedDepthDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    sharedDepthDesc.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED;

    hr = m_pDevice11->CreateTexture2D(&sharedDepthDesc, nullptr, &m_pSharedDepth11);
    if (FAILED(hr) || !m_pSharedDepth11)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    IDXGIResource1* pDxgiDepth = nullptr;
    hr = m_pSharedDepth11->QueryInterface(IID_PPV_ARGS(&pDxgiDepth));
    if (FAILED(hr) || !pDxgiDepth)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }
    hr = pDxgiDepth->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &m_hSharedDepth);
    SafeReleaseCom(pDxgiDepth);
    if (FAILED(hr) || !m_hSharedDepth)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    hr = m_pDevice12->OpenSharedHandle(m_hSharedDepth, IID_PPV_ARGS(&m_pSharedDepth12));
    if (FAILED(hr) || !m_pSharedDepth12)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    D3D11_TEXTURE2D_DESC sharedMvDesc = sharedDepthDesc;
    sharedMvDesc.Format = DXGI_FORMAT_R16G16_FLOAT;

    hr = m_pDevice11->CreateTexture2D(&sharedMvDesc, nullptr, &m_pSharedMVecs11);
    if (FAILED(hr) || !m_pSharedMVecs11)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    IDXGIResource1* pDxgiMv = nullptr;
    hr = m_pSharedMVecs11->QueryInterface(IID_PPV_ARGS(&pDxgiMv));
    if (FAILED(hr) || !pDxgiMv)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }
    hr = pDxgiMv->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &m_hSharedMVecs);
    SafeReleaseCom(pDxgiMv);
    if (FAILED(hr) || !m_hSharedMVecs)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    hr = m_pDevice12->OpenSharedHandle(m_hSharedMVecs, IID_PPV_ARGS(&m_pSharedMVecs12));
    if (FAILED(hr) || !m_pSharedMVecs12)
    {
        ReleaseSharedSceneBuffers();
        return false;
    }

    m_sharedRenderW = renderW;
    m_sharedRenderH = renderH;
    m_depthInputFormat = typelessDepthFmt;
    m_bForceResetNextEval = true;

    Msg("* [DLSS-G Bridge] Shared Depth (R32F) + MVecs (RG16F) ready: %ux%u", renderW, renderH);
    return true;
}

void CDx11DlssGBridge::ReleaseSharedSceneBuffers()
{
    SafeReleaseCom(m_pSharedMVecs12);
    SafeCloseKernelHandle(m_hSharedMVecs);
    SafeReleaseCom(m_pSharedMVecs11);

    SafeReleaseCom(m_pSharedDepth12);
    SafeCloseKernelHandle(m_hSharedDepth);
    SafeReleaseCom(m_pSharedDepth11);

    SafeReleaseCom(m_pDepthScratchUAV11);
    SafeReleaseCom(m_pDepthScratch11);

    SafeReleaseCom(m_pDepthInputSRV11);
    SafeReleaseCom(m_pDepthInputCopy11);

    m_sharedRenderW = 0;
    m_sharedRenderH = 0;
    m_depthInputFormat = DXGI_FORMAT_UNKNOWN;
}

bool CDx11DlssGBridge::CaptureSceneInputs(
    ID3D11Texture2D* pDepthTex11,
    ID3D11Texture2D* pVelocityTex11,
    const DlssGCameraData& camData)
{
    if (!m_bActive || !pDepthTex11 || !pVelocityTex11 || !m_pImmCtx11 || !m_pDepthConvertCS11)
        return false;

    if (m_fgMode == 0 || !m_ngxDlssG.IsSupported())
        return false;

    D3D11_TEXTURE2D_DESC depthDesc{};
    pDepthTex11->GetDesc(&depthDesc);

    D3D11_TEXTURE2D_DESC velDesc{};
    pVelocityTex11->GetDesc(&velDesc);

    if (depthDesc.Width == 0 || depthDesc.Height == 0 ||
        velDesc.Width != depthDesc.Width || velDesc.Height != depthDesc.Height)
    {
        return false;
    }

    if (!EnsureSharedSceneBuffers(depthDesc.Width, depthDesc.Height, depthDesc.Format))
        return false;

    // The previous frame's DLSSG evaluation reads shared Depth/MVecs: D3D11 waits for it here at the latest
    BeforeBackbufferWrite();

    m_pImmCtx11->CopyResource(m_pSharedMVecs11, pVelocityTex11);
    m_pImmCtx11->CopyResource(m_pDepthInputCopy11, pDepthTex11);

    ID3D11ComputeShader* pPrevCS = nullptr;
    ID3D11ShaderResourceView* pPrevSRV = nullptr;
    ID3D11UnorderedAccessView* pPrevUAV = nullptr;
    m_pImmCtx11->CSGetShader(&pPrevCS, nullptr, nullptr);
    m_pImmCtx11->CSGetShaderResources(0, 1, &pPrevSRV);
    m_pImmCtx11->CSGetUnorderedAccessViews(0, 1, &pPrevUAV);

    m_pImmCtx11->CSSetShader(m_pDepthConvertCS11, nullptr, 0);
    m_pImmCtx11->CSSetShaderResources(0, 1, &m_pDepthInputSRV11);
    m_pImmCtx11->CSSetUnorderedAccessViews(0, 1, &m_pDepthScratchUAV11, nullptr);

    const UINT groupsX = (depthDesc.Width + 7u) / 8u;
    const UINT groupsY = (depthDesc.Height + 7u) / 8u;
    m_pImmCtx11->Dispatch(groupsX, groupsY, 1u);

    ID3D11ShaderResourceView* nullSRV = nullptr;
    ID3D11UnorderedAccessView* nullUAV = nullptr;
    m_pImmCtx11->CSSetUnorderedAccessViews(0, 1, &nullUAV, nullptr);
    m_pImmCtx11->CSSetShaderResources(0, 1, &nullSRV);

    m_pImmCtx11->CopyResource(m_pSharedDepth11, m_pDepthScratch11);

    m_pImmCtx11->CSSetShader(pPrevCS, nullptr, 0);
    if (pPrevSRV)
        m_pImmCtx11->CSSetShaderResources(0, 1, &pPrevSRV);
    if (pPrevUAV)
        m_pImmCtx11->CSSetUnorderedAccessViews(0, 1, &pPrevUAV, nullptr);

    SafeReleaseCom(pPrevUAV);
    SafeReleaseCom(pPrevSRV);
    SafeReleaseCom(pPrevCS);

    m_capturedCamera = camData;
    m_capturedCamera.renderWidth = depthDesc.Width;
    m_capturedCamera.renderHeight = depthDesc.Height;
    m_bSceneInputsValidThisFrame = true;
    return true;
}

// ------------------------------------------------------------------------------------------------
// ReShade (mid-frame HDR ITM on a swapchain buffer of the PRESENT queue)
// ------------------------------------------------------------------------------------------------

void CDx11DlssGBridge::OnInitReShadeRuntime(reshade::api::effect_runtime* runtime)
{
    if (!runtime)
        return;

    if (m_hWnd && runtime->get_hwnd() && runtime->get_hwnd() != static_cast<void*>(m_hWnd))
        return;

    // init_effect_runtime can fire on the pacer thread (inside PresentTextureLocked) or on a
    // thread already inside Present()/render_effects() with presentMutex held - do not lock it
    // again there, it is not recursive.
    if (!m_pPacer || m_pPacer->worker.get_id() == std::this_thread::get_id() || t_presentMutexDepth > 0)
    {
        if (m_pActiveReShadeRuntime != runtime)
        {
            ReleaseReShadeResources();
            m_pActiveReShadeRuntime = runtime;
        }
        return;
    }

    std::lock_guard<std::mutex> presentLock(m_pPacer->presentMutex);
    if (m_pActiveReShadeRuntime != runtime)
    {
        ReleaseReShadeResources();
        m_pActiveReShadeRuntime = runtime;
    }
}

void CDx11DlssGBridge::OnDestroyReShadeRuntime(reshade::api::effect_runtime* runtime)
{
    if (!runtime || m_pActiveReShadeRuntime != runtime)
        return;

    // destroy_effect_runtime can fire on the pacer thread (inside PresentTextureLocked, with
    // presentMutex held by that thread) or on a thread already inside Present()/render_effects().
    // There WaitForGpuIdle must not run: DrainPendingPresents would wait for the pacer itself
    // and its presentMutex lock would self-deadlock. Wait for the queues directly instead.
    if (!m_pPacer || m_pPacer->worker.get_id() == std::this_thread::get_id() || t_presentMutexDepth > 0)
    {
        SpinWaitFence(m_pWorkFence12, m_workFenceValue);
        SpinWaitFence(m_pPresentFence12, m_presentFenceValue);
        ReleaseReShadeResources();
        m_pActiveReShadeRuntime = nullptr;
        return;
    }

    // Other threads: let the pacer finish everything first, then swap the state under presentMutex.
    WaitForGpuIdle();
    std::lock_guard<std::mutex> presentLock(m_pPacer->presentMutex);
    if (m_pActiveReShadeRuntime == runtime)
    {
        ReleaseReShadeResources();
        m_pActiveReShadeRuntime = nullptr;
    }
}

void CDx11DlssGBridge::SetEffectsState(reshade::api::effect_runtime* runtime, bool state)
{
    if (!m_pPacer || !runtime)
        return;

    // set_effects_state races with the pacer's ReShade present inside presentMutex; take it too.
    std::lock_guard<std::mutex> presentLock(m_pPacer->presentMutex);
    runtime->set_effects_state(state);
}

void CDx11DlssGBridge::ReleaseReShadeResources()
{
    if (m_pPacer)
    {
        if (m_bReShadeResourcesValid && m_pActiveReShadeRuntime)
        {
            reshade::api::device* dev = m_pActiveReShadeRuntime->get_device();
            if (dev)
            {
                for (UINT i = 0; i < MAX_SWAPCHAIN_BUFFERS; ++i)
                {
                    if (m_pPacer->reshadeRtvHandles[i] != 0)
                    {
                        dev->destroy_resource_view(reshade::api::resource_view{m_pPacer->reshadeRtvHandles[i]});
                        m_pPacer->reshadeRtvHandles[i] = 0;
                    }
                    if (m_pPacer->reshadeRtvSrgbHandles[i] != 0)
                    {
                        dev->destroy_resource_view(reshade::api::resource_view{m_pPacer->reshadeRtvSrgbHandles[i]});
                        m_pPacer->reshadeRtvSrgbHandles[i] = 0;
                    }
                }
            }
        }
        else
        {
            for (UINT i = 0; i < MAX_SWAPCHAIN_BUFFERS; ++i)
            {
                m_pPacer->reshadeRtvHandles[i] = 0;
                m_pPacer->reshadeRtvSrgbHandles[i] = 0;
            }
        }
    }

    m_bReShadeResourcesValid = false;
}

bool CDx11DlssGBridge::EnsureReShadeResources(reshade::api::effect_runtime* runtime)
{
    if (!runtime || !m_pPacer)
        return false;

    if (m_bReShadeResourcesValid && m_pActiveReShadeRuntime == runtime)
        return true;

    ReleaseReShadeResources();
    m_pActiveReShadeRuntime = runtime;

    reshade::api::device* dev = runtime->get_device();
    if (!dev || dev->get_api() != reshade::api::device_api::d3d12)
        return false;

    const uint32_t count = std::min<uint32_t>(runtime->get_back_buffer_count(), MAX_SWAPCHAIN_BUFFERS);
    if (count == 0)
        return false;

    // RTVs directly on the swapchain buffers so ReShade keeps the HDR10 (BT.2020 PQ) permutation
    for (uint32_t i = 0; i < count; ++i)
    {
        const reshade::api::resource backRes = runtime->get_back_buffer(i);
        if (backRes.handle == 0)
        {
            ReleaseReShadeResources();
            return false;
        }

        const reshade::api::resource_desc backDesc = dev->get_resource_desc(backRes);
        const reshade::api::format fmtLinear = reshade::api::format_to_default_typed(backDesc.texture.format, 0);
        const reshade::api::format fmtSrgb = reshade::api::format_to_default_typed(backDesc.texture.format, 1);

        reshade::api::resource_view rtvLinear{0};
        reshade::api::resource_view rtvSrgb{0};

        if (!dev->create_resource_view(backRes, reshade::api::resource_usage::render_target, reshade::api::resource_view_desc(fmtLinear), &rtvLinear))
        {
            ReleaseReShadeResources();
            return false;
        }

        if (!dev->create_resource_view(backRes, reshade::api::resource_usage::render_target, reshade::api::resource_view_desc(fmtSrgb), &rtvSrgb))
        {
            rtvSrgb = rtvLinear;
        }

        m_pPacer->reshadeRtvHandles[i] = rtvLinear.handle;
        m_pPacer->reshadeRtvSrgbHandles[i] = (rtvSrgb.handle != rtvLinear.handle) ? rtvSrgb.handle : 0;
    }

    m_bReShadeResourcesValid = true;
    Msg("* [DLSS-G Bridge] Bound ReShade D3D12 SwapChain RTVs (Buffers=%u, Format=%d) for mid-frame HUDless ITM.",
        count, static_cast<int>(m_backbufferFormat));
    return true;
}

bool CDx11DlssGBridge::RenderReShadeEffectsAndCaptureHudless(reshade::api::effect_runtime* runtime)
{
    if (!m_bActive || !runtime || !m_pSwapChain3 || !m_pSharedBackbuffer12 || !m_pDlssgHudless12 || !m_pPacer)
        return false;

    if (m_hWnd && runtime->get_hwnd() && runtime->get_hwnd() != static_cast<void*>(m_hWnd))
        return false;

    uint32_t rsW = 0;
    uint32_t rsH = 0;
    runtime->get_screenshot_width_and_height(&rsW, &rsH);
    if (rsW != m_proxyWidth || rsH != m_proxyHeight)
        return false;

    // ReShade ordering rule: ReShade renders effects at most once between two Presents. The pacer
    // must have issued the last Present of the previous frame before this frame's effects run,
    // otherwise render_effects() silently does nothing and an SDR frame slips through.
    if (m_bLastFrameUsedFg && m_lastEnqueuedBatchId != 0)
    {
        const int64_t t0 = QueryQpcNow();
        {
            std::unique_lock<std::mutex> lock(m_pPacer->queueMutex);
            const bool ordered = m_pPacer->doneCv.wait_for(lock, std::chrono::milliseconds(150), [this] {
                return m_pPacer->lastRealSubmittedBatchId >= m_lastEnqueuedBatchId || m_pPacer->stop;
            });
            if (!ordered)
            {
                const int64_t now = QueryQpcNow();
                if (m_lastReShadeOrderWarnQpc == 0 || now - m_lastReShadeOrderWarnQpc >= m_qpcFreq) // rate limit: 1/s
                {
                    m_lastReShadeOrderWarnQpc = now;
                    Msg("! [DLSS-G Bridge] ReShade ordering wait timed out after 150 ms (batch %llu).",
                        static_cast<unsigned long long>(m_lastEnqueuedBatchId));
                }
            }
        }
        m_midFrameWaitQpc += QueryQpcNow() - t0;
    }

    // D3D11 finished the 3D scene (the deferred wait normally went in already, at phase_pp)
    BeforeBackbufferWrite();
    ++m_fence11Value;
    const UINT64 sceneDoneFence = m_fence11Value;
    if (FAILED(m_pContext11_4->Signal(m_pFence11To12_11, sceneDoneFence)))
        return false;
    m_pContext11_4->Flush();

    UINT64 reshadeDoneFence = 0;
    {
        std::lock_guard<std::mutex> presentLock(m_pPacer->presentMutex);

        PresentMutexScopeGuard presentMutexScope; // render_effects() re-enters via begin_effects
        if (!EnsureReShadeResources(runtime))
            return false;

        reshade::api::command_queue* rsQueue = runtime->get_command_queue();
        if (!rsQueue)
            return false;

        const uint32_t backIdx = runtime->get_current_back_buffer_index();
        if (backIdx >= MAX_SWAPCHAIN_BUFFERS || m_pPacer->reshadeRtvHandles[backIdx] == 0)
            return false;

        const reshade::api::resource backRes = runtime->get_back_buffer(backIdx);
        auto* pBackBuf12 = reinterpret_cast<ID3D12Resource*>(static_cast<uintptr_t>(backRes.handle));
        if (!pBackBuf12)
            return false;

        if (FAILED(m_pPresentQueue12->Wait(m_pFence11To12_12, sceneDoneFence)))
            return false;

        rsQueue->flush_immediate_command_list();
        reshade::api::command_list* rsCmdList = rsQueue->get_immediate_command_list();
        ID3D12GraphicsCommandList* pCmd12 = nullptr;
        if (rsCmdList != nullptr)
        {
            pCmd12 = reinterpret_cast<ID3D12GraphicsCommandList*>(static_cast<uintptr_t>(rsCmdList->get_native()));
        }
        if (!pCmd12)
            return false;

        D3D12_RESOURCE_BARRIER preFxCopy[2] = {
            MakeTransition(pBackBuf12, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST),
            MakeTransition(m_pSharedBackbuffer12, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE)};

        pCmd12->ResourceBarrier(2, preFxCopy);
        pCmd12->CopyResource(pBackBuf12, m_pSharedBackbuffer12);

        D3D12_RESOURCE_BARRIER toRtv = MakeTransition(
            pBackBuf12, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
        pCmd12->ResourceBarrier(1, &toRtv);

        const reshade::api::resource_view rtvLinear{m_pPacer->reshadeRtvHandles[backIdx]};
        const reshade::api::resource_view rtvSrgb{
            m_pPacer->reshadeRtvSrgbHandles[backIdx] != 0
                ? m_pPacer->reshadeRtvSrgbHandles[backIdx]
                : m_pPacer->reshadeRtvHandles[backIdx]};

        if (runtime->get_effects_state())
        {
            runtime->render_effects(rsCmdList, rtvLinear, rtvSrgb);
        }

        rsCmdList = rsQueue->get_immediate_command_list();
        pCmd12 = nullptr;
        if (rsCmdList != nullptr)
        {
            pCmd12 = reinterpret_cast<ID3D12GraphicsCommandList*>(static_cast<uintptr_t>(rsCmdList->get_native()));
        }
        if (!pCmd12)
            return false;

        D3D12_RESOURCE_BARRIER postFxCopy[3] = {
            MakeTransition(pBackBuf12, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE),
            MakeTransition(m_pSharedBackbuffer12, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST),
            MakeTransition(m_pDlssgHudless12, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST)};

        pCmd12->ResourceBarrier(3, postFxCopy);
        pCmd12->CopyResource(m_pDlssgHudless12, pBackBuf12);
        pCmd12->CopyResource(m_pSharedBackbuffer12, pBackBuf12);

        D3D12_RESOURCE_BARRIER restoreBarriers[3] = {
            MakeTransition(pBackBuf12, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT),
            MakeTransition(m_pSharedBackbuffer12, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON),
            MakeTransition(m_pDlssgHudless12, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON)};

        pCmd12->ResourceBarrier(3, restoreBarriers);
        rsQueue->flush_immediate_command_list();

        ++m_presentFenceValue;
        reshadeDoneFence = m_presentFenceValue;
        CheckFenceHr(m_pPresentQueue12->Signal(m_pPresentFence12, reshadeDoneFence), "PresentQueue.Signal(reshadeDone)");
    }

    CheckFenceHr(m_pContext11_4->Wait(m_pPresentFence11, reshadeDoneFence), "Context11.Wait(reshadeDone)");

    m_bHudlessCapturedThisFrame = true;
    m_bReShadeRenderedThisFrame = true;
    return true;
}

// ------------------------------------------------------------------------------------------------
// Swapchain plumbing
// ------------------------------------------------------------------------------------------------

HRESULT CDx11DlssGBridge::AcquireBackBufferD3D11(ID3D11Texture2D** ppOutSurface)
{
    if (!ppOutSurface)
        return E_POINTER;

    *ppOutSurface = nullptr;
    if (!m_bActive || !m_pSharedBackbuffer11)
        return E_FAIL;

    m_pSharedBackbuffer11->AddRef();
    *ppOutSurface = m_pSharedBackbuffer11;
    return S_OK;
}

HRESULT CDx11DlssGBridge::ResizeBuffers(UINT width, UINT height, DXGI_SWAP_CHAIN_DESC* pInOutChainDesc)
{
    if (!m_bActive || !m_pSwapChain3)
        return E_FAIL;

    const UINT safeWidth = std::max<UINT>(width, 8u);
    const UINT safeHeight = std::max<UINT>(height, 8u);

    DrainPendingPresents(true);
    WaitForGpuIdle();

    m_ngxDlssG.ReleaseFeature();
    ReleaseSharedSceneBuffers();
    ReleaseSwapChainBuffersAndProxy();

    const HRESULT hr = [&] {
        r5_audit::SwapchainScope swapchainCall;
        return m_pSwapChain3->ResizeBuffers(0, safeWidth, safeHeight, DXGI_FORMAT_UNKNOWN, m_swapChainFlags);
    }();
    if (FAILED(hr))
    {
        Msg("!![DLSS-G Bridge] ResizeBuffers(%ux%u) failed (hr=0x%08X).", safeWidth, safeHeight, static_cast<unsigned int>(hr));
        return hr;
    }

    if (pInOutChainDesc)
    {
        m_pSwapChain3->GetDesc(pInOutChainDesc);
    }

    UpdateMonitorRefreshRate();

    if (!AcquireSwapChainBuffersAndCreateProxy())
        return E_FAIL;

    m_bForceResetNextEval = true;
    m_bRecreateFeatureRequested = true;
    m_bLastFrameUsedFg = false;
    return S_OK;
}

UINT CDx11DlssGBridge::AcquireNextWorkAllocator()
{
    const UINT slot = m_workAllocCursor;
    m_workAllocCursor = (m_workAllocCursor + 1u) % NUM_WORK_ALLOCATORS;
    WaitCpuForFence(m_pWorkFence12, m_workAllocFenceValues[slot], m_hWorkFenceEventMain, INFINITE);
    return slot;
}

UINT CDx11DlssGBridge::AcquireNextPresentAllocator()
{
    const UINT slot = m_presentAllocCursor;
    m_presentAllocCursor = (m_presentAllocCursor + 1u) % NUM_PRESENT_ALLOCATORS;
    WaitCpuForFence(m_pPresentFence12, m_presentAllocFenceValues[slot], m_hPresentFenceEventAlloc, INFINITE);
    return slot;
}

HRESULT CDx11DlssGBridge::PresentTextureLocked(
    ID3D12Resource* pSrcTex12,
    UINT syncInterval,
    UINT presentFlags,
    bool suppressReShadeEffects,
    UINT64* pOutPresentFence)
{
    if (!m_pSwapChain3 || !m_pPresentQueue12 || !m_pPresentCmdList12 || !pSrcTex12)
        return E_FAIL;

    PresentMutexScopeGuard presentMutexScope; // ReShade callbacks re-enter from Present()
    const UINT allocIdx = AcquireNextPresentAllocator();

    const UINT backBufIdx = m_pSwapChain3->GetCurrentBackBufferIndex();
    ID3D12Resource* pDstBackBuffer = m_swapChainBuffers12[backBufIdx];
    ID3D12CommandAllocator* pAllocator = m_presentAllocators12[allocIdx];
    if (!pDstBackBuffer)
        return E_FAIL;

    HRESULT hr = pAllocator->Reset();
    if (FAILED(hr))
        return hr;

    hr = m_pPresentCmdList12->Reset(pAllocator, nullptr);
    if (FAILED(hr))
        return hr;

    D3D12_RESOURCE_BARRIER preCopy[2] = {
        MakeTransition(pDstBackBuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST),
        MakeTransition(pSrcTex12, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE)};

    m_pPresentCmdList12->ResourceBarrier(2, preCopy);
    m_pPresentCmdList12->CopyResource(pDstBackBuffer, pSrcTex12);

    D3D12_RESOURCE_BARRIER postCopy[2] = {
        MakeTransition(pDstBackBuffer, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT),
        MakeTransition(pSrcTex12, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON)};

    m_pPresentCmdList12->ResourceBarrier(2, postCopy);
    hr = m_pPresentCmdList12->Close();
    if (FAILED(hr))
        return hr;

    ID3D12CommandList* const ppCmdLists[] = {m_pPresentCmdList12};
    r5_audit::SubmitScope submit("dlssg_present");
    m_pPresentQueue12->ExecuteCommandLists(1, ppCmdLists);

    // ReShade already ran mid-frame: keep its on_present pass from processing this frame again.
    // (ReShade resets its "rendered this frame" flag on every Present, also with effects disabled.)
    bool restoreEffects = false;
    if (suppressReShadeEffects && m_pActiveReShadeRuntime && m_pActiveReShadeRuntime->get_effects_state())
    {
        m_pActiveReShadeRuntime->set_effects_state(false);
        restoreEffects = true;
    }

    {
        r5_audit::PresentScope presenting;
        hr = m_pSwapChain3->Present(syncInterval, presentFlags);
    }

    if (restoreEffects && m_pActiveReShadeRuntime)
    {
        m_pActiveReShadeRuntime->set_effects_state(true);
    }

    ++m_presentFenceValue;
    CheckFenceHr(m_pPresentQueue12->Signal(m_pPresentFence12, m_presentFenceValue), "PresentQueue.Signal(present)");
    m_presentAllocFenceValues[allocIdx] = m_presentFenceValue;
    if (pOutPresentFence)
        *pOutPresentFence = m_presentFenceValue;
    return hr;
}

// ------------------------------------------------------------------------------------------------
// Present (main thread)
// ------------------------------------------------------------------------------------------------

HRESULT CDx11DlssGBridge::Present(UINT syncInterval, UINT presentFlags)
{
    if (!m_bActive || !m_pSwapChain3 || !m_pPresentQueue12 || !m_pWorkQueue12 || !m_pWorkCmdList12 ||
        !m_pSharedBackbuffer12 || !m_pPacer)
        return E_FAIL;

    ++m_backbufferFrameId;

    UINT sanitizedFlags = presentFlags;
    if (syncInterval > 0 || !m_bAllowTearing)
    {
        sanitizedFlags &= ~DXGI_PRESENT_ALLOW_TEARING;
    }
    else if (sanitizedFlags & DXGI_PRESENT_ALLOW_TEARING)
    {
        BOOL bFullscreen = FALSE;
        if (SUCCEEDED(m_pSwapChain3->GetFullscreenState(&bFullscreen, nullptr)) && bFullscreen)
            sanitizedFlags &= ~DXGI_PRESENT_ALLOW_TEARING;
    }

    // D3D11 finished the final frame (with the 200-nit UI)
    BeforeBackbufferWrite(); // safety: keeps the D3D11 -> D3D12 fence chain ordered even if no hook fired
    ++m_fence11Value;
    const UINT64 finalUiFence = m_fence11Value;
    HRESULT hr = m_pContext11_4->Signal(m_pFence11To12_11, finalUiFence);
    if (FAILED(hr))
        return hr;
    m_pContext11_4->Flush();

    auto finishFrameFlags = [this]() {
        m_bHudlessCapturedThisFrame = false;
        m_bReShadeRenderedThisFrame = false;
        m_bSceneInputsValidThisFrame = false;
        m_midFrameWaitQpc = 0;
    };

    const bool replayFlash = ImmersionReplay::FlashFrame();

    // Plain (non-FG) present of the D3D11 frame on the PRESENT queue
    auto presentPassthrough = [&]() -> HRESULT {
        if (m_hWaitableLatencyObj)
            WaitForSingleObject(m_hWaitableLatencyObj, 50);

        UINT64 releaseFence = 0;
        HRESULT phr = S_OK;
        {
            std::lock_guard<std::mutex> presentLock(m_pPacer->presentMutex);
            CheckFenceHr(m_pPresentQueue12->Wait(m_pFence11To12_12, finalUiFence), "PresentQueue.Wait(finalUi)");
            phr = PresentTextureLocked(m_pSharedBackbuffer12, syncInterval, sanitizedFlags, m_bReShadeRenderedThisFrame || replayFlash, &releaseFence);
        }
        if (releaseFence)
            CheckFenceHr(m_pContext11_4->Wait(m_pPresentFence11, releaseFence), "Context11.Wait(release)");
        return phr;
    };

    const bool canRunFg =
        !replayFlash &&
        (m_fgMode > 0) &&
        m_bSceneInputsValidThisFrame &&
        m_ngxDlssG.IsSupported() &&
        (m_pSharedDepth12 != nullptr) &&
        (m_pSharedMVecs12 != nullptr);

    if (!canRunFg)
    {
        if (m_bLastFrameUsedFg)
        {
            DrainPendingPresents(false);
            m_bLastFrameUsedFg = false;
        }

        m_bForceResetNextEval = true;
        hr = presentPassthrough();
        finishFrameFlags();
        return hr;
    }

    constexpr uint32_t multiCount = 1u; // 2x
    const bool isHdr = (m_backbufferFormat == DXGI_FORMAT_R10G10B10A2_UNORM ||
                        m_backbufferFormat == DXGI_FORMAT_R16G16B16A16_FLOAT);

    const bool dimsChanged =
        (m_lastFeatDisplayW != m_proxyWidth) ||
        (m_lastFeatDisplayH != m_proxyHeight) ||
        (m_lastFeatRenderW != m_capturedCamera.renderWidth) ||
        (m_lastFeatRenderH != m_capturedCamera.renderHeight) ||
        (m_lastFeatFormat != m_backbufferFormat);

    // After a failed creation, don't retry (and stall on WaitForGpuIdle) every frame: back off
    // unless something changed that explicitly requests recreation.
    if (!m_ngxDlssG.IsFeatureCreated() && !m_bRecreateFeatureRequested && QueryQpcNow() < m_nextFeatureRetryQpc)
    {
        m_bForceResetNextEval = true;
        hr = presentPassthrough();
        finishFrameFlags();
        return hr;
    }

    // (Re)create the NGX DLSS-G feature when settings/dimensions change
    if (!m_ngxDlssG.IsFeatureCreated() || m_bRecreateFeatureRequested || dimsChanged)
    {
        DrainPendingPresents(true);
        m_bLastFrameUsedFg = false;
        WaitForGpuIdle();

        m_ngxDlssG.ReleaseFeature();
        m_bRecreateFeatureRequested = false;

        const UINT initAlloc = AcquireNextWorkAllocator();
        m_workAllocators12[initAlloc]->Reset();
        m_pWorkCmdList12->Reset(m_workAllocators12[initAlloc], nullptr);

        CheckFenceHr(m_pWorkQueue12->Wait(m_pFence11To12_12, finalUiFence), "WorkQueue.Wait(finalUi)");
        const bool created = m_ngxDlssG.EnsureFeature(
            m_pWorkCmdList12,
            m_proxyWidth,
            m_proxyHeight,
            m_capturedCamera.renderWidth,
            m_capturedCamera.renderHeight,
            m_backbufferFormat,
            multiCount,
            isHdr);

        m_pWorkCmdList12->Close();
        if (created)
        {
            ID3D12CommandList* const initLists[] = {m_pWorkCmdList12};
            r5_audit::SubmitScope submit("dlssg_init");
            m_pWorkQueue12->ExecuteCommandLists(1, initLists);
        }
        ++m_workFenceValue;
        CheckFenceHr(m_pWorkQueue12->Signal(m_pWorkFence12, m_workFenceValue), "WorkQueue.Signal(work)");
        m_workAllocFenceValues[initAlloc] = m_workFenceValue;

        if (!created)
        {
            // Exponential backoff: 1, 2, 4 ... 30 s between attempts.
            m_featureCreateFailures = std::min<uint32_t>(m_featureCreateFailures + 1u, 6u);
            const int64_t backoffSec = std::min<int64_t>(int64_t(1) << (m_featureCreateFailures - 1u), 30);
            m_nextFeatureRetryQpc = QueryQpcNow() + backoffSec * m_qpcFreq;
            Msg("! [DLSS-G Bridge] DLSS-G feature creation failed (%u in a row), next attempt in %lld s.",
                m_featureCreateFailures, static_cast<long long>(backoffSec));
            hr = presentPassthrough();
            finishFrameFlags();
            return hr;
        }

        WaitForGpuIdle();
        m_featureCreateFailures = 0;
        m_nextFeatureRetryQpc = 0;
        m_lastFeatDisplayW = m_proxyWidth;
        m_lastFeatDisplayH = m_proxyHeight;
        m_lastFeatRenderW = m_capturedCamera.renderWidth;
        m_lastFeatRenderH = m_capturedCamera.renderHeight;
        m_lastFeatFormat = m_backbufferFormat;
        m_bForceResetNextEval = true;
    }

    // At most one DLSSG evaluation in flight (keeps the GPU queue short when GPU-bound)
    if (m_lastEvalDoneFence != 0)
        WaitCpuForFence(m_pWorkFence12, m_lastEvalDoneFence, m_hWorkFenceEventMain, 100);

    // Target slot must be free (normally already ensured in OnBeforeInputWait)
    const UINT slotIdx = m_nextSlotIdx;
    UINT64 slotFreeFence = 0;
    bool slotFree = true;
    {
        std::unique_lock<std::mutex> lock(m_pPacer->queueMutex);
        m_pPacer->doneCv.wait_for(lock, std::chrono::milliseconds(250), [this, slotIdx] {
            return !m_fgSlots[slotIdx].inUseByPacer || m_pPacer->stop;
        });
        slotFreeFence = m_fgSlots[slotIdx].presentDoneFenceValue;
        // Check the wait result: if the pacer still owns the slot, this frame must not use it.
        slotFree = !m_fgSlots[slotIdx].inUseByPacer;
    }
    if (!slotFree)
    {
        // The pacer still owns the target slot (its wait timed out): never reuse a slot it may
        // still be copying out of. Drain the pacer (waits until it is idle, so the slot is released
        // and queued frames keep their order), then continue normally.
        Msg("! [DLSS-G Bridge] FG slot %u still owned by the pacer after 250 ms, draining.", slotIdx);
        DrainPendingPresents(true);
        bool stillBusy = false;
        {
            std::lock_guard<std::mutex> lock(m_pPacer->queueMutex);
            stillBusy = m_fgSlots[slotIdx].inUseByPacer;
            slotFreeFence = m_fgSlots[slotIdx].presentDoneFenceValue;
        }
        if (stillBusy) // pacer stopped
        {
            m_bForceResetNextEval = true;
            m_bLastFrameUsedFg = false;
            hr = presentPassthrough();
            finishFrameFlags();
            return hr;
        }
    }
    m_nextSlotIdx = (slotIdx + 1u) % NUM_FG_SLOTS;
    FgOutputSlot& slot = m_fgSlots[slotIdx];

    DlssGCameraData evalCam = m_capturedCamera;
    evalCam.colorBuffersHdr = isHdr;
    if (m_bForceResetNextEval)
    {
        evalCam.resetHistory = true;
        m_bForceResetNextEval = false;
    }

    const UINT evalAlloc = AcquireNextWorkAllocator();
    m_workAllocators12[evalAlloc]->Reset();
    m_pWorkCmdList12->Reset(m_workAllocators12[evalAlloc], nullptr);

    // GPU-side dependencies of this evaluation:
    //  - the pacer's last copy out of this slot (PRESENT queue)
    //  - the final D3D11 frame
    if (slotFreeFence != 0)
        CheckFenceHr(m_pWorkQueue12->Wait(m_pPresentFence12, slotFreeFence), "WorkQueue.Wait(slotFree)");
    CheckFenceHr(m_pWorkQueue12->Wait(m_pFence11To12_12, finalUiFence), "WorkQueue.Wait(finalUi)");

    ID3D12Resource* const pHudless = m_bHudlessCapturedThisFrame ? m_pDlssgHudless12 : nullptr;
    constexpr D3D12_RESOURCE_STATES kShaderReadState =
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

    D3D12_RESOURCE_BARRIER preEval[5]{};
    UINT numPre = 0;
    preEval[numPre++] = MakeTransition(m_pSharedBackbuffer12, D3D12_RESOURCE_STATE_COMMON, kShaderReadState);
    preEval[numPre++] = MakeTransition(m_pSharedDepth12, D3D12_RESOURCE_STATE_COMMON, kShaderReadState);
    preEval[numPre++] = MakeTransition(m_pSharedMVecs12, D3D12_RESOURCE_STATE_COMMON, kShaderReadState);
    if (pHudless)
        preEval[numPre++] = MakeTransition(pHudless, D3D12_RESOURCE_STATE_COMMON, kShaderReadState);
    preEval[numPre++] = MakeTransition(slot.pInterp, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    m_pWorkCmdList12->ResourceBarrier(numPre, preEval);

    // On a history reset the evaluation only primes NGX; its output is not shown.
    const bool evalOk = m_ngxDlssG.EvaluateSingleFrame(
        m_pWorkCmdList12,
        m_pSharedBackbuffer12,
        pHudless,
        m_pSharedDepth12,
        m_pSharedMVecs12,
        slot.pInterp,
        1u,
        multiCount,
        m_backbufferFrameId,
        evalCam);

    D3D12_RESOURCE_BARRIER uavBarrier{};
    uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    uavBarrier.UAV.pResource = slot.pInterp;
    m_pWorkCmdList12->ResourceBarrier(1, &uavBarrier);

    D3D12_RESOURCE_BARRIER preRealCopy[2] = {
        MakeTransition(m_pSharedBackbuffer12, kShaderReadState, D3D12_RESOURCE_STATE_COPY_SOURCE),
        MakeTransition(slot.pReal, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST)};
    m_pWorkCmdList12->ResourceBarrier(2, preRealCopy);
    m_pWorkCmdList12->CopyResource(slot.pReal, m_pSharedBackbuffer12);

    D3D12_RESOURCE_BARRIER postEval[6]{};
    UINT numPost = 0;
    postEval[numPost++] = MakeTransition(m_pSharedBackbuffer12, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    postEval[numPost++] = MakeTransition(slot.pReal, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
    postEval[numPost++] = MakeTransition(m_pSharedDepth12, kShaderReadState, D3D12_RESOURCE_STATE_COMMON);
    postEval[numPost++] = MakeTransition(m_pSharedMVecs12, kShaderReadState, D3D12_RESOURCE_STATE_COMMON);
    if (pHudless)
        postEval[numPost++] = MakeTransition(pHudless, kShaderReadState, D3D12_RESOURCE_STATE_COMMON);
    postEval[numPost++] = MakeTransition(slot.pInterp, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
    m_pWorkCmdList12->ResourceBarrier(numPost, postEval);

    m_pWorkCmdList12->Close();
    ID3D12CommandList* const evalLists[] = {m_pWorkCmdList12};
    r5_audit::SubmitScope submit("dlssg_eval");
    m_pWorkQueue12->ExecuteCommandLists(1, evalLists);

    ++m_workFenceValue;
    const UINT64 evalDoneFence = m_workFenceValue;
    CheckFenceHr(m_pWorkQueue12->Signal(m_pWorkFence12, evalDoneFence), "WorkQueue.Signal(evalDone)");
    m_workAllocFenceValues[evalAlloc] = evalDoneFence;
    m_lastEvalDoneFence = evalDoneFence;

    // D3D11 must not touch the shared backbuffer / depth / mvecs before the evaluation read them.
    // v3: the GPU-side wait is deferred to the first write into those resources in the next frame
    // (BeforeBackbufferWrite, called from u_setrt(base RT) = phase_pp). The whole 3D scene of the
    // next frame renders into engine-owned targets, so it can now overlap this evaluation.
    m_pendingD3D11WaitFence = evalDoneFence;

    QueuedBatch batch{};
    batch.slotIdx = slotIdx;
    batch.batchId = ++m_batchCounter;
    batch.evalDoneFence = evalDoneFence;
    batch.hasInterp = evalOk && !evalCam.resetHistory;
    batch.suppressReShade = m_bReShadeRenderedThisFrame;
    batch.syncInterval = syncInterval;
    batch.presentFlags = sanitizedFlags;
    batch.frameStartQpc = m_frameStartQpc;
    batch.midFrameWaitQpc = m_midFrameWaitQpc;
    batch.submitQpc = QueryQpcNow();

    {
        std::lock_guard<std::mutex> lock(m_pPacer->queueMutex);
        slot.inUseByPacer = true;
        m_pPacer->queue.push_back(batch);
        m_pPacer->busy = true;
    }
    m_pPacer->workCv.notify_one();

    m_lastEnqueuedBatchId = batch.batchId;
    m_bLastFrameUsedFg = true;
    finishFrameFlags();
    return S_OK;
}

// ------------------------------------------------------------------------------------------------
// Teardown
// ------------------------------------------------------------------------------------------------

void CDx11DlssGBridge::WaitForGpuIdle()
{
    DrainPendingPresents(true);

    if (!m_pContext11_4 || !m_pFence11To12_11 || !m_pFence11To12_12 || !m_pPacer)
        return;

    BeforeBackbufferWrite();

    ++m_fence11Value;
    const UINT64 d3d11Done = m_fence11Value;
    if (FAILED(m_pContext11_4->Signal(m_pFence11To12_11, d3d11Done)))
        return;
    m_pContext11_4->Flush();

    if (m_pWorkQueue12 && m_pWorkFence12)
    {
        CheckFenceHr(m_pWorkQueue12->Wait(m_pFence11To12_12, d3d11Done), "WorkQueue.Wait(d3d11Done)");
        ++m_workFenceValue;
        const UINT64 workDone = m_workFenceValue;
        CheckFenceHr(m_pWorkQueue12->Signal(m_pWorkFence12, workDone), "WorkQueue.Signal(workDone)");
        WaitCpuForFence(m_pWorkFence12, workDone, m_hWorkFenceEventMain, 2000);
    }

    if (m_pPresentQueue12 && m_pPresentFence12)
    {
        UINT64 presentDone = 0;
        {
            std::lock_guard<std::mutex> presentLock(m_pPacer->presentMutex);
            CheckFenceHr(m_pPresentQueue12->Wait(m_pFence11To12_12, d3d11Done), "PresentQueue.Wait(d3d11Done)");
            ++m_presentFenceValue;
            presentDone = m_presentFenceValue;
            CheckFenceHr(m_pPresentQueue12->Signal(m_pPresentFence12, presentDone), "PresentQueue.Signal(presentDone)");
        }
        WaitCpuForFence(m_pPresentFence12, presentDone, m_hPresentFenceEventMain, 2000);
    }
}

void CDx11DlssGBridge::PreSwapChainRelease()
{
    DrainPendingPresents(true);

    if (m_bActive)
    {
        WaitForGpuIdle();
    }

    m_bActive = false;
    m_bLastFrameUsedFg = false;
    m_lastEvalDoneFence = 0;
    m_pendingD3D11WaitFence = 0;

    m_ngxDlssG.ReleaseFeature();
    ReleaseSharedSceneBuffers();
    ReleaseSwapChainBuffersAndProxy();

    SafeCloseKernelHandle(m_hWaitableLatencyObj);

    SafeReleaseCom(m_pWorkCmdList12);
    for (UINT i = 0; i < NUM_WORK_ALLOCATORS; ++i)
    {
        SafeReleaseCom(m_workAllocators12[i]);
    }

    SafeReleaseCom(m_pPresentCmdList12);
    for (UINT i = 0; i < NUM_PRESENT_ALLOCATORS; ++i)
    {
        SafeReleaseCom(m_presentAllocators12[i]);
    }

    SafeReleaseCom(m_pSwapChain3);
}

void CDx11DlssGBridge::Destroy()
{
    // Stop and join the pacer BEFORE releasing the swapchain, command lists, allocators, slots
    // and fences: PresentTextureLocked on the pacer thread uses all of them.
    if (m_pPacer)
    {
        {
            std::lock_guard<std::mutex> lock(m_pPacer->queueMutex);
            m_pPacer->stop = true;
            m_pPacer->expedite.store(true, std::memory_order_release);
        }
        if (m_pPacer->hWakeEvent)
            SetEvent(m_pPacer->hWakeEvent);
        m_pPacer->workCv.notify_all();
        m_pPacer->doneCv.notify_all();

        if (m_pPacer->worker.joinable())
            m_pPacer->worker.join();
    }

    PreSwapChainRelease();

    if (m_pPacer)
    {
        SafeCloseKernelHandle(m_pPacer->hTimer);
        SafeCloseKernelHandle(m_pPacer->hWakeEvent);
        SafeCloseKernelHandle(m_pPacer->hEvalEvent);
        delete m_pPacer;
        m_pPacer = nullptr;
    }

    LogClose();

    m_ngxDlssG.Shutdown();

    m_pActiveReShadeRuntime = nullptr;
    m_hWnd = nullptr;

    SafeReleaseCom(m_pPresentFence11);
    SafeCloseKernelHandle(m_hPresentFence);
    SafeReleaseCom(m_pPresentFence12);
    SafeCloseKernelHandle(m_hPresentFenceEventAlloc);
    SafeCloseKernelHandle(m_hPresentFenceEventMain);

    SafeReleaseCom(m_pWorkFence11);
    SafeCloseKernelHandle(m_hWorkFence);
    SafeReleaseCom(m_pWorkFence12);
    SafeCloseKernelHandle(m_hWorkFenceEventMain);

    SafeReleaseCom(m_pFence11To12_11);
    SafeCloseKernelHandle(m_hFence11To12);
    SafeReleaseCom(m_pFence11To12_12);

    SafeCloseKernelHandle(m_hMainWaitTimer);

    SafeReleaseCom(m_pWorkQueue12);
    SafeReleaseCom(m_pPresentQueue12);
    SafeReleaseCom(m_pDevice12);

    SafeReleaseCom(m_pDepthConvertCS11);
    SafeReleaseCom(m_pContext11_4);
    SafeReleaseCom(m_pDevice11_5);
    m_pImmCtx11 = nullptr;
    m_pDevice11 = nullptr;

    if (m_bTimerPeriodActive)
    {
        timeEndPeriod(1);
        m_bTimerPeriodActive = false;
    }

    m_fence11Value = 0;
    m_workFenceValue = 0;
    m_presentFenceValue = 0;
    m_batchCounter = 0;
    m_lastEnqueuedBatchId = 0;
    m_lastEvalDoneFence = 0;
}
