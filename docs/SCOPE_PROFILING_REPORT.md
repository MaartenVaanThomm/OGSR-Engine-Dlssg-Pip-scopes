# PiP scope profiling report

Date: 2026-12-09

Capture: `scope trace.tracy` (local file, not committed), Tracy 0.11.2 / protocol 72, OGSR GA, PSO scope. The trace contains 2,969 PiP-rendered frames with three effective `r_3dss_pip_res_scale` values. It has no PiP-off segment, so it measures the scope passes, not the end-to-end FPS difference.

The instrumentation is in [r2_R_calculate.cpp](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp): `pip_scope_pass` CPU (:430), `pip_res_scale` and `pip_aim_k` plots (:456, :467), `pip_inner_scene` CPU (:515), and `pip_render` D3D11 GPU (:519). See [TRACY_SCOPE_PROFILING.md](TRACY_SCOPE_PROFILING.md) for the design.

## Summary

- `pip_scope_pass`: **1.699 ms CPU mean**, 2.485 ms p95.
- `pip_render`: **2.108 ms GPU mean**, 2.567 ms p95.
- The inner scene (`CalculateInternal()` + `Render()`) accounts for 1.686 ms CPU. The outer pass bookkeeping is 0.013 ms.
- `CalculateInternal()` costs only 0.016 ms of main-thread dispatch time. It also submits sector, light, rain and sun jobs whose worker-thread time is not included in `pip_scope_pass`; waits for that work surface inside `CRender::Render()`. Almost all measured main-thread PiP time is `CRender::Render()` at 1.665 ms.
- Effective resolution scale changes GPU cost clearly: 1.738 ms at 0.5, 2.134 ms at 0.8, 2.492 ms at 1.0. CPU values are not a clean scale comparison because the segments were captured at different times/scenes.
- CPU and GPU times overlap and must not be added together.

## Results by effective resolution scale

Means and p95 values are per PiP-rendered frame.

| Effective scale | Frames | CPU `pip_scope_pass` mean / p95 | GPU `pip_render` mean / p95 |
|---|---:|---:|---:|
| 0.5 | 498 | 1.530 / 2.229 ms | **1.738 / 1.993 ms** |
| 0.8 | 2,135 | 1.763 / 2.530 ms | **2.134 / 2.468 ms** |
| 1.0 | 336 | 1.548 / 2.093 ms | **2.492 / 3.024 ms** |

Within this capture, scale 0.5 saves about 0.40 ms GPU versus 0.8; scale 1.0 adds about 0.36 ms versus 0.8. The 0.8 setting appears in two separate segments (1,411 and 724 frames). Treat the scale numbers as directional until a fixed-camera A/B capture is available.

## Estimated frame-rate cost

These are throughput models, not measured FPS deltas. The model is:

```text
FPS after PiP = 1000 / (1000 / target FPS + added PiP time)
```

It ignores frame caps, vsync, existing frame headroom and CPU/GPU overlap. CPU-dominated and GPU-dominated models use the measured CPU or GPU cost alone. The serialized model adds both and is a pessimistic upper bound, not a prediction. A fixed-FPS cap can hide the cost until the frame budget is exhausted; actual uncapped FPS may differ from all three models.

The 1.699 ms / 2.108 ms baseline inputs are all-frame means across the mixed 0.5/0.8/1.0 scale segments, not a default-0.8-only baseline. All derived FPS and optimization figures are calculated from unrounded trace means and then rounded for display, so hand calculations from the displayed 3-decimal inputs can differ by 0.01 FPS or 0.001 ms.

| Added-time model | Cost | 30 FPS target | 60 FPS target | 120 FPS target |
|---|---:|---:|---:|---:|
| CPU-dominated | 1.699 ms | 28.54 (−1.46) | 54.45 (−5.55) | 99.67 (−20.33) |
| GPU-dominated | 2.108 ms | 28.22 (−1.78) | 53.26 (−6.74) | 95.77 (−24.23) |
| Serialized | 3.807 ms | 26.92 (−3.08) | 48.84 (−11.16) | 82.37 (−37.63) |

Values are estimated FPS after PiP, with FPS lost in parentheses. As a share of the frame budget, the serialized cost is 11.4% at 30 FPS, 22.8% at 60 FPS and 45.7% at 120 FPS.

### Illustrative optimization target

This is a target for planning, not a measured result. It assumes:

- 50% less `CRender::Render` self time: 0.282 ms saved;
- 50% less static submission time: 0.226 ms saved;
- `r_3dss_pip_details 0`: 0.086 ms CPU saved;
- no GPU saving credited, because the trace does not break GPU time down by effect.

