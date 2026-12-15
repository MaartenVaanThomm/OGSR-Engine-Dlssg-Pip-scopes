# Phase 0 spec: PiP bench harness

Shared contract for the phase 0 workers (P0a stats, P0b bench command, P0c Tracy zones, P0d scripts). Plan: [../SCOPE_OPTIMIZATION_PLAN.md](../SCOPE_OPTIMIZATION_PLAN.md), phase 0. If something here conflicts with the plan, this file wins.

## Flow (no human typing in-game)

1. `tools\run_scope_bench.ps1 -Install <game> -Exe base|opt` deploys the exe, writes `<game>\_appdata_\pip_bench.ltx`, starts `tracy-capture`, launches the game with `-load <save> -$ cfg_load pip_bench`. The engine runs a `-$ <cmd> <arg>` console command once the level has loaded (`ogsr_engine/xrGame/Level_start.cpp:178`).
2. `pip_bench.ltx` holds any variant cvars (ablation: e.g. `r_3dss_pip_opt_x 0`) and, last, `pip_bench <tag> quit`.
3. `pip_bench` waits 8 s start delay (level streaming settles), forces the zoom, runs warm-up + 6 segments, writes the CSVs, prints the summary, restores settings, releases the zoom and, with `quit`, runs the `quit` console command 3 s after "BENCH DONE".
4. The script waits for the game to exit, stops/finishes the Tracy capture, runs `tracy-csvexport`, prints the summary CSV.

## Console commands (P0b)

| Command | Args | Meaning |
|---|---|---|
| `pip_bench` | `<tag> [quit]` | start the bench. `<tag>`: `[A-Za-z0-9_-]{1,32}`, goes into file names. `quit`: quit the game after the bench. Second call while running: prints "already running", does nothing. `pip_bench stop` aborts (restores settings, writes what it has). |
| `pip_bench_hold_zoom` | `0/1`, default 0 | dev cvar: keep the active weapon zoomed (the bench sets it to 1 while running and restores it after). |

Registered in `ogsr_engine/xrGame/console_commands.cpp` (game console commands live there).

## Sequence

All times are game real time (sum of `Device.fTimeDelta`), constants in the header below.

| Stage | Duration | PiP (`r_3dss_pip`) |
|---|---|---|
| start delay | 8 s | unchanged |
| warm-up | 5 s | 1 |
| segments 0..5 | 20 s each | off, on, off, on, off, on |

- Settle: the first 1.0 s of every segment is not counted (cvar toggle transient).
- Aimed frame: `Is3dssZoomed && (!pipOn || g_3dss_pip_aim_k >= 0.999f)` (`g_3dss_pip_aim_k` is only updated while `r_3dss_pip` is 1, `ogsr_engine/xrGame/Actor.cpp:845`).
- A segment whose counted (post-settle) frames are less than 90% aimed is repeated, at most 2 retries per segment; after that it is marked `valid=0` and the bench continues.
- Forced while running, restored after: `r_fps_lock` off (`xr_ioc_cmd.cpp:526`), `rs_v_sync` off (`:528`), `r_dlssg` off (`xrRender_console.cpp:999`), `r_3dss_pip` (restored to its value before the bench). Save the previous values as console strings (`IConsole_Command::Status`/`GetValue`-style) and restore by executing them.

## Per-frame data

- `frame_ms` = `Device.fTimeDelta * 1000`.
- `pip_cpu_ms`: new global `float g_3dss_pip_pass_cpu_ms` defined in `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp`. `RenderPipScopePass` sets it to 0 at entry and, when the pass actually runs (after the early-outs), stores the QPC (`CTimer`/`QueryPerformanceCounter`) time from after the early-outs to the end of the function. Always compiled (not Tracy-only). The bench reads it in its per-frame update; that value belongs to the previously rendered frame, same as `fTimeDelta`, which is fine.
- `pip_fov` = `g_3dss_pip_fov` (only meaningful when PiP on), `aim_k` = `g_3dss_pip_aim_k`.

## Files written by the bench

