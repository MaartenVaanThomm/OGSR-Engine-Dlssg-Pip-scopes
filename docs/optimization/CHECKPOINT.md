# PiP scope optimization: checkpoint

## Current status · 13 December 2026 · OpenAI GPT-6.3 Astra

Start with the [renderer summary](SUMMARY.md) and [expanded testing results](PHASE8_RESULTS.md). The representative queue finished and requires no restart. Human visual acceptance and timing follow-ups remain open. The expanded harness builds on the replay work through `d023920df`. Earlier entries describe the state at the time, including superseded branch, process and launch instructions.

## Original renderer work

Plan: [../SCOPE_OPTIMIZATION_PLAN.md](../SCOPE_OPTIMIZATION_PLAN.md). Phase 0 contract: [P0_SPEC.md](P0_SPEC.md) (its "Revision 1" section wins over the text above it). Baseline numbers: [../SCOPE_PROFILING_REPORT.md](../SCOPE_PROFILING_REPORT.md), section "Fixed-camera baseline (phase 1)". Brainstorm and ranked backlog: [BOARD.md](BOARD.md), section "R3 - coordinator synthesis". A fresh session reads the plan, then this file, then BOARD.md R3.

## Status (2026-12-12)

- **Phase 4, visual acceptance pending.** See the [implementation report](SUMMARY.md) and [benchmark results](../SCOPE_OPTIMIZATION_RESULTS.md). Earlier sections below record decisions at the time.
- Branch `pip-scope-optimization`. Commits: `33bc22322` plan; `595774975` phase 0; `2892d9b38` `-start` launch fix; `9f760a2b9` compare-script CSV fix; `766fd44fe` bench screenshot-frame fix; `ff630c492` phase 1 docs; `ceabcf497` phase 2 (BOARD.md); `fe1801e2f` phase 3; `13cbc6f28` model-escalation rule; `42f2faab5` fix round 3; `99a546fc0` fix round 4 (+ research plan); `ba378ed61` round 5, `721c1c8bf` round 6, `be5936cd4` round 7, `0aa0d6d65` round 8, `5cb8930a5` round 9, `6c1fbddec` round 10. The `fork` remote is archived (push returns 403): commits are local only.
- Baseline exe: `bin_x64\xrEngine.pipbase.exe` = build of `766fd44fe`, ReleaseTracyProfiler, SHA-256 prefix `ba97f50a3d704050`.
- Optimized exe: `bin_x64\xrEngine.pipopt.exe` = phase 3 tree, ReleaseTracyProfiler (`CONFIGURATION_GA=ReleaseTracyProfiler`, `-t:Rebuild`), SHA-256 prefix `54e1e2fe339fa88d` (round 10, 6c1fbddec, before the upstream merge. Round 9 was `6eb6c8c10e3868b5`, round 8 was `bb04f6fa313353db`, round 7 was `6ee30b9223f50587`, round 6 was `95d246756b110cb6`, round 5 was `3946ac17f59efe0e`, round 4 was `3a11133d96128263`, round 3 `767b8c3fdaa434c9`). Both local only (`bin_x64` is gitignored). Switching between Release and Tracy configs needs `-t:Rebuild` (intermediates are shared).

## Phase 3 outcome