That gives 0.594 ms CPU saved per PiP frame, from 1.699 ms to **1.106 ms**. The serialized model becomes 3.214 ms with GPU time unchanged.

| Added-time model after target | Cost | 30 FPS target | 60 FPS target | 120 FPS target |
|---|---:|---:|---:|---:|
| CPU-dominated | 1.106 ms | 29.04 (−0.96) | 56.27 (−3.73) | 105.94 (−14.06) |
| GPU-dominated, unchanged | 2.108 ms | 28.22 (−1.78) | 53.26 (−6.74) | 95.77 (−24.23) |
| Serialized | 3.214 ms | 27.36 (−2.64) | 50.30 (−9.70) | 86.60 (−33.40) |

The target reduces the modeled CPU cost by 35%. It does not claim a 35% FPS improvement: at high target FPS the unchanged GPU cost dominates.

## CPU hotspots

`CRender::Render()` is at [r4_R_render.cpp:266-270](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L266). Self time is the parent zone minus its direct child zones; it is currently uninstrumented setup, synchronization and other render-body work.

| Component | Mean per PiP frame | Share of `CRender::Render` |
|---|---:|---:|
| `CRender::Render` self time | **0.564 ms** | **33.8%** |
| `dsgraph_render_static` | **0.452 ms** | **27.1%** |
| `CRenderTarget::phase_combine` | **0.230 ms** | **13.8%** |
| `CRender::render_lights` | **0.187 ms** | **11.2%** |
| `CDetailManager::Render` | **0.086 ms** | **5.2%** |
| Dynamic, LODs and other | **0.147 ms** | **8.8%** |

Deeper zones show the following rounded values; child sums can differ from parent means by 0.001 ms:

