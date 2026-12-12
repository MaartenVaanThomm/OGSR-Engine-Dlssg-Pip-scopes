# PiP scope optimization: checkpoint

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
