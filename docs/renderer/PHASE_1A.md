# Phase 1A · Measuring the R4 critical path

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

## What the old captures establish

The [December analysis](../RENDERER_LONG_TERM_STRATEGY.md) gives a mean 0.746137 ms between the end of PiP G-buffer and the start of PiP lights in the all-enabled run. That is elapsed GPU timestamp time. The CPU sun zone spans several operations and can overlap GPU work. Subtracting its 0.717016 ms mean from the gap would have no physical interpretation.

The eight GPU exports contain 147,342 complete main renders and 64,883 complete PiP renders. Another 236 main renders contain G-buffer and combine but lack a lights marker. All 236 precede the first PiP interval in their respective captures. The control alone has 18,092 complete main, 8,095 PiP and 32 incomplete main renders. The exports do not tell us why those markers are absent. Keep these records visible in coverage counts and out of three-zone statistics. Never zip the main zone lists by position. The first missing marker would shift subsequent matches.

A Render invocation is a view. The outer `pip_render` wraps a call to `Render()`, which emits its own GPU zone. In the control 7,948 of 8,095 wrappers have exactly the same start and end as their nested Render. Use inclusive containment and the view-specific child names. A view count cannot supply a presented frame count. These CSVs lack the keys to pair views with counted benchmark frames.

## Where to instrument after baseline acceptance

Source references below use the historical optimization commit `6c1fbddec3a1fa9a73a0e404f5d05b407dfe7855`. Inspect with `git show 6c1fbddec:ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp`. Recheck every location on the accepted revision. No hooks are installed by this document.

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

1. Reserve the game and adapter. Pin the accepted build and [stationary D3D11 A/A inputs](../DX12_RESEARCH_PLAN.md#renderer-autotests). Establish variation with identical settings before enabling detailed tracing. Repeat with tracing enabled to measure overhead.
2. Keep timing and draw capture separate. For each timed view reconcile the ordered GPU subintervals against the original endpoints. Report uncovered time separately. Reject overlapping siblings, unaccounted missing spans and mismatched frame IDs. Keep nested parent spans out of sums.
3. For the draw capture collect per-context records, then flatten each list at its actual execution position. Reconcile against independent submitted draw counts before [grouping](../../tools/renderer_research/grouping/README.md). Split pass IDs across clears, copies and hazards. Preserve fallback reasons. Measure cross-view reuse by stable object, mesh and material identity, keeping visibility and history view-specific.
4. Report whether a worker completion delays playback and whether the queue actually empties. If the observations cannot establish causality, retain the interval as unresolved. Keep the [phase 1B stop condition](../DX12_RESEARCH_PLAN.md#1-first-parallel-assignments) in force.
