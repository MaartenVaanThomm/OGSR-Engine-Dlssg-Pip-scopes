# R5 (DX12) research progress

**Updated 12 December 2026** · [Interactive dashboard](https://maartenvaanthomm.github.io/OGSR-Engine-Dlssg-Pip-scopes/) · [Checkpoint](DX12_CHECKPOINT.md) · [Plan](DX12_RESEARCH_PLAN.md) · [History](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commits/dx12-research/docs/DX12_PROGRESS.md)

![Overall and per-phase research milestones. See the checklist below for the underlying counts.](renderer/progress.svg)

**Next up · Phase 2** — Capture one static opaque family and its shadow casters in main and PiP. Preserve draw order and count every fallback before attempting batching.

The approved R4 baseline passed 56 serial launches. Dormant hooks changed the median paired mean by +0.011 ms, within the variation seen between clean repeats. Keep asynchronous sun recording. The first runnable R5 game build remains mandatory at [Phase 4B, milestone 3](DX12_RESEARCH_PLAN.md#4b-first-runnable-build).

[Baseline and overhead](renderer/PHASE_1A.md#accepted-stationary-baseline) [Dispatch repeat](renderer/PHASE_1A.md#dispatch-replication) [Workload decision](renderer/decisions/0009-sun-dispatch.md) [Verification](DX12_CHECKPOINT.md#phase-1a-stationary-control)

## How to read the chart

Each required phase has four equally weighted milestones. Overall progress counts checked milestones across the eight required phases, rounded to the nearest percent. The percentages describe research coverage. Engineering time and production readiness follow different timelines.

## Milestones

### 0 · Experiment design

- [x] Define the [versioned scene and image tolerances](../tools/renderer_research/fixture/README.md).
- [x] Round-trip the fixture and [reject incompatible or incomplete inputs](DX12_CHECKPOINT.md#offline-checkpoint-at-8f8c900e8).
- [x] Detect [draw order and history errors](DX12_CHECKPOINT.md#reviewed-synthetic-replay-at-ed0bb7bf3).
- [x] Propose a [whole-frame performance threshold](DX12_RESEARCH_PLAN.md#5-decide-whether-to-fund-production).

### 1A · Profiling

- [x] [Audit historical coverage](DX12_CHECKPOINT.md#phase-1a-historical-coverage) and [map the capture points](renderer/PHASE_1A.md).
- [x] [Qualify the stationary control and measure instrumentation overhead](renderer/PHASE_1A.md#observer-effects-on-the-approved-baseline).
- [x] [Capture real draw grouping, view overlap, copies and fallback rates](renderer/PHASE_1A.md#live-opaque-draw-capture) for the first opaque pass and depth-copy sites.
- [x] Explain the [CPU, GPU and presentation critical path](renderer/PHASE_1A.md#draw-dispatch-and-presentation) for the stationary case and [select the next experiment](renderer/decisions/0009-sun-dispatch.md).

### 1B · Standalone replay

- [x] Validate [D3D11 and D3D12 readbacks](DX12_CHECKPOINT.md#reviewed-synthetic-replay-at-ed0bb7bf3) against the synthetic oracle.
- [x] Report [shader compatibility and linkage failures](DX12_CHECKPOINT.md#offline-checkpoint-at-8f8c900e8).
- [x] Exercise [debug, lifetime and rendering failure cases](DX12_CHECKPOINT.md#fault-coverage-and-documentation-at-59a028d0d-and-11e3f8498).
- [x] Verify [repeated hardware replay](DX12_CHECKPOINT.md#d3d12-hardware-replay-at-698bd4cc9) and [record reproducible runs](DX12_CHECKPOINT.md#offline-tool-review).

### 2 · D3D11 control

- [ ] Snapshot an opaque family and its shadow casters.
- [ ] Replay ordered draws with independent view selection and history.
- [ ] Check intermediate outputs and fallback coverage across assets and scales.
- [ ] [Compare legacy, unchanged and improved D3D11 paths](DX12_RESEARCH_PLAN.md#2-establish-the-d3d11-control).

### 3 · DX12 parity

- [ ] Replay real opaque and shadow or light passes.
- [ ] Add PiP, target reuse, combine and temporal output.
- [ ] Validate intermediate images, draw coverage and resource lifetime.
- [ ] [Report memory stability and cold and warm pipeline costs](DX12_RESEARCH_PLAN.md#3-replay-equivalent-work-on-dx12).

### 4 · GPU-driven rendering

- [ ] Freeze the candidate list and CPU visibility reference.
- [ ] Validate D3D11 compute culling.
- [ ] Validate D3D12 indirect draws against the same reference.
- [ ] [Compare density limits and quality across all views](DX12_RESEARCH_PLAN.md#4-test-the-gpu-driven-design).

### 4B · First runnable build

- [ ] [Scope one complete scene](DX12_RESEARCH_PLAN.md#4b-first-runnable-build) and estimate the missing render passes.
- [ ] Add startup selection between R4 (DX11) and R5 (DX12) and implement R5 presentation.
- [ ] Run one complete scene in the engine with DX12. Check visual parity, loading, resize, Alt+Tab and shutdown.
- [ ] Measure paired runs in the engine.

### 5 · Production decision

- [ ] Run warmed, order-balanced workloads with noise controls.
- [ ] Check representative hardware and document gaps.
- [ ] Independently review equivalence, timing and variance.
- [ ] [Record the funding decision and migration estimate](DX12_RESEARCH_PLAN.md#5-decide-whether-to-fund-production).

---

Tracker by GPT-6.1 Terra and GPT-6.3 Astra (Codex). [Chart generator](renderer/progress.py) · [Checkpoint procedure](DX12_RESEARCH_PLAN.md#branch-and-integration-rules)