- Static scene submission: `render_static_visual_trees` 0.156 ms and `render_static_visual` 0.090 ms, plus 0.010 ms in `apply_lmaterial`. That is about 289 tree and 416 normal visual submissions per PiP frame. The remaining 0.195 ms is static traversal, sorting and setup in [r__dsgraph_render.cpp:22-135](../ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp#L22).
- Combine: `CRender::render_forward` accounts for 0.172 ms of the 0.230 ms, with 0.038 ms self time and the rest in `set_Element` and distortion.
- Lights: the named leaf zones total about 0.036 ms, leaving 0.151 ms in unzoned code. The main unzoned block is `render_lights_shadowed()` ([r2_R_lights.cpp:114-275](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp#L114)): shadowed-light filtering and sorting, SMAP rect packing, shadow-map clears and generation via `render_lights_shadowed_one()`, `light_pool.wait_for_tasks()` (:242), and deferred command-list submission (:258). This is not just setup/sorting.
- Details are almost entirely `CDetailManager::hw_Render`. `r_3dss_pip_details` defaults to 1 ([xrRender_console.cpp:95](../ogsr_engine/Layers/xrRender/xrRender_console.cpp#L95)); testing 0 could remove about 0.086 ms CPU plus associated GPU work if the visual result is acceptable.

## Next steps

1. Add sub-zones to the unzoned `CRender::Render` body: scene prepare and static/dynamic waits, `light_waiter`, sky/clear, target and z-buffer operations, rain/sun synchronization, accumulators/self-illumination, and lighting setup ([r4_R_render.cpp:330-377, :429-516, :541-557](../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp#L330)). Also split `render_lights_shadowed()` ([r2_R_lights.cpp:114-275](../ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp#L114)) so shadow-map generation, light-worker waits and command submission are distinguishable. The 0.564 ms `CRender::Render` self time is the largest unknown.
2. Capture a fixed-camera PiP off/on pair to measure the real frame-time and FPS delta. Also A/B `r_3dss_pip_details`, `r_3dss_pip_share_sun`, `r_3dss_pip_share_rain`, and resolution scale instead of assuming savings.
3. Use the new sub-zones to decide whether the first optimization should target render-body synchronization, shadowed-light work or static draw submission. `CalculateInternal()` is not a worthwhile direct main-thread target, but reducing or sharing its dispatched async jobs may reduce waits inside `Render()`. Outer scope-pass bookkeeping is not a worthwhile first target.

## Fixed-camera baseline (phase 1)

Date: 2026-12-10. Run manifest `pip_run_base_20261210_011316.json` (local, in the GA install's `_appdata_\logs`, not committed). Exe `xrEngine.pipbase.exe` at commit `766fd44fe` (ReleaseTracyProfiler, SHA-256 prefix `ba97f50a3d704050`). Save `test`: Cordon village, AK-74 + PSO, aimed at an NPC with houses and trees behind ([screenshot, segment 3](optimization/screens/baseline_seg3.jpg)). 2560x1440; the bench forces v-sync, fps lock and DLSS-G off. Launch: `tools\run_scope_bench.ps1 -Install E:\Gry\OGSR-GA -Exe base`. 6 x 20 s interleaved segments, all valid on the first attempt, game exit code 0.

| PiP | Frames | Avg FPS | 1% low FPS | Frame time mean / p95 (ms) |
|---|---:|---:|---:|---:|
| off (seg 0, 2, 4) | 8845 | 155.2 | 126.9 | 6.44 / 6.97 |
| on (seg 1, 3, 5) | 5724 | 101.7 | 75.5 | 9.83 / 10.50 |

Segment means: off 6.38 / 6.48 / 6.47 ms, on 9.77 / 9.92 / 9.80 ms.

- **PiP cost: 3.39 ms per frame** (on mean - off mean), noise band 0.15 ms (largest segment-mean range). PiP takes the frame rate from 155 to 102 FPS (-34%).
- This is larger than the 2026-12-09 trace (1.70 ms CPU / 2.11 ms GPU): this view (village, NPC, trees) is heavier, and it is the view phase 4 uses.
- Launch-to-launch drift: an earlier run of the same view (before the screenshot fix, recomputed without the screenshot frames) had off 7.00 ms and cost 3.54 ms. Absolute frame times move ~8% between launches; the cost moves ~0.15 ms, inside the verdict threshold. Compare costs, not absolute FPS, across launches.
- No real PiP-on spikes: the only counted frames > 20 ms (2 of 5724, ~21 ms) are the frame right after each bench screenshot. The earlier run had one 44-105 ms cluster about 1 s into the first PiP-on segment (PiP CPU 23-38 ms); it did not repeat.

Tracy means, ms (`pip_*` zones are the PiP pass only; CPU = main thread):

| Part | PiP pass | Main pass | Note |
|---|---:|---:|---|
| whole pass, CPU | `pip_scope_pass` 2.99 | - | `pip_inner_scene` 2.97 |
| whole pass, GPU | `pip_render` 3.76 | `Render` 5.56 (all frames) | PiP GPU > CPU: PiP-on frames are likely GPU-bound |
| G-buffer, CPU / GPU | 1.17 / 0.81 | 1.09 / 1.14 | |
| lights, CPU / GPU | 1.15 / 1.24 | 0.53 / 0.48 | **PiP lights cost 2-2.5x the main pass** |
| shadowed lights, CPU | 1.11 | 0.49 | of which shadow-map generation 0.88 vs 0.41, accumulation 0.22 vs 0.08 |
| sun, CPU | 0.29 | 0.31 | |
| scene part 1, CPU | 0.11 | 0.17 | |
| combine, CPU / GPU | 0.15 / 0.61 | 0.34 / 3.11 | |

Findings for phase 2:

1. Lighting is the largest PiP part: 1.15 ms CPU and 1.24 ms GPU, 2-2.5x the main pass for a smaller view. Shadow-map generation alone is 0.88 ms CPU. Either the PiP pass re-renders shadow maps the main pass already has, or more shadowed lights pass the PiP frustum. Needs a light count per pass.
2. The PiP G-buffer costs about as much CPU as the main G-buffer (1.17 vs 1.09 ms) despite the narrow FOV: draw submission, not pixels, dominates.
3. The 0.564 ms unzoned `CRender::Render` self time from the 2026-12-09 report is now split; no unzoned part stands out (`rr_tail`, `rr_light_wait`, `rr_copy_zbuffer` are each < 0.03 ms).

Harness fixes found during phase 1: `-load <save>` crashes at startup (the bench now uses `-start server(<save>/single/alife/load) client(localhost)`, see `docs/BUILDING_AND_TESTING.md`); `tracy-csvexport` writes zone names with unquoted commas (C++ templates), which `tools/compare_scope_bench.ps1` now handles; the bench counted its own ~240 ms screenshot frames, which inflated the PiP-on mean by ~0.13 ms and cut the 1% low from ~75 to ~30 FPS (fixed in `766fd44fe`).

## Build verification

- `tests\run_tests.cmd`: 25 tests, 0 failed.
- `ReleaseTracyProfiler` build succeeded and contains the new zones/plots.
- Normal `Release` build succeeded with the instrumentation compiled out.