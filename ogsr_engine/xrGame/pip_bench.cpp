#include "stdafx.h"
#include "../Include/r5_diag_gate.h"
#include "pip_bench.h"

#include "../xr_3da/XR_IOConsole.h"
#include "../xr_3da/xr_ioc_cmd.h"
#include "../xr_3da/device.h"
#include "../xr_3da/pure.h"
#include "../xr_3da/Render.h"
#include "../xr_3da/gamefont.h"
#include "../Include/pip_dlssg_math.h"
#include "../Include/r4_stationary.h"

#include "ImmersionReplay.h"
#include "actor.h"
#include "Actor_Flags.h"
#include "Weapon.h"
#include "inventory.h"
#include "level.h"
#include "hudmanager.h"
#include "xr_level_controller.h"

#include <filesystem>
#include <fstream>
#include <locale>
#include <shellapi.h>
#include <string_view>

#pragma comment(lib, "shell32.lib")

// Globals owned elsewhere (monolithic exe, extern works across xrGame/render)
extern int ps_r_3dss_pip; // Layers/xrRender/xrRender_console.cpp

int g_pip_bench_hold_zoom = 0;

namespace
{
// One finished segment attempt; the summary uses the final attempt of each segment.
struct BenchSegRecord
{
    std::vector<float> frameMs;   // counted frames only
    std::vector<float> pipCpuMs;  // same frames
    size_t discarded = 0;         // frames not counted (settle, not aimed, snap mismatch, PiP state)
    bool   valid = false;
    bool   done  = false;         // final attempt finished
};

struct BenchState
{
    bool   running = false;       // armed or sequencing (seqFrame/seqRender registered)
    bool   armed = false;         // R3: waiting for the actor/weapon before the start delay
    bool   quitRequested = false;
    bool   finished = false;      // Done stage reached, inside the 3 s "BENCH DONE" window
    bool   completed = false;     // explicit: all 6 segments finished; sticky during BENCH DONE
    float  finishTime = 0.f;      // Device.fTimeGlobal when Done was reached
    CTimer armTimer;              // R3: real-time stopwatch for the arming wait
    std::string tag;
    std::string timeStr;          // YYYYMMDD_HHMMSS at bench start, used in file names
    pipdlssg::BenchFrameDriver driver;
    IWriter* csv = nullptr;       // per-frame CSV, open while running
    string_path csvPath{};        // full path, for the log line
    string_path summaryPath{};
    int    desiredPip = -1;       // last r_3dss_pip value applied by the bench (-1 = none yet)
    bool   zoomForced = false;    // pip_bench_hold_zoom set to 1 when the warm-up started
    u16    zoomWeaponId = 0;      // R9: ID of the weapon the bench holds/acquired the zoom on
    bool   zoomAcquired = false;  // R9: the bench issued the zoom-in itself (not the player)
    bool   zoomAcquirePending = false; // Action succeeded; ownership transfers once IsZoomed is observed
    bool   zoomReleasePending = false; // R9: release rejected (weapon pending), retrying
    CTimer zoomReleaseTimer;          // R9: real-time limit for retrying a rejected release
    int    lastSeg = -1, lastAttempt = -1;
    std::vector<float> curFrameMs, curPipCpuMs; // current segment attempt
    size_t curDiscarded = 0;
    BenchSegRecord segs[pipdlssg::kBenchSegments];
    xr_vector<xr_string> savedCvars; // "name value" console strings to restore
    float  repeatMsgUntil = 0.f;  // Device.fTimeGlobal until which the repeat message shows
    int    repeatSeg = -1;
    int    pendingScreenshotSeg = -1;     // R10: this render's on-segment screenshot target
    int    pendingScreenshotAttempt = -1;
    int    screenshotRequestedSeg = -1;   // R10: most recently requested segment/attempt
    int    screenshotRequestedAttempt = -1;
    u32    screenshotFrame = 0;          // render frame that took the bench screenshot
    bool   screenshotFrameValid = false; // screenshotFrame is the frame of the last screenshot

