# PiP scope optimization plan

Original plan dated 2026-12-09 for `pip-scope-optimization`. See the [implementation report and reproduction steps](optimization/SUMMARY.md) for phase 4.

Inputs: [SCOPE_PROFILING_REPORT.md](SCOPE_PROFILING_REPORT.md) (1.699 ms CPU / 2.108 ms GPU mean per PiP frame, 0.564 ms unexplained `CRender::Render` self time, no GPU breakdown, no PiP-off segment, no fixed-camera capture) and [TRACY_SCOPE_PROFILING.md](TRACY_SCOPE_PROFILING.md).

## Goal and success criteria

Reduce the frame-time cost of the PiP scope pass (`CRender::RenderPipScopePass`, `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:410`) without a visible change in the scope image, unless an optimization is opt-in.

The result is measured, not modeled. Cost = (frame time with PiP on) - (frame time with PiP off), same exe, same spot, same view.

| Metric | Source | Target (confirmed after phase 1; baseline in brackets) |
|---|---|---|
| PiP cost, mean frame time delta | bench CSV | -30% vs baseline: <= 2.37 ms [3.39 ms] |
| Average FPS while aimed | bench CSV | higher than baseline, beyond run-to-run noise [101.7] |
| 1% low FPS while aimed | bench CSV | not worse [75.5] |
| `pip_scope_pass` CPU / `pip_render` GPU mean | Tracy | lower [2.99 ms / 3.76 ms] |
| Image | screenshots A/B | no visible difference for default-on changes |

Phase 1 (2026-12-10) confirmed the -30% target: the baseline cost is 3.39 ms with a 0.15 ms noise band, so a 1.02 ms saving is about 3.4x the base + opt verdict threshold (~0.30 ms). Details: `docs/SCOPE_PROFILING_REPORT.md`, section "Fixed-camera baseline (phase 1)".

## Phases

| # | Phase | Who | Output |
|---|---|---|---|
| 0 | Bench harness and finer zones | agent | `pip_bench` command, sub-zones, scripts, baseline exe |
| 1 | Baseline capture | human (~15 min) | baseline numbers + Tracy trace with sub-zones |
| 2 | Brainstorm (2-model board) | agents | ranked optimization backlog |
| 3 | Implement, one cvar per optimization | agents | optimized exe, unit tests, docs |
| 4 | Final A/B test | human (~20 min) | results table, verdict |

Phase 1 comes before the brainstorm (decided) so the models argue about measured numbers (the 0.564 ms unknown, light/shadow split, GPU split), not guesses.

### Phase 0: harness (agent)

1. **Sub-zones** listed in the report's "Next steps" item 1: `CRender::Render` body (`r4_R_render.cpp:330-377, 429-516, 541-557`) and `render_lights_shadowed()` (`r2_R_lights.cpp:114-275`). Add GPU zones (`TracyD3D11Zone`) for the main PiP GPU blocks (gbuffer, lights/shadows, combine) so GPU time is no longer one number. All compile out in `Release`.
2. **`pip_bench` console command** (engine, works in plain `Release`, no Tracy needed). Runs a fixed sequence while the player holds aim:
   - warm-up 5 s;
   - segments of 20 s each, interleaved to cancel drift: `off, on, off, on, off, on` where `off` = `r_3dss_pip 0`, `on` = `r_3dss_pip 1`;
   - optional `pip_bench <cfg>` argument applies a variant cvar set for the `on` segments (used in phase 3 for per-optimization ablation);
   - records per frame: frame time (`Device.fTimeDelta`), PiP on/off, `Is3dssZoomed`, `g_3dss_pip_aim_k`, a QPC timer around `RenderPipScopePass` (CPU cost without Tracy);
   - discards frames where aim was lost (`Is3dssZoomed` false or `aim_k < 0.999`) and reports how many;
   - writes `_appdata_\logs\pip_bench_<exe-tag>_<time>.csv` (per frame) and a summary line in the log: per segment type mean FPS, mean/p95/p99 frame time, 1% low, PiP CPU mean;
   - shows on-screen text: "BENCH: hold aim, don't move - segment 3/6", then "BENCH DONE".
   - Statistics (mean, percentiles, 1% low, segment filtering) go into `ogsr_engine/Include/pip_dlssg_math.h` with tests in `tests/`, per the repo convention.