Directory: `_appdata_\logs\` (FS alias `$logs$`). `<time>` = `YYYYMMDD_HHMMSS` local time at bench start.

1. `pip_bench_<tag>_<time>.csv`, one row per frame inside a segment (start delay and warm-up excluded):
   ```
   seg,attempt,pip,t_ms,frame_ms,pip_cpu_ms,aimed,counted,pip_fov,aim_k
   ```
   `seg` 0..5, `attempt` 0..2, `pip` 0/1, `t_ms` time since segment start, `aimed` 0/1, `counted` 0/1 (after settle and aimed), floats with 4 decimals.
2. `pip_bench_<tag>_<time>_summary.csv`:
   ```
   tag,row,pip,frames,discarded,valid,avg_fps,low1_fps,mean_ms,p95_ms,p99_ms,pip_cpu_ms
   ```
   `row` = `seg0`..`seg5` (final attempt of each segment), then `off` and `on` (all counted frames of valid segments of that type pooled), then one row `cost` where `mean_ms` = PiP cost (see below), `p95_ms` = noise band, other numeric fields 0, `pip` = -1.
3. Log lines (`Msg`), one per summary row: `[pip_bench] <row> pip=<p> frames=<n> discarded=<d> valid=<v> avg_fps=<f> low1_fps=<f> mean_ms=<f> p95_ms=<f> p99_ms=<f> pip_cpu_ms=<f>`, and `[pip_bench] cost_ms=<f> noise_ms=<f> csv=<path>`.
4. Screenshot at the end of each `on` segment via the existing `screenshot` console command (lands in `_appdata_\screenshots`).

## Statistics (P0a, `ogsr_engine/Include/pip_dlssg_math.h`, namespace `pipdlssg`, std only)

Exact API; P0b calls only this. Header-only, `inline`, no engine types.

```cpp
// --- PiP bench ---
constexpr float kBenchStartDelayS = 8.f;
constexpr float kBenchWarmupS     = 5.f;
constexpr float kBenchSegmentS    = 20.f;
constexpr float kBenchSettleS     = 1.f;
constexpr int   kBenchSegments    = 6;      // off,on,off,on,off,on
constexpr int   kBenchMaxRetries  = 2;
constexpr float kBenchMinAimedFrac = 0.9f;
constexpr float kBenchAimK        = 0.999f;

inline bool BenchSegmentPipOn(int seg);                        // seg odd -> true
inline bool BenchFrameAimed(bool zoomed, bool pipOn, float aimK);

struct BenchStats
{
    size_t frames = 0;      // counted frames
    size_t discarded = 0;   // not counted (settle or not aimed)
    double avgFps = 0, low1Fps = 0, meanMs = 0, p95Ms = 0, p99Ms = 0, pipCpuMs = 0;
};

// Nearest-rank percentile, p in [0,100]; empty -> 0. Takes a copy (sorts it).
inline double BenchPercentile(std::vector<float> v, double p);
// 1% low FPS: 1000 / mean of the slowest ceil(1% of n) frame times (at least 1 frame); empty -> 0.
inline double BenchLow1Fps(const std::vector<float>& frameMs);
// avgFps = 1000 * n / sum(frameMs); meanMs = sum/n; pipCpuMs = mean of pipCpuMs over the same frames.
// frameMs and pipCpuMs are the counted frames only (same length); discarded is passed through.
inline BenchStats BenchComputeStats(const std::vector<float>& frameMs, const std::vector<float>& pipCpuMs, size_t discarded);

// PiP cost and noise from per-segment means of valid segments:
// cost = mean(on segment meanMs) - mean(off segment meanMs);
// noise = max(range of on segment meanMs, range of off segment meanMs) (range = max - min; one segment -> 0).
// Returns false if there is no valid on or no valid off segment.
inline bool BenchCostAndNoise(const std::vector<double>& offSegMeans, const std::vector<double>& onSegMeans, double& costMs, double& noiseMs);

// Sequencer: pure state machine; the engine feeds it dt and the aimed flag each frame.
enum class BenchStage { Idle, StartDelay, Warmup, Segment, Done };
struct BenchFrameInfo
{
    BenchStage stage;   // stage this frame belongs to
    int seg;            // -1 outside segments
    int attempt;        // 0..kBenchMaxRetries
    bool pipOn;         // desired r_3dss_pip for this frame
    bool counted;       // segment frame after settle and aimed
    float tInStageS;    // time since stage/segment start, before adding dt
};
class BenchSequencer
{
public:
    void Start();                                  // -> StartDelay, all counters reset
    // Advance by one frame. Returns info for this frame. When a segment ends, segmentEnded()
    // is true until the next Update; the caller reads lastSegment*() then. Repeats a segment
    // (attempt+1) if its aimed fraction of post-settle frames < kBenchMinAimedFrac and attempts remain.
    BenchFrameInfo Update(float dtS, bool aimed);
    BenchStage stage() const;
    bool segmentEnded() const;                     // a segment finished on the last Update
    int lastSegment() const; int lastAttempt() const;
    bool lastSegmentValid() const;                 // aimed fraction OK
    bool lastSegmentWillRepeat() const;
    // desired r_3dss_pip for the current stage (warm-up -> true; Idle/StartDelay/Done -> unchanged, returns false)
    bool WantsPip(bool& pipOn) const;
};

