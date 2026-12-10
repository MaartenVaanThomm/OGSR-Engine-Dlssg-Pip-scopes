# PiP scope optimization: checkpoint

Plan: [../SCOPE_OPTIMIZATION_PLAN.md](../SCOPE_OPTIMIZATION_PLAN.md). Phase 0 contract: [P0_SPEC.md](P0_SPEC.md) (its "Revision 1" section wins over the text above it). Baseline numbers: [../SCOPE_PROFILING_REPORT.md](../SCOPE_PROFILING_REPORT.md), section "Fixed-camera baseline (phase 1)". Brainstorm and ranked backlog: [BOARD.md](BOARD.md), section "R3 - coordinator synthesis". A fresh session reads the plan, then this file, then BOARD.md R3.

## Status (2026-12-10)

- **Phases 0-3 done.** **Phase 4 (human A/B) is next**, after a compact and the user's decision on the open `lens_bounds` finding (below).
- Branch `pip-scope-optimization`. Commits: `33bc22322` plan; `595774975` phase 0; `2892d9b38` `-start` launch fix; `9f760a2b9` compare-script CSV fix; `766fd44fe` bench screenshot-frame fix; `ff630c492` phase 1 docs; `ceabcf497` phase 2 (BOARD.md); phase 3 = the commit that adds this version of the file.
- Baseline exe: `bin_x64\xrEngine.pipbase.exe` = build of `766fd44fe`, ReleaseTracyProfiler, SHA-256 prefix `ba97f50a3d704050`.
- Optimized exe: `bin_x64\xrEngine.pipopt.exe` = phase 3 tree, ReleaseTracyProfiler (`CONFIGURATION_GA=ReleaseTracyProfiler`, `-t:Rebuild`), SHA-256 prefix `2f78984ee38dcc3f`. Both local only (`bin_x64` is gitignored). Switching between Release and Tracy configs needs `-t:Rebuild` (intermediates are shared).

## Phase 3 outcome

- Seven default-on cvars `r_3dss_pip_opt_*` (all default 1; 0 = old behavior), documented in `.github/PIP_DLSSG.md`: `lens_bounds`, `light_faces`, `combine_direct`, `skip_dead`, `mrt_trim`, `details_cull`, `sun_frustum`. Opt-in #8-#10 not implemented (reserve if phase 4 misses the target).
- Briefs and review write-ups: `docs/optimization/briefs/` (COMMON, P3_0x item briefs, P3_REVIEW, P3_FIX1, P3_FIX2).
- Workers: muse-spark-1.3 high (#1, #2, #7), glm-5.3-flash Z.ai (#3-#6), fix round 1 muse-wonder-1.0 high (step-up after #1 shipped a never-running path) + glm; fix round 2 Claude Sonnet 5.5 high (user choice: Muse weekly quota exhausted until 2026-12-14). Reviews: gpt-6.2-sol medium, two low re-checks.
- Gate: Release + ReleaseTracyProfiler full rebuilds clean; `tests\run_tests.cmd` 77/77.
- Dependencies: `combine_direct` and `sun_frustum` act only on frames where `lens_bounds` took its tight path; the tight path needs the weapon aimed, idle and the HUD still for 4 frames (`g_3dss_pip_weapon_settled`, `Weapon.cpp`, `player_hud.cpp`), so walking while aimed falls back to the old cost. Tracy plot `pip_lens_bounds_fallback` shows how often.
- Other Tracy plots: `pip_lens_bounds_w/h`, `pip_light_faces_in/rejected/drawn`, `pip_details_slots`, `pip_sun_casters`.

## Open finding (re-check 2, gpt-6.2-sol)

`lens_bounds`: the HUD motion detector measures the HUD root `m_transform` only; a separated-hands aimed-idle animation can move the attachment bone (and the lens) while the root is still (`player_hud.cpp:1241, 1459`). The coordinator's view: the steady gate also limits the registered lens-center shift between frames (`kPipLensMaxShiftUv` 0.02, covered by the pad), so only abrupt bone motion would escape; the failure is a visible lens-edge artifact, not a crash. Reviewer verdicts: `lens_bounds` fix needed, `combine_direct` and `sun_frustum` risky-keep-default-0 (they depend on it), the other four ok. Options: fix round 3 (compare the lens pose after bone updates), or phase 4 with an explicit lens-edge check and default 0 for any item that shows an artifact.

## Phase 4 A/B watch list (from worker and review reports)

Lens edges and rim on recoil, fast flicks, firing, reloading, aimed idle animation; PSO / SUSAT / Specter-type reticles; thermal vision; bullet tracers in the scope; puddles in rain (near and far); `r_3dss_pip_res_scale` < 1; grass at the lens edge (wind, walking through it); point-light shadows at the lens edge; sun shadows while the tight path toggles; check that `pip_lens_bounds_fallback` reaches 0 when standing aimed.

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
| Model escalation | `T0` models (`muse-wonder-1.0`, `gpt-6.2-astra`, `claude-opus-5-5`, `gemini-4-carbon`) only with explicit user approval; escalate by raising effort on the same model first (`muse-spark-1.3` `max`). Muse weekly quota exhausted until 2026-12-14 |
| Coordinator | does not edit engine code (tools/docs one-liners OK); checkpoints + compact after each phase |

## Next step: phase 4

1. User decision on the open `lens_bounds` finding (fix round 3 first, or go straight to A/B).
2. Bench: `run_scope_bench.ps1 -Exe opt` vs the baseline run; compare PiP cost (target <= 2.37 ms, baseline 3.39 ms).
3. Per-cvar ablation (each `r_3dss_pip_opt_*` at 0 in turn) for its share of the saving.
4. Human visual A/B per the watch list above; any item with a visible change gets default 0.
5. If the target is missed: opt-in #8 `point_shadows_off`, #9 `lod_bias` (glm), #10 `hom` (muse, from 2026-12-14).

## Open questions

- `lens_bounds` open finding: fix round 3 or A/B first (see above).
