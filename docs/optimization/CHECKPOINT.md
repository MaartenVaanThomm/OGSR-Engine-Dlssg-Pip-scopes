# PiP scope optimization: checkpoint

Plan: [../SCOPE_OPTIMIZATION_PLAN.md](../SCOPE_OPTIMIZATION_PLAN.md). Phase 0 contract: [P0_SPEC.md](P0_SPEC.md) (its "Revision 1" section wins over the text above it). Baseline numbers: [../SCOPE_PROFILING_REPORT.md](../SCOPE_PROFILING_REPORT.md), section "Fixed-camera baseline (phase 1)". Brainstorm and ranked backlog: [BOARD.md](BOARD.md), section "R3 - coordinator synthesis". A fresh session reads the plan, then this file, then BOARD.md R3.

## Status (2026-12-10)

- **Phases 0-3 done** (including fix round 3). **Phase 4 (human A/B) is next**, after a compact.
- Branch `pip-scope-optimization`. Commits: `33bc22322` plan; `595774975` phase 0; `2892d9b38` `-start` launch fix; `9f760a2b9` compare-script CSV fix; `766fd44fe` bench screenshot-frame fix; `ff630c492` phase 1 docs; `ceabcf497` phase 2 (BOARD.md); `fe1801e2f` phase 3; `13cbc6f28` model-escalation rule; fix round 3 = the commit that adds this version of the file. The `fork` remote is archived (push returns 403): commits are local only.
- Baseline exe: `bin_x64\xrEngine.pipbase.exe` = build of `766fd44fe`, ReleaseTracyProfiler, SHA-256 prefix `ba97f50a3d704050`.
- Optimized exe: `bin_x64\xrEngine.pipopt.exe` = phase 3 tree, ReleaseTracyProfiler (`CONFIGURATION_GA=ReleaseTracyProfiler`, `-t:Rebuild`), SHA-256 prefix `767b8c3fdaa434c9` (after fix round 3). Both local only (`bin_x64` is gitignored). Switching between Release and Tracy configs needs `-t:Rebuild` (intermediates are shared).

## Phase 3 outcome

