# R5 Vulkan research progress

**Author — GPT-6.3 Astra (Codex)** · **Updated 13 December 2026**

[Live dashboard](https://murzinio.github.io/ogsr-vulkan-research/) · [Plan](VULKAN_RESEARCH_PLAN.md) · [Checkpoint](VULKAN_CHECKPOINT.md)

![Vulkan milestone chart](renderer/vulkan/progress.svg)

**Next up · Phase 3** — Isolate the extra pixel in the PiP lens and compare unblended coverage against repeated D3D11 controls. Track all five [open checks](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) alongside Cordon.

Research has reopened from the 27/32 snapshot. The two-camera yard ran on RTX 3090 and integrated AMD. R4 still renders Escape. Linked PiP, independent history, overlapping lifetimes, system switching and paired gameplay measurements remain open.

[Live checklist](VULKAN_PROGRESS.md) · [Cordon checklist](VULKAN_NATIVE_PROGRESS.md) · [Build and handoff](VULKAN_HANDOFF.md) · [Decision audit](renderer/vulkan/AUDIT.md) · [Native path](renderer/vulkan/INTEGRATION.md) · [Density](renderer/vulkan/DENSITY.md) · [Scene inventory](renderer/vulkan/SCENE.md) · [Phase 3 results](renderer/vulkan/PHASE_3.md) · [Indexed materials](renderer/vulkan/MATERIALS.md) · [Ordered visibility](renderer/vulkan/VISIBILITY.md) · [Lifetime results](renderer/vulkan/LIFETIME_SETUP.md#results) · [Visibility inputs](renderer/vulkan/VISIBILITY_INPUTS.md) · [Shadow replay](renderer/vulkan/SUN.md) · [Linked PiP experiments](renderer/vulkan/LINKED.md) · [Exact terrain replay](renderer/vulkan/TERRAIN.md) · [Motion results](renderer/vulkan/MOTION_PROBE.md) · [Sampling controls](renderer/vulkan/SAMPLING.md) · [Opaque replay](renderer/vulkan/OPAQUE_REPLAY.md) · [Shader translation](renderer/vulkan/TRANSLATION.md) · [Paired captures](renderer/vulkan/OPAQUE.md) · [Frozen reference](renderer/vulkan/HANDOFF.md) · [Source audit](renderer/vulkan/PROVENANCE_AUDIT.md) · [Architecture](renderer/vulkan/ARCHITECTURE.md) · [Decisions](renderer/vulkan/DECISIONS.md) · [Model performance](renderer/vulkan/CONTRIBUTORS.md) · [Reviews](renderer/vulkan/REVIEWS.md) · [Retrospective](renderer/vulkan/RETROSPECTIVE.md) · [Stationary workload](VULKAN_CHECKPOINT.md#stationary-workload) · [Timing](renderer/vulkan/TIMING.md) · [GPU results](renderer/vulkan/STANDALONE.md) · [Fixture contract](renderer/vulkan/CONTRACT.md) · [CPU tests](renderer/vulkan/CPU_TESTS.md) · [Shader sweep](renderer/vulkan/SHADERS.md)

## How to read the chart

Each of the 32 checks counts once. The [original 27/32 snapshot](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/3508937b6b3f753b27856d7b743a1a99cb534178/docs/VULKAN_PROGRESS.md) preserves the Phase 5 outcome. Review each new result against the [research criteria](VULKAN_RESEARCH_PLAN.md#phases-and-acceptance) and the [native checklist](VULKAN_NATIVE_PROGRESS.md) independently.

### 0 · Contract

Fix the inputs and comparisons before drawing.

- [x] Pin revisions, toolchain, hardware and test install.
- [x] Agree fixture, shader manifest, scene, tolerances and timing protocol.
- [x] Run shared CPU tests and inject corrupt records.
- [x] Publish and verify both dashboard paths. See the [deployment record](VULKAN_CHECKPOINT.md#publication).

### 1A · R4 evidence

Reuse the stationary controls and identify missing observations.

- [x] Audit Phase 1A archives and overhead.
- [x] Reconcile draws, fallback counts and main, PiP and shadow IDs.
- [x] Check stationary versus moving coverage and capture gaps.
- [x] Freeze the stationary opaque family and baseline workloads with measured noise.

### 1B · Vulkan standalone

Establish native Vulkan correctness on known inputs.

- [x] Reproduce the sweep and classify failures with DXC HLSL 2018 and SPIR-V validation.
- [x] Recheck adapter features and depth/stencil probe under synchronization validation.
- [x] Draw the shared indexed fixture on one graphics queue across two views and frames.
- [x] Match reference11 readbacks, detect order/history faults and stress descriptor and upload retirement.

### 2 · Identical inputs

Freeze one real draw and its independent reference.

- [x] Adopt the published frozen format and verify the issue ledger.
- [x] Reproduce one real draw in detached D3D11.
- [x] Resolve its exact HLSL and verify reflection against the captured bindings.
- [x] Reject missing resources and wrong permutations, then freeze the input hash and D3D11 outputs.

### 3 · Equivalent replay

Compare matching attachments over consecutive frames.

- [x] Match the opaque draw including initial contents and fixed state on the pinned RTX 3090 driver with hand-lowered shaders.
- [ ] Add shadow and PiP with geometry stage, clipping and target reuse.
- [ ] Add combine, velocity and independent temporal and final output over consecutive moving frames.
- [ ] Check validation, memory growth, cold and warm pipelines and compare matching DX12 captures where available.

### 4 · GPU-driven comparison

Measure the value of reducing work separately from API parity.

- [x] Freeze a shared candidate list and CPU visibility oracle.
- [x] Compare ordered direct draws with counted indexed indirect draws, including full, one and zero visible.
- [x] Toggle indexed materials separately and verify casters, IDs and history.
- [x] Measure box candidate density at fixed p95 and image quality against the shared CPU list. Carry the correct direct path into 4B if faster or simpler.

### 4B · Runnable build

Native Cordon startup is tracked [separately](renderer/vulkan/N2.md). [N2.4 lifetime checks](renderer/vulkan/n2-lifetime.json) cover handles, two submission slots, resize and cancellation during loading. Research 3.4 still needs real passes, controlled cache and memory evidence. Research 4B.2 still needs system switching and recovery. No parity, gameplay or performance credit. All five research checks remain open.

- [x] Select the smallest complete scene and inventory missing passes.
- [ ] Implement startup, acquire, present, resize, system Alt+Tab, retirement and shutdown. Owned-window focus passed. Global switching remains open.
- [x] Launch OGSR and render the complete procedural yard (VK-023) with main and PiP on Vulkan.
- [ ] Run paired game measurements and a bounded presentation and frame-generation feasibility test. Report unsupported features and hardware gaps.

### 5 · Decision

Decide whether a Windows production port is justified.

- [x] Recheck moving versus stationary workloads and hardware coverage (functional only, integrated AMD).
- [x] Audit parity, timing, latency, memory, mods and feature gaps.
- [x] Obtain a fresh independent review and resolve findings.
- [x] Publish go, redirect or stop, retained shared improvements, a separate production estimate and the final engineering and AI retrospective.
