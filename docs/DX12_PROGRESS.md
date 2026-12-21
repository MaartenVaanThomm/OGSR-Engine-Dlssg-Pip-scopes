# R5 (DX12) research progress

**Updated 13 December 2026** · [Interactive dashboard](https://murzinio.github.io/ogsr-dx12-research/) · [Checkpoint](DX12_CHECKPOINT.md) · [Plan](DX12_RESEARCH_PLAN.md) · [History](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commits/dx12-research/docs/DX12_PROGRESS.md)

![Overall and per-phase research milestones. See the checklist below for the underlying counts.](renderer/progress.svg)

**Next up** — Keep R4 as default. Native OGSR level rendering remains unimplemented. See the [handoff](renderer/HANDOFF.md).

Phase 5 concluded with production deferred. The procedural yard missed the R4 p95 ceiling. Gameplay through D3D11On12 was slower in every measured segment. Native gameplay performance is unknown. The all-view density comparison remains open.

[Decision](renderer/phases/PHASE_5.md#production-decision) · [Run the yard](renderer/phases/PHASE_4B.md#runnable-scene) · [Retrospective](renderer/phases/RETROSPECTIVE.md) · [Estimate](renderer/phases/PRODUCTION_ESTIMATE.md) · [Checkpoint](DX12_CHECKPOINT.md#phase-5-production-decision)

## How to read the chart

The [Cordon tracker](DX12_NATIVE_PROGRESS.md) and [implementation plan](DX12_NATIVE_PLAN.md) track the playable level separately. [Open the native dashboard](https://murzinio.github.io/ogsr-dx12-research/#native).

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

- [x] [Audit historical coverage](DX12_CHECKPOINT.md#phase-1a-historical-coverage) and [map the capture points](renderer/phases/PHASE_1A.md).
- [x] [Qualify the stationary control and measure instrumentation overhead](renderer/phases/PHASE_1A.md#observer-effects-on-the-approved-baseline).
- [x] [Capture real draw grouping, view overlap, copies and fallback rates](renderer/phases/PHASE_1A.md#live-opaque-draw-capture) for the first opaque pass and depth-copy sites.
- [x] Explain the [CPU, GPU and presentation critical path](renderer/phases/PHASE_1A.md#draw-dispatch-and-presentation) for the stationary case and [select the next experiment](renderer/decisions/0009-sun-dispatch.md).

### 1B · Standalone replay

Render the same synthetic scene through DX11 and DX12 outside the game. This isolates shader, memory and synchronization problems in the new backend before R5 has to handle real game assets.

- [x] Validate [D3D11 and D3D12 readbacks](DX12_CHECKPOINT.md#reviewed-synthetic-replay-at-ed0bb7bf3) against the synthetic oracle.
- [x] Report [shader compatibility and linkage failures](DX12_CHECKPOINT.md#offline-checkpoint-at-8f8c900e8).
- [x] Exercise [debug, lifetime and rendering failure cases](DX12_CHECKPOINT.md#fault-coverage-and-documentation-at-59a028d0d-and-11e3f8498).
- [x] Verify [repeated hardware replay](DX12_CHECKPOINT.md#d3d12-hardware-replay-at-698bd4cc9) and [record reproducible runs](DX12_CHECKPOINT.md#offline-tool-review).

### 2 · D3D11 control

Capture real R4 draws and replay them on DX11 with the same inputs. Matching the images at each step gives R5 a reference and lets us separate the cost of reorganizing draws from the cost of changing graphics APIs.

- [x] [Snapshot an opaque family and its shadow casters](renderer/phases/PHASE_2.md#frame-local-snapshots).
- [x] [Replay ordered draws with independent view selection and history](renderer/phases/PHASE_2.md#ordered-issue-control).
- [x] [Check intermediate outputs and fallback coverage across assets and scales](renderer/phases/PHASE_2.md#same-frame-intermediate-comparison).
- [x] [Compare legacy, ordered and reduced-binding D3D11 replay](renderer/phases/PHASE_2.md#packet-binding-experiment).

### 3 · DX12 parity

Compare selected DX12 draws with the DX11 reference, including the main lighting resolve, scope view and data carried between frames. Deferred shadow replay and a complete frame remain open.

- [x] Replay real opaque and shadow or light passes. [Tested scope](renderer/phases/PHASE_3.md#validation-results) covers one static leaf and the main lighting resolve.
- [x] Add PiP, target reuse, combine and temporal output. [Tested scope](renderer/phases/PHASE_3.md#ordered-pip-and-connected-output) covers consecutive draws, direct tonemap to lens and moving velocity.
- [x] [Validate intermediate images, draw coverage and resource lifetime](renderer/phases/PHASE_3.md#phase-3-review-and-decision) for the tested profile.
- [x] [Report memory stability and cold and warm pipeline costs](renderer/phases/PHASE_3.md#memory-and-pipeline-creation-report). First-use measurements retain the driver cache.

### 4 · GPU-driven rendering

Test whether the GPU can select visible objects and issue draws more efficiently while preserving geometry and shadows in every view. The results determine which path goes into R5. If GPU-driven rendering is slower, Phase 4B still goes ahead with the Phase 3 path.

- [x] [Freeze the candidate list and CPU visibility reference](renderer/phases/PHASE_4.md#frozen-opaque-candidates).
- [x] [Validate D3D11 compute culling](renderer/phases/PHASE_4.md#d3d11-compute-culling).
- [x] [Validate D3D12 indirect draws against the same reference](renderer/phases/PHASE_4.md#counted-d3d12-indirect-draws).
- [ ] [Compare density limits and quality across all views](renderer/phases/PHASE_4.md#independent-review). Open pending equivalent native casters, histories and fallbacks.

### 4B · Native yard demo

These four checks cover a generated scene running in the engine loop. It bypasses level loading, simulation, PiP and the gameplay UI. The intended real-level deliverable remains open outside this original research score.

- [x] [Scope the procedural yard and estimate missing game passes](renderer/decisions/0019-scene.md).
- [x] [Select R4 or R5 and present on D3D12](renderer/phases/PHASE_4B.md#startup-verification).
- [x] [Run the native yard, check pixels, resize, engine focus recovery and shutdown](renderer/phases/PHASE_4B.md#runnable-scene). Desktop Alt+Tab remains unverified.
- [x] [Measure the paired in-engine yard runs](renderer/phases/PHASE_4B.md#native-yard-measurements).

### 5 · Production decision

Compare R5 with R4 across workloads and hardware, then estimate the work needed for full game coverage, mod compatibility and upscalers. The results guide the decision on whether to expand the one-scene build into a production renderer.

- [x] [Run warmed comparisons with varied order and noise controls](renderer/phases/PHASE_5.md#stationary-gameplay). One save, four measured segments.
- [x] [Check available hardware and document gaps](renderer/phases/PHASE_5.md#hardware-matrix). RTX 3090 tested. Discrete Radeon and older adapters unverified.
- [x] [Independently review equivalence, timing and variance](renderer/phases/PHASE_5.md#independent-review).
- [x] [Defer production funding and retain R4](renderer/phases/PHASE_5.md#production-decision). [Migration estimate](renderer/phases/PRODUCTION_ESTIMATE.md).

---

Tracker by GPT-6.1 Terra and GPT-6.3 Astra (Codex). [Chart generator](renderer/progress.py) · [Checkpoint procedure](DX12_RESEARCH_PLAN.md#branch-and-integration-rules)
