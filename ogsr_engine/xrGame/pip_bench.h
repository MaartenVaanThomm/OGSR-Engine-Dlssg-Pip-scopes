#pragma once

// PiP scope bench harness (docs/optimization/P0_SPEC.md, task P0b, Revision 1).
// The pip_bench console command arms while the level is still loading (R3), then runs a fixed
// off/on segment sequence while the weapon is force-zoomed via the dev cvar
// pip_bench_hold_zoom, and writes per-frame and summary CSVs into $logs$. Statistics/sequencer
// live in Include/pip_dlssg_math.h.

#include "../xrCore/xrCore.h" // u32

#include <string>

class CActor;

// R5 render-time snapshot of the frame being rendered. Defined in
// Layers/xrRenderPC_R4/r2_R_calculate.cpp, written by CRender::RenderPipScopePass at entry and
// exit of every rendered frame; read by the bench in pip_bench.cpp to pair each
// Device.fTimeDeltaReal sample with the snapshot of the frame that delta measures.
struct SPipBenchSnapshot { u32 frame; bool pipCvar; bool zoomed; float aimK; bool ran; float cpuMs; float fov; };
extern SPipBenchSnapshot g_pip_bench_snap;

// R10: unbind the back buffer render target before Render->Screenshot(). Defined in
// Layers/xrRenderPC_R4/r2_R_calculate.cpp (HW.h does not compile in xrGame TUs).
void PipBench_UnbindRenderTargets();

// Dev cvar pip_bench_hold_zoom (0/1, default 0), defined in pip_bench.cpp and
// registered in console_commands.cpp. While 1, the active weapon is kept zoomed
// through its normal zoom path (see PipBench_HoldZoomUpdate).
extern int g_pip_bench_hold_zoom;

// Registers the "pip_bench" console command and the "pip_bench_hold_zoom" cvar.
// Called from CCC_RegisterCommands() in console_commands.cpp.
void PipBench_RegisterCommands();

// Per-frame forced zoom, called from CActor::UpdateCL. While g_pip_bench_hold_zoom
// is 1 and the local actor's weapon can zoom but is not zoomed, the normal zoom-in
// action (kWPN_ZOOM, CMD_START -> CWeapon::OnZoomIn) is issued. R9: the bench remembers the
// weapon (by ID) and whether it acquired the zoom itself; a weapon swap while holding aborts
// the bench (never re-zoom another weapon), and the release is retried on later frames while
// the weapon is pending (Action returns false) for up to 2 s, only on the same weapon and
// only if the bench acquired the zoom. Zoom factor/step are never touched, so script-driven
// dynamic zoom (GA ogsr_3dss.script, s3ds_param_2.w) keeps working as for a player.
void PipBench_HoldZoomUpdate(CActor* actor);

// ---- Replay mode (issue #10 step 3) --------------------------------------------------------
// "pip_bench replay" is accepted only as a leading cmd line of an ImmersionReplay script. The
// replay owns input and timing (no forced zoom, no start delay/warm-up/segment sequencer); its
// markers "seg:<name>" / "seg_end" delimit the segments (see BenchReplayRecorder in
// Include/pip_dlssg_math.h). Frame time is the real, unsmoothed Device.fTimeDeltaReal with
// vsync, the FPS lock and DLSS-G forced off for the run. Output: <replay csv>.bench.csv beside the
// replay CSV (BenchReplayCsvHeader: the static bench columns plus replay_frame, play_frame,
// seg_name, marker, flash, zoomed, last_sample) and per-segment statistics in the log. The bench
// CSV is closed before the replay reports done; every end path restores the cvars it changed.
// Called from ImmersionReplay.cpp.
struct PipBenchReplayInfo
{
    std::string scriptStem;    // script file name without extension (bench tag)
    std::string replayCsvPath; // absolute UTF-8 path of the replay CSV just opened
    double fixedDt = 0.0;      // script fixed_dt, 0 = real time (input is not repeatable)
};
bool PipBench_ReplayArmed();                                // accepted by the leading cmd, not started yet
bool PipBench_ReplayStart(const PipBenchReplayInfo& info);  // replay CSV is open; false = abort the replay
void PipBench_ReplayOnFrameStart();                         // top of ImmersionReplay::OnFrame (frame start stamp)
void PipBench_ReplayOnMarker(const std::string& label);     // a script marker was processed on this frame
void PipBench_ReplayOnLastFrame(bool normalEnd);            // after the last frame's present, before Finish
void PipBench_ReplayAbort(const char* reason);              // any other end; no-op unless a replay bench runs

// True while a pip_bench run is active (armed or sequencing).
bool PipBench_IsRunning();

// R7 cleanup hooks (idempotent): finish a running/armed bench - close the CSV, write the
// summary (marked aborted unless the run completed), restore the forced cvars, release the
// zoom, unregister seqFrame/seqRender.
void PipBench_OnLevelUnload(); // called from CLevel::net_Stop, before objects are destroyed
void PipBench_OnAppExit();     // called from CGamePersistent::OnAppEnd (seqAppEnd), i.e. app exit
                               // before CConsole::~CConsole saves the console config (cfg_save)