    // Replay mode (pip_bench replay, issue #10 step 3); the static bench fields above are unused.
    bool   replayMode = false;        // armed by the leading cmd, or running
    bool   replayStarted = false;     // replay CSV opened, bench CSV open, rows being written
    bool   replayWriteFailed = false; // a bench CSV write failed
    bool   stationaryStillSeen = false; // independent of startFrame's zero sentinel
    std::ofstream replayCsv;
    std::string replayCsvPath;
    pipdlssg::BenchReplayRecorder recorder;
    LARGE_INTEGER frameStartQpc{};    // QPC at the start of the current replay frame
};

BenchState g_bench;

bool StationaryEnabled()
{
    // Parse Windows arguments rather than matching substrings in Core.Params.
    static const bool enabled = [] {
        int count = 0;
        auto argv = r5_diag_gate::argv(&count);
        bool found = false;
        if (argv)
        {
            for (int i = 1; i < count; ++i)
                if (std::wstring_view{argv[i]} == L"-r4_stationary")
                    found = true;
            LocalFree(argv);
        }
        return found;
    }();
    return enabled;
}

void PipBench_OnFrame();
void PipBench_OnRenderText();
void PipBench_TakePendingScreenshot();
void PipBench_Finish(LPCSTR reason);
void PipBench_StartRun();
void PipBench_SegmentEnded();
void PipBench_AttemptZoomRelease();
void PipBench_ReplayFinish(LPCSTR reason, bool completed, bool stopReplay);
void PipBench_ReplayOnFrame();
void PipBench_ReplayCommand(LPCSTR extra);

CWeapon* ActiveWeapon()
{
    if (!g_pGameLevel || !g_actor || !g_actor->g_Alive())
        return nullptr;
    return smart_cast<CWeapon*>(g_actor->inventory().ActiveItem());
}

class CPipBenchClient : public pureFrame, public pureRender
{
public:
    void OnFrame() override { PipBench_OnFrame(); }
    void OnRender() override { PipBench_OnRenderText(); }
};

// R10: separate seqRender client at LOW priority - it runs after CLevel::OnRender (NORMAL)
// has rendered the complete frame into the back buffer, but still before
// CRenderDevice::End() -> CRender::End() presents it.
class CPipBenchShotClient : public pureRender
{
public:
    void OnRender() override { PipBench_TakePendingScreenshot(); }
};

CPipBenchClient g_benchClient;
CPipBenchShotClient g_benchShotClient;

// Saves the previous value of a cvar as a console string ("name value") for restore.
void SaveCvar(LPCSTR name)
{
    if (IConsole_Command* c = Console->GetCommand(name))
    {
        IConsole_Command::TStatus st;
        c->Status(st);
        if (st[0])
            g_bench.savedCvars.push_back(xr_string(name) + " " + st);
    }
}

void RestoreSavedCvars()
{
    for (const auto& s : g_bench.savedCvars)
        Console->Execute(s.c_str());
    g_bench.savedCvars.clear();
    g_bench.desiredPip = -1;
}

// Writes the summary CSV (seg rows from final attempts, pooled off/on, cost) and the
// matching Msg lines, then closes the per-frame CSV. `completed` is set only after all six
// final attempts finish (false for stop/abort) - R8 marks the cost row with it.
void WriteSummaryAndLog(bool completed)
{
    if (g_bench.csv)
    {
        FS.w_close(g_bench.csv);
        g_bench.csv = nullptr;
    }

    char fn[128];
    sprintf_s(fn, "pip_bench_%s_%s_summary.csv", g_bench.tag.c_str(), g_bench.timeStr.c_str());
    FS.update_path(g_bench.summaryPath, "$logs$", fn);
    IWriter* w = FS.w_open(g_bench.summaryPath);
    if (!w)
    {
        Msg("! [pip_bench] cannot open %s for writing", g_bench.summaryPath);
        return;
    }
    w->w_string(pipdlssg::BenchSummaryCsvHeader().c_str());

    auto writeRow = [&](const std::string& row, int pip, const pipdlssg::BenchStats& s, bool valid)
    {
        const std::string line = pipdlssg::BenchSummaryCsvRow(g_bench.tag, row, pip, s, valid);
        w->w_string(line.c_str());
        Msg("[pip_bench] %s pip=%d frames=%d discarded=%d valid=%d avg_fps=%.4f low1_fps=%.4f mean_ms=%.4f p95_ms=%.4f p99_ms=%.4f pip_cpu_ms=%.4f",
            row.c_str(), pip, (int)s.frames, (int)s.discarded, valid ? 1 : 0,
            s.avgFps, s.low1Fps, s.meanMs, s.p95Ms, s.p99Ms, s.pipCpuMs);
    };

    std::vector<double> offSegMeans, onSegMeans;
    std::vector<float> offFrames, offCpu, onFrames, onCpu;
    size_t offDiscarded = 0, onDiscarded = 0;

    for (int i = 0; i < pipdlssg::kBenchSegments; ++i)
    {
        const BenchSegRecord& rec = g_bench.segs[i];
        if (!rec.done)
            continue;
        const bool pipOn = pipdlssg::BenchSegmentPipOn(i);
        const pipdlssg::BenchStats s = pipdlssg::BenchComputeStats(rec.frameMs, rec.pipCpuMs, rec.discarded);
        char row[16];
        sprintf_s(row, "seg%d", i);
        writeRow(row, pipOn ? 1 : 0, s, rec.valid);
        if (rec.valid)
        {
            if (pipOn)
            {
                onSegMeans.push_back(s.meanMs);
                onFrames.insert(onFrames.end(), rec.frameMs.begin(), rec.frameMs.end());
                onCpu.insert(onCpu.end(), rec.pipCpuMs.begin(), rec.pipCpuMs.end());
                onDiscarded += rec.discarded;
            }
            else
            {
                offSegMeans.push_back(s.meanMs);
                offFrames.insert(offFrames.end(), rec.frameMs.begin(), rec.frameMs.end());
                offCpu.insert(offCpu.end(), rec.pipCpuMs.begin(), rec.pipCpuMs.end());
                offDiscarded += rec.discarded;
            }
        }
    }

    const pipdlssg::BenchStats offS = pipdlssg::BenchComputeStats(offFrames, offCpu, offDiscarded);
    const pipdlssg::BenchStats onS  = pipdlssg::BenchComputeStats(onFrames, onCpu, onDiscarded);
    writeRow("off", 0, offS, !offSegMeans.empty());
    writeRow("on", 1, onS, !onSegMeans.empty());

    double costMs = 0.0, noiseMs = 0.0;
    if (pipdlssg::BenchCostAndNoise(offSegMeans, onSegMeans, costMs, noiseMs))
    {
        pipdlssg::BenchStats c{};
        // R8: cost row carries the valid segment counts; valid=1 only for a complete run
        // (all 6 segments, not stopped/aborted) with 3 valid off and 3 valid on segments.
        c.frames = offSegMeans.size();
        c.discarded = onSegMeans.size();
        c.meanMs = costMs;
        c.p95Ms = noiseMs; // noise band; other numeric fields stay 0, pip = -1
        const bool valid = pipdlssg::BenchCostRowValid(completed, offSegMeans.size(), onSegMeans.size());
        writeRow("cost", -1, c, valid);
        Msg("[pip_bench] cost_ms=%.4f noise_ms=%.4f valid=%d csv=%s", costMs, noiseMs, valid ? 1 : 0, g_bench.csvPath);
    }
    else
        Msg("[pip_bench] cost not computable (need at least one valid on and one valid off segment) csv=%s", g_bench.csvPath);

    FS.w_close(w);
}

// R9: try to release the zoom the bench acquired. Only on the same weapon (by ID); if the
// release action is rejected (weapon pending, CInventory::Action returns false) the caller
// retries on later frames until the real-time timer expires, then logs a warning.
void PipBench_AttemptZoomRelease()
{
    if (!g_bench.zoomReleasePending || !g_bench.zoomAcquired)
        return;
    if (g_bench.zoomReleaseTimer.GetElapsed_sec() >= 2.f)
    {
        Msg("! [pip_bench] warning: no successful zoom release within 2 s - giving up");
        g_bench.zoomReleasePending = false;
        return;
    }
    CWeapon* wpn = ActiveWeapon();
    if (!wpn)
        return; // Retry until the same deadline; a missing weapon during teardown is not success.
    if (wpn->ID() != g_bench.zoomWeaponId)
    {
        Msg("! [pip_bench] weapon changed before the zoom release - not touching the new weapon");
        g_bench.zoomReleasePending = false;
        return;
    }
    if (!wpn->IsZoomed())
    {
        g_bench.zoomReleasePending = false; // already unzoomed (e.g. by the player)
        return;
    }
    // Normal zoom-out: hold mode releases on CMD_STOP, aim-toggle mode on CMD_START
    const bool ok = g_actor->inventory().Action(kWPN_ZOOM, psActorFlags.test(AF_WPN_AIM_TOGGLE) ? CMD_START : CMD_STOP);
    if (ok)
        g_bench.zoomReleasePending = false;
}

// R7: one idempotent cleanup used by the normal end, "pip_bench stop", level unload and app
// exit. Closes the CSV, writes the summary (cost row marked aborted unless the run
// completed), restores the forced cvars, releases the zoom (R9) and unregisters
// seqFrame/seqRender.
void PipBench_Finish(LPCSTR reason)
{
    if (!g_bench.running)
        return;

    if (g_bench.replayMode)
    {
        // Only an explicit "pip_bench stop" also stops the replay it was riding on; level unload,
        // replay end and app exit are driven by the replay/engine themselves.
        PipBench_ReplayFinish(reason, false, !xr_strcmp(reason, "stop"));
        return;
    }

    const bool completed = g_bench.completed;
    const bool quit = g_bench.quitRequested;
    WriteSummaryAndLog(completed);
    RestoreSavedCvars(); // includes r_3dss_pip and pip_bench_hold_zoom
    if (g_bench.zoomAcquirePending)
    {
        if (CWeapon* wpn = ActiveWeapon())
        {
            if (wpn->ID() == g_bench.zoomWeaponId && wpn->IsZoomed())
                g_bench.zoomAcquired = true;
        }
        g_bench.zoomAcquirePending = false;
    }
    if (g_bench.zoomForced && g_bench.zoomAcquired)
    {
        // R9: release the zoom we acquired, on the same weapon only; a rejected release
        // keeps zoomReleasePending and is retried from PipBench_HoldZoomUpdate for 2 s.
        g_bench.zoomReleasePending = true;
        g_bench.zoomReleaseTimer.Start();
        PipBench_AttemptZoomRelease();
    }
    Device.seqFrame.Remove(&g_benchClient);
    Device.seqRender.Remove(&g_benchClient);
    Device.seqRender.Remove(&g_benchShotClient);
    g_bench.pendingScreenshotSeg = -1;
    g_bench.pendingScreenshotAttempt = -1;
    Msg("[pip_bench] finished reason=%s completed=%d tag=%s summary=%s", reason, completed ? 1 : 0,
        g_bench.tag.c_str(), g_bench.summaryPath);
    g_bench.running = false;
    g_bench.armed = false;
    g_bench.finished = false;
    g_bench.quitRequested = false;
    g_bench.zoomForced = false;
    // BENCH DONE completion remains true until the next arm, so a stop in the 3 s display
    // window still reports complete data; every other finish path resets it on re-arm.
    if (quit)
        Console->Execute("quit");
}

// Called when the sequencer reports a finished segment (valid or repeated).
void PipBench_SegmentEnded()
{
    const int seg = g_bench.driver.lastSegment();
    const int attempt = g_bench.driver.lastAttempt();
    if (seg < 0 || seg >= pipdlssg::kBenchSegments)
        return;

    BenchSegRecord& rec = g_bench.segs[seg];
    rec.frameMs = g_bench.curFrameMs;
    rec.pipCpuMs = g_bench.curPipCpuMs;
    rec.discarded = g_bench.curDiscarded;
    rec.valid = g_bench.driver.lastSegmentValid();
    rec.done = true;

    Msg("[pip_bench] segment %d attempt %d finished: frames=%d discarded=%d valid=%d%s",
        seg, attempt, (int)rec.frameMs.size(), (int)rec.discarded, rec.valid ? 1 : 0,
        g_bench.driver.lastSegmentWillRepeat() ? " (repeating)" : "");

    if (g_bench.driver.lastSegmentWillRepeat())
    {
        g_bench.repeatSeg = seg;
        g_bench.repeatMsgUntil = Device.fTimeGlobal + 2.f;
    }
}

// R10: runs from seqRender at LOW priority, i.e. after CLevel::OnRender -> CRender::Render()
// wrote the complete frame into the back buffer and before CRenderDevice::End() presents.
// Render->Screenshot() (Layers/xrRender/r__screenshot.cpp) CaptureTexture()s
// Target->get_base_rt() - the swapchain back buffer (CRT::CreateBase wraps
// HW.AcquireBackBufferSurface) - at call time. Called from OnFrame instead, the back buffer
// would already be post-Present and its content undefined (the swap chain uses
// DXGI_SWAP_EFFECT_FLIP_DISCARD, dx10HW.cpp), which is why the old code could capture an
// unreliable image. CaptureTexture does a plain CopyResource, so unbind the back buffer
// first (a resource bound as RTV must not be a copy source).
void PipBench_TakePendingScreenshot()
{
    if (g_bench.pendingScreenshotSeg < 0)
        return;
    const int seg = g_bench.pendingScreenshotSeg;
    const int attempt = g_bench.pendingScreenshotAttempt;
    const pipdlssg::BenchFrameInfo& target = g_bench.driver.nextFrame();
    if (target.stage != pipdlssg::BenchStage::Segment ||
        target.seg != seg || target.attempt != attempt)
    {
        g_bench.pendingScreenshotSeg = -1;
        g_bench.pendingScreenshotAttempt = -1;
        return;
    }
    if (!g_bench.running || !Render)
        return;

    const SPipBenchSnapshot& snap = g_pip_bench_snap;
    const bool aimed = pipdlssg::BenchFrameAimed(snap.zoomed, snap.pipCvar, snap.aimK);
    if (snap.frame != Device.dwFrame || !target.pipOn || !snap.pipCvar || !aimed || !snap.ran)
        return;

    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);
    SYSTEMTIME st;
    GetLocalTime(&st);