// Formatting helpers (pure, used for the CSV and log lines).
inline std::string BenchFrameCsvHeader();   // "seg,attempt,pip,t_ms,frame_ms,pip_cpu_ms,aimed,counted,pip_fov,aim_k"
inline std::string BenchSummaryCsvHeader(); // "tag,row,pip,frames,discarded,valid,avg_fps,low1_fps,mean_ms,p95_ms,p99_ms,pip_cpu_ms"
inline std::string BenchSummaryCsvRow(const std::string& tag, const std::string& row, int pip, const BenchStats& s, bool valid);
inline bool BenchTagValid(const std::string& tag);   // [A-Za-z0-9_-]{1,32}
```

The frame crossing a stage boundary belongs to the stage it started in (time `tInStageS` < duration); the next frame starts the next stage at 0. A frame of a segment is counted if `tInStageS >= kBenchSettleS` and aimed.

## On-screen text (P0b)

While running, centered near the top, readable: `BENCH: don't move or touch the mouse - <stage> seg <i>/6 (PiP on|off)`, `BENCH: aim lost, repeating segment <i>` for 2 s after a repeat decision, and `BENCH DONE` for 3 s at the end.

## Tracy (P0c)

CPU `ZoneScopedN` and GPU `TracyD3D11Zone(HW.profiler_ctx, ...)` sub-zones; both compile to nothing in plain `Release`. Names: `rr_` prefix (render), `rl_` prefix (lights). They run in the main pass too; the PiP pass's zones nest under `pip_render` / `pip_inner_scene`.

## Bench-related Tracy marker (P0b)

At each segment start: `TracyMessageL`-style message `pip_bench seg <i> pip <0|1>` (compiles out without Tracy), plus `TracyPlot("pip_bench_pip", 0/1)`.

## Revision 1 (after the gpt-6.2-sol review) — wins over everything above

R1. **Launch line** (corrected in phase 1: `-load` crashes, see `docs/BUILDING_AND_TESTING.md`): `xrEngine.exe -$cfg_load pip_bench -start server(<save>/single/alife/load) client(localhost)`, `-start` last for the same reason as below. Original text: `xrEngine.exe -$cfg_load pip_bench -load <save>`. No space after `-$` (the `-$` sscanf in `Level_start.cpp:178` starts right after `$`); `-load` last because `x_ray.cpp:216` executes everything after `-load ` as the console command. `run_scope_bench.ps1` defaults `-Save` to `test` and checks `<game>\_appdata_\savedgames\<save>.sav` exists before deploying anything.

R2. **Loading-screen keypress**: the run script sets `keypress_on_start off` in `<game>\_appdata_\user_ogsr.ltx` before launch (GA has it `on`, which pauses the game until a key press).

R3. **Arming**: `pip_bench <tag> [quit]` executed before the actor/weapon is ready does not fail. It arms and waits (real time, up to 60 s) until the local actor is alive and its active weapon has a scope attached with 3D scope enabled; then the 8 s start delay begins. Only after the 60 s timeout does it print an error (and, with `quit`, still quits so the script does not hang).

R4. **Time base**: sequencing and `frame_ms` use `Device.fTimeDeltaReal` (unsmoothed, not capped), not `fTimeDelta`.

