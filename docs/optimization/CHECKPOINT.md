# PiP scope optimization: checkpoint

Plan: [../SCOPE_OPTIMIZATION_PLAN.md](../SCOPE_OPTIMIZATION_PLAN.md). Phase 0 contract: [P0_SPEC.md](P0_SPEC.md) (its "Revision 1" section wins over the text above it). A fresh session reads the plan, then this file.

## Status (2026-12-09, late evening)

- **Phase 0 done** (harness, sub-zones, scripts, baseline exe). **Phase 1 (human baseline capture) is next**, waiting for the user.
- Branch `pip-scope-optimization` (from `pip-scope-profiling`). Commits: `33bc22322` plan + checkpoint; phase 0 commit = the one that adds this version of the file (`git log -1 -- docs/optimization/CHECKPOINT.md`).
- Baseline exe: `bin_x64\xrEngine.pipbase.exe` (ReleaseTracyProfiler, SHA-256 prefix `c3aff8326ba692b3`; `bin_x64` is gitignored, so the exe is local only). `bin_x64\xrEngine.exe` is the same build right now. A plain Release build of the same tree was kept in the scratchpad only (not needed later).
- Gate at commit: `tests\run_tests.cmd` 43 tests pass; `Release` and `ReleaseTracyProfiler` (`CONFIGURATION_GA=ReleaseTracyProfiler`, `-t:Rebuild` when switching configs) build with exit 0; `pip_rr_*` zone names present in the Tracy exe.

## What phase 0 built

| Part | Files | Notes |
|---|---|---|
| Bench stats, sequencer, frame driver (pure, tested) | `ogsr_engine/Include/pip_dlssg_math.h` (bench section), `tests/test_pip_bench.cpp` | `BenchFrameDriver` pairs each `fTimeDeltaReal` sample with the render snapshot of the frame it measures (callback at `dwFrame` F describes render F-1) |
| `pip_bench <tag> [quit]` / `pip_bench stop`, `pip_bench_hold_zoom` | `ogsr_engine/xrGame/pip_bench.{h,cpp}`, hooks in `Actor.cpp`, `console_commands.cpp`, `Level_network.cpp` (unload), `GamePersistent.cpp` (app exit) | arms until actor + scoped weapon ready (60 s), 8 s delay, 5 s warm-up, 6x20 s off/on, 1 s settle, retry <90% counted, forces fps lock/vsync/DLSS-G off and restores, forced zoom via the normal zoom action, screenshots mid on-segment, auto-quit |
| Render snapshot + pass CPU timer | `r2_R_calculate.cpp` (`g_pip_bench_snap`, `PipBench_UnbindRenderTargets`) | always compiled |
| Tracy sub-zones | `pip_tracy_zones.h`, `r4_R_render.cpp`, `r2_R_lights.cpp`, `r4_rendertarget_phase_combine.cpp`; table in `docs/TRACY_SCOPE_PROFILING.md` | each `rr_`/`rl_` zone has a `pip_` twin active only in the PiP pass |
| Scripts | `tools/run_scope_bench.ps1`, `tools/compare_scope_bench.ps1` | run manifest JSON per launch; verdict better / worse / no measurable change / inconclusive, threshold = noise_base + noise_opt |

Launch line used by the script: `xrEngine.exe -$cfg_load pip_bench -start server(test/single/alife/load) client(localhost)` (no space after `-$`; `-start` must be last). Phase 1 found that `-load test` crashes at startup (null luabind allocator, upstream bug), so it was replaced. The script sets `keypress_on_start off` in the GA `user_ogsr.ltx`.

## Worker outcomes (phase 0)

| Task | Model | Result |
|---|---|---|
| P0a stats + tests | Mistral Large 4, low | pass first try |
| P0b bench command | Mistral Large 4, high | review: 3 blockers + issues; fix round 1 (Mistral high) partly failed re-check + HW.h compile fix (Mistral low) -> stepped up: Copilot `mai-code-2` medium for fix rounds 3-4, passed |
| P0c zones | Mistral Large 4, low | review fixes OK; Tracy `__LINE__` collision fixed in one more Mistral low pass |
| P0d scripts | Mistral Large 4, low | review + re-check failures -> stepped up to Mistral high for rounds 3-4, passed (tested with fake exes) |
| Review | `codex`/`gpt-6.2-sol` medium, re-checks low (2) | 13 findings -> spec Revision 1 (R1-R16); second re-check found a screenshot regression, fixed; coordinator verified the last small round itself (diff + gate) instead of a 4th review |

Lesson: workers can't build the engine, so compile errors in Tracy-only code surface only at the coordinator's `ReleaseTracyProfiler` build — always build both configs at the gate.

## Decisions (user-confirmed, unchanged from planning)

| Topic | Decision |
|---|---|
| Test save | `test` in `E:\Gry\OGSR-GA` (AK-74 + PSO) |
| Tracy tools | CLI copied to `%LOCALAPPDATA%\Programs\Tracy-0.11.2` next to the GUI; scripts use `-TracyDir` / `$env:OGSR_TRACY_DIR` |
| Brainstorm (phase 2) | after the baseline; `codex`/`gpt-6.2-astra` medium + `antigravity`/`gemini-4-neon` medium; board `docs/optimization/BOARD.md`, rounds per plan |
| P3 workers | shared-state: `muse`/`muse-spark-1.3` high; simple: `acpRegistry_glm_agent`/`glm-5.3-flash` (Z.ai) `thought_level: high` — Z.ai quota reset 2026-12-09, no fallback needed (user) |
| Review | `codex`/`gpt-6.2-sol` medium, re-checks low |
| Coordinator | does not edit engine code; checkpoints + compact after each phase |

## Next step: phase 1 (human)

1. In pwsh, repo root: `$env:OGSR_TRACY_DIR = "$env:LOCALAPPDATA\Programs\Tracy-0.11.2"`
2. `pwsh tools\run_scope_bench.ps1 -Install E:\Gry\OGSR-GA -Exe base`
3. Don't touch mouse/keyboard ~3 min; the game loads the save, the bench zooms, runs, shows "BENCH DONE" and quits.
4. Send the script's printed summary + the manifest path (`E:\Gry\OGSR-GA\_appdata_\logs\pip_run_base_*.json`) to the coordinator.

Then the coordinator: checks the manifest + Tracy CSV exports (first real check of the csvexport parsing), adds the "fixed-camera capture" section to `docs/SCOPE_PROFILING_REPORT.md`, sets the real target (plan "Goal"), updates this file, asks to compact, and starts phase 2 (brainstorm brief in `docs/optimization/BOARD.md`).

If the run fails: the newest `E:\Gry\OGSR-GA\_appdata_\logs\*.log` (lines `[pip_bench]`) + the script output.

## Usage snapshot (AI Meter, 2026-12-09 ~20:00)

Mistral Vibe 28% month; Z.ai 0% week; Claude 8% 5 h / 43% week; OpenAI 37% week; Antigravity 50% week; Muse 33% week; Copilot ~0%; Qwen 10% month. Re-check before phase 2.

## Open questions

None.