    g_bench.pendingScreenshotSeg = -1;
    g_bench.pendingScreenshotAttempt = -1;
    g_bench.screenshotRequestedSeg = seg;
    g_bench.screenshotRequestedAttempt = attempt;
    PipBench_UnbindRenderTargets();
    g_bench.screenshotFrame = Device.dwFrame;
    g_bench.screenshotFrameValid = true;
    Render->Screenshot(); // SM_NORMAL, lands in _appdata_\screenshots
    Msg("[pip_bench] screenshot seg=%d attempt=%d requested qpc=%lld wall=%04d%02d%02d_%02d%02d%02d.%03d",
        seg, attempt, qpc.QuadPart, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
        st.wMilliseconds);
}

// Saves + forces the frame-rate cvars and starts the sequencer (8 s start delay).
void PipBench_StartRun()
{
    g_bench.savedCvars.clear();
    SaveCvar("r_fps_lock");
    SaveCvar("rs_v_sync");
    SaveCvar("r_dlssg");
    SaveCvar("r_3dss_pip");
    SaveCvar("pip_bench_hold_zoom");
    Console->Execute("r_fps_lock nofpslock"); // the 0 token of r_fps_lock
    Console->Execute("rs_v_sync 0");
    Console->Execute("r_dlssg off");
    // pip_bench_hold_zoom is set to 1 when the warm-up starts (after the start delay)
    g_bench.desiredPip = ps_r_3dss_pip; // current value; WantsPip applies changes from here
    g_bench.driver.Start();
}

