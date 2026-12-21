# Phase 1A · Measuring the R4 critical path

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

## What the old captures establish

The [December analysis](../../RENDERER_LONG_TERM_STRATEGY.md) gives a mean 0.746137 ms between the end of PiP G-buffer and the start of PiP lights in the all-enabled run. That is elapsed GPU timestamp time. The CPU sun zone spans several operations and can overlap GPU work. Subtracting its 0.717016 ms mean from the gap would have no physical interpretation.

The eight GPU exports contain 147,342 complete main renders and 64,883 complete PiP renders. Another 236 main renders contain G-buffer and combine but lack a lights marker. All 236 precede the first PiP interval in their respective captures. The control alone has 18,092 complete main, 8,095 PiP and 32 incomplete main renders. The exports do not tell us why those markers are absent. Keep these records visible in coverage counts and out of three-zone statistics. Never zip the main zone lists by position. The first missing marker would shift subsequent matches.

A Render invocation is a view. The outer `pip_render` wraps a call to `Render()`, which emits its own GPU zone. In the control 7,948 of 8,095 wrappers have exactly the same start and end as their nested Render. Use inclusive containment and the view-specific child names. A view count cannot supply a presented frame count. These CSVs lack the keys to pair views with counted benchmark frames.

## Slow PiP views in the historical control

**Keep the lights interval alongside the gap in the next capture.** The gap occupies 45.08% of aggregate PiP Render time. It accounts for 27.63% of the difference between the slowest 405 views and the full set. Lights contributes more to that difference than the gap. A capture restricted to the gap would miss most of the additional elapsed time.