R5. **Render-time snapshot** (fixes frame pairing). In `r2_R_calculate.cpp` replace the bare `g_3dss_pip_pass_cpu_ms` with a struct global written by `RenderPipScopePass` at entry and exit:
   ```cpp
   struct SPipBenchSnapshot { u32 frame; bool pipCvar; bool zoomed; float aimK; bool ran; float cpuMs; float fov; };
   extern SPipBenchSnapshot g_pip_bench_snap;
   ```
   Entry: `frame = Device.dwFrame`, `pipCvar`, `zoomed = Is3dssZoomed`, `aimK`, `ran = false`, `cpuMs = 0`, `fov = g_3dss_pip_fov`. Exit of a pass that ran: `ran = true`, `cpuMs`. The bench pairs each `fTimeDeltaReal` sample with the snapshot of the frame that delta measures (verify the `dwFrame` increment vs `OnFrame` vs render order in `device.cpp` and document the relation in a comment). A sample whose snapshot frame does not match (render skipped, window inactive) is written with `counted=0` and a new CSV column `snap_ok=0`. Aimed is computed from the snapshot. A frame is counted only if: in a segment, after settle, `snap_ok`, aimed, and `ran == segment pip` (actual PiP state equals the segment's; transition frames are thus excluded). The PiP toggle (`r_3dss_pip`) is applied at the first frame of the new segment, before that frame's render.
   Frame CSV header becomes: `seg,attempt,pip,t_ms,frame_ms,pip_cpu_ms,aimed,counted,pip_fov,aim_k,snap_ok,pip_ran`.

R6. **Counters**: reset per-attempt counters before recording the attempt's first row (the first discarded row was lost).

R7. **Cleanup**: one idempotent `PipBench_Finish(reason)` used by normal end, `pip_bench stop`, level unload (call it from the level teardown before objects are destroyed) and app exit (before the console config is saved). It closes the CSV, writes the summary marked aborted if not complete, restores the settings, releases the zoom, unregisters `seqFrame`/`seqRender`.

R8. **Completion in the summary**: the `cost` row's `frames` = number of valid off segments, `discarded` = number of valid on segments, `valid` = 1 only if the run completed all 6 segments (not stopped/aborted) and both counts are 3. Aborted runs still write the `cost` row (with `valid=0`) when computable.

R9. **Forced zoom ownership**: the harness remembers the weapon (by ID) and whether it acquired the zoom itself. Starting while the player is already zoomed -> not acquired -> not released at the end. Release only on the same weapon, only if acquired; if the release action is rejected (weapon pending), retry on later frames until it succeeds or 2 s pass, then log a warning. No re-zoom on a different weapon after a swap (log + abort the bench).

R10. **Screenshots**: only the final attempt of each `on` segment (not attempts that will repeat). Before taking it, check how `Render->Screenshot()` captures (`r__screenshot.cpp`): if it reads the back buffer at call time from `OnFrame`, request it so it captures after that frame's render and before present (use or add the engine's deferred screenshot request if there is one); document what you found. The bench logs `[pip_bench] screenshot seg=<i> file=<name>` when the file name is known, else `[pip_bench] screenshot seg=<i> requested`.

R11. **Run manifest**: `run_scope_bench.ps1` writes `<game>\_appdata_\logs\pip_run_<tag>_<time>.json` with exe variant, exe hash, save, launch line, start/end times, game exit code, frame CSV, summary CSV, Tracy trace and export paths (or null), screenshot files created during the run, ablation cvar. `compare_scope_bench.ps1` reads the newest manifest per variant (or `-BaseRun`/`-OptRun` paths) and uses only the artifacts it lists.

R12. **Tracy exports**: CPU `tracy-csvexport <trace>` (header has `mean_ns`; read the real header names from the protocol-72 source `%LOCALAPPDATA%\Temp\opencode\tracy-protocol72\tracy-*\csvexport\src\csvexport.cpp`) and GPU `tracy-csvexport -g <trace>` (individual events; aggregate mean per name yourself). Check exit codes.

R13. **PiP-only zone names**: each `rr_`/`rl_` CPU zone and each new GPU zone is emitted under a second name with `pip_` prefix when `RImplementation.m_bRenderingPipScope` (or the existing equivalent flag) is true, using Tracy's `active` argument: `ZoneNamedN(__z_main, "rr_x", !pip); ZoneNamedN(__z_pip, "pip_rr_x", pip);` and `TracyD3D11NamedZone(ctx, varname, name, active)` for GPU. So aggregates split cleanly into main-pass and PiP-pass zones. Warm-up frames are included in `pip_*` aggregates (acceptable, documented).

R14. **Verdict** (`compare_scope_bench.ps1`): "inconclusive" unless both runs' `cost` rows have `valid=1`. Threshold = `noise_base + noise_opt`. d > threshold -> better, d < -threshold -> worse, else "no measurable change".

R15. **Ablation**: `-Ablate` requires `-Exe opt`; validate all tags (`[A-Za-z0-9_-]{1,32}`; truncate long cvar names deterministically) before any deployment.

R16. **Zone fixes**: `rl_shadowmap_gen` must end before `rl_shadowed_accum` starts (no nesting); `rr_gbuffer` either includes `phase_scene_prepare` or the doc says it does not.