void PipBench_OnFrame()
{
    if (!g_bench.running)
        return;

    if (g_bench.replayMode)
    {
        PipBench_ReplayOnFrame();
        return;
    }

    // R4: unsmoothed, uncapped real frame time (fTimeDelta is smoothed and clamped to >= 10 fps)
    const float dt = Device.fTimeDeltaReal;

    // R3: armed - wait (real time, up to kBenchArmTimeoutS) until the local actor is alive and
    // its active weapon has a scope attached with 3D scope enabled, then start the 8 s delay.
    // The command may run via "-$" during level load, when the actor/weapon is not there yet.
    if (g_bench.armed)
    {
        CWeapon* wpn = ActiveWeapon();
        const bool ready = wpn && wpn->IsZoomEnabled() && wpn->IsScopeAttached() && wpn->Is3dssEnabled();
        if (ready)
        {
            g_bench.armed = false;
            PipBench_StartRun();
            Msg("[pip_bench] started tag=%s quit=%d csv=%s", g_bench.tag.c_str(), g_bench.quitRequested ? 1 : 0, g_bench.csvPath);
        }
        else if (g_bench.armTimer.GetElapsed_sec() >= pipdlssg::kBenchArmTimeoutS)
        {
            Msg("! [pip_bench] no alive actor with a 3D scope weapon within %.0f s - aborting", pipdlssg::kBenchArmTimeoutS);
            PipBench_Finish("arm_timeout");
        }
        return;
    }

    // At callback F, dt belongs to render F-1 and g_pip_bench_snap was written by F-1.
    // Device::on_idle() increments dwFrame, runs seqFrame, then renders the new dwFrame.
    // BenchFrameDriver keeps F-1's sequencing attribution until this callback, emits its row,
    // and returns the state/toggle for render F.
    const std::uint32_t measuredFrame = Device.dwFrame > 0 ? Device.dwFrame - 1 : 0;
    pipdlssg::BenchRenderSnapshot pureSnap;
    pureSnap.frame = g_pip_bench_snap.frame;
    pureSnap.pipCvar = g_pip_bench_snap.pipCvar;
    pureSnap.zoomed = g_pip_bench_snap.zoomed;
    pureSnap.aimK = g_pip_bench_snap.aimK;
    pureSnap.ran = g_pip_bench_snap.ran;
    pureSnap.cpuMs = g_pip_bench_snap.cpuMs;
    pureSnap.fov = g_pip_bench_snap.fov;
    pureSnap.screenshot = g_bench.screenshotFrameValid && g_bench.screenshotFrame == measuredFrame;
    const pipdlssg::BenchDriverUpdate update = g_bench.driver.Update(dt, measuredFrame, pureSnap);

    // Emit the previous render before resetting counters for the render that follows.
    if (update.hasRow && g_bench.csv)
    {
        const pipdlssg::BenchFrameRow& row = update.row;
        g_bench.csv->w_printf("%d,%d,%d,%s,%s,%s,%d,%d,%s,%s,%d,%d\r\n",
            row.frame.seg, row.frame.attempt, row.frame.pipOn ? 1 : 0,
            pipdlssg::BenchFormatF4(row.frame.tInStageS * 1000.f).c_str(),
            pipdlssg::BenchFormatF4(row.frameMs).c_str(),
            pipdlssg::BenchFormatF4(row.pipCpuMs).c_str(),
            row.aimed ? 1 : 0, row.counted ? 1 : 0,
            pipdlssg::BenchFormatF4(row.pipFov).c_str(),
            pipdlssg::BenchFormatF4(row.aimK).c_str(),
            row.snapOk ? 1 : 0, row.pipRan ? 1 : 0);
        if (row.counted)
        {
            g_bench.curFrameMs.push_back(row.frameMs);
            g_bench.curPipCpuMs.push_back(row.pipCpuMs);
        }
        else
            ++g_bench.curDiscarded;
    }

    if (g_bench.driver.segmentEnded())
        PipBench_SegmentEnded();

    // R6: the new attempt owns the render following this callback. Its counters are reset after
    // the ending attempt's final row has been consumed, before the new render can produce a row.
    if (update.next.stage == pipdlssg::BenchStage::Segment &&
        (update.next.seg != g_bench.lastSeg || update.next.attempt != g_bench.lastAttempt))
    {
        g_bench.lastSeg = update.next.seg;
        g_bench.lastAttempt = update.next.attempt;
        g_bench.curFrameMs.clear();
        g_bench.curPipCpuMs.clear();
        g_bench.curDiscarded = 0;

        char msg[64];
        sprintf_s(msg, "pip_bench seg %d pip %d", update.next.seg, update.next.pipOn ? 1 : 0);
        TracyMessage(msg, xr_strlen(msg));
        TracyPlot("pip_bench_pip", update.next.pipOn ? 1.0 : 0.0);

        Msg("[pip_bench] segment %d/%d (attempt %d), PiP %s",
            update.next.seg + 1, pipdlssg::kBenchSegments, update.next.attempt,
            update.next.pipOn ? "on" : "off");
    }

    // This cvar is synchronous and is changed before render F. Warm-up and every first segment
    // frame therefore cannot inherit the previous render's PiP mode.
    if (update.setPip && (update.pipOn ? 1 : 0) != g_bench.desiredPip)
    {
        g_bench.desiredPip = update.pipOn ? 1 : 0;
        string128 cmd;
        sprintf_s(cmd, "r_3dss_pip %d", g_bench.desiredPip);
        Console->Execute(cmd);
    }

    // Queue every PiP-on attempt's first eligible render at t >= 10 s. The LOW-priority
    // screenshot callback validates this render's snapshot, so a non-aimed frame is retried
    // on the next render rather than capturing the following segment with PiP disabled.
    if (update.next.stage == pipdlssg::BenchStage::Segment && update.next.pipOn &&
        update.next.tInStageS >= 10.f &&
        (g_bench.screenshotRequestedSeg != update.next.seg ||
         g_bench.screenshotRequestedAttempt != update.next.attempt))
    {
        g_bench.pendingScreenshotSeg = update.next.seg;
        g_bench.pendingScreenshotAttempt = update.next.attempt;
    }

    // R9: force zoom for the warm-up render and retain ownership only when our accepted
    // zoom action is later observed to have made this weapon zoomed.
    if (update.next.stage == pipdlssg::BenchStage::Warmup && !g_bench.zoomForced)
    {
        g_bench.zoomForced = true;
        Console->Execute("pip_bench_hold_zoom 1");
        if (CWeapon* wpn = ActiveWeapon())
        {
            g_bench.zoomWeaponId = wpn->ID();
            g_bench.zoomAcquired = false;
            g_bench.zoomAcquirePending = false;
        }
    }

    // All segments done: start the 3 s "BENCH DONE" window; PipBench_Finish runs after it
    // (or immediately on stop/level unload/app exit).
    if (g_bench.driver.completed() && !g_bench.finished)
    {
        g_bench.completed = true;
        g_bench.finished = true;
        g_bench.finishTime = Device.fTimeGlobal;
        Msg("[pip_bench] BENCH DONE tag=%s", g_bench.tag.c_str());
    }

    // "BENCH DONE" shows for 3 s; with "quit" the quit command runs 3 s after it
    if (g_bench.finished && Device.fTimeGlobal - g_bench.finishTime >= 3.f)
        PipBench_Finish("done");
}

