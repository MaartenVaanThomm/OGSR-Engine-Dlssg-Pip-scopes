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

## Build verification

- `tests\run_tests.cmd`: 25 tests, 0 failed.
- `ReleaseTracyProfiler` build succeeded and contains the new zones/plots.
- Normal `Release` build succeeded with the instrumentation compiled out.