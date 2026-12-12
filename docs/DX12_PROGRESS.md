# R5 (DX12) research progress

**Updated 12 December 2026** · [Interactive dashboard](https://murzinio.github.io/ogsr-dx12-research/) · [Checkpoint](DX12_CHECKPOINT.md) · [Plan](DX12_RESEARCH_PLAN.md) · [History](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commits/dx12-research/docs/DX12_PROGRESS.md)

![Overall and per-phase research milestones. See the checklist below for the underlying counts.](renderer/progress.svg)

**Next up · Phase 4** — Freeze the main and PiP candidate lists and compare GPU selection with a CPU visibility reference. Qualify shadow casters before measuring the combined workload.

D3D11 and D3D12 replayed 22 visible draws and detected each omission. The lens passed with the precision overlay. The original shader still exceeds the colour limit. The first runnable game build is due in [Phase 4B](DX12_RESEARCH_PLAN.md#4b-first-runnable-build).

[Coverage tests](renderer/PHASE_3.md#visibility-and-omission-controls) [Lens results](renderer/PHASE_3.md#lens-path-at-zoom-release) [Checkpoint](DX12_CHECKPOINT.md#phase-3-image-validation)

## How to read the chart

Each required phase has four equally weighted milestones. Overall progress counts checked milestones across the eight required phases, rounded to the nearest percent. The percentages describe research coverage. Engineering time and production readiness follow different timelines.

## Milestones

### 0 · Experiment design

Define a small test scene, the images it should produce and how much variation is acceptable. These tests give R4 and R5 the same target and catch errors such as a scope view using the main camera’s previous frame.

- [x] Define the [versioned scene and image tolerances](../tools/renderer_research/fixture/README.md).
- [x] Round-trip the fixture and [reject incompatible or incomplete inputs](DX12_CHECKPOINT.md#offline-checkpoint-at-8f8c900e8).
- [x] Detect [draw order and history errors](DX12_CHECKPOINT.md#reviewed-synthetic-replay-at-ed0bb7bf3).
- [x] Propose a [whole-frame performance threshold](DX12_RESEARCH_PLAN.md#5-decide-whether-to-fund-production).

### 1A · Profiling

Measure where R4 spends each frame, from CPU draw submission to GPU rendering and presentation. Comparing the main and scope views shows which work R5 could share and which costs a switch to DX12 alone would leave unchanged.

- [x] [Audit historical coverage](DX12_CHECKPOINT.md#phase-1a-historical-coverage) and [map the capture points](renderer/PHASE_1A.md).
- [x] [Qualify the stationary control and measure instrumentation overhead](renderer/PHASE_1A.md#observer-effects-on-the-approved-baseline).
- [x] [Capture real draw grouping, view overlap, copies and fallback rates](renderer/PHASE_1A.md#live-opaque-draw-capture) for the first opaque pass and depth-copy sites.
- [x] Explain the [CPU, GPU and presentation critical path](renderer/PHASE_1A.md#draw-dispatch-and-presentation) for the stationary case and [select the next experiment](renderer/decisions/0009-sun-dispatch.md).

### 1B · Standalone replay

Render the same synthetic scene through DX11 and DX12 outside the game. This isolates shader, memory and synchronization problems in the new backend before R5 has to handle real game assets.

- [x] Validate [D3D11 and D3D12 readbacks](DX12_CHECKPOINT.md#reviewed-synthetic-replay-at-ed0bb7bf3) against the synthetic oracle.
- [x] Report [shader compatibility and linkage failures](DX12_CHECKPOINT.md#offline-checkpoint-at-8f8c900e8).
- [x] Exercise [debug, lifetime and rendering failure cases](DX12_CHECKPOINT.md#fault-coverage-and-documentation-at-59a028d0d-and-11e3f8498).
- [x] Verify [repeated hardware replay](DX12_CHECKPOINT.md#d3d12-hardware-replay-at-698bd4cc9) and [record reproducible runs](DX12_CHECKPOINT.md#offline-tool-review).

### 2 · D3D11 control

Capture real R4 draws and replay them on DX11 with the same inputs. Matching the images at each step gives R5 a reference and lets us separate the cost of reorganizing draws from the cost of changing graphics APIs.

- [x] [Snapshot an opaque family and its shadow casters](renderer/PHASE_2.md#frame-local-snapshots).
- [x] [Replay ordered draws with independent view selection and history](renderer/PHASE_2.md#ordered-issue-control).
- [x] [Check intermediate outputs and fallback coverage across assets and scales](renderer/PHASE_2.md#same-frame-intermediate-comparison).
- [x] [Compare legacy, ordered and reduced-binding D3D11 replay](renderer/PHASE_2.md#packet-binding-experiment).

### 3 · DX12 parity

Compare selected DX12 draws with the DX11 reference, including the main lighting resolve, scope view and data carried between frames. Deferred shadow replay and a complete frame remain open.

- [x] Replay real opaque and shadow or light passes. [Tested scope](renderer/PHASE_3.md#validation-results) covers one static leaf and the main lighting resolve.
- [x] Add PiP, target reuse, combine and temporal output. [Tested scope](renderer/PHASE_3.md#ordered-pip-and-connected-output) covers consecutive draws, direct tonemap to lens and moving velocity.
- [x] [Validate intermediate images, draw coverage and resource lifetime](renderer/PHASE_3.md#phase-3-review-and-decision) for the tested profile.
- [x] [Report memory stability and cold and warm pipeline costs](renderer/PHASE_3.md#memory-and-pipeline-creation-report). First-use measurements retain the driver cache.

### 4 · GPU-driven rendering

Test whether the GPU can select visible objects and issue draws more efficiently while preserving geometry and shadows in every view. The results determine which path goes into R5. If GPU-driven rendering is slower, Phase 4B still goes ahead with the Phase 3 path.

- [ ] Freeze the candidate list and CPU visibility reference.
- [ ] Validate D3D11 compute culling.
- [ ] Validate D3D12 indirect draws against the same reference.
- [ ] [Compare density limits and quality across all views](DX12_RESEARCH_PLAN.md#4-test-the-gpu-driven-design).

### 4B · First runnable build

Make R5 selectable alongside R4 at startup. Milestone 3 delivers the first runnable build with one complete scene. Running that scene through both renderers shows how R5 performs with the rest of the engine active.

- [ ] [Scope one complete scene](DX12_RESEARCH_PLAN.md#4b-first-runnable-build) and estimate the missing render passes.
- [ ] Add startup selection between R4 (DX11) and R5 (DX12) and implement R5 presentation.
- [ ] Run one complete scene in the engine with DX12. Check visual parity, loading, resize, Alt+Tab and shutdown.
- [ ] Measure paired runs in the engine.

### 5 · Production decision

Compare R5 with R4 across workloads and hardware, then estimate the work needed for full game coverage, mod compatibility and upscalers. The results guide the decision on whether to expand the one-scene build into a production renderer.

- [ ] Run warmed, order-balanced workloads with noise controls.
- [ ] Check representative hardware and document gaps.
- [ ] Independently review equivalence, timing and variance.
- [ ] [Record the funding decision and migration estimate](DX12_RESEARCH_PLAN.md#5-decide-whether-to-fund-production).

---

Tracker by GPT-6.1 Terra and GPT-6.3 Astra (Codex). [Chart generator](renderer/progress.py) · [Checkpoint procedure](DX12_RESEARCH_PLAN.md#branch-and-integration-rules)
