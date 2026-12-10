# PiP scope optimization: checkpoint

Plan: [../SCOPE_OPTIMIZATION_PLAN.md](../SCOPE_OPTIMIZATION_PLAN.md). Phase 0 contract: [P0_SPEC.md](P0_SPEC.md) (its "Revision 1" section wins over the text above it). Baseline numbers: [../SCOPE_PROFILING_REPORT.md](../SCOPE_PROFILING_REPORT.md), section "Fixed-camera baseline (phase 1)". Brainstorm and ranked backlog: [BOARD.md](BOARD.md), section "R3 - coordinator synthesis". A fresh session reads the plan, then this file, then BOARD.md R3.

## Status (2026-12-10)

- **Phases 0, 1 and 2 done.** **Phase 3 (implement) is next**, waiting for the user's go-ahead after a compact.
- Branch `pip-scope-optimization`. Commits: `33bc22322` plan; `595774975` phase 0; `2892d9b38` `-start` launch fix; `9f760a2b9` compare-script CSV fix; `766fd44fe` bench screenshot-frame fix; `ff630c492` phase 1 docs; phase 2 = the commit that adds this version of the file (BOARD.md).
- Baseline exe: `bin_x64\xrEngine.pipbase.exe` = build of `766fd44fe`, ReleaseTracyProfiler, SHA-256 prefix `ba97f50a3d704050` (local only, `bin_x64` is gitignored). The Release config has not been rebuilt since `766fd44fe`: build it at the next gate.

## Baseline (run `pip_run_base_20261210_011316.json`)

PiP off 155.2 FPS / 6.44 ms, on 101.7 FPS / 9.83 ms, **cost 3.39 ms** (noise 0.15 ms). Target: cost <= 2.37 ms. Tracy: `pip_scope_pass` 2.99 ms CPU, `pip_render` 3.76 ms GPU (GPU-bound); PiP lights 1.15 CPU / 1.24 GPU (2-2.5x main). Compare costs, not absolute FPS (launch-to-launch drift ~8%).

## Phase 2 outcome

- Board: `codex`/`gpt-6.2-astra` high + `antigravity`/`gemini-4-neon` high (user asked for high), rounds 1 and 2 run in parallel, each model wrote its own file which the coordinator appended verbatim. Both completed first try.
- Coordinator-verified key fact: the current PiP scissor is 94.9% x 68.0% of the screen and the cull frustum ~98% of the PiP FOV at the test settings (`r2_R_calculate.cpp:492-509, 526-527`): the "tight" bounds are not tight.
- Backlog (BOARD.md R3), default-on candidates: 1 `lens_bounds` (muse), 2 `light_faces` (muse), 3 `combine_direct`, 4 `skip_dead`, 5 `mrt_trim` (glm, one worker in sequence), 6 `details_cull` (glm), 7 `sun_frustum` (muse, after #1). Opt-in: 8 `point_shadows_off`, 9 `lod_bias` (glm), 10 `hom` (muse, only if needed). Dropped: `share_light_smap`, main `vis.visible` reuse, `mark_invisible` reuse, scissor-clipped copies, `smap_main_lod`.
- Usage at launch (AI Meter): OpenAI week 39%, Antigravity Gemini week 58%, Z.ai 1% (5 h and week).

## Decisions (user-confirmed, unchanged)

| Topic | Decision |
|---|---|
| Test save | `test` in `E:\Gry\OGSR-GA` (AK-74 + PSO, village view) |
| Tracy tools | CLI in `%LOCALAPPDATA%\Programs\Tracy-0.11.2`; scripts use `$env:OGSR_TRACY_DIR` |
| P3 workers | shared-state: `muse`/`muse-spark-1.3` `reasoningEffort: high`; simple: `acpRegistry_glm_agent`/`glm-5.3-flash` (Z.ai) `thought_level: high` |
| Review | `codex`/`gpt-6.2-sol` medium, re-checks low |
| Coordinator | does not edit engine code (tools/docs one-liners OK); checkpoints + compact after each phase |

## Next step: phase 3

1. Check AI Meter (Muse, Z.ai).
2. Brief per item from BOARD.md R3 (and the R1/R2 entries it merges): cvar `r_3dss_pip_opt_<name>` registered in `xrRender_console.cpp` next to the other `r_3dss_pip_*`, default per R3, behavior identical to today when 0; pure logic into `pip_dlssg_math.h` with a test; Tracy zone/plot named; doc row in `.github/PIP_DLSSG.md`; workers don't build; coordinator gate = `msbuild` Release + ReleaseTracyProfiler + `tests\run_tests.cmd`.
3. Run #1 then #2 (muse, sequence) alongside #3-#5 (one glm worker) and #6 (another glm worker); file ownership in each brief. Then #7, then opt-in #8-#9.
4. One `codex`/`gpt-6.2-sol` review of the full diff; fixes go to a worker.
5. Build `xrEngine.pipopt.exe`; checkpoint; phase 4 (human A/B with `run_scope_bench.ps1 -Exe opt` + per-cvar ablation).

## Open questions

None.
