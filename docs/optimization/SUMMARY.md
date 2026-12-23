# PiP scope optimization report

Report and validation update by OpenAI GPT-6.3 Astra · 13 December 2026

## Current status

The renderer work met its fixed-camera cost target. The subsequent [expanded validation](EXPANDED_TEST_PLAN.md) used a separate phase numbering scheme and measured total frame time with all seven switches Off and On. The [Phase 8 report](PHASE8_RESULTS.md) covers 161 timing cases and 21 video cases. The median FPS gain across 98 PiP cases was 16.4%. The 56% figure below measures the reduction in incremental PiP cost on the original save.

**Visual acceptance remains open.** Start with the [exceptions](PHASE8_RESULTS.md#visual-findings) and [human checklist](EXPANDED_TEST_PLAN.md#human-acceptance). The local dashboard is `V:/OGSR-issue10/phase8/representative.html`. The [harness guide](../../tools/immersion_test/README.md#representative-phase-8-runs) covers reproduction and verification. The [checkpoint](CHECKPOINT.md) records implementation decisions, interruptions and recovery.

The test measures the extra frame time for the second view while aimed. The target is a 30% reduction from 3.39 ms to at most 2.37 ms, with unchanged visuals. The [comparison](../SCOPE_OPTIMIZATION_RESULTS.md) contains frame rates, CPU and GPU zones, individual settings and paired screenshots. Visual acceptance is still open.

## Phase 4 result, December 12

The all-on control measured **1.493 ms**, down **1.896 ms (56%)** from the December 10 baseline. The summed noise band was 0.473 ms. Aimed FPS rose from 101.7 to 120.3 and 1% lows from 75.5 to 84.9. PiP-off FPS also moved from 155.2 to 146.6, so the paired on/off penalty is the primary measure. Tracy measured 1.951 ms CPU and 1.655 ms GPU for the optimized pass.

Disabling `lens_bounds` raised cost to 3.100 ms (+1.607 ms, threshold 0.461). This includes dependent work such as direct combine and sun culling. The other six individual changes were within noise. Do not sum the deltas or conclude that the other settings have zero effect. Direct combine is worth a repeat if finer attribution matters (+0.176 ms frame cost and +0.273 ms scope GPU time when disabled).

All eight December 12 launches used the round 10 executable, three valid pairs each, three screenshots each, successful Tracy exports and one counted PiP FOV of 48.0214. The game saved the disabled option on exit. Each ablation therefore explicitly set the other six to 1. The original settings were restored before the control and after it. Round 10 had 103 passing unit tests. The merged checkout passed 113 on December 12.

The three stationary screenshot pairs show no obvious clipping at review scale. Foreground shrubs, haze, NPC positions and a HUD message vary across captures. Shrub placement also varies between runs with grass culling enabled. Check in the same session before attributing a difference to a switch. Motion and other scope types remain unverified.

## What changed

The [original profile](../SCOPE_PROFILING_REPORT.md) lacked a matched PiP-off interval. Phase 0 added a scripted benchmark, frame attribution, CPU and GPU zones split by pass, and manifest-based comparison (595774975). Review caught startup, frame pairing and incomplete capture problems. Live testing then exposed three more issues. Deferred `-start` avoids initializing Lua too early (2892d9b38), the exporter parser handles commas in template names (9f760a2b9), and screenshot frames are recorded but excluded from timing (766fd44fe). Counting the screenshot had added about 0.13 ms to the mean and distorted 1% lows.

Phase 1 measured 155.2 FPS without PiP and 101.7 with PiP on the fixed save. Tracy measured 2.99 ms CPU and 3.76 ms GPU for the scope pass, including 1.24 ms GPU for lights. CPU and GPU overlap. Neither zone time alone measures the frame-time penalty. The [baseline report](../SCOPE_PROFILING_REPORT.md#fixed-camera-baseline-phase-1) records that distinction.

Phase 2 used two independent proposals followed by cross-review and coordinator ranking ([board, R3](BOARD.md#r3---coordinator-synthesis-claude-opus-5-5)). The old scissor covered about 65% of the screen and culling retained nearly the whole field of view. Cutting that area reduces work across geometry, lighting and post-processing. The team kept the D3D11 renderer and existing sun/rain sharing semantics.

* Main-view shadow maps can have different casters. Main light visibility is a frame old during PiP. Reusing the visibility markers would also mutate shared state.
* Clipping copies could lose source pixels needed by distortion, wet reflections or lens offsets. Main-view shadow LOD would change casters and the test configuration disabled its distance cutoff.
* Removing point shadows, biasing LOD and sharing the hierarchical occlusion map remain optional experiments. They risk visible changes and the measured target did not require them. Motion-based padding was unnecessary for this save.

## Phase 3 and the first measurements

The [briefs](briefs/) record the changes and reviews. Times below are milliseconds from individual runs, with the largest within-state range of segment means in parentheses. Dimensions are fractions of screen width and height.

| Round | Change and evidence | Cost (noise) | Mean rectangle |
|---|---|---:|---|
| 1 | Broke the circular dependency on a previous tight frame, corrected projection and light/sun culling, kept direct tonemapping scissored and padded grass bounds for motion. | — | — |
| 2 | Guarded sun frustum plane capacity, aimed movement, direct output eligibility and work with face culling disabled. Both rounds landed in fe1801e2f. | — | — |
| 3 | Tracked camera-relative attachment and bone motion (42f2faab5). All 6,866 PiP frames fell back. | 3.09 (0.11) | 0.680 × 0.950 |
| 4 | Registered generic lens meshes as well as eyecups (99a546fc0). Missing registration explained the fallback. Shadowed lights dropped from 60 to 13. | 1.36 (0.10) | 0.265 × 0.408 |
| 5 | Validated the lens set, rigidity, motion and UV conversion (ba378ed61). The chromatic offset margin was about 20 times too large. | 1.83 (0.26) | 0.359 × 0.503 |
| 6 | Matched lens identities, checked bone translation and clamped reads in all three reticle shaders with the actual chromatic offset (721c1c8bf). | 1.36 (0.07) | 0.272 × 0.416 |
| 7 | Used linear level-zero sampling only on tight frames. Added geometry shader expansion, negative chroma and resize guards (be5936cd4). | combined below | — |
| 8 | Covered eyecup center offsets and depth with a sphere, classified triangles and published bounds after a completed write (0aa0d6d65). | combined below | — |
| 9 | Converted radii to world units, included unchanged triangles, rejected unreadable fits (5cb8930a5). Tight on 8,057/8,119 frames. | 1.81 (0.06) | 0.352 × 0.559 |
| 10 | Projected a disc with measured half-thickness, retaining sphere fallback (6c1fbddec). PSO thickness zero, no unstable triangles, tight on 7,952/8,008 frames. | 1.54 (0.22) | 0.300 × 0.467 |

Rounds 7–9 shared one measurement after the user released the GPU. Round 6 omitted part of the enlarged geometry and used a sampler whose footprint could escape the clamp. Its time is an unsafe target. Round 9 inflated a flat lens in depth. Round 10 removed that excess while retaining the geometry shader margin. Its first run had slower PiP-off frames too, so background load was a possibility.

Two checks mattered beyond passing tests. Plot each fallback reason before tuning the projection. Test the scale bound on an identity transform, where the Frobenius norm is √3 and needlessly increases the radius by 73%. The replacement uses the square root of the maximum absolute row sum of AᵀA, which is 1 for a rotation.

## Configuration

Defaults and ranges come from `ogsr_engine/Layers/xrRender/xrRender_console.cpp:92-133,1016-1061`. Every suffix below follows `r_3dss_pip_opt_`, defaults to 1 and accepts 0 to disable. The [console reference](../../.github/PIP_DLSSG.md#pip-scopes) lists individual ranges and mod integration.

| Suffix | Work saved | Conditions |
|---|---|---|
| lens_bounds | Limits scissor and culling to projected glass plus margins. | Optical zoom, settled aim and HUD, valid stable lens set, scissor enabled and no target resize. |
| light_faces | Rejects point-light shadow cube faces before packing. | Needs scissoring. A wider formula frustum may reject few or none. |
| combine_direct | Writes tonemap and tracers directly to the scope texture, avoiding two copies. | Tight frame, compatible targets, no active PiP SMAA or heat vision. |
| skip_dead | Skips unused bloom and redundant depth copying. | Keeps the depth copy when puddles can consume it. |
| mrt_trim | Skips velocity output and unused heat targets and clears. | Preserves heat output for thermal modes. |
| details_cull | Culls grass slots against the PiP view with displacement margin. | Grass enabled, normal detail pass. |
| sun_frustum | Restricts cascade caster selection. | Tight frame, separate sun shadows and sufficient plane capacity. |

Other settings use prefix `r_3dss_pip_` unless shown in full. These are compiled defaults. The game install and per-weapon profiles can override them.

* `r_3dss_pip 0` enables the second view when set to 1. `3d_body 1` draws the surrounding model. `details 1`, `smaa 0`, `scissor 1`, `share_sun 0` and `share_rain 0` control vegetation, antialiasing, clipping and shadow reuse.
* `res_scale 0.80` sets scope resolution. `lens_scale 1.85` changes glass diameter. `hud_fov 55` overrides `scope_size 0.55` unless zero. `z_offset 0` adjusts eye distance and `zoom_sens 1` controls sensitivity. `lens_ramp 0.5` controls enlargement during aim. `cfg 1` enables profiles with `cfg_info`, `cfg_save` and `cfg_reload`.
* [Eyecup](../../.github/PIP_DLSSG.md#3d-eyecup) uses `eyecup 1`. The `eyecup_` suffixes are `flare 0.5`, `fit 0`, `radius 0`, `depth 0` and `body 1` for shape, fit and body blending.
* [Exit pupil](../../.github/PIP_DLSSG.md#exit-pupil-shadow) uses `pupil 1`. Under `pupil_`, displacement and response use `max 0.60`, `time 0.45`, `turn 1`, `move 1`, `spring 0`. Input thresholds are `deadzone 15`, `full 250`, `move_deadzone 0.6`, `move_full 6`. Shaping uses `curve 1`, `attack 0.03`, `soft 0.35`, `cap 1`. Inspect with `pupil_info`.

The tight path uses the previous registration, so motion and set changes trigger conservative fallback. See `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:433-455,714-858` and `r4_rendertarget_phase_combine.cpp:208-242`. Custom shaders must adopt the [clamp helpers](../../.github/PIP_DLSSG.md#shader-options) or disable lens bounds. DLSS/FSR resizing and supersampling can suppress the saving even with every switch enabled.

## Reproduction on Windows

Use PowerShell 7 from the repo. GA is installed at `E:\Gry\OGSR-GA`. The `test` save is a fixed Cordon village view with the AK-74 and PSO. This install uses 2560×1440 DLAA, scope resolution scale 1, scissoring and grass on, PiP SMAA and sun/rain sharing off. Do not compare it directly with upscaling or the compiled resolution default.

Use the archived local `bin_x64\xrEngine.pipbase.exe` (766fd44fe, SHA-256 prefix `ba97f50a3d704050`) and `xrEngine.pipopt.exe` (6c1fbddec, `54e1e2fe339fa88d`). Both are ReleaseTracyProfiler. The later upstream merge is outside this measurement. When regenerating, use the [build instructions](../BUILDING_AND_TESTING.md), `CONFIGURATION_GA=ReleaseTracyProfiler` and `-t:Rebuild` when switching configuration because the intermediates overlap. Check the hashes before running. The tagged binaries and traces are local. The runner deploys the current shaders and then the tagged binary. For a historical baseline, use matching baseline shaders and a separate prepared install. This report reuses the original December 10 capture.

```powershell
$ga = 'E:\Gry\OGSR-GA'
$env:OGSR_TRACY_DIR = "$env:LOCALAPPDATA\Programs\Tracy-0.11.2"
$logs = "$ga\_appdata_\logs"
Get-FileHash bin_x64\xrEngine.pip*.exe
.\tests\run_tests.cmd
# For a fresh baseline run this in the baseline checkout with its own install.
# .\tools\run_scope_bench.ps1 -Install $baselineInstall -Exe base
$start = Get-Date
.\tools\run_scope_bench.ps1 -Install $ga -Exe opt -Ablate
$batch = @(Get-ChildItem "$logs\pip_run_opt_no_*.json" |
    Where-Object LastWriteTime -ge $start | Sort-Object LastWriteTime)
if ($batch.Count -ne 7) { throw 'Incomplete batch' }
# Explicit control even if the previous play session disabled options.
$allOn = $batch | ForEach-Object { (Get-Content $_ -Raw | ConvertFrom-Json).ablation_cvar + '=1' }
.\tools\run_scope_bench.ps1 -Install $ga -Exe opt -Variant $allOn
.\tools\compare_scope_bench.ps1 -Install $ga -BaseRun "$logs\pip_run_base_20261210_011316.json" -AblationRuns $batch.FullName
```

The runner overwrites the active test executable, prepares settings, launches the save, aims, records and quits. Leave the machine idle through the exports. Each run alternates three 20-second off/on pairs with frame generation, v-sync and FPS limiting disabled. See the [benchmark contract](P0_SPEC.md), especially Revision 1, and `ogsr_engine/xrGame/pip_bench.cpp:150-209,376-386`. Inspect the summary's cost row only when valid. Its mean is the PiP penalty and its p95 field stores the noise band, not the frame p95. Compare the penalty difference with the sum of the two bands. Absolute FPS drifts with scene and load. A single batch cannot establish small effects or isolate interactions.

Each manifest records the executable hash, save, CSVs, captures, export status and screenshots. Use protocol 72 tools. For a diagnostic export run `& "$env:OGSR_TRACY_DIR\tracy-csvexport.exe" -u -p -f pip_lens_bounds $trace` with the manifest's `tracy_trace` path. Omitting the filter produced 168 GB of events. Inspect width, height, fallback and reason plots together with `pip_gate_*`, `pip_light_faces_*`, `pip_details_slots` and `pip_sun_casters` using the relevant filter for each. Check the fit log for unstable triangles and the frame CSV for changes in FOV.

## Decisions and model performance

The user chose the save, high-effort brainstorm, Z.ai for GLM, Sonnet during the Muse quota interruption and the shader clamp. The coordinator ranked proposals, chose the measurement gates, requested the tighter scale bound and closed repeated code review after round 8. The bounded sampler avoids stale reads but can stretch edge pixels.

| Model and effort | Work and observed outcome |
|---|---|
| Claude Opus 5.5 | Planned, coordinated, synthesized the board and checked builds, measurements and late fixes. Diagnosed the sphere overhead. Coordinator effort unverified. |
| Mistral Large 4.0, low for statistics, zones and scripts, high for engine command | All four initial tasks built. Review found 13 issues, followed by four repair rounds. Script fixes escalated to high. The statistics tests were useful, while build success missed frame attribution and real exporter behavior. |
| Copilot MAI-Code-2, medium | Took over frame attribution after repeated failures. Added simulations and handled a further screenshot timing fix. |
| GPT-6.2 Astra and Gemini 4 Neon, high | Both completed proposal and cross-review on the first attempt. Astra challenged shadow/visibility reuse and proposed exact face culling. Neon proposed lens bounds, combine work, grass and sun culling. |
| GLM-5.3-Flash via Z.ai, high | Implemented combine, dead work, MRT and grass changes. Direct output and grass needed review fixes. The later screenshot exclusion passed on the first attempt. |
| Muse Spark 1.3, high | Implemented bounds, light faces and sun culling. Initial bounds could never activate. Rounds 5–8 addressed successive correctness findings. Round 6 needed a follow-up for reporting. |
| Muse Wonder 1.0, high | Stepped in for shared-state fixes in round 1. Re-check still found plane capacity and motion risks. |
| Claude Sonnet 5.5, high | Rounds 2–4. Fixed motion checks and instrumented the gates that identified missing registration. Review still found multiple-mesh and sampling issues. |
| GPT-6.2 Sol, medium review and low re-checks | Found harness blockers, unreachable paths, geometry, sampler and lifetime defects. Repeated static review could not establish actual scene coverage or cost. |
| Muse Spark 1.3, medium | Rounds 9–10. Needed a correction to identity scaling. Implemented the slab, with the coordinator finishing plot analysis. |
| GPT-6.3 Astra, medium | Took over the per-option batch, verified config persistence, updated the runner and comparison, and assembled this report. |

Recorded usage snapshots are account totals. At phase 0 launch Mistral was at 28% monthly, Claude at 8% of five hours and 43% weekly, Z.ai at 0%. At phase 2 launch OpenAI was at 39% weekly, Gemini at 58% weekly and Z.ai at 1% in both windows. Muse exhausted its allocation before the upgrade. Per-task quota charges are unverified and cannot be inferred from those snapshots.

## Original visual acceptance checklist

1. Compare the paired on-segment screenshots in the results. Look at the rim, glass, vegetation, local shadows and distant geometry. NPC and weather changes can differ between launches.
2. Launch the deployed optimized build from its bin directory with `Start-Process .\xrEngine.exe -ArgumentList '-start server(test/single/alife/load) client(localhost)' -WorkingDirectory $PWD`. Keep PiP on. In the console run `cfg_load pip_opt_off`, then `cfg_load pip_opt_on` and let the view settle. The runner generates both files. They change only the seven optimization switches. Repeat with just the suspect option disabled. Record the setting, scope, zoom and screenshot for any difference. Finish with `cfg_load pip_opt_on`.
3. Check aim transitions, idle sway, rapid turns, recoil, reload, tracers, grass in wind, rain puddles and sun shadow transitions. Check a lens becoming visible mid-aim for a one-frame edge stretch. Check night-vision blur for sharpness and thermal output for missing data.
4. Repeat with PSO, SUSAT and Specter-type lenses, at reduced scope resolution and near screen edges. Verify fallback with upscaling, scissoring disabled, legacy scopes and the optimization disabled. Include [test plan](../SCOPE_TEST_PLAN.md) rows 1, 4, 5 and 6. A visible regression blocks default-on acceptance for the responsible option.

The [pilot](PHASE7_PILOT.md) found that walking can cause the paired views to diverge. Moving performance and SWR remain unverified. The [research round](RESEARCH_ROUND_PLAN.md) follows visual acceptance and needs a separate model decision. No additional quality trade-offs are enabled.