- Seven default-on cvars `r_3dss_pip_opt_*` (all default 1; 0 = old behavior), documented in `.github/PIP_DLSSG.md`: `lens_bounds`, `light_faces`, `combine_direct`, `skip_dead`, `mrt_trim`, `details_cull`, `sun_frustum`. Opt-in #8-#10 not implemented (reserve if phase 4 misses the target).
- Briefs and review write-ups: `docs/optimization/briefs/` (COMMON, P3_0x item briefs, P3_REVIEW, P3_FIX1-5, P3_REVIEW4, P3_RECHECK5).
- Workers: muse-spark-1.3 high (#1, #2, #7), glm-5.3-flash Z.ai (#3-#6), fix round 1 muse-wonder-1.0 high (step-up after #1 shipped a never-running path) + glm; fix rounds 2-4 Claude Sonnet 5.5 high (user choice while the Muse quota was exhausted), fix round 5 muse-spark-1.3 high. Reviews: gpt-6.2-sol medium, two low re-checks.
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
| Model escalation | `T0` models (`muse-wonder-1.0`, `gpt-6.2-astra`, `claude-opus-5-5`, `gemini-4-carbon`) only with explicit user approval; escalate by raising effort on the same model first (`muse-spark-1.3` `max`). User upgraded the Muse subscription (2026-12-10): Muse available again |
| Coordinator | does not edit engine code (tools/docs one-liners OK); checkpoints + compact after each phase |

## Original phase 4 checklist

1. Bench: `run_scope_bench.ps1 -Exe opt` vs the baseline run; compare PiP cost (target <= 2.37 ms, baseline 3.39 ms).
2. Per-cvar ablation (each `r_3dss_pip_opt_*` at 0 in turn) for its share of the saving.
3. Human visual A/B per the watch list above; any item with a visible change gets default 0.
4. If the target is missed: opt-in #8 `point_shadows_off`, #9 `lod_bias` (glm), #10 `hom` (muse, from 2026-12-14).

## Phase 4 bench 1 (2026-12-10)

Run `pip_run_opt_20261210_112912`: PiP cost **3.09 ms** (noise 0.11) vs 3.39 baseline, target 2.37 missed. `pip_lens_bounds_fallback` = 1 on all 6866 PiP frames although aimed (`pip_aim_k` 1.0), bounds stuck at 0.68 x 0.95, `light_faces` rejected 0: `lens_bounds`, `light_faces`, `combine_direct`, `sun_frustum` inactive; the 0.30 ms came from `skip_dead`, `mrt_trim`, `details_cull`. Fix round 4 (brief `briefs/P3_FIX4.md`, Claude Sonnet 5.5 high): diagnose the gate, then fix; if sway is the cause, item #11 `r_3dss_pip_opt_lens_motion_pad` (graded padding from measured motion instead of a binary fallback). Plots: `tracy-csvexport -u -p -f pip_scope_pass <trace>`.

**Fix round 4 result (committed `99a546fc0`; review `briefs/P3_REVIEW4.md`, gpt-6.2-sol medium, found 2 bugs + 2 risks + 2 nits -> round 5):** cause was a missing lens registration, not sway: only `susat` / `3dss_pso` eyecup lenses registered a disc, GA's PSO uses the generic `3dss_reticle` (`pip_lens_bounds_reason` = no registration on 6917/6917 frames; `pip_gate_hud_motion` 0.6%, `d_pos`/`d_rot` ~0). Fix: all 3DSS lenses register (radius 0.5 x lens scale, up to 4 meshes unioned), Specter pad only for the Specter reticle type. #11 `lens_motion_pad` not needed (no continuous motion). Run `pip_run_opt_20261210_120518`: **PiP cost 1.36 ms** (noise 0.10), target 2.37 met; fallback 0.012; rect 0.265 x 0.408; shadowed lights in PiP 60 -> 13, light faces drawn 54 -> 12. Tests 80/80, Release + Tracy clean, `pipopt.exe` `3a11133d96128263`. New gate plots: `pip_lens_bounds_reason`, `pip_gate_*`. A/B: the tight path and its dependents run on a common scope for the first time.

## Fix round 5 and re-check 5 (2026-12-10)

**Round 5** (brief `briefs/P3_FIX5.md`, `muse-spark-1.3` high, first try): G1 whole lens set validated before the eyecup upgrade; G2 clip in screen space -> map to RT -> expand by shader footprint -> clamp; G3 worst-vertex residual + rigidity / bones-move-together check; G4 set signature + per-disc projected extents; G5 plots gated; G6 reasons split (`NoRegistration`/`InvalidFit`/`Overflow`/`SetChanged`). Coordinator verified: tests 86/86, Release + Tracy rebuilds clean, `pipopt.exe` `3946ac17f59efe0e`, install cvars all 1. Run `pip_run_opt_20261210_124245`: **PiP cost 1.83 ms** (noise 0.26; round 4 1.36), fallback 0.0066, rect 0.359 x 0.503 (round 4 0.265 x 0.408), shadowed lights 29. The widening is the chroma pad (`s3dss.script` default chromatism on, `3d_chroma_power` 0.02 -> 0.046/side).

**Re-check 5** (`briefs/P3_RECHECK5.md`, gpt-6.2-sol low): bugs: G3 rigidity check compares rows 0..2 only, misses bone translation (`SkeletonX.cpp:940`); G2 chroma still applies at power 0 (FOV term, `3dss_reticle.ps:135`) but the CPU pads 0. Risks: chroma pad ~20x too wide (shader offset ~0.0023 RT UV at power 0.02 / 60 deg; normal non-blur path skips `chroma_sample`); thermal pixel snap (`3dss_reticle.ps:248`, `infrared.h:82`) and Jacobian-driven thick-glass / tube taps not bounded; GS extrapolation on thin triangles; a fresh eyecup with no matching generic disc is dropped silently (`SkeletonX.cpp:1904`); one-frame visibility lag, order-swap restarting the hold. Nits: weapon-key store not gated at cvar 0 (`Weapon.cpp:2519`); G1 / overflow tests bypass registration.

**Coordinator proposal for round 6 (awaiting user OK):** stop proving every shader read on the CPU (each review finds another path). Pass the tight RT rect to the lens shaders and clamp every PiP sample to it in one helper used by `3dss_reticle.ps`, `_pso.ps`, `_susat.ps` (closes chroma, thermal, thick glass, blur, future effects); then CPU bounds only cover where the lens is drawn, and the chroma / footprint pads shrink to a small margin (should recover most of 1.36 -> 1.83 ms). Also fix the G3 translation bug, unmatched eyecup -> formula, match discs by identity, gate the weapon-key store, registration-level tests. Costs: shaders change, so the install needs them redeployed (check that `prepare_scope_test.ps1` copies gamedata shaders); mod shaders without the clamp still rely on CPU bounds. Worker `muse-spark-1.3` high, then a low re-check, then commit, then the write-up below.

## Fix round 6 and re-check 6 (2026-12-10)

**Round 6** (`briefs/P3_FIX6.md`, `muse-spark-1.3` high; needed one nudge to write its report): new `shaders/r3/pip_lens_clamp.h`, all 23 `s_prev_frame` reads in the three reticle PS files clamped to the published scissor rect (`pip_lens_clamp_rect`, half-texel inset CPU-side); exact chroma pad (~0.0023 RT UV); R1 rigidity includes translation; R2 `EyecupMismatch` (reason 10) -> formula; R3 identity-matched set; R5 key store gated; R6 `PipLensFrameResolve` + tests. Coordinator verified: 89/89 tests, no unrouted `s_prev_frame.Sample`, exe `95d246756b110cb6`, run manifest present. Run `pip_run_opt_20261210_142511`: **PiP cost 1.36 ms** (noise 0.07), fallback 0.0066, rect 0.272 x 0.416. `prepare_scope_test.ps1` already mirrors shaders and clears `shaders_cache`.

**Re-check 6** (`briefs/P3_RECHECK6.md`, gpt-6.2-sol low): bugs: anisotropic wrap sampler `smp_base` taps past the clamp; clamp active on legacy 3DSS, cvar 0, formula frames and after skipped PiP (stale rect); rect in source-RT space while the lens may read a linearly resolved copy (DLSS/FSR scaling, `r_3dss_scale_factor > 1`), and `r_3dss_pip_scissor 0` publishes an unapplied scissor. Risks: one-frame visibility lag; GS bezel / thin-triangle expansion vs the 0.04 pad; negative chroma power. Fix round 7: `briefs/P3_FIX7.md` (H1-H6).

## Fix round 7 and re-check 7 (2026-12-10)

**Round 7** (`briefs/P3_FIX7.md`, `muse-spark-1.3` high): H1 clamped reads via `smp_rtlinear` + `SampleLevel 0` only when active; H2 sentinel rect `(0,0,-1,-1)` = clamp off except on completed tight passes; H3 tight path off with `r_3dss_pip_scissor 0` or a resized scope target (DLSS/FSR upscale, `r_3dss_scale_factor > 1`; GA DLAA is same-size); H4 not fixable pre-pass (A/B list); H5 fit-time CPU replica of the GS expansion (`PipGsMeshScale`, `PipGsLensCenter`); H6 `|2*power + zoomMul|`. Coordinator verified 91/91 tests, exe `6ee30b9223f50587`. **Bench not run**: user paused it (GPU needed for local AI); install holds the round 7 exe + shaders. Bench must confirm the tight path still runs on GA PSO (fallback near 0, no `InvalidFit`).

**Re-check 7** (`briefs/P3_RECHECK7.md`, gpt-6.2-sol low): bug: eyecup override reuses `gsE` from the generic center; flat-ring projection of a 3D radius. Risks: one weight>4 triangle rejects the whole fit (also at `K <= 1.001`); rect/readiness published before the scope target is written; H4 lag (A/B). Fix round 8: `briefs/P3_FIX8.md` (J1-J3, no game launch).

## Fix round 8 and re-check 8 (2026-12-10)

**Round 8** (`briefs/P3_FIX8.md`, `muse-spark-1.3` high, no game launch): J1 eyecup center distance added to the expanded radius, sphere envelope projection (`PipLensEllipseMax`, `PipLensProjectSphere`, near plane -> formula); J2 body triangles skipped, passthrough bound `passR` cached separately (tight path now possible at `K <= 1.001`), per-fit log with triangle class counts; J3 rect + readiness published only after the scope target is written (`m_bPipScopeTargetWritten`). Coordinator verified 96/96 tests, exe `bb04f6fa313353db`.

**Re-check 8** (`briefs/P3_RECHECK8.md`, gpt-6.2-sol low, declared last review round): bugs: bind-space `gsE/gsD/passR` vs HUD-world radius (bone scale > 1); expanded bound omits passthrough (near-zero-determinant) triangles. Risk: sphere corner-box slack and `InvalidFit` on GA PSO -> check in bench (rect w/h, `NearPlane`, `InvalidFit`, fit log unstable count, PiP GPU time). Fix round 9: `briefs/P3_FIX9.md` (K1-K2), coordinator verifies the diff itself instead of another re-check.

## Fix round 9 (2026-12-10)

`briefs/P3_FIX9.md`, `muse-spark-1.3` medium, no game launch. K1 bind-space radii scaled to HUD-world by a stretch bound; the worker first used the Frobenius norm (1.73 at identity, would have inflated every lens radius by 73%), coordinator sent it back for `PipStretchBoundGershgorin` (sqrt of the max abs row sum of A'A: exact for rotations and uniform scale, upper bound on the max singular value); degenerate / non-finite -> formula. K2 expanded radius = `max(passR, gsE + S*gsD)`, incomplete index traversal -> fit unusable. Coordinator verified the diff, 99/99 tests, exe `6eb6c8c10e3868b5`. No re-check (loop closed; bench + A/B are the gate).

**Bench checklist for rounds 7-9** (install already holds the round 7 shaders; the exe needs no redeploy, `pipopt.exe` is run from `bin_x64`): PiP cost vs 1.36 ms (round 6), noise; `pip_lens_bounds_fallback` near 0; reason histogram with `InvalidFit` and `NearPlane` near 0; mean `pip_lens_bounds_w/h` vs 0.272 / 0.416 (sphere envelope and stretch only widen); game log fit line for the GA PSO (`tri ... unstable 0`, accepted); no shader compile errors.

## Write-up delivered in [SUMMARY.md](SUMMARY.md)

Write `docs/optimization/SUMMARY.md` (linked from the plan, this file and `docs/ARCHITECTURE.md`): what was done per phase and fix round; what was explored, measured and dropped (with reasons); decisions and who made them; every model used, in which role, effort, outcome and evaluation (first-try success, step-ups, review findings, quota cost); every configurable cvar (`r_3dss_pip_opt_*` and related PiP cvars, defaults, effect, dependencies; verify in `xrRender_console.cpp`); test setup (GA install, save, bench and compare scripts, Tracy tools and plot export, unit tests, exe variants and hashes, known noise); bench history (baseline, bench 1, fix 4, fix 5); open risks and the A/B watch list; lessons (e.g. the 100% fallback found only by plotting the gate, reviews catching never-running paths); what is next (phase 4 A/B, test coverage list, research round).

## Later test coverage (user request, 2026-12-10)

1. Other scopes: extend the test script to spawn and equip more scopes (not only AK-74 + PSO).
2. Different zoom levels, ideally scripted.
3. Movement in game: scripted strafe right/left and forward/back, switching every few seconds so the player stays around a center point.
4. The SWR install case (`tools\setup_swr_test.ps1`).

## After phase 4 (user request, 2026-12-10)

Another review / brainstorm round for missed optimizations, with the phase 4 bench and ablation data (where the remaining PiP cost sits) as input. Include online research first: how shipped games and engines render PiP scopes and related secondary views (mirrors, portals, planar reflections, security cameras), e.g. GDC/SIGGRAPH talks, engine docs, postmortems. Look for an established modern approach we missed, and compare each technique with what this fork does. Plan: [RESEARCH_ROUND_PLAN.md](RESEARCH_ROUND_PLAN.md) (structure C: lead + three specialists, staged rounds, output `BOARD2.md`; chosen 2026-12-10).

## Open questions


## Bench of rounds 7-9 and fix round 10 (2026-12-10)

Bench `pip_run_opt_20261210_183254` (exe `6eb6c8c10e3868b5`): PiP cost 1.81 ms (noise 0.06) vs 1.36 ms in round 6. Tight path intact: reasons Tight 8057, NotAllowed 33, SetChanged 28, NoRegistration 1 (of 8119); fallback 0.0076; PSO fit `unstable 0`, `tri body 0/pass 0/exp 60`; no shader errors. Cause: mean rect 0.352 x 0.559 vs 0.272 x 0.416 (about 1.7x area) from the round 8 sphere envelope (depth inflation of a flat, face-on lens) plus the round 7 GS expansion. Fix round 10 (`briefs/P3_FIX10.md`, `muse-spark-1.3` medium, bench allowed): slab envelope (in-plane disc + fit-time off-plane thickness). Note: `tracy-csvexport -u -p` also writes every zone (168 GB); pipe through `grep -a "^pip_lens"`.

Fix round 10 result: worker (`muse-spark-1.3` medium) implemented `PipLensProjectSlab` (in-plane disc + fit-time half-thickness `t` along the normal, same corner box; degenerate axes / missing `t` -> sphere envelope), ended its turn during the plot export; coordinator finished the analysis. 103/103 tests, exe `54e1e2fe339fa88d`. Bench `pip_run_opt_20261210_192533`: PiP cost 1.54 ms, noise 0.22 (PiP-off frames 6.87 ms vs 6.47 ms in the previous run: background GPU load, re-measure in the ablation). Rect 0.300 x 0.467 (1.24x round 6 area = GS expansion squared); reasons Tight 7952, NotAllowed 27, SetChanged 28, NoRegistration 1 (of 8008); fallback 0.0070; PSO fit `thick E 0 D 0 pass 0`, `unstable 0`; no shader errors. Plot export: use `tracy-csvexport -u -p -f pip_lens_bounds <trace>` (39 s, small file); without `-f` it writes every zone (168 GB, over 1 h).
## Phase 4 measurements complete (2026-12-12)

Seven isolated ablations plus control `pip_run_opt_20261212_120358.json`, all valid. Original round 10 executable, SHA-256 prefix `54e1e2fe339fa88d`, before merge 4c97caca8. All-on 1.493 ms (noise 0.322), 120.3 FPS aimed. Only disabling lens bounds and its dependents cleared the summed noise threshold (+1.607 ms). See [results](../SCOPE_OPTIMIZATION_RESULTS.md) and [summary](SUMMARY.md). All switches restored to 1. The runner now sets every switch explicitly during ablation and creates manual A/B presets. Current checkout tests passed 113/113.

**Next is human A/B.** In GA load `test`, compare `cfg_load pip_opt_off` and `cfg_load pip_opt_on` without reloading. Check the [watch list](SUMMARY.md#visual-acceptance-and-remaining-coverage) and foreground vegetation. Record any regression before deciding defaults. Then expand coverage and revisit the research plan.

## Expanded testing plan (2026-12-12)

Checkpoint author — OpenAI GPT-6.3 Astra

The [expanded plan](EXPANDED_TEST_PLAN.md) starts from a disposable copy of the GA `test` save. Preserve the stationary control, then automate god mode, inventory setup, coverage checks for every scope, and teleport routes through indoor, outdoor, shadow and rain conditions. Capture paired video for correctness and measure performance separately with capture disabled.

Phase 4 results remain at `66c353152`. Issue #10 work through `16d2a8ded` is already on this branch, including paired launches, lens checks and replay timing. No expanded cases have run. Human visual acceptance remains open. Once #10 is complete, map the harness against the plan, reproduce the stationary control and qualify the small pilot before expanding coverage.

## Issue #10 integration audit (2026-12-12)

Checkpoint author — OpenAI GPT-6.3 Astra

On `pip-scope-optimization` at `d023920df`, #10 is present locally. See [integration findings](EXPANDED_TEST_PLAN.md#integration-findings). The analyzer passed 12 tests and the launch helpers passed 114 checks using synthetic data and fake installs. The paired runner passed `-StrictInstall -WhatIf` for `scope_walk.imr` with `E:\Gry\OGSR-issue10\A` and `B`, local `bin_x64\xrEngine.exe` (SHA-256 prefix `624dadc19b49c780`) and identical `test.sav` files (`7bd26e8808cd0a81`). Profile lines differed only in the seven switches, all off in A and on in B. These are disk checks. No game launched or runtime settings verified in this phase.

Next implement and test profile staging, restoration and capture-free timing offline in the existing runners. Then add fixture inventory and runtime checks. Require operator confirmation before any game launch, including the stationary control. Keep the previous A/A walk drift visible when qualifying video comparisons. No PR requested.

## Capture-free replay and profile automation (2026-12-12)

Checkpoint author — OpenAI GPT-6.3 Astra

Added [same-build optimization pairs](../../tools/immersion_test/README.md#same-build-optimization-pairs) to the existing runners. Use `-OptimizationPair` for A off and B on, `-ReverseOrder` for B first and `-TimingOnly` for CSV-only measurement. Profile staging occurs inside the backup lifetime. Check archived settings at exit, restore the original profile and verify profile and save hashes. A hard termination of PowerShell can still require manual backup recovery.

Offline verification passed 124 PowerShell checks and three timing tests, including malformed data cases. The CSV validator accepted all six archived #10 walk, flick and cycle runs with matching input pairs. These recorded runs test parsing only. A reverse-order timing dry run passed on the two #10 installs. No game launched and no new performance evidence collected.

Next inventory the resolved GA content and design runtime verification for fixture identity, settings and pose. Staged and exit files cannot establish in-game state. Live qualification, repeated timing and the visual pilot remain open. Obtain confirmation before running the game. Keep changes local pending commit instructions.

## Inventory and runtime fixture instrumentation (2026-12-12)

Checkpoint author — OpenAI GPT-6.3 Astra

Expanded testing is through phase 3 of the [eight-phase testing roadmap](EXPANDED_TEST_PLAN.md#eight-phase-testing-roadmap). Phase 4 awaits explicit launch approval.

GA's loose config contains only the optional override. Added an opt-in merged-settings export, benchmark telemetry, [inventory and fixture checks](../../tools/immersion_test/README.md#inventory-and-stationary-fixture-check) and a short stationary scenario. Alternate references can replace the host or converge on the same runtime ID. Preserve ambiguous sources and report unresolved references. No scope coverage is credited yet.

Release x64 built successfully (SHA-256 prefix `0098719c12099b7e`, existing constant-overflow warnings). Offline tests passed 131 C++, 124 PowerShell and 19 Python checks. Strict dry run passed on both #10 installs. No game launched. Changes remain local.

Next, only after explicit approval, run the stationary pair using `tools/immersion_test/run_scope_pair.ps1` with `-InstallA E:\Gry\OGSR-issue10\A -InstallB E:\Gry\OGSR-issue10\B -ExeA bin_x64/xrEngine.exe -ExeB bin_x64/xrEngine.exe -Scenario tools/immersion_test/scenarios/scope_inventory.imr -Save test -OutDir E:\Gry\OGSR-issue10\inventory-01 -OptimizationPair -TimingOnly -ScopeInventory`. Verify inventory counts, findings, runtime settings, pose and cleanup. Full setup automation, location qualification and moving visual checks remain open. Do not open a PR.

## Phase 4 — live GA inventory and stationary qualification (2026-12-12)

Checkpoint author — OpenAI GPT-6.3 Astra

Complete. Two approved launches from the isolated #10 installs, A off then B on, at `E:\Gry\OGSR-issue10\inventory-01`. The archived executable SHA-256 begins `098719c12099b7ef` (correcting the phase 3 transcription). Both runs exited normally and both original profile and save hashes matched after restoration. The disposable installs retain the staged executable and symbols.

Both exports matched. Fixed the parser to accept GA's `WP_SCOPE` and read hints from the resolved scope. Reprocessed the archived files and passed 21 Python tests. The [candidate ledger](GA_SCOPE_CANDIDATES.md) has 23 referenced or built-in IDs, 14 with explicit 3D hints, plus unreferenced `wpn_scope`. Across 262 configured hosts, 1,698 combinations predict 258 runtime identities. Keep all 249 findings visible in the archived inventory JSON (213 repeated references, 27 disabled sections with scope fields, eight unlisted replacements and the one unreferenced section).

The save produced `wpn_ak74_pso/wpn_addon_scope_pso` on `l01_escape`, weather `default_swtc_etalon`, god mode and dynamic zoom on. All seven settings matched on every frame. Both runs passed 400/400 counted PiP checks. Maximum paired position difference was 0.000031 world units with identical yaw, pitch and PiP FOV. The new stationary gate allows 0.001 units for position jitter. Average FPS was 103.00 off and 123.74 on. One short timing pair provides no repeatability or visual evidence. Ten possible source combinations map to the observed identity.

Next, Phase 5 should automate setup and verify the actual fixture and destination. Resolve unreferenced and unavailable entries explicitly. Phase 4 launch permission has ended. Ask again before launching. Changes remain local. No PR.

## Phase 5 — isolated GA setups and scene qualification (2026-12-12)

Checkpoint author — OpenAI GPT-6.3 Astra

The opt-in setup in `ogsr_engine/xrGame/ImmersionReplay.cpp` uses fresh in-game objects, the normal attachment path, automatic replacement detection, god mode, same-level teleports, fixed environment time and weather. It waits for the equipped item before starting the settle clock. `ogsr_engine/xr_3da/Environment.h` exposes the actual environment clock for telemetry. The setup uses one save load per case. It does not accumulate a heavy inventory or credit aliases without evidence. [Protocol and locations](GA_SCOPE_CANDIDATES.md#phase-5-setup-protocol) and [run instructions](../../tools/immersion_test/README.md#isolated-ga-setup-probes) are on disk.

Findings from the live probes informed three changes. The standard collision correction moved a valid saved pose by up to half a unit, so surveyed destinations now use direct placement with velocity reset and a measured settle gate. Consecutive launches could read the prior log during a one-second timestamp allowance, so only logs written since launch are accepted. GA can replace an item with another object of the same section. The analyzer accepts that only for a configured respawn and checks the equipped ID on every counted frame. The first two false rejections in `qualification.log` were reprocessed from raw archives. The later offline report is authoritative.

Release x64 executable SHA-256 `BDB61FCE6FE55D4A7D93D3910E59A08B4913379AD8962ADD5852CD22FEFF1711`. Artifacts under `E:\Gry\OGSR-issue10\phase5` include the survey, generated inputs in `full`, off-mode batches in `qualification` and `locations`, and the on-mode scene repeats in `repeat`. Keep the initial `first` and `sample` experiments out of the report. The generated `all-pairs` plan has 1,698 calibration setups plus six environment probes. That exhaustive sweep belongs to Phase 8.

All seven scene pairs matched with a maximum start position difference of 0.000015 world units, identical angles, FOV, weather, rain density and environment time. The measured rain density was 1 in rain and 0 in dry cases. The configuration, pose and pass checks do not prove image correctness or a performance gain. Confirm composition, sun and shade, vegetation, indoor contrast and moving landmarks during visual qualification. All positions are on one map.

**Complete.** The offline audit in `E:\Gry\OGSR-issue10\phase5\report.json` verified all 29 off-mode setups (23 calibration IDs plus six environment probes) and all seven on-mode repeats. No missing or rejected cases. The [calibration table](GA_SCOPE_CANDIDATES.md#verified-calibration-sources) records 14 PiP IDs and nine negative controls. The orphan has no host or visual and remains unavailable. Both profiles and saves matched their original hashes, no backup or test process remained, and the shared lock was released. The guard interrupted one batch on detecting a process. Only unstarted cases were resumed. Offline checks passed with 131 C++ tests, 124 PowerShell checks, 27 Python tests and a clean whitespace check apart from Git line-ending warnings.

Next, compact before Phase 6. Phase 5 game approval has expired. Get fresh approval before launching, use the shared lock for all game, GPU and foreground tests, and keep offline work outside it. Qualify stationary sweeps and movement, video correspondence and injected defects before trusting visual comparisons. Changes remain local on `pip-scope-optimization`. No PR.

## Phase 6 — movement and tagged video

Checkpoint author — OpenAI GPT-6.3 Astra

Release x64 SHA-256 `938175488B4F2AE96BEE92C7538773ADB21C84A0207FA9AC3FE650DC2D44209A`. Reproduction commands and dependencies are in [the replay README](../../tools/immersion_test/README.md#tagged-route-captures). The [capture contract](../../tools/immersion_test/CONTRACT.md#tagged-capture-extension) describes the present hook. Phase 5 setup probes still use their original strict stationary window. The separate moving route validates the input schedule, actual movement, sweep response, pass state and end of zoom. Keep all tagged captures out of FPS results.

Artifacts live in `E:\Gry\OGSR-issue10\phase6`. Exclude `A` and `AA`, the initial untagged experiments where benchmark startup overrode the requested cap. Use `routes`, `ref` and `repeat`. The two calibration Off runs agreed on activation at play tick 54 and deactivation at 1204. The maximum separation was 0.027952 world units. Of 1,351 ticks, 1,311 had both recordings and passed the provisional pose and background gates. The remaining 40 were absent from at least one recording. The 142 outside flags include an NVIDIA overlay in the upper right of the repeat. Preserve the flags and inspect the clips. No release verdict follows from this comparison.

Inspected tagged stills from all seven scenes at tick 250. Calibration includes a moving NPC and foliage. Interior has strong window contrast, a nearby NPC and dialogue across the lens. Village and shade show fences, brickwork and foliage under different lighting, but a sharp moving shadow crossing remains unverified. Vista shows the road, trees and distance haze. Rain telemetry reads 1, though individual rain streaks are hard to verify in the still. Night has deep shadow and a visible illuminated reticle. All scenes are on l01_escape. Each additional scene sweep had 951 replay ticks, 10–25 missing video ticks and no video gap above 45 ms. The non-PiP control stayed inactive. Its first capture lost 79 ticks with a 1.33 s gap. The `retry` capture lost 25 with a 156 ms gap and a corresponding 160 ms present stall. Both remain incomplete.

The offline self-test checks blackout, displaced test reticle, clipped edge, missing patch, frozen content and delayed activation state. All six localized correctly on synthetic texture and on a short synthetic sequence using decoded calibration tick 250 as background. This verifies large injected changes. Small reticle shifts, color-only differences, ghosting and visually delayed output with correct telemetry still need native review. Thresholds, the circular housing fit and the 640 × 360 luminance analysis remain provisional. Only the calibration optic has a verified default radius.

Calibration A/B results for the tagged build above are in `candidate-report` (ref versus candidate) and `repeat-candidate` (repeat versus that same candidate). The first matched 1,252 of 1,351 ticks, excluded 45 missing and 54 state or pose mismatches and flagged 133 outside changes. The second matched 1,302 ticks and flagged 19 outside changes at the end of the NVIDIA notification. Neither comparison flagged an in-lens change. These share one On recording. A further Off repeat in `clean` showed different vegetation and 0.155 units of drift, leaving only 877 valid pairs in `clean-report`. Keep the walk open and retain all three repeats. The most repeatable pair alone would overstate agreement. `aa-final` is the current report for the first two Off runs.

GA ignores the original keyboard zoom actions for 3DSS. The failed trace is `ref/zoom`. Added replay-only wheel dispatch through the level input path. The exploratory `ref/wheel` established the direction. The final `ref/range` run on Release x64 SHA-256 `9DE8E746F686675B65D4B9B78B3E30E934D72D3942A13EB362DB45359289E540` recorded 11 different aimed FOV values from 48.0214 to 21.6164 and back, with both plateaus and two interrupted entries followed by two crouched holds. Of 2,101 ticks, 30 were missing from video. See `range.json`. Do not pair across these executable hashes.

**Phase 6 tooling complete.** Release built with existing warnings. Passed 131 C++ tests, 124 PowerShell checks, 31 Python tests and lint on the three new Python files. Verified that all 50 review clips opened and decoded a frame, both original profiles and saves matched their hashes and no capture backup remained. The shared wrapper was reacquired for each live test and released after cleanup. Keep waiting, builds, CPU analysis and reporting outside the mutex. No workers or PR. Changes remain local on `pip-scope-optimization`.

Compact before Phase 7. Run the pilot on one build with fresh approval for game launches. Measure repeatability and storage, address the notification and moving vegetation, validate masks for additional optics, resolve walking drift and decide how to handle recording gaps before fixing thresholds. Use separate capture-free timings. No claim of visual equivalence or performance gain from Phase 6.

## Phase 7 — GA pilot and sizing

Author — OpenAI GPT-6.3 Astra

Completed the pilot on the Phase 6 wheel build, SHA-256 `9DE8E746F686675B65D4B9B78B3E30E934D72D3942A13EB362DB45359289E540`. See [results, limits and sizing](PHASE7_PILOT.md), [reproduction](../../tools/immersion_test/README.md#phase-7-pilot) and the [eight-phase roadmap](EXPANDED_TEST_PLAN.md#eight-phase-testing-roadmap). Evidence lives under `E:/Gry/OGSR-issue10/phase7`. Use `all-coverage.json` for all 17 comparisons and `timing/summary.json` for the six alternating pairs. The original 16 comparisons underpin the storage estimate. The reverse-order grass check is diagnostic.

New tools in `tools/immersion_test` are `scope_pilot.py`, `pilot_coverage.py`, `run_pilot_timing.ps1`, `pilot_timing.py` and `selftest/test_pilot.py`. The fixture runner accepts 120 fps acquisition. The generator supports two additional pilot camera setups. The independent capture-free stationary test passed all three gates. Pooled Off and On were 100.26 and 122.45 FPS. No full-matrix performance or visual approval. Walking pose drift, vegetation, an NPC, missing video ticks, the NVIDIA notification and an unverified shadow crossing limit the visual results. Keep the original thresholds. The reversed pair showed grass changing within Off mode too.

Verified 38 independent launches (26 video and 12 timing) under individual shared leases. Original profiles and saves matched the recorded hashes, no backup remained, and all 129 evidence clips decoded a frame. Passed 34 Python tests, 124 PowerShell checks, new Python lint and git diff whitespace checks. No new C++ changes this phase. No workers or PR. Work remains local on `pip-scope-optimization`.

**Compact before Phase 8 and obtain fresh game approval.** Start with offline resume checks, coverage records, evidence retention and disk preflight. The 1,836-case projection is 177 game hours and about 1.7 TiB. Free space is under 60 GiB. Keep the mutex only during active game, GPU or foreground tests through cleanup. The fixture runner locks internally per launch. Do not nest or hold it during CPU analysis, builds, waiting or reporting.

## Phase 8 — first stationary batch, 2026-12-12

Author — OpenAI GPT-6.3 Astra

Phase 8 is in progress. Operator approved Phase 8 under the shared lock, with a pause before scaling up. Use V: if needed and minimize retained data. The first batch used E: only. See [matrix instructions](../../tools/immersion_test/README.md#phase-8-stationary-matrix). New files include `scope_matrix.py`, `archive/compact.py` and their two self-tests. The timing validator now supports explicit negative controls and the Phase 5 fixture window. The previous 400-frame pilot still reproduces its exact summary from a temporary copy.

Evidence root `E:/Gry/OGSR-issue10/phase8`. Use `manifest.json`, `index.html`, `coverage.json` and `calibration__wpn_addon_scope_pso__wpn_ak74`. The first dry-run manifest in `phase8-preflight` predates the final harness. Same wheel executable and inventory as Phase 7. The manifest contains 1,698 calibration pairs and 138 additional cases, with the unpaired orphan separate. Only one case measured. No human acceptance. No PR.

All 15 launches used independent shared leases through cleanup. Both profiles and saves matched after the runs. Off versus On had 951 of 951 matched ticks and no flags. The repeated Off recording lost ticks 99, 819 and 864 outside transition windows. No flags in 948 matched ticks. All four review clips decoded a frame. Keep the case open for repeat coverage. Six capture-free AB/BA pairs of 100 counted still frames gave 106.26 FPS Off and 141.22 On. Mean paired frame-time change was −23.81% (95% interval −33.05% to −14.57%). All three timing gates were within budget. The second Off launch averaged 84.17 FPS versus 110–114 for the other five. Retained all six and made no extrapolation to other cases or the longer Phase 7 window.

Offline verification passed 43 Python tests, lint on the new files and pilot timing, a full matrix integrity scan and git whitespace checks (line-ending warnings only). No C++ changes this phase. All 169 trace bundle members including the manifest matched SHA-256 after ZIP compression, 20.41 MiB down to 2.67 MiB. The first case remains intact. No automatic pruning. Preserve source evidence until reviewed.

The three CPU x264 CRF 23 review copies total 192.45 MiB versus 781.83 MiB originally (75.4% smaller). Verified all 8,379 frame timestamps, dimensions and tag values including frames without tags. This preserves the observed missing ticks. Pixel comparisons use the originals only. At this case's size, three proxies and one trace ZIP for every case would be about 350 GiB before originals, clips, retries and exceptions. This is a projection for review copies only. Compressing copies does not free space while originals are retained. The Phase 7 projection of 1,761 GiB assumes all raw and derived evidence kept.

Next, resolve the repeated Off gap, qualify a control and the remaining masks, and batch representative cases before bulk aliases. Keep the 20 GiB reserve. Avoid running CPU encoders alongside timing runs. Use a fresh output root for retries or harness changes. Retain the current case as evidence. Phase 8 remains open with 1,835 cases pending and human review outstanding.

Storage update (OpenAI GPT-6.3 Astra, 2026-12-12). Store new video evidence and fresh matrix roots under `V:/OGSR-issue10`. Keep the install base at `E:/Gry/OGSR-issue10`. Its `phase8` directory is a junction to `V:/OGSR-issue10/phase8`. The matrix integrity check passed through the junction. The two paths access the same files, so deleting through either path removes evidence. The migration hashes are in `V:/OGSR-issue10/migration.csv`.

### Phase 8 checkpoint — control and reference calibration, 2026-12-12

Author — OpenAI GPT-6.3 Astra

Phase 8 remains open. 27 more launches through the shared wrapper, each released after cleanup. The two profiles and both saves match their original hashes. All video evidence is on V:. The matrix at `V:/OGSR-issue10/phase8` now has **2 measured, 11 partial and 1,823 pending**. The first report refresh overlapped a new reference write and correctly stopped at the unsealed directory. After all writers exited, a full `scope_matrix.py check` passed and refreshed the index. Do not refresh while staging references. All 47 Python tests passed, including four mask tests. The new helper and tests passed Ruff. All 25 new review clips decoded at least one frame. No human acceptance yet.

- The supplemental PSO Off repeat matched 950/951 against the same reference, with no flags. It recovered 99, 819 and 864 but lost 937. All ticks are represented across both repeats. Neither repeat was complete alone. Preserve the sealed original and the separate `V:/OGSR-issue10/phase8-retries/calibration__wpn_addon_scope_pso__wpn_ak74/off01/receipt.json` with run hashes and both summaries.
- Eotech control on M4 Eotech had zero aimed PiP passes across 12 timing launches. Six balanced pairs, 100 counted frames per launch. Off 166.69 FPS, On 167.37 FPS. Mean paired frame time −0.39% (95% interval −2.25 to +1.48%), p95 −2.97% (−10.80 to +4.85%), p99 −6.95% (−32.36 to +18.45%). Mean and p95 within the pilot margins. P99 inconclusive. Use a longer independent timing window before interpreting tail cost.
- Both control comparisons matched 945/951, six capture exclusions each, none in transition windows. Off/Off flagged 163 ticks and Off/On 214, all full-frame differences. No still segment flags. Sampled images show a changing upper-right notification and vegetation differences. See `V:/OGSR-issue10/control.jpg` and `control-ab.jpg`. They do not explain every event. Keep both comparisons in review. Do not relax thresholds or mask the scene to force acceptance.
- [Mask helper](../../tools/immersion_test/archive/masks.py) staged 11 missing calibration Off references in two batches, reusable by the existing manifest. See [instructions](../../tools/immersion_test/README.md#calibrating-additional-lens-masks). Offline proposals and previews are in `V:/OGSR-issue10/masks-01`, manual trials in `masks-02`. The external `fit_stats.py` counts consecutive center jumps over four pixels for earlier fits. New inspections record those directly. The helper is outside the top-level manifest hash. No engine, manifest, sealing or scoring changes.

| Calibration representative | Missing ticks | Provisional radius at 640 × 360 or reason to hold |
|---|---|---|
| detector | none | 59 |
| elcan | 39, 894 | 76 |
| kashtan | 823 | 61 from second inspection |
| leupold | none | 76 |
| night | 927 | Hold. 75 follows the housing, 67 jumps 50 times |
| pgo7 | 774 | Hold. 59 jumps 26 times |
| po4x34 | none | Hold. 117 cuts inside and drops below threshold once, 126 jumps 162 times |
| pso2 | none | Hold. 52 cuts inside, 62 jumps 56 times |
| pu | 406 | 73 from second inspection. 97 follows the housing |
| susat | 0 | 76 |
| susat_night | 252 | 77 |

These seven provisional fits were reviewed at still, vertical and weakest samples. They need repeat and candidate checks on the same pair. The existing manifest still reports mask_required for these cases. No alias transfer. Keep the existing PSO radius 57 despite an automated suggestion of 58. Next separate the radius used for tracking from the lens boundary for difficult shapes, validate the four holds, and run representative pairs before bulk aliases. Keep supplemental scores separate from sealed results. Phase 8 game approval applies only under the shared lock. Keep offline checks outside the lock and avoid concurrent encoders during timing.

### Phase 8 sampling decision — OpenAI GPT-6.3 Astra

The operator declined exhaustive video analysis. [Phase 8 selection](EXPANDED_TEST_PLAN.md#phase-8-selection) targets 161 timing cases, with 21 selected for video plus targeted follow-ups. Preserve all prior evidence on V:. The existing matrix runner always captures, so keep routine timing separate. Next validate the four held masks offline and prepare capture-free scheduling for the remaining timing cases. No new runs or evidence changes in this planning update.

### Phase 8 representative runner and mask follow-up — OpenAI GPT-6.3 Astra

The primary matrix passed its preflight integrity scan before the new batch. All originals stay on V:. The [representative runner](../../tools/immersion_test/README.md#representative-phase-8-runs) schedules 21 video cases and 140 capture-free cases. The queue checks the original manifest each case and reuses sealed evidence. One writer only. Keep the shared mutex inside run_fixtures.ps1 and keep CPU analysis outside. A PAUSE file at the matrix root stops the queue at a case boundary. Check selected-01.log, then queue-01.log and queue.json under V:/OGSR-issue10/phase8 before resuming. Never launch a duplicate queue. Testing remains in Phase 8.

The offline mask tool now separates tracking from scoring at 640 × 360. Night 75/67, PO4x34 117/126 and PSO2 52/62 used stable reference centers with updated scoring overlays. See V:/OGSR-issue10/held.png. Keep the one low-confidence PO4x34 tick excluded. PGO7 now uses a narrow dark rim at 60/60. Its reference had 599 captured scoring ticks, minimum correlation 0.284, no low-confidence fits and no adjacent jumps over four pixels. Tick 774 remains missing. See masks-03 and rim.png on V:. These are provisional reference fits only. The supplemental screen tool verifies each complete case before writing separate AA and AB scores and tracking diagnostics under scores/<case>. Never infer visual equivalence.

The 39 non-encoder Python tests passed, including four added selection, resume, pause, regression and narrow-rim checks. Ruff passed for the archive tools and new tests. The 12 FFmpeg tests were excluded during live testing to avoid racing the process guard. Detector completed 12 timing launches with 113.90 Off and 139.03 On FPS. Mean frame time changed by −18.08% (paired 95% interval −18.49% to −17.66%). All three timing gates were within limits. Visual review pending.

Elcan completed all 12 timing launches at 113.38 Off and 131.20 On FPS. Mean frame time changed by −13.57% (95% interval −15.06% to −12.09%). All three timing gates were within limits. Detector and Elcan both still need supplemental screens. The primary scan finished successfully with four measured and nine partial cases. Both profiles matched the original hashes. The external PowerShell wait guard rejected the handoff despite a successful runner exit. After checking the exit code and seals, the queue was started directly at 22:28 local on December 12. Python PIDs 79620 and 23904 at launch, log V:/OGSR-issue10/phase8/queue-01.log. The first hunters_toz capture-free Off launch completed and sealed. Check process state and log before any further runs. The queue checks all 161 selected cases including prior results. Timing-only and supplemental progress is separate from the primary index. Human acceptance and anomaly triage remain open.

### Phase 8 progress at 22:48 local — OpenAI GPT-6.3 Astra

The existing queue continued without a restart. Six unique measured cases include PSO, Detector, Elcan, ACOG, Eotech and hunters_toz. The queue's own list temporarily omits prior results until it revisits them. Four PiP cases met all timing gates. The two controls remain inconclusive. The capture-free hunters_toz case completed with 167.15 Off and 164.37 On FPS. Mean time changed by +1.72% (95% interval −0.44% to +3.87%). ACOG recorded 108.92 Off and 134.96 On FPS, mean time −18.28% (−27.82% to −8.74%). Kashtan is in progress.

The new offline archive/review.py combines primary video summaries, supplemental screens and queue-confirmed timing-only results. See V:/OGSR-issue10/phase8/representative.html and the [review instructions](../../tools/immersion_test/README.md#review-snapshot). All 129 links in the six-case snapshot resolved. A PowerShell helper (PID 82524) refreshes this snapshot on queue checkpoint changes while Python PID 23904 runs. It exits with the queue. Do not start a duplicate. All 55 Python tests passed including FFmpeg, four new review tests and the prior selection tests. Ruff and git diff --check passed with line-ending warnings from Git.

- ACOG AA matched 944/951 without flags. AB matched 947/951 and flagged 41 ticks, all outside before PiP activated at 54. The three interval peaks showed canopy differences. Neither comparison lost ticks in transition windows.
- Detector AA matched 948/951 with six outside flags. AB matched 951/951 with 666 outside flags. Elcan AA matched 949/951 with 214 outside flags. AB matched 947/951 with 189 outside flags. No weak fits, center jumps over four pixels or transition gaps in those four comparisons. Sampled peaks include foreground vegetation and canopy variation. Preserve all original flags.
- The Eotech control showed different vegetation in the same patch between both Off recordings as well as On. V:/OGSR-issue10/eotech-triples.py recovered exact tagged ticks for each of the 12 AB interval peaks. All reproduced the reported maximum 11 × 11 difference at y=0–19 in the canopy. See eotech-triples.png and bush-398.png / bush-403.png in Off, Off, On order. ground-250.png samples the same screen patch in ACOG, Detector, Eotech and PSO rows. Compare within each row only. Vegetation varies across baseline launches. DetailManager_Decompress.cpp lines 116–194 randomize placement and scale. This is a plausible contributor, not proof for every event. Keep the Detector discrepancy open for a targeted repeat. No scoring threshold or renderer change.

Next review the remaining cases, follow up on controls and uncertain visual results, verify all seals and profile restoration after the queue stops and obtain human acceptance. No compaction requested by the operator.

### Phase 8 interruption and later baselines — OpenAI GPT-6.3 Astra, 2026-12-13

At 01:49 the interior Detector pair 4 Off launch stopped on the existing-process guard before writing output. A separate R4 smoke game was observed. Both profiles matched the original hashes. Waited for exit without taking the lock, verified the seven sealed steps and completed the remaining five under the normal per-launch mutex. All timing gates were within limits. The restored queue revalidated the original 32 results and added the completed case. As of 01:56, 33/161 measured, 23 within limits, ten inconclusive and no confirmed timing regressions. All 21 selected primary video comparisons exist. Coverage gaps remain.

Queue PID 37396 (parent 30656), queue-02.log under V:/OGSR-issue10/phase8, original checkpoint copied to before-resume-02.json. Snapshot refresh resumed. New capture-free retry handling waits for observed conflicting processes outside the lock if the destination does not exist. Rechecks every case on restart without shrinking the published queue. An offline command waiting for this queue to exit will compare the remaining eight brightness cases, interior PSO and night PSO using the later Off recording, then refresh the page. Check later-off-02.log before restarting any work. No new game instances in that follow-up.

For nine calibration cases the original Off frame at tick 250 is much brighter than both later recordings. Mean luma for the two later recordings differed by at most 1.28 on a 0–255 scale for these cases. E:/ and V:/ installations and evidence were left intact. See V:/OGSR-issue10/still-250-01 and the [later-baseline commands](../../tools/immersion_test/README.md#interrupted-launches-and-brightness-checks). Original Kashtan AB flagged every matched tick. Later Off vs On matched 950 of 951 with zero flags. This isolates a baseline mismatch without establishing its cause. Keep the original results. Interior PSO AB diverged in position from tick 399 and excluded 550 ticks for pose or state, with maximum drift about 0.094. Night PSO shows a one-tick activation difference in both AA and AB. PSO2 has six pose or state exclusions near activation. Vista has bounds flags in both comparisons. These need targeted review before acceptance.

### Phase 8 automated sample complete — OpenAI GPT-6.3 Astra, 13 December 2026

[Results, limitations and review steps](PHASE8_RESULTS.md). The queue exited successfully after all 161 timing cases. The 98 PiP cases gained a median 16.4% FPS and met mean and p95 budgets. Eight PiP and 46 control cases remain inconclusive on at least one metric. No timing regression crossed the predefined threshold. The 21 paired screens, 11 later-baseline comparisons and fresh interior retry have finished. All worker processes for this batch have exited. Do not restart the queue. Evidence, integrity results and remaining exceptions are in the report. The human review remains open. Prioritize a controlled indoor comparison, low-light freeze checks and noisy timing tails. No PR opened.