void PipBench_OnRenderText()
{
    if (!g_bench.running || g_bench.replayMode || !g_hud || !HUD().GetUI())
        return;

    CGameFont* F = HUD().Font().pFontGraffiti19Russian;
    if (!F)
        return;

    F->SetAligment(CGameFont::alCenter);
    F->SetColor(color_argb(255, 255, 230, 80));
    F->OutSetI(0.5f, 0.08f); // centered near the top, normalized coords

    if (g_bench.finished)
    {
        F->OutNext("BENCH DONE");
        return;
    }

    if (g_bench.armed)
    {
        F->OutNext("BENCH: waiting for actor/weapon...");
        return;
    }

    const pipdlssg::BenchStage stage = g_bench.driver.stage();
    if (stage == pipdlssg::BenchStage::Segment && g_bench.lastSeg >= 0)
    {
        const bool pipOn = pipdlssg::BenchSegmentPipOn(g_bench.lastSeg);
        F->OutNext("BENCH: don't move or touch the mouse - seg %d/%d (PiP %s)",
            g_bench.lastSeg + 1, pipdlssg::kBenchSegments, pipOn ? "on" : "off");
    }
    else if (stage == pipdlssg::BenchStage::Warmup)
        F->OutNext("BENCH: don't move or touch the mouse - warm-up");
    else
        F->OutNext("BENCH: don't move or touch the mouse - start delay");

    if (Device.fTimeGlobal < g_bench.repeatMsgUntil && g_bench.repeatSeg >= 0)
        F->OutNext("BENCH: aim lost, repeating segment %d", g_bench.repeatSeg + 1);
}