3. **Frame-rate conditions forced by the bench** (restored at the end): `r_fps_lock` off (`xr_ioc_cmd.cpp:526`), `rs_v_sync` off (`:528`), `r_dlssg off` (`xrRender_console.cpp:999`). The game is launched without `-forcedlssgbridge` for the FPS runs so the bridge's pacer does not shape frame times. Aim: the bench keeps the weapon zoomed itself (dev cvar, approved), so the human does not hold the mouse button for 2+ minutes.
4. **Baseline exe**: build the current branch (`pip-scope-profiling` + phase 0 harness, no optimizations) as `ReleaseTracyProfiler`, keep it as `bin_x64\xrEngine.pipbase.exe` in the repo and in the install. The optimized build later becomes `xrEngine.pipopt.exe`. Both exes carry the same harness and zones, so the only difference is the optimizations.
5. **Tracy command-line tools**: the repo has only `3rd_party/Src/tracy/public` (client). Protocol-72 builds already exist locally from the profiling session: `tracy-capture.exe` and `tracy-csvexport.exe` under `%LOCALAPPDATA%\Temp\opencode\tracy-protocol72\build72-{capture,csvexport}\Release` (the `build-*` folders are another protocol; don't use them), GUI in `%LOCALAPPDATA%\Programs\Tracy-0.11.2`. Temp can be cleaned, so phase 0 copies the two tools next to the GUI. The scripts take `-TracyDir` or `$env:OGSR_TRACY_DIR` (no machine paths in tracked files) and fail with a clear message if the tools are missing.
6. **`tools\run_scope_bench.ps1`**: one command per launch.
   ```powershell
   pwsh tools\run_scope_bench.ps1 -Install <game> -Exe base   # or -Exe opt
   ```
   It: refuses to run while the game runs; deploys the chosen exe as `xrEngine.exe` (keeps the other variants); deploys shaders (reuses `prepare_scope_test.ps1`); writes `_appdata_\pip_bench.ltx` (forced settings + `pip_bench`); starts `tracy-capture -o <logs>\pip_<exe>_<time>.tracy -s <duration>` in the background; launches the game straight into the test save (`-load <save>`); after the game exits, runs `tracy-csvexport` on the trace and prints the bench summary.
7. **`tools\compare_scope_bench.ps1`**: reads the newest base and opt bench CSVs + Tracy CSV exports, writes `docs/SCOPE_OPTIMIZATION_RESULTS.md` (table below) and prints a verdict: "better / no measurable change / worse", using run-to-run spread across the 3 `on` and 3 `off` segments as the noise band.

Tracy overhead: the capture is connected during the bench, so zone overhead is in both exes equally. If the numbers look odd, repeat one run with `-NoTracy` (no capture) to check.

### Phase 1: baseline capture (human)

Same steps as phase 4, run once with `-Exe base`. Purpose: real PiP cost, noise level, and the sub-zone breakdown that phase 2 uses. Agent then updates [SCOPE_PROFILING_REPORT.md](SCOPE_PROFILING_REPORT.md) with a "fixed-camera capture" section.

### Phase 2: brainstorm on a message board

Two models (three optional), one board file, fixed rounds. Coordinator: this session.

- **Board**: `docs/optimization/BOARD.md`, append-only; each entry headed `## R<round> - <model>`. Coordinator writes the brief at the top.
- **Brief**: phase 1 numbers, the PiP pass code path with `path:line`, constraints (no visible change for default-on changes, D3D11 render path only, the DLSS-G bridge untouched, no shader-model upgrade, must keep `r_3dss_pip_share_*` semantics), the format below.
- **Round 1, independent** (models don't see each other): up to 8 ideas each. Per idea: mechanism, code location, expected CPU/GPU saving with the measured number it relies on, visual risk, how to measure it, effort (S/M/L).
- **Round 2, cross-review**: each model reads the other's ideas, checks claims against the code, marks each idea keep/drop/merge with a reason, and may add up to 2 new ideas.
- **Round 3, synthesis** (coordinator): ranked backlog by (expected saving / effort) with visual risk as a gate; each item gets a cvar name and an owner.
- Stop rule: no round 4. Disagreements that the code can't settle become a measurement in phase 3 (ablation), not more discussion.

Candidate directions to seed the brief (not conclusions):

- render-thread sync points: `r_main.sync()` + `ClearState()` + `cleanup_contexts()` run twice per PiP frame (`r2_R_calculate.cpp:477-481, 525-529`);
- shadowed local lights in PiP: skip, cap count, or reuse the main view's shadow maps;
- defaults of `r_3dss_pip_share_sun` / `r_3dss_pip_share_rain` (0) and `r_3dss_pip_details` (1);
- post effects in the PiP combine that the lens cannot show (`phase_combine` PiP branch, `r4_rendertarget_phase_combine.cpp:223-263`);
- static submission cost under the tight PiP frustum (`dsgraph_render_static`, LOD thresholds at the magnified FOV);
- temporal amortization (render PiP every 2nd frame or at reduced rate while the view is still); opt-in only, visible.

Model choice (proposal): `codex` / `gpt-6.2-sol` (medium) and `antigravity` / `gemini-4-neon` (medium), both T1 per the routing table, different providers for independent views. Third optional: `muse` / `muse-wonder-1.0` (medium). Confirm limits in AI Meter before launch.

### Phase 3: implement

- One console cvar per optimization (`r_3dss_pip_opt_<name>`, default on only for changes with no visible effect), so phase 4 can toggle each one and a bad one can be disabled without a rebuild. Document them in `.github/PIP_DLSSG.md`.
- Order by the backlog; after each item, a quick `pip_bench` run by the agent is not possible (needs the game), so the agent checks build + unit tests, and the human ablation in phase 4 covers each cvar.
- Pure logic (e.g. light selection or amortization rules) into `pip_dlssg_math.h` with tests.
- Review: one cross-provider review of the full diff before phase 4.

### Phase 4: final A/B test (human)

See "Human test" below.

## Agents

Coordinator: Claude Opus 5.5, `effort: medium` (this session). It writes briefs, runs the build/test gate, checks results and does the phase 2 synthesis, but does not edit engine code (review fixes go to a worker too). Implementation workers: no Claude, Codex or Gemini models (brainstorm and review may use them). The coordinator's own view enters at the synthesis, so no Claude model brainstorms. Usage checked 2026-12-09 in AI Meter: Muse 16% of the week, Qwen 10% of the month, Mistral Vibe 25% of the month, Grok 32% of the week, Copilot ~0% of the month, OpenAI 28% and Gemini (Antigravity) 48% of the week. Not used: Gemini CLI (out of quota). The Z.ai GLM agent was at 96% of its week, resetting 2026-12-09 ~18:00; it is only needed in phase 3, so check it again then.

| Role | Model (`provider` / `model`) | Reasoning | Tier | Why |
|---|---|---|---|---|
| Brainstorm A | `codex` / `gpt-6.2-astra` | `reasoningEffort: medium` | T0 | strongest GPT; two short rounds, so the top model is cheap here |
| Brainstorm B | `antigravity` / `gemini-4-neon` | `thought_level: medium` | T1 | third family next to GPT and the Claude coordinator |
| P0a: `pip_bench` stats in `pip_dlssg_math.h`, unit tests, CSV/summary writer | `acpRegistry_mistral_vibe` / `mistral-large-4-0` | `thinking: low` (pass explicitly) | T4 | pure logic with a test gate |
| P0b: `pip_bench` command: segment sequencing, forced zoom (dev cvar), cvar save/restore, screenshots | `acpRegistry_mistral_vibe` / `mistral-large-4-0` | `thinking: high` | T4 | riskiest P0 task: forced zoom touches weapon state in `xrGame`, and GA zooms through its own script |
| P0c: Tracy sub-zones (CPU + GPU) | `acpRegistry_mistral_vibe` / `mistral-large-4-0` | `thinking: low` | T4 | mechanical, exact locations given |
| P0d: `run_scope_bench.ps1`, `compare_scope_bench.ps1`, Tracy tool copy | `acpRegistry_mistral_vibe` / `mistral-large-4-0` | `thinking: low` | T4 | scripts against a clear spec, reuse `prepare_scope_test.ps1` |
| P3: optimizations touching PiP/main shared state (sync points, shadows, sun/rain sharing) | `muse` / `muse-spark-1.3` | `reasoningEffort: high` (default is max; pass high) | T2 | cross-pass invariants are judgment work, so it starts higher; fallback `acpRegistry_qwen_tokenplan` / `qwen4-max(openai)`, `reasoning_effort: high` |
| P3: simple optimizations (cvar defaults, skipping effects in the PiP combine) | `acpRegistry_glm_agent` / `glm-5.3-flash` (Z.ai) | `thought_level: high` (default is max; pass high) | T4 | bounded edits; the synthesis brief names file, lines and cvar; fallback `acpRegistry_qwen_tokenplan` / `qwen3.8-max(openai)`, `reasoning_effort: medium` |
| Docs and results write-up | `acpRegistry_mistral_vibe` / `mistral-large-4-0` | `thinking: low` | T4 | copy work |
| Review (P0 diff and full P3 diff) | `codex` / `gpt-6.2-sol` | `reasoningEffort: medium`; fix re-checks `low` | review | different family from the coordinator; focus checklist + `COVERED:` line |

Rules for the run:

- Estimate low, step up on failure: a worker that fails its gate twice moves one step up, then to T2 `muse` / `muse-spark-1.3`, `reasoningEffort: high`.
  - P0 tasks (Mistral Large): T3 step is `acpRegistry_github_copilot` / `mai-code-2`, `reasoning_effort: medium`. Its monthly pool is unused and it moves load off Mistral Vibe, which carries all of P0. Copilot runs one long task at a time.
  - P3 simple optimizations (Z.ai GLM 5.3 Flash): T3 step is `acpRegistry_qwen_tokenplan` / `qwen3.8-max(openai)`, `reasoning_effort: medium` (Qwen at 10% of the month), so a Z.ai quota problem does not also block the fallback.
- One checkout, one branch, file ownership per worker (bench: `xr_3da` console + `r2_R_calculate.cpp` timer + `pip_dlssg_math.h` + `tests/`; zones: `r4_R_render.cpp`, `r2_R_lights.cpp`, `r4_rendertarget_phase_combine.cpp`; scripts: `tools/`). Workers don't build the engine; the coordinator runs `msbuild` and `tests\run_tests.cmd` as the gate, so two engine builds never run at once.
- Brainstorm workers only read code and write to `docs/optimization/BOARD.md`; they don't edit code.
- Re-check AI Meter before each phase; if a listed provider is rate-limited, the coordinator asks before switching.

## Checkpoints

After each phase (and before each human test) the coordinator updates `docs/optimization/CHECKPOINT.md` and asks the user to compact or clear the session. The file holds everything a fresh session needs: phase done, commits (SHA + one line), decisions with their reason, worker outcomes (model, pass/fail, step-ups), measured numbers, open questions, and the exact next step with its brief. It is committed with the phase's work. The next session starts by reading this plan and `CHECKPOINT.md`, not the transcript.

## Human test

What you need: the GA install (`E:\Gry\OGSR-GA`), the test save with the AK-74 + PSO already attached (save `test`, confirmed), ~20 minutes, no other heavy programs running. Don't touch the mouse during a bench.

### Steps

1. Close the game. Point the script at the Tracy CLI tools once per shell (they ship in `%LOCALAPPDATA%\Programs\Tracy-<version>` on this machine):
   ```powershell
   $env:OGSR_TRACY_DIR = "$env:LOCALAPPDATA\Programs\Tracy-0.11.2"   # folder with tracy-capture.exe and tracy-csvexport.exe
   ```
   (or pass `-TracyDir <folder>`; without Tracy tools the runs work too, only with `-NoTracy`). In the repo folder:
   ```powershell
   pwsh tools\run_scope_bench.ps1 -Install E:\Gry\OGSR-GA -Exe base
   ```
   The game starts by itself and loads the save (`test` by default, `-Save <name>` to change).
2. Don't move or touch the mouse for about 2.5 minutes while the bench runs (the save starts you facing the test spot). If the on-screen text says "aim lost", the segment is repeated automatically.
3. The game quits by itself when the bench is done ("BENCH DONE", then `quit`). The script prints the summary, saves the Tracy trace + CSV exports and writes a run manifest.
4. Repeat steps 1-3 with `-Exe opt`.
5. Run:
   ```powershell
   pwsh tools\compare_scope_bench.ps1 -Install E:\Gry\OGSR-GA
   ```
   It writes `docs/SCOPE_OPTIMIZATION_RESULTS.md` and prints the verdict.
6. Image check: each run's bench takes a screenshot at the end of each `on` segment (`_appdata_\screenshots`). The compare script writes a `Screenshots` table in the results file pairing the base and opt shots side by side by on-segment order (1, 3, 5), one image per cell, missing ones marked. Look at them; note any difference.
7. Optional ablation (if the result is unclear or something looks wrong): `pwsh tools\run_scope_bench.ps1 -Install E:\Gry\OGSR-GA -Exe opt -Ablate` runs the bench once per optimization cvar turned off. Takes ~3 min per cvar.

Report back: the verdict line, the results file, any visual difference with the screenshot names.

### Results table (filled by the compare script)

| Exe | PiP | Avg FPS | 1% low | Frame time mean / p95 | PiP CPU (QPC) | `pip_scope_pass` CPU | `pip_render` GPU |
|---|---|---:|---:|---:|---:|---:|---:|
| base | off | | | | - | - | - |
| base | on | | | | | | |
| opt | off | | | | - | - | - |
| opt | on | | | | | | |

Plus: PiP cost (on - off frame time) for base and opt, the change in %, the noise band, discarded-frame count, Tracy sub-zone table for base vs opt.

## Risks

- Scene noise (NPCs, weather, time of day) changes frame time between runs. Mitigated by the save, interleaved off/on segments and reporting the noise band; still unverified how stable the test spot is until phase 1.
- GA runs its own `ogsr_3dss.script` with dynamic zoom; the bench must not change the zoom step. The bench records the effective PiP FOV per frame to catch that.
- Optimizations that touch shared state between the PiP and main pass (sun/rain sharing, static frame reset) can break the main view (see the fixes in [SCOPE_TEST_PLAN.md](SCOPE_TEST_PLAN.md) rows 4-6). Phase 4 should also run test plan rows 1, 4, 5, 6 on the opt exe.