- Seven default-on cvars `r_3dss_pip_opt_*` (all default 1; 0 = old behavior), documented in `.github/PIP_DLSSG.md`: `lens_bounds`, `light_faces`, `combine_direct`, `skip_dead`, `mrt_trim`, `details_cull`, `sun_frustum`. Opt-in #8-#10 not implemented (reserve if phase 4 misses the target).
- Briefs and review write-ups: `docs/optimization/briefs/` (COMMON, P3_0x item briefs, P3_REVIEW, P3_FIX1, P3_FIX2, P3_FIX3).
- Workers: muse-spark-1.3 high (#1, #2, #7), glm-5.3-flash Z.ai (#3-#6), fix round 1 muse-wonder-1.0 high (step-up after #1 shipped a never-running path) + glm; fix rounds 2 and 3 Claude Sonnet 5.5 high (user choice: Muse weekly quota exhausted until 2026-12-14). Reviews: gpt-6.2-sol medium, two low re-checks.
- Gate: Release + ReleaseTracyProfiler full rebuilds clean; `tests\run_tests.cmd` 79/79.
- Dependencies: `combine_direct` and `sun_frustum` act only on frames where `lens_bounds` took its tight path; the tight path needs the weapon aimed, idle and the HUD still for 4 frames (`g_3dss_pip_weapon_settled`, `Weapon.cpp`, `player_hud.cpp`), so walking while aimed falls back to the old cost. Tracy plot `pip_lens_bounds_fallback` shows how often.
- Other Tracy plots: `pip_lens_bounds_w/h`, `pip_light_faces_in/rejected/drawn`, `pip_details_slots`, `pip_sun_casters`.

## Fix round 3 (re-check 2 finding, resolved)

`lens_bounds`: the HUD motion detector (`player_hud.cpp` end of `update`) now compares the final weapon attachment transform `m_item_transform` relative to the camera (covers the separated-hands anchor bone and script-anim items) plus every weapon-model bone in model space (covers aim/idle animations moving the lens bone), after this frame's `CalculateBones`. Runs only with `r_3dss_pip`, `r_3dss_pip_opt_lens_bounds` and zoom on. Helper `PipTransformDelta` in `pip_dlssg_math.h`, 2 new tests. Not re-reviewed (coordinator read the diff). A/B risk: weapons with a looping aimed-idle bone animation (breathing sway) stay on the formula path, so no `lens_bounds` saving on them; check `pip_lens_bounds_fallback` per weapon.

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

1. Bench: `run_scope_bench.ps1 -Exe opt` vs the baseline run; compare PiP cost (target <= 2.37 ms, baseline 3.39 ms).
2. Per-cvar ablation (each `r_3dss_pip_opt_*` at 0 in turn) for its share of the saving.
3. Human visual A/B per the watch list above; any item with a visible change gets default 0.
4. If the target is missed: opt-in #8 `point_shadows_off`, #9 `lod_bias` (glm), #10 `hom` (muse, from 2026-12-14).

## Phase 4 bench 1 (2026-12-10)

Run `pip_run_opt_20261210_112912`: PiP cost **3.09 ms** (noise 0.11) vs 3.39 baseline, target 2.37 missed. `pip_lens_bounds_fallback` = 1 on all 6866 PiP frames although aimed (`pip_aim_k` 1.0), bounds stuck at 0.68 x 0.95, `light_faces` rejected 0: `lens_bounds`, `light_faces`, `combine_direct`, `sun_frustum` inactive; the 0.30 ms came from `skip_dead`, `mrt_trim`, `details_cull`. Fix round 4 (brief `briefs/P3_FIX4.md`, Claude Sonnet 5.5 high): diagnose the gate, then fix; if sway is the cause, item #11 `r_3dss_pip_opt_lens_motion_pad` (graded padding from measured motion instead of a binary fallback). Plots: `tracy-csvexport -u -p -f pip_scope_pass <trace>`.

**Fix round 4 result (uncommitted, under review `briefs/P3_REVIEW4.md`, gpt-6.2-sol medium):** cause was a missing lens registration, not sway: only `susat` / `3dss_pso` eyecup lenses registered a disc, GA's PSO uses the generic `3dss_reticle` (`pip_lens_bounds_reason` = no registration on 6917/6917 frames; `pip_gate_hud_motion` 0.6%, `d_pos`/`d_rot` ~0). Fix: all 3DSS lenses register (radius 0.5 x lens scale, up to 4 meshes unioned), Specter pad only for the Specter reticle type. #11 `lens_motion_pad` not needed (no continuous motion). Run `pip_run_opt_20261210_120518`: **PiP cost 1.36 ms** (noise 0.10), target 2.37 met; fallback 0.012; rect 0.265 x 0.408; shadowed lights in PiP 60 -> 13, light faces drawn 54 -> 12. Tests 80/80, Release + Tracy clean, `pipopt.exe` `3a11133d96128263`. New gate plots: `pip_lens_bounds_reason`, `pip_gate_*`. A/B: the tight path and its dependents run on a common scope for the first time.

## Later test coverage (user request, 2026-12-10)

1. Other scopes: extend the test script to spawn and equip more scopes (not only AK-74 + PSO).
2. Different zoom levels, ideally scripted.
3. Movement in game: scripted strafe right/left and forward/back, switching every few seconds so the player stays around a center point.
4. The SWR install case (`tools\setup_swr_test.ps1`).

## After phase 4 (user request, 2026-12-10)

Another review / brainstorm round for missed optimizations, with the phase 4 bench and ablation data (where the remaining PiP cost sits) as input. Include online research first: how shipped games and engines render PiP scopes and related secondary views (mirrors, portals, planar reflections, security cameras), e.g. GDC/SIGGRAPH talks, engine docs, postmortems. Look for an established modern approach we missed, and compare each technique with what this fork does. Plan: [RESEARCH_ROUND_PLAN.md](RESEARCH_ROUND_PLAN.md) (structure C: lead + three specialists, staged rounds, output `BOARD2.md`; chosen 2026-12-10).

## Open questions

- None.