void PipBench_Command(LPCSTR args)
{
    string128 tok1, tok2;
    _GetItem(args, 0, tok1, ' ');
    _GetItem(args, 1, tok2, ' ');

    if (!xr_strlen(tok1))
    {
        Msg("! [pip_bench] usage: pip_bench <tag> [quit] | pip_bench stop | pip_bench replay");
        return;
    }

    if (!xr_strcmp(tok1, "stop"))
    {
        if (!g_bench.running)
        {
            Msg("[pip_bench] not running");
            return;
        }
        PipBench_Finish("stop");
        Msg("[pip_bench] stopped by user");
        return;
    }

    if (!xr_strcmp(tok1, "replay"))
    {
        PipBench_ReplayCommand(tok2);
        return;
    }

    if (g_bench.running)
    {
        Msg("[pip_bench] already running");
        return;
    }

    const std::string tag = tok1;
    const bool quitRequested = !xr_strcmp(tok2, "quit");
    if (!pipdlssg::BenchTagValid(tag))
    {
        Msg("! [pip_bench] invalid tag '%s' (allowed: [A-Za-z0-9_-]{1,32})", tok1);
        return;
    }

    if (g_bench.zoomReleasePending)
    {
        PipBench_AttemptZoomRelease();
        if (g_bench.zoomReleasePending)
        {
            Msg("! [pip_bench] previous zoom release is still pending - not starting a new run");
            return;
        }
    }

    // R3: do NOT fail when the actor/weapon is not ready yet (the command can run via "-$"
    // during level load, before the actor is spawned). Arm and wait in PipBench_OnFrame.
    SYSTEMTIME st;
    GetLocalTime(&st);
    char timeStr[32];
    sprintf_s(timeStr, "%04d%02d%02d_%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    char fn[160];
    sprintf_s(fn, "pip_bench_%s_%s.csv", tag.c_str(), timeStr);
    FS.update_path(g_bench.csvPath, "$logs$", fn);
    g_bench.csv = FS.w_open(g_bench.csvPath);
    if (!g_bench.csv)
    {
        Msg("! [pip_bench] cannot open %s for writing - aborting", g_bench.csvPath);
        if (quitRequested)
            Console->Execute("quit");
        return;
    }
    g_bench.csv->w_string(pipdlssg::BenchFrameCsvHeader().c_str());

    g_bench.tag = tag;
    g_bench.timeStr = timeStr;
    g_bench.quitRequested = quitRequested;
    g_bench.running = true;
    g_bench.armed = true;
    g_bench.finished = false;
    g_bench.completed = false;
    g_bench.finishTime = 0.f;
    g_bench.zoomForced = false;
    g_bench.zoomWeaponId = 0;
    g_bench.zoomAcquired = false;
    g_bench.zoomAcquirePending = false;
    g_bench.zoomReleasePending = false;
    g_bench.lastSeg = g_bench.lastAttempt = -1;
    g_bench.curFrameMs.clear();
    g_bench.curPipCpuMs.clear();
    g_bench.curDiscarded = 0;
    g_bench.repeatMsgUntil = 0.f;
    g_bench.repeatSeg = -1;
    g_bench.pendingScreenshotSeg = -1;
    g_bench.pendingScreenshotAttempt = -1;
    g_bench.screenshotRequestedSeg = -1;
    g_bench.screenshotRequestedAttempt = -1;
    g_bench.screenshotFrame = 0;
    g_bench.screenshotFrameValid = false;
    for (int i = 0; i < pipdlssg::kBenchSegments; ++i)
        g_bench.segs[i] = BenchSegRecord{};
    g_bench.armTimer.Start();
    // The driver stays Idle until arming succeeds; PipBench_StartRun() calls Start().

    Device.seqFrame.Add(&g_benchClient);
    Device.seqRender.Add(&g_benchClient, REG_PRIORITY_HIGH); // queue text before CLevel::OnRender flushes fonts
    Device.seqRender.Add(&g_benchShotClient, REG_PRIORITY_LOW); // R10: screenshots after the render, before present

    Msg("[pip_bench] armed tag=%s quit=%d csv=%s (waiting up to %.0f s for the actor and a 3D scope weapon)",
        tag.c_str(), g_bench.quitRequested ? 1 : 0, g_bench.csvPath, pipdlssg::kBenchArmTimeoutS);
}

// ---- Replay mode (pip_bench replay) ---------------------------------------------------------

pipdlssg::BenchRenderSnapshot ReplaySnapshot()
{
    pipdlssg::BenchRenderSnapshot s;
    s.frame = g_pip_bench_snap.frame;
    s.pipCvar = g_pip_bench_snap.pipCvar;
    s.zoomed = g_pip_bench_snap.zoomed;
    s.aimK = g_pip_bench_snap.aimK;
    s.ran = g_pip_bench_snap.ran;
    s.cpuMs = g_pip_bench_snap.cpuMs;
    s.fov = g_pip_bench_snap.fov;
    return s;
}

void ReplayWriteRow(const pipdlssg::BenchReplayRecorder::Step& step, std::uint32_t measuredFrame)
{
    if (!step.hasRow || !g_bench.replayCsv.is_open() || g_bench.replayWriteFailed)
        return;
    g_bench.replayCsv << pipdlssg::BenchReplayCsvRow(step.row);
    if (StationaryEnabled())
        g_bench.replayCsv << ',' << measuredFrame;
    g_bench.replayCsv << '\n';
    if (!g_bench.replayCsv)
    {
        g_bench.replayWriteFailed = true;
        Msg("! [pip_bench] cannot write %s", g_bench.replayCsvPath.c_str());
    }
}

// One idempotent cleanup for every replay-mode end (last frame, replay abort, stop, level unload,
// app exit, write failure): closes the bench CSV, logs per-segment statistics, restores the cvars
// and unregisters the frame client. `stopReplay` additionally stops the replay (bench-side
// failures and "pip_bench stop"; a replay without its timings is useless).
void PipBench_ReplayFinish(LPCSTR reason, bool completed, bool stopReplay)
{
    if (!g_bench.running || !g_bench.replayMode)
        return;

    bool csvOk = !g_bench.replayWriteFailed;
    if (g_bench.replayCsv.is_open())
    {
        g_bench.replayCsv.flush();
        csvOk = csvOk && static_cast<bool>(g_bench.replayCsv);
        g_bench.replayCsv.close();
        csvOk = csvOk && static_cast<bool>(g_bench.replayCsv);
    }
    const bool ok = completed && csvOk;

    if (g_bench.replayStarted)
    {
        int idx = 0;
        for (const pipdlssg::BenchReplaySegment& seg : g_bench.recorder.segments())
        {
            const pipdlssg::BenchStats s = pipdlssg::BenchComputeStats(seg.frameMs, seg.pipCpuMs, seg.discarded);
            const double n = static_cast<double>(seg.frameMs.size());
            Msg("[pip_bench] replay seg%d %s frames=%d discarded=%d aimed_pct=%.1f pip_ran_pct=%.1f avg_fps=%.4f low1_fps=%.4f mean_ms=%.4f p95_ms=%.4f p99_ms=%.4f pip_cpu_ms=%.4f",
                idx, seg.name.c_str(), (int)s.frames, (int)s.discarded,
                n > 0.0 ? 100.0 * static_cast<double>(seg.aimedFrames) / n : 0.0,
                n > 0.0 ? 100.0 * static_cast<double>(seg.pipRanFrames) / n : 0.0,
                s.avgFps, s.low1Fps, s.meanMs, s.p95Ms, s.p99Ms, s.pipCpuMs);
            ++idx;
        }
    }

    RestoreSavedCvars(); // r_fps_lock, rs_v_sync, r_dlssg, r_3dss_pip, pip_bench_hold_zoom
    Device.seqFrame.Remove(&g_benchClient);
    Msg("[pip_bench] replay finished reason=%s completed=%d csv_ok=%d rows=%d counted=%d tag=%s csv=%s", reason, ok ? 1 : 0,
        csvOk ? 1 : 0, (int)g_bench.recorder.rows(), (int)g_bench.recorder.countedRows(), g_bench.tag.c_str(),
        g_bench.replayCsvPath.c_str());

    g_bench.running = false;
    g_bench.replayMode = false;
    g_bench.replayStarted = false;
    g_bench.replayWriteFailed = false;
    r4_stationary::startFrame = 0;
    g_bench.stationaryStillSeen = false;
    if (stopReplay)
        Console->Execute("immersion_replay_stop");
}

void PipBench_ReplayOnFrame()
{
    if (!g_bench.replayStarted)
        return;

    // Callback F: Device.fTimeDeltaReal and g_pip_bench_snap describe render F-1, the replay frame
    // that renders next (F) was already advanced by ImmersionReplay::OnFrame earlier this iteration.
    const std::uint32_t measuredFrame = Device.dwFrame > 0 ? Device.dwFrame - 1 : 0;
    pipdlssg::BenchReplayFrameState cur;
    cur.active = ImmersionReplay::Recording() && !Device.Paused();
    cur.flash = ImmersionReplay::FlashFrame();
    cur.playFrame = ImmersionReplay::PlayFrameIndex();
    cur.replayFrame = ImmersionReplay::FrameIndex();
    ReplayWriteRow(g_bench.recorder.OnCallback(Device.fTimeDeltaReal, measuredFrame, ReplaySnapshot(), cur), measuredFrame);
    if (g_bench.replayWriteFailed)
        PipBench_ReplayFinish("csv_write_error", false, true);
}

void PipBench_ReplayCommand(LPCSTR extra)
{
    if (xr_strlen(extra))
    {
        Msg("! [pip_bench] usage: pip_bench replay (no arguments)");
        return;
    }
    if (!ImmersionReplay::InLeadingCommands())
    {
        Msg("! [pip_bench] 'pip_bench replay' is only valid as a leading cmd line of an immersion_replay script");
        return;
    }
    if (g_bench.running)
    {
        Msg("! [pip_bench] already running - cannot start a replay bench");
        return;
    }
    if (g_bench.zoomReleasePending)
    {
        PipBench_AttemptZoomRelease();
        if (g_bench.zoomReleasePending)
        {
            Msg("! [pip_bench] previous zoom release is still pending - not starting a new run");
            return;
        }
    }

    g_bench.savedCvars.clear();
    SaveCvar("r_fps_lock");
    SaveCvar("rs_v_sync");
    SaveCvar("r_dlssg");
    SaveCvar("r_3dss_pip");
    SaveCvar("pip_bench_hold_zoom");
    g_bench.recorder.Start();
    r4_stationary::startFrame = 0;
    g_bench.stationaryStillSeen = false;
    g_bench.tag.clear();
    g_bench.replayCsvPath.clear();
    g_bench.replayStarted = false;
    g_bench.replayWriteFailed = false;
    g_bench.running = true;
    g_bench.replayMode = true;
    Device.seqFrame.Add(&g_benchClient);
    Msg("[pip_bench] replay armed (waiting for the replay to start)");
}

class CCC_PipBench : public IConsole_Command
{
public:
    CCC_PipBench(LPCSTR N) : IConsole_Command(N) {}
    void Execute(LPCSTR args) override { PipBench_Command(args ? args : ""); }
    void Info(TInfo& I) override { strcpy_s(I, "run the PiP scope bench: pip_bench <tag> [quit] | pip_bench stop | pip_bench replay (leading cmd of an immersion_replay script)"); }
};
} // namespace