The [historical control](../../RENDERER_LONG_TERM_STRATEGY.md#8-reproduction-and-limits) has 8,095 complete PiP views. Select the slowest 5% by nested Render duration, rounding the count up and breaking ties by earlier start. Use that same selection for every column. Times are mean milliseconds. The last row includes the intervals before G-buffer, between lights and combine, and after combine.

| GPU interval | All views | Slowest 405 | Difference |
| --- | ---: | ---: | ---: |
| Full Render | 1.655309 | 2.462514 | +0.807205 |
| G-buffer | 0.210048 | 0.342901 | +0.132853 |
| G-buffer end to lights start | 0.746137 | 0.969169 | +0.223032 |
| Lights | 0.459439 | 0.727035 | +0.267596 |
| Combine | 0.217069 | 0.393807 | +0.176738 |
| Other intervals | 0.022615 | 0.029601 | +0.006986 |

The nested Render excludes a small amount of wrapper time included in the earlier 1.655326 ms PiP mean. The control's Render p95 is 2.034688 ms and p99 is 2.997248 ms. The gap's own p95 is 1.001472 ms. Percentiles for different spans can select different views. Subtracting them would lose the shared population used above.

Across all eight exports, the gap accounts for 16.84–29.85% of the difference using each run's own slowest 5%. Each configuration has one run. These figures describe elapsed intervals in the sampled views, including uncounted work. They cannot establish a recurring cause, identify GPU idle time or predict a DX12 speedup.

For the next capture preserve all three named zones and their parent. Also record light counts, shadowed light counts and actual submissions per view alongside the planned gap breakdown. Compare the same view IDs across zones. Separate startup, steady state and transitions before interpreting slow views. Check the observer overhead against the stationary control first.

### Independent control calculation

Run the [containment audit](../../../tools/renderer_research/trace_audit/README.md) first. Only the complete PiP population in this pinned control permits the sorted one-to-one pairing below. The main view has missing markers. The five output columns follow the first five table rows.

```python
from pathlib import Path
import csv
from bisect import bisect_left
from statistics import mean

path = Path("E:/Gry/OGSR-GA/_appdata_/logs/pip_opt_20261212_120358_gpu.csv")
with path.open(encoding="utf-8-sig") as f:
    rows = list(csv.reader(f))[1:]
def zones(name):
    return sorted((int(t), int(t)+int(d)) for n, _, t, d in rows if n == name)
renders = dict(zones("Render"))
windows = sorted(renders)
samples = []
for wrapper, g, l, c in zip(zones("pip_render"), zones("pip_rr_gpu_gbuffer"),
                            zones("pip_rr_gpu_lights"), zones("pip_rr_gpu_combine"), strict=True):
    start = windows[bisect_left(windows, wrapper[0])]
    end = renders[start]
    assert wrapper[0] <= start <= g[0] < g[1] <= l[0] < l[1] <= c[0] < c[1] <= end <= wrapper[1]
    samples.append((end-start, g[1]-g[0], l[0]-g[1], l[1]-l[0], c[1]-c[0]))
assert len(samples) == 8095
tail = sorted(samples, key=lambda x: -x[0])[:405]
for group in (samples, tail):
    print(*(round(mean(column)/1e6, 6) for column in zip(*group)))
```

## Where to instrument after baseline acceptance

Source references below use the historical optimization commit `6c1fbddec3a1fa9a73a0e404f5d05b407dfe7855`. Inspect with `git show 6c1fbddec:ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp`. Recheck every location on the accepted revision. The provisional hooks live on a [separate instrumentation branch](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-r4-instrumentation/docs/R4_CAPTURE.md).

| Source under ogsr_engine/Layers | Observation to add | Why |
| --- | --- | --- |
| xrRenderPC_R4/r2_R_calculate.cpp, pip_inner_scene and xrRenderPC_R4/r4_R_render.cpp:272 | Assign a logical frame ID before the view split and an invocation ID per Render. Log skipped renders and resets. | Separate main and PiP even with equal timestamp edges. |
| r4_R_render.cpp:374–395 | Preserve G-buffer end. Measure light_waiter.wait on the CPU. | A join can delay submission. Its duration alone cannot establish GPU starvation. |
| r4_R_render.cpp:419–489 | Split LODs, details, conditional depth copy and wallmarks. Count actual copy calls and bytes from the resource description. | The CPU copy scope includes the decision even when it skips the copy. The HUD copies here are main-only. |
| r4_R_render.cpp:492–533 | Log inactive, shared and independent rain and sun paths. Time actual GPU work where issued. | Disabled work needs a reason so missing timestamps are detectable. |
| render_phase_sun.h:18–64 | Trace task enqueue, worker start and finish, each wait, synchronous render and flush separately. Carry parent view IDs into tasks. | The same sync call can join a worker or render inline. |
| render_phase_sun.cpp:382–453 and xrRender/R_Backend.h:562–575 | Record cascade and context ID. Separate CPU FinishCommandList and ExecuteCommandList spans. Bracket execution on the immediate GPU timeline per cascade. | Worker recording, list finalization and playback have different costs. Preserve submission order. |
| r4_R_render.cpp:536–594 | Cover accumulator setup and emissive work through the existing lights start. | Bound the residual after accounting for the instrumented parts. |

Unqualified filenames are in xrRenderPC_R4. Capture queue activity with a system GPU trace aligned to the same run before attributing any residual to idle time. Carry the logical frame ID through submission and presentation, including repeated or generated presents. Keep raw GPU ticks, their frequency and disjoint status. Reject invalid timestamps. Read back queries asynchronously and report overflow or dropped records. Avoid a new per-frame wait.

## First run and rejection rules

1. Reserve the game and adapter. Pin the accepted build and [stationary D3D11 A/A inputs](../../DX12_RESEARCH_PLAN.md#renderer-autotests). Establish variation with identical settings before enabling detailed tracing. Repeat with tracing enabled to measure overhead.
2. Keep timing and draw capture separate. For each timed view reconcile the ordered GPU subintervals against the original endpoints. Report uncovered time separately. Reject overlapping siblings, unaccounted missing spans and mismatched frame IDs. Keep nested parent spans out of sums.
3. For the draw capture collect per-context records, then flatten each list at its actual execution position. Reconcile against independent submitted draw counts before [grouping](../../../tools/renderer_research/grouping/README.md). Split pass IDs across clears, copies and hazards. Preserve fallback reasons. Measure cross-view reuse by stable object, mesh and material identity, keeping visibility and history view-specific.
4. Report whether a worker completion delays playback and whether the queue actually empties. If the observations cannot establish causality, retain the interval as unresolved. Use the [Phase 1A findings](../../DX12_RESEARCH_PLAN.md#1-first-parallel-assignments) to select a representative replay workload. Phase 4B remains required regardless of speedup.

## Offline interval validation

Use the [timing contract and tests](../../../tools/renderer_research/timing/README.md) to check a proposed capture layout before adding queries. [Decision 0005](../decisions/0005-timing.md) explains the accounting. The producer owns the following checks when adapting R4.

- Take the gap endpoints directly from the G-buffer end and lights start queries. Separate timestamps around an extra marker can shift both boundaries.
- Keep a manifest of scheduled views independent of successful query results. Record skipped views and resets separately. A gap in logical frame numbers alone cannot tell us whether the game skipped a view.
- Retain the query frequency, disjoint result and collection failures for each query batch. Split batches at clock changes. Normalize durations only after validation.
- For each parent, check that the durations of its immediate children plus its uncovered ticks equal its duration. Keep the parent in the report for orientation. Never add it again when summing its descendants.

The December CSVs contain converted nanoseconds and lack logical frame IDs and query status. They can supply realistic interval shapes for arithmetic tests. Synthetic keys or clock metadata assigned during those tests provide no evidence of real frame alignment or query health.

## Pairing main and PiP submissions

Use the [overlap analyzer](../../../tools/renderer_research/overlap/README.md) for paired submission counts. [Decision 0006](../decisions/0006-overlap.md) separates shared objects from matching draws. The following capture points refer to the same historical optimization revision as the timing table. Check them again on the accepted build.

| Source under ogsr_engine/Layers | Producer responsibility |
| --- | --- |
| xrRenderPC_R4/r2_R_calculate.cpp:789–881 | Carry the frame key through PiP culling, the inner render, context resets and projection restoration. Preserve the actual invocation IDs. Pair by scheduler identity even when PiP renders first. |
| xrRender/r__dsgraph_build.cpp:457–469 and 536–554 | Record candidate identity before dynamic and static LOD selection if measuring broad visibility. Keep these records separate from submissions. |
| xrRender/r__dsgraph_render.cpp:76–82 and 163–190 | Carry instance identity and the selected pass and material into the visual render call. Resolve the actual geometry including LOD and submesh at emission. An object pointer alone can be recycled. Use a generation or a capture-local instance ID. |
| xrRenderDX10/dx10R_Backend_Runtime.h:317–329, 361 and 384 | Count calls after early exits. Count an instanced call once. If several objects share one call, record a fallback until the schema supports instance lists. Reconcile deferred work at playback, excluding discarded lists and counting repeated executions. |

Assign invocation IDs from one namespace across both views within the frame. If timing keys use separate per-view counters, map the full timing key to a unique invocation ID before pairing. Reserve an out-of-band numeric ID for unknown fields on fallback records and keep the reason explicit. Exclude these placeholders from eligible records.

For a first capture, restrict pairing to the same opaque pass family on both views. Retain the complete submission ledger separately. Check scheduled pairs against the export to detect a missing pair, then check each side against independent call counts. Include unmatched views in coverage reporting. Never manufacture an empty PiP list for an invocation that did not run.

## Native instrumentation prototypes

[Decision 0007](../decisions/0007-queries.md) covers timing ownership and the existing profiler. The [D3D11 collector](../../../tools/renderer_research/queries/README.md) records eight endpoints on the immediate context. The standalone test labels synthetic clears with the planned pass names. A real sample still needs the actual subpasses, a scheduler manifest, explicit handling of skipped work and an independent overhead control.

The [depth-copy counter](../../../tools/renderer_research/copies/README.md) covers three full-resource copy sites in the historical G-buffer to lights interval. Source and destination use render dimensions in `r4_rendertarget.cpp:217–228,286–288`. The source depth view comes from `r4_rendertarget.h:240`. Get the actual resource descriptors after allocation and refresh them after resize. A tight lens scissor changes raster coverage while a full copy still covers the resource.

| View | Required decisions in order | Logical bytes read at 2560 × 1440 | Logical bytes written |
| --- | --- | ---: | ---: |
| Main | Before HUD, after HUD, final depth | 42.1875 MiB | 42.1875 MiB |
| PiP with depth copy | Final depth issued | 14.0625 MiB | 14.0625 MiB |
| PiP without depth copy | Final depth explicitly skipped | 0 | 0 |

Use one bounded batch per frame. Preserve the frame, view and invocation fields explicitly across modules. Check the batch against scheduled invocations and count issued calls independently. Snapshot descriptors into storage valid through accounting. On this path the optimization can suppress the last PiP copy when no puddle needs it. Preserve the decision inputs if testing why it was skipped. The counter alone cannot verify the predicate. Report other copy sites and resolves separately. Logical byte totals cannot establish memory traffic or execution time.

## Provisional R4 smoke run

**Integration and measurement — GPT-6.3 Astra (Codex)** · **Implementation — GPT-6.1 Terra (Codex)** · 12 December 2026

The owner authorized an isolated build from `d023920df` while visual acceptance remained pending. The [build and run guide](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/e47778cf6/docs/R4_CAPTURE.md) identifies the dependencies, executable, save and log. No engine changes were applied to the optimization or research checkouts.

The RTX 3090 run returned one valid session from the [R4 log reader](../../../tools/renderer_research/timing/README.md#provisional-r4cap-game-logs). All 512 sample keys matched their copy records. The 256 consecutive frames had one PiP and one main view each, sharing a 1 GHz timestamp frequency. Each main invocation copied three 2560 × 1440 depth surfaces. PiP skipped the conditional depth copy in every captured invocation. The scale calculation above agrees with 44,236,800 bytes in each direction per main view. Independent driver-level copy counts remain unavailable.

The window began at frame 1050 and ended at 1305. Its summary preceded the first benchmark segment by about 2.9 seconds. All six segments subsequently succeeded with 15,680 counted rows, but those rows do not overlap the query window. Treat the run as validation of the collection path. Align frame IDs with counted rows and measure the cost of the hooks against a matched control before using timings for a decision.

## Live opaque draw capture

A [separate stationary replay](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/7b50906f0a731dc5aee72a90d91f85c291dc6811/docs/R4_CAPTURE.md#stationary-draw-capture) at engine revision `bdf8450cd` sampled frame 656 on the 60th PiP invocation. It ran before the counted segment with timestamp capture disabled. The depth-copy observations above belong to a different launch. Do not join the two by frame number.

| Priority-zero G-buffer scope | Submitted | Eligible draws D | Consecutive groups B | Groups M | Fallbacks |
| --- | ---: | ---: | ---: | ---: | ---: |
| PiP static | 278 | 215 | 152 | 152 | 63 |
| PiP dynamic | 37 | 0 | 0 | 0 | 37 |
| Main static | 1,061 | 664 | 335 | 335 | 397 |
| Main dynamic | 132 | 0 | 0 | 0 | 132 |
| Total | 1,508 | 879 | 487 | 487 | 629 |

Fallbacks accounted for 41.7% of issued calls, comprising 319 instanced, 169 dynamic and 141 other unsupported calls. Each instanced submission counts once. The eligible set covers non-instanced static normal leaves only. Among those, 214 distinct leaves occurred in both views. Matching leaf, selected geometry and material with multiplicity gave 214 matches out of 215 PiP and 664 main draws. One PiP draw and 450 main draws remained unmatched. Dynamic overlap is unknown.

The [exporter](../../../tools/renderer_research/overlap/r4_draw.py) preserves immediate-context order. An independent tally from the raw log checked each scope against the backend call counter, intersected draw multisets and counted consecutive runs with equal pool, pipeline, material and pass index, splitting at every fallback or scope change. All counts agreed. No material was certified indexable, so M equals B by construction.

Static leaf addresses are assumed stable only within this pair. Geometry includes selected buffer ranges. Selected pass, layout and topology provide partial state keys. Neither complete state compatibility nor lifetime across frames has been established. These groups cannot predict how many calls a DX12 backend could eliminate. Later LODs, HUD, details, shadows, lighting and deferred playback are outside these scopes. Repeat in counted segments on the accepted baseline before drawing workload conclusions.

## Stationary alignment on provisional R4

[Decision 0008](../decisions/0008-stationary.md) defines frame attribution and the overhead experiment. The [instrumentation run record](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/ad4353f14/docs/R4_CAPTURE.md#stationary-captures-inside-the-counted-segment) pins the inputs and raw output hashes. All three launches matched 400 counted, aimed PiP rows at play frames 250–649. The first draw-run marker was replay frame 266, one earlier than the other launches. Engine frame, replay frame and play frame are distinct.

- **Timestamp coverage.** All 512 views at play frames 314–569 reconciled without drops, errors, cancellations or pending queries. Mean G-buffer end to lights start was 0.723328 ms for PiP and 1.431152 ms for main. The PiP render interval averaged 1.590548 ms. The gap includes rendering work and potentially idle time. These endpoints alone cannot divide the two.
- **Copy accounting.** All 256 PiP views reported a skip. The main view reported 768 copies totaling 11,324,620,800 logical bytes in each direction. The hook cannot verify the policy independently.
- **Draw coverage.** At play frame 314 the separate draw run contained 1,505 calls. D/B/M was 876/487/487. Of 213 eligible PiP draws, 212 matched main. The 629 fallbacks comprised 169 dynamic, 319 instanced and 141 unsupported calls. Material indexing remains disabled in this diagnostic.
- **Observer effect.** Over the same 256 offsets the control averaged 7.642 ms per frame and the query run 8.075 ms. This single fixed-order pair cannot separate instrumentation overhead from launch variation. Keep the 0.433 ms difference as a reason to run alternating controls and inspect logging costs. Do not subtract it from GPU measurements.

The instrumentation branch remains provisional. These runs qualify frame selection only. The accepted optimization build, A/A noise, repeated overhead measurements and the explanation of the critical path remain open.

## Stationary CPU observations

The [CPU run record](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/416ca1bf8/docs/R4_CAPTURE.md#stationary-cpu-capture) identifies the separate build and launch. The table shows elapsed time on the rendering thread in milliseconds over 256 pairs at play frames 314–569. Each row has 256 calls per view. A wait on an already completed future can return immediately.

| Call | PiP mean | PiP p95 | Main mean | Main p95 |
| --- | ---: | ---: | ---: | ---: |
| Static graph wait | 0.1554 | 0.2180 | 0.4825 | 0.5934 |
| Dynamic graph wait | 0.0019 | 0.0005 | 0.0008 | 0.0004 |
| Light export wait | 0.0002 | 0.0004 | 0.0003 | 0.0004 |
| Rain sync | 0.0008 | 0.0011 | 0.0007 | 0.0009 |
| Sun sync | 0.5702 | 0.8383 | 0.0982 | 0.1505 |

Present averaged 0.2059 ms with a p95 of 0.2443 ms per frame. The engine calls `HW.WaitOnSwapChain()` before frame limiting and Present. This first recording omitted both the earlier wait and frame limiting. It cannot measure end-to-end latency.

The largest measured PiP call was `r_sun.sync()`. It can wait on calculation, wait on a draw task or render cascades inline, then flush deferred work. The separate GPU launch used a different binary and a different clock. Subtracting these CPU durations from the GPU gap would give a meaningless residual. Decompose the sun call before choosing a scheduling change. For the main view, measure when the static graph is submitted and when it actually runs relative to the wait. Keep worker execution, queue occupancy and presentation latency open until separately observed.

## Repeated control experiment

The [capture procedure](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b105c5a12/docs/R4_CAPTURE.md#detailed-cpu-capture-and-repeated-controls) fixes the launch order. [Series validation](../../../tools/renderer_research/timing/SERIES.md) and an independent calculation from the [20 archived input sets](../evidence/2026-12-12-controls.csv) agreed. The CSV lists SHA-256 digests of the log, bench CSV, replay CSV and launch manifest. Original files remain local under `series-20261212153533`.

All 20 launches used instrumentation revision `ed76788ab` on top of provisional R4, the same Release executable, profile, save and replay, and the same disposable installation. The log checks confirmed native D3D11, frame generation disabled, RTX 3090 and a 2560×1440 scope target. Windows reported NVIDIA driver 32.0.16.1742. V-sync and the frame cap were off. No builds ran alongside the series. These controls do not establish uniform CPU scheduling, clocks, shader cache state or image equivalence.

The unit of replication is one launch. Each block contains two alignment-only controls A and B, one GPU query launch Q and one detailed CPU launch D. Each launch contributed 400 counted frames, with the same 256 offsets measured in each. The first four blocks balanced position. The fifth used AQBD. The initial smoke runs are excluded.

| Mean frame time over matched offsets (ms) | A | B | Q | D |
| --- | ---: | ---: | ---: | ---: |
| 1 | 7.8764 | 7.7452 | 8.1093 | 8.1312 |
| 2 | 7.9016 | 8.0890 | 7.8312 | 8.1178 |
| 3 | 8.3187 | 8.1343 | 8.1737 | 7.8716 |
| 4 | 7.9463 | 8.2267 | 8.1443 | 8.1826 |
| 5 | 8.2289 | 8.1343 | 8.1795 | 8.1459 |

| Within-block difference (ms) | Median mean difference | Range of mean differences | Median p95 difference | Median full-segment mean difference |
| --- | ---: | ---: | ---: | ---: |
| B − A | −0.0946 | −0.1844 to +0.2804 | −0.0011 | −0.0894 |
| Q − mean(A,B) | −0.0021 | −0.1641 to +0.2985 | +0.0047 | −0.0036 |
| D − mean(A,B) | +0.0961 | −0.3549 to +0.3204 | −0.0572 | +0.0793 |

Both instrumentation differences changed sign. The data cannot resolve a small fixed cost. The single earlier +0.433 ms observation did not repeat consistently. Control 3A had a matched p99 of 11.8469 ms and remains in the sample. The comparison includes shared hook and alignment costs on both sides. A definitive A/A qualification still requires the accepted build and an uninstrumented comparison.

Across five D launches the median of per-launch mean PiP sun sync times was 0.5550 ms. The draw-task wait alone ranged from 0.4288 to 0.4595 ms. Main static wait ranged from 0.4748 to 0.4891 ms. The separate swap-chain wait ranged from 2.5582 to 2.9659 ms, while Present ranged from 0.1812 to 0.1972 ms. Every measured sun sync took the draw-task path. The Q launches placed the PiP G-buffer-to-lights interval between 0.6638 and 0.7730 ms. These are separate observations. They cannot establish that the GPU was idle while the CPU waited.

## GPU gap breakdown

**The sun interval accounted for a median 96.64% of the PiP gap across five launches.** The range was 96.56–96.92%. This locates elapsed time between the marker after rain and the marker after sun blending. It includes possible queue starvation and the playback of deferred work. It does not show that the shaders consumed that fraction of GPU capacity or that eliminating this time is feasible.

The [instrumentation guide](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/233646087/docs/R4_CAPTURE.md#gpu-intervals-between-g-buffer-and-lights) describes the seven additional timestamp boundaries. The [archive hashes](../evidence/2026-12-12-gaps.csv) identify the original files in `gaps-20261212154232`. The engine was rebuilt at `5e5998adc`. All 11 launches used this same binary, driver and stationary input. Exclude the initial detailed warmup 0g. Alternate ordinary queries Q and detailed queries G in the order QG, GQ, QG, GQ, QG.

| Pair | Q mean frame ms | G mean frame ms | G − Q ms |
| --- | ---: | ---: | ---: |
| 1 | 8.0963 | 8.0987 | +0.0024 |
| 2 | 8.1221 | 8.1483 | +0.0262 |
| 3 | 7.8848 | 8.2092 | +0.3244 |
| 4 | 8.1502 | 8.1925 | +0.0423 |
| 5 | 7.8731 | 8.2270 | +0.3539 |

The additional instrumentation coincided with slower matched frame times in all five pairs. The median difference was +0.0423 ms. Both large differences occurred with Q first. Seven extra timestamps per view and extra log output can affect scheduling. Treat this as a localization experiment. No correction was applied.

The table reports median per-launch means in milliseconds. Each detailed launch contributed 256 pairs. All 2,560 detailed views reconciled to their original endpoints in integer ticks. The median of each component is computed separately, so the displayed rows need not sum to the median total. An optional interval may represent a skipped path or unresolved timestamp precision.

| GPU interval | PiP | Main |
| --- | ---: | ---: |
| Light wait and occlusion preparation | <0.0001 | 0.0021 |
| Second scene block | 0.0245 | 0.4393 |
| Depth-copy decision and any copy | <0.0001 | 0.0743 |
| Wallmarks | <0.0001 | 0.0072 |
| Rain | <0.0001 | <0.0001 |
| Sun through blend | 0.6981 | 0.9058 |
| Emissive | <0.0001 | 0.0015 |
| Tail to lights | <0.0001 | <0.0001 |
| **Detailed gap** | **0.7228** | **1.4403** |
| Ordinary query gap | 0.7202 | 1.4391 |

The main sun interval accounted for a median 63.42% of its gap. The next experiment should correlate sun task scheduling, per-cascade command-list execution and queue occupancy in one launch. If the queue stays busy through playback, inspect the cascade workloads. If it drains before playback, investigate the worker completion and submission order first. The provisional measurements cannot decide between those cases. Repeat the controls after visual acceptance and before selecting the phase 2 workload.

## Sun recording and playback

The [instrumentation build](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/da8a2d365/docs/R4_CAPTURE.md#sun-workers-and-cascade-playback) recorded task dispatch, recording, render-thread joins and each cascade's deferred command list in one launch. Read [the timing contract](../../../tools/renderer_research/timing/README.md) before comparing the clocks. The same pinned replay, save and original profile were used on the RTX 3090. All numbers below are provisional.

After one excluded warmup, alternate gap-only G and extra sun profiling S in order GS, SG, GS, SG, GS. Each launch passed all 256 matched frames. [Archive hashes](../evidence/2026-12-12-sun.csv) identify the original files in `sunpairs-20261212155815`. Mean frame differences S minus G were −0.0015, −0.0100, −0.0175, +0.0237 and −0.0160 ms. The median was −0.0100 ms. The PiP sun interval itself was longer in all five S launches. Treat the extra markers as a potential perturbation even when whole-frame changes are small.

Values below are medians of the five S launch means in milliseconds. Concurrent worker durations overlap. Each GPU interval includes elapsed time between adjacent timestamp commands. The medians of components need not add to a median total.

| Observation | PiP | Main |
| --- | ---: | ---: |
| Calculation dispatch to start | 0.0085 | 0.0104 |
| Calculation | 0.4819 | 0.5234 |
| Draw dispatch to start | 0.0059 | 0.0053 |
| Draw task including cascade joins | 0.5471 | 0.5280 |
| Recording cascade 0 / 1 / 2 | 0.1219 / 0.2735 / 0.5250 | 0.1120 / 0.2323 / 0.5025 |
| Render thread entering sync to ready | 0.4642 | 0.0115 |
| Draw completion after sync entry, clipped at zero | 0.4562 | 0.0108 |
| CPU flush including three lists | 0.1016 | 0.0810 |
| GPU bracket 0 / 1 / 2 | 0.2038 / 0.2811 / 0.2588 | 0.3596 / 0.3561 / 0.2106 |
| Entire GPU sun interval | 0.7413 | 0.9366 |

For each launch, count views where draw completion followed sync entry, then take the median count. That happened in 254 of 256 PiP views and 11 of 256 main views. On PiP, most of the wait elapsed before recording completed. The longest recording job was the far cascade by median duration. The largest PiP GPU bracket was the middle cascade. A change to CPU scheduling and a change to shadow workload test different hypotheses.

### Independent Windows traces

Two separate S launches used the [ETW exporter and CPU verifier](../../../tools/renderer_research/etw/README.md). Each contained exactly 768 PiP and 768 main cascade correlations with zero reported trace losses. For each cascade, the D3D11 event pair began inside FinishCommandList and ended at or after the return from ExecuteCommandList. The pair is a lifetime observation. The CPU call brackets and GPU queries separate the stages.

| Local trace | PID | Unique 450/451 pairs | ETL SHA-256 |
| --- | ---: | ---: | --- |
| `sun-20261212155750` | 78976 | 1,578 | `1cb0872f6f1705e922e7c186127518bddbe03e1340185b8f1110fd5f0a7aa463` |
| `mapped-20261212160158` | 26612 | 1,586 | `92bdbad9ad956ced7c7f411c8c17555901f56f31ed152a0c4c565d3acefe1708` |

The [scheduler diagnostic](../../../tools/renderer_research/etw/OCCUPANCY.md) found a running context on node 0, engine 0 for 98.01% and 96.86% of PiP sun ticks **if** the device and scheduler GPU timestamps share an epoch and rate. Shifting by ±10 microseconds barely changed those shares. Main coverage varied from 86.86% to 99.47%. Extra resource events linked devices to contexts and queues in the second trace, but the scheduler identifiers did not match the game's queue handles. These ratios cannot identify process-specific busy time, GPU utilization or an empty queue.

A separate clock sensitivity check used each event 432 calibration point within five seconds of the first and last measured GPU timestamps. At 1 GHz GPU and 10 MHz QPC, compute each offset as GPU ticks minus 100 times CPU ticks. For the first trace the offsets spanned 110,584 ns and for the second 110,432 ns. Even using the largest observed offset, subtracting converted CPU flush end from the same view's GPU sun start gave a minimum PiP lead of 10.02 and 10.18 ms respectively. The observed points do not bracket every frame. This extrapolation assumes a common GPU clock and cannot prove causality. It makes a direct one-for-one conversion of a CPU wait into same-frame GPU idle time especially doubtful.

## Draw dispatch and presentation

**Keep asynchronous recording enabled.** The extra CPU work from starting draw recording at the join largely coincided with less time spent waiting for the swap chain. Changing dispatch produced no consistent whole-frame benefit across the two measurement modes. [Decision 0009](../decisions/0009-sun-dispatch.md) selects the next experiment and lists observations that would change this conclusion.

The only intended profile difference was `r_mt_sun_draw on` (A) versus `off` (B). Both retained `r_mt_sun on`, so the three cascade tasks could still run in parallel. The disposable profile was restored. The B profile SHA-256 was `599b8b666bbf38a43ac0b7ad80cb8adca1dcac09de2b018e9b9e7d99d84fef7b`. Both series ran the same executable, save and replay. The recorded revision changed from `6adaf6860` to `da8a2d365` for documentation only.

Two preliminary S captures confirmed inline draw start at or after sync entry with equal enqueue and start ticks on all 512 B views and zero A views. Exclude these from the comparisons. The [paired reporter](../../../tools/renderer_research/timing/SUN_PAIRS.md) revalidates the ten alignment-only launches in [sunorder-20261212160615](../evidence/2026-12-12-sun-order.csv) and ten CPU detail launches in [sunpresent-20261212161010](../evidence/2026-12-12-sun-present.csv). Both used AB, BA, AB, BA, AB. Each cell below is the B minus A difference in launch means for the same 256 play frames, in ms. The final row is the median of those differences.

| Pair | Frame, alignment only | Frame, CPU detail | PiP sync | Main sync | Both syncs | Swap wait | Present |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | −0.0162 | −0.0471 | +0.0109 | +0.4657 | +0.4766 | −0.3111 | −0.0095 |
| 2 | +0.0117 | −0.0938 | +0.0764 | +0.4986 | +0.5750 | −0.9239 | +0.0225 |
| 3 | +0.0356 | −0.0487 | +0.0215 | +0.4887 | +0.5102 | −0.3910 | +0.0140 |
| 4 | −0.2933 | −0.0328 | +0.0517 | +0.5060 | +0.5578 | −0.7394 | +0.0025 |
| 5 | −0.1426 | −0.0365 | +0.0332 | +0.4802 | +0.5134 | −0.4818 | −0.0095 |
| **Median** | **−0.0162** | **−0.0471** | **+0.0332** | **+0.4887** | **+0.5134** | **−0.4818** | **+0.0025** |

The median paired p95 change was +0.0205 ms with alignment alone and −0.0490 ms with CPU detail. The largest alignment-only difference was retained. In CPU detail, subtracting PiP view start from main view end in each frame gave a median paired increase of 0.4892 ms. Extending the same interval to Present return gave −0.0032 ms. These are elapsed CPU intervals. They exclude simulation before the first view and do not measure display latency.

**Critical path for this stationary case.** PiP often waits for deferred recording. Main normally overlaps most of it with other work. Flush finalizes each list and queues playback in order. The three playback brackets account for nearly the entire measured sun interval. Additional CPU recording on the render thread shortens the subsequent swap wait in every pair. A CPU join alone therefore overstates the opportunity for a frame-time improvement. Process-specific queue starvation, the division between shader work and stalls, and the causes of the slower tail remain unresolved. Keep the system trace diagnostic separate from the capture-free timing comparison.

The next control must use the visually accepted PiP revision. Compare identical uninstrumented launches first, then compare an uninstrumented build to the same revision with dormant hooks and recheck the effect of active recording. Keep the independent review and Phase 2 integration pending until that qualification.

## Accepted stationary baseline

On 12 December 2026 the owner explicitly approved `d023920dfb2d46fdd849715adb1f136cb0996006` for the renderer baseline. This approval applies to the committed PiP tree. Local optimization edits and the earlier pre-merge executable are outside this comparison. The renderer work does not change the optimization branch's own release checklist.

The uninstrumented executable came from a Git archive of that commit, with separate copies of the 13 dependency revisions in the [build record](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/da8a2d365/docs/R4_CAPTURE.md#build-and-isolate). Both binaries use VS 2022 x64 Release without Tracy. The clean build required clearing `NoDefaultCurrentDirectoryInExePath` for the LuaJIT and DirectXTex batch steps. Compiler warnings included C4756 and C4723. The instrumented binary is the same one used in the earlier dispatch experiment.

| Build | SHA-256 |
| --- | --- |
| Clean R4 at `d023920df` | `59ec2ff5aacf84608468393159eef6801a7f55ca819f860b7aa1d64fafc059f2` |
| R4 with hooks at `6adaf6860` | `81984bae9fb8f446d6ebc04e7aacdc36a9190fc53d935bf612a07d7f852997d1` |

### Comparison protocol

The [serial runner](../../../tools/renderer_research/timing/RUN_OVERHEAD.md) uses the same disposable installation for both binaries. The [analyzer](../../../tools/renderer_research/timing/OVERHEAD.md) checks two warmups and five blocks of six launches. It excludes both warmups from the results. Each launch contributes one mean and three nearest-rank percentiles from play frames 314 through 569. The experimental unit is a launch. Treating every frame as an independent replicate would understate uncertainty.

A and B repeat the clean executable. C runs the instrumented executable with every capture switch absent. D adds frame alignment. Q adds paired queries and copy accounting. S adds gap and cascade timestamps and CPU sun records. Compare B−A for repeatability, C−A for the effect of switching binaries, D−C for alignment, Q−D for query capture and S−Q for detailed profiling. C−A includes any compiler and code layout effects of the two builds. S−Q combines several observers.

The clean replay format lacks an engine frame ID. Its [validator](../../../tools/renderer_research/timing/LEGACY.md) matches the log markers and counted play frames. Only the aligned runs establish an explicit engine-frame mapping. A fixed replay script and a successful aimed PiP check do not prove pixel equivalence. The renderer parity tests remain a separate Phase 2 requirement.

### Observer effects on the approved baseline

All 32 launches passed. The [evidence table](../evidence/2026-12-12-overhead.csv) records the raw log, CSV and manifest digests, including warmups. The local archive is `E:/Build/r4-overhead-1797089620007`. The [content hash](../../../tools/renderer_research/timing/run_overhead.ps1) was `7abc9df4097de5913b9ce77086f4e9f0c4226b96d9eb7df14a3490d47dc50b72` before and after the series. This covers the loose gamedata, mods, root game archives, bin DLLs and fsgame.ltx. It excludes the mutable shader cache. Profile, save and replay hashes match the earlier stationary series. Each game log confirms the command, RTX 3090 and native D3D11 swap chain with frame generation disabled. The runner restored the original executable and user profile byte for byte.

Values are milliseconds. Each column except the range gives the median of five within-block differences. The last row compares the full observer with clean A directly. Medians of differences need not add up.

| Change | Mean | Mean range | p50 | p95 | p99 |
| --- | ---: | ---: | ---: | ---: | ---: |
| B−A, repeat clean | −0.0117 | −0.0556 to +0.0677 | +0.0180 | +0.0278 | −0.0741 |
| C−A, dormant | +0.0105 | −0.0881 to +0.0646 | +0.0499 | −0.0609 | +0.2053 |
| D−C, alignment | +0.0028 | −0.0265 to +0.0563 | −0.0074 | +0.0579 | −0.1187 |
| Q−D, queries | −0.0467 | −0.2885 to +0.0105 | −0.0735 | −0.0439 | +0.0771 |
| S−Q, detailed sun | +0.0368 | −0.0441 to +0.3426 | +0.0265 | +0.0109 | +0.3205 |
| S−A, full observer | +0.0045 | −0.0238 to +0.0414 | +0.0291 | −0.0405 | +0.1641 |

The clean runs qualify the stationary timing control for this setup. Their observed range is descriptive and cannot bound future noise. Switching the clean comparator from A to B moves the dormant median from +0.0105 to −0.0025 ms. No consistent dormant cost is resolved. Query-only runs 1Q and 5Q were unusually fast, so adding queries appears to save time and adding sun detail appears to cost time in those blocks. Retain both. Use clean timing launches for performance decisions and separate captures for diagnosis. A small S−A median does not establish zero observer effect, especially in the tail.

Across five S launches, the median PiP sun share of the G-buffer-to-lights interval was 96.68% (96.48–96.87%). The median main share was 65.42% (60.23–67.60%). These are ratios of summed intervals within each launch. They reproduce the provisional PiP result and leave the division between execution and stalls unresolved.

### Dispatch replication

The [dispatch runner](../../../tools/renderer_research/timing/RUN_DISPATCH.md) completed 12 launches in each mode. Each series warmed both profiles and then alternated five pairs. The local archives use the overhead directory name with `-control` and `-cpu-detail` suffixes. The executable and content digest matched the instrumented overhead runs. The profiles differed by exactly the bytes changing `r_mt_sun_draw on` to `off`. All 24 end profiles matched the intended switch. In each detailed launch, the CPU records confirmed the requested recording path in both views for all 256 frames.

| Inline minus asynchronous, ms | [Aligned control](../evidence/2026-12-12-repeat-control.csv) | [CPU detail](../evidence/2026-12-12-repeat-cpu-detail.csv) |
| --- | ---: | ---: |
| Median change in mean frame time | −0.0009 | +0.0170 |
| Range of mean changes | −0.2987 to +0.0119 | −0.0363 to +0.1072 |
| Median change in p95 | −0.0216 | −0.0028 |

Block three of the aligned control improved by 0.2987 ms. The two subsequent pairs went the opposite way. The detailed runs again showed increased combined sun synchronization in every pair (median +0.5040 ms) and decreased swap-chain wait in every pair (−0.4809 ms). Median Present CPU time changed by −0.0038 ms. An independent calculation from the raw QPC records gave +0.5153 ms from PiP start to main view end and +0.0259 ms from PiP start through Present return.

Keep [asynchronous recording](../decisions/0009-sun-dispatch.md) as the control. This repeat shows no reliable frame-time win from the switch. No images were compared and no visual equivalence or input-to-display latency claim follows. Prioritize a correct ordered D3D11 replay before testing renderer changes.

### Independent Phase 1A review

Claude Opus 5.5 reviewed `34ec39996` against the instrumented code at `6adaf6860`. **Pass for the ordered D3D11 control only.** The reviewer reproduced the 30 measured launch means and p99s, the additional S−A and C−B comparisons, and the dispatch results. The coordinator checked the GPU interval shares separately. The review did not independently verify them.

#### Window sensitivity

The coordinator recomputed both windows from the same 30 measured CSVs. The primary 256 frames coincide with the capture window. The full 400 include frames outside active collection, so they test sensitivity to selection. Each cell gives the median of five differences in mean frame time, in milliseconds.

| Comparison | Play frames 314–569 | Play frames 250–649 |
| --- | ---: | ---: |
| Clean repeat B−A | −0.0117 | −0.0098 |
| Dormant C−A | +0.0105 | +0.0175 |
| Alignment D−C | +0.0028 | +0.0350 |
| Queries Q−D | −0.0467 | −0.0710 |
| Detailed sun S−Q | +0.0368 | +0.0168 |
| Full observer S−A | +0.0045 | +0.0057 |

All five full-window Q−D differences were negative (−0.3188 to −0.0325 ms). Four full-window D−C differences were positive. The short window alone obscures that pattern. Capture changes execution conditions and launch order was only partly counterbalanced. These data cannot establish that queries accelerate rendering. Keep clean runs for timing. In 1C, three frames exceeded 12 ms (maximum 20.8783 ms), moving that block's C−A p99 by +5.3164 ms. Retain the raw data and exclude p99 from this decision.

The asynchronous input profile was recovered from the pinned local source after the series and archived as `async.ltx` beside each `inline.ltx`. Its digest matched all measured A manifests and the byte comparison confirmed the single switch change. Both dispatch archives passed revalidation.

#### Limits carried into Phase 2

- The submitted draw ledger samples one aligned frame, play frame 314. Treat its grouping and overlap counts as a starting case. Before choosing an optimization workload, repeat the census across multiple play frames in at least three launches, including fallbacks and actual shadow casters.
- The GPU timeline bounds elapsed work. Queue occupancy and execution versus stalls remain open. Require calibrated, process-specific evidence correlated with cascade playback before attributing idle time or selecting an optimization on that basis.
- Capture the original order and test attachment parity first. The review authorizes no performance, image equivalence or production conclusion.