void PipBench_RegisterCommands()
{
    CMD1(CCC_PipBench, "pip_bench");
    CMD4(CCC_Integer, "pip_bench_hold_zoom", &g_pip_bench_hold_zoom, 0, 1);
}

bool PipBench_ReplayArmed()
{
    return g_bench.running && g_bench.replayMode && !g_bench.replayStarted;
}

bool PipBench_ReplayStart(const PipBenchReplayInfo& info)
{
    if (!PipBench_ReplayArmed())
    {
        Msg("! [pip_bench] replay requested by the script but the bench is not armed (is 'pip_bench replay' a leading cmd line?)");
        return false;
    }

    g_bench.tag = pipdlssg::BenchReplayTagFromStem(info.scriptStem);
    g_bench.replayCsvPath = pipdlssg::BenchReplayCsvPath(info.replayCsvPath);
    g_bench.replayCsv.open(std::filesystem::path(std::u8string(g_bench.replayCsvPath.begin(), g_bench.replayCsvPath.end())),
        std::ios::binary | std::ios::trunc);
    if (!g_bench.replayCsv)
    {
        Msg("! [pip_bench] cannot open %s for writing - aborting the replay", g_bench.replayCsvPath.c_str());
        PipBench_ReplayFinish("start_failed", false, false);
        return false;
    }
    g_bench.replayCsv.imbue(std::locale::classic());
    g_bench.replayCsv << pipdlssg::BenchReplayCsvHeader();
    if (StationaryEnabled())
        g_bench.replayCsv << ",engine_frame";
    g_bench.replayCsv << '\n';

    // Real, uncapped timing and no forced zoom; the previous values come back in PipBench_ReplayFinish.
    // Done here, after all leading cmd lines, so a script cannot re-enable the FPS lock before the first frame.
    Console->Execute("r_fps_lock nofpslock");
    Console->Execute("rs_v_sync 0");
    Console->Execute("r_dlssg off");
    Console->Execute("pip_bench_hold_zoom 0");

    g_bench.recorder.Start();
    QueryPerformanceCounter(&g_bench.frameStartQpc);
    g_bench.replayStarted = true;
    Msg("[pip_bench] replay started tag=%s fixed_dt=%.6f csv=%s", g_bench.tag.c_str(), info.fixedDt, g_bench.replayCsvPath.c_str());
    if (!(info.fixedDt > 0.0))
        Msg("! [pip_bench] replay has no fixed_dt: injected input depends on the real frame time and is not repeatable");
    CWeapon* wpn = ActiveWeapon();
    if (!wpn || !wpn->IsScopeAttached() || !wpn->Is3dssEnabled())
        Msg("! [pip_bench] replay: the active weapon has no attached 3D scope; segments will not exercise the PiP pass");
    return true;
}

void PipBench_ReplayOnFrameStart()
{
    if (g_bench.running && g_bench.replayMode)
        QueryPerformanceCounter(&g_bench.frameStartQpc);
}

void PipBench_ReplayOnMarker(const std::string& label)
{
    if (!g_bench.running || !g_bench.replayMode || !g_bench.replayStarted)
        return;
    if (StationaryEnabled() && label == "seg:still")
    {
        if (g_bench.stationaryStillSeen)
        {
            Msg("R4ALIGN error duplicate");
            return;
        }
        g_bench.stationaryStillSeen = true;
        // A useful alignment requires a nonzero engine frame: zero is the shared unarmed sentinel.
        r4_stationary::startFrame = Device.dwFrame;
        Msg("R4ALIGN start %u", r4_stationary::startFrame);
    }
    if (g_bench.recorder.OnMarker(label) == pipdlssg::BenchSegMarkerKind::Invalid)
        Msg("! [pip_bench] replay: ignored marker '%s' (segment names are [A-Za-z0-9_-]{1,32})", label.c_str());
}

void PipBench_ReplayOnLastFrame(bool normalEnd)
{
    if (!g_bench.running || !g_bench.replayMode)
        return;
    if (g_bench.replayStarted)
    {
        // The delta of this frame is only known at the next callback, which never comes: measure it
        // from the frame start stamp to the end of its present, with its own render snapshot.
        LARGE_INTEGER now, freq;
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        const float dt = static_cast<float>(static_cast<double>(now.QuadPart - g_bench.frameStartQpc.QuadPart) /
                                            static_cast<double>(freq.QuadPart));
        ReplayWriteRow(g_bench.recorder.OnLastFrame(dt, Device.dwFrame, ReplaySnapshot()), Device.dwFrame);
    }
    PipBench_ReplayFinish(normalEnd ? "replay_done" : "replay_csv_error", normalEnd, false);
}

void PipBench_ReplayAbort(const char* reason)
{
    PipBench_ReplayFinish(reason, false, false);
}

bool PipBench_IsRunning()
{
    return g_bench.running;
}

void PipBench_OnLevelUnload()
{
    PipBench_Finish("level_unload");
}

void PipBench_OnAppExit()
{
    PipBench_Finish("app_exit");
}

void PipBench_HoldZoomUpdate(CActor* actor)
{
    if (g_bench.zoomReleasePending && !g_bench.running)
    {
        PipBench_AttemptZoomRelease();
        return;
    }

    if (!actor || actor != g_actor || !g_pGameLevel)
        return;

    if (g_bench.zoomReleasePending)
    {
        PipBench_AttemptZoomRelease();
        return;
    }

    auto* wpn = smart_cast<CWeapon*>(actor->inventory().ActiveItem());
    if (!wpn)
        return;

    if (g_bench.running && !g_bench.replayMode && g_pip_bench_hold_zoom)
    {
        if (g_bench.zoomWeaponId == 0)
        {
            // first weapon seen while holding: adopt it
            g_bench.zoomWeaponId = wpn->ID();
            g_bench.zoomAcquired = false;
            g_bench.zoomAcquirePending = false;
        }
        // R9: never re-zoom a different weapon after a swap - abort the bench instead
        else if (wpn->ID() != g_bench.zoomWeaponId)
        {
            Msg("! [pip_bench] weapon changed while the bench holds the zoom - aborting the bench");
            PipBench_Finish("weapon_swap");
            return;
        }
        if (wpn->IsZoomed())
        {
            if (g_bench.zoomAcquirePending)
            {
                g_bench.zoomAcquired = true;
                g_bench.zoomAcquirePending = false;
            }
        }
        else if (wpn->IsZoomEnabled())
        {
            // Same path as the zoom key press: Action(kWPN_ZOOM, CMD_START) -> OnZoomIn()
            if (actor->inventory().Action(kWPN_ZOOM, CMD_START))
            {
                g_bench.zoomAcquirePending = true;
                if (wpn->IsZoomed())
                {
                    g_bench.zoomAcquired = true;
                    g_bench.zoomAcquirePending = false;
                }
            }
        }
    }
}
