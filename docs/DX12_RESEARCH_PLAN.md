# R5 (DX12) research and parallel work plan

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Proposed for [#7](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/7)

**Planning checks and tracker rule — GPT-6.1 Terra (Codex)** · Two independent workers checked Windows prerequisites, offline measurement limits and staffing.

**Status · 13 December 2026** — The schedule and gates below are the original plan. Read the [handoff](renderer/HANDOFF.md) for the actual scope and remaining work. Phase 4 ended without a valid combined comparison. Phase 4B used a procedural yard. The Phase 5 decision was to defer production.

## 12 December execution plan

Resume from the [checkpoint](DX12_CHECKPOINT.md). Today's target is a tested synthetic fixture and a repeatable offscreen D3D12 draw. A matching D3D11 reference is the stretch goal. Real scene replay depends on new captures. Budget time from kickoff in Warsaw and stop at midnight or earlier if capacity runs out. These are review points, not delivery promises.

| Elapsed | Worker A | Worker B | Worker C | Required handoff |
| --- | --- | --- | --- | --- |
| 0–45 min | Define fixture v1 and reader API | Check x64 toolchain and debug interface | Specify expected pixels, IDs, history and grouping counts independently | Agree one example record, ownership and tolerances |
| 45 min–3 h | Implement reader, writer and malformed inputs | Build standalone device, clear, fence and readback test | Implement offline grouping tests and shader probe checks | Reader round-trip, independent expected counts and verified clear colour |
| 3–6 h | Generate two views and shadow records | Draw indexed geometry using the fixture, reuse a target | Compare readbacks and inject ordering and history faults | Demonstrate a passing case and deliberate failures |
| 6–8 h | Add synthetic D3D11 reference if ready | Stress resource lifetime and repeated frames | Report coverage, skips and shader failures | Compare identical inputs or document first failing stage |
| Remaining time | Fix reviewed defects | Rebuild and rerun from clean outputs | Independent review by a fresh worker | Commit tested increments and record exact resume point |

Use three Codex workers at most. GPT-6.1 Terra medium is the proposed starting point for bounded tasks. Give a fresh GPT-6.2 Sol low worker a freed slot for a checklist recheck. Confirm live availability and remaining allowance before each wave. A stale usage reading is unknown. Keep time for review and handoff. If capacity tightens, drop the D3D11 stretch goal first.

**Review authorization (12 December 2026).** The user approved Claude Opus, AGY Neon and Muse Wonder for any later DX12 research review, including rechecks. These are optional choices alongside Codex. Check availability and quota before assigning a reviewer. This approval covers reviews only.

**Independent phase reviews.** Starting at the Phase 1A decision, request one fresh review from outside the implementing model family at each major gate (1A, 2, 3, 4, 4B and 5). Choose an available approved reviewer from Opus, AGY Neon or Muse Wonder. Reserve a second opinion for disputed evidence, architectural risk or the production funding decision. If the selected reviewer is unavailable, report it before changing provider.

Give the reviewer the pinned diff, expected behavior, test results, raw evidence locations and known limitations. Ask which findings could change the decision and what observation would disprove each concern. Phase 1A needs an audit of overhead, sample selection and CPU/GPU attribution. Phase 2 needs draw and fallback equivalence. Phase 3 needs resource lifetime, barriers and image parity. Phase 4 needs workload and quality controls. Phase 4B needs launch, presentation, recovery and a complete scene. Phase 5 needs an independent check of the recommendation against the evidence. Record the model, findings, fixes and recheck in contributor history. Continue independent work while the review runs.

**Parallel work on this machine.** Use the three worker slots for separate code paths or analysis and keep the coordinator responsible for integration. During live measurements reserve the machine for one operator. Other workers can inspect source and prepare tests without building or running graphics. A worker can start reviewing a frozen component while other components finish. Keep final gate review on the integrated revision.

All proposed paths below are relative to `tools/renderer_research/`. A owns `fixture/` and `reference11/`, B owns `native12/` and the standalone build entry point, C owns `validation/` and separate probe tests. A alone changes the shared schema. Test executables should return nonzero on mismatch and identify the failing record, pass or pixel. Record commands, adapter, debug-layer status and fixture hash. Keep diagnostics separate from timing.

For the first fixture use flat colours, integer IDs and unambiguous interior sample points. Require exact expected values there. Specify depth format and tolerance before the first run. Include a target clear between views, a changed second-frame transform and one intentionally stale history reference. For grouping, hand-check three cases with four consecutive draws from one mesh pool. Identical compatible state gives D/B/M = 4/1/1. Alternating eligible textures gives 4/4/1. Alternating incompatible depth state gives 4/4/4. Preserve order throughout.

If a prerequisite fails, continue independent tests and record the missing evidence. A clear alone does not pass the draw gate. A software adapter run validates logic only. Leave R4 hooks, production integration, NVRHI selection and GPU-driven work for the gates below. Today's offline assignments supersede the general phase 1 staffing table until the PiP baseline is available.

## Research scope

**Renderer names.** R5 is the native Direct3D 12 renderer. Phase 4B will add the startup identifier `renderer_r5`. If implemented, [**R5 Vulkan**](VULKAN_RENDERER_ASSESSMENT.md#5-what-a-native-implementation-would-require) will use `renderer_r5_vk`. R4 remains the Direct3D 11 renderer under `renderer_r4` (see [EngineAPI.cpp:49](../ogsr_engine/xr_3da/EngineAPI.cpp#L49) and [dx10HW.cpp:188](../ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp#L188)).

**Start with three workers and one coordinator.** Build a small standalone D3D12 replay tool while measuring R4. Keep D3D11 shipping. Wait for a validated PiP baseline before changing scene submission. Deliver a runnable DX12 build for one complete scene in Phase 4B even if the standalone tests show no speedup. Phase 5 uses the in-engine measurements to decide whether to expand the build into a production renderer.

The [D3D12 assessment](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/9d07d8e4c/docs/DX12_RENDERER_ASSESSMENT.md#6-minimum-viable-native-design), [Vulkan assessment](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/9d07d8e4c/docs/VULKAN_RENDERER_ASSESSMENT.md) and [long-term strategy](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/9d07d8e4c/docs/RENDERER_LONG_TERM_STRATEGY.md#7-choosing-a-backend-over-a-multi-year-horizon) supply the evidence and proposed experiments. Worker counts, ownership and sequencing below are planning estimates. No implementation or speedup is implied.

## Concurrency by phase

Counts are simultaneous implementation workers, excluding one coordinator. The ceiling assumes separate checkouts and stable interfaces. It describes independent assignments, not expected speedup. With four total agent slots, run at most three workers and queue the rest. Reuse a freed slot for independent review.

| Phase | Start condition | Recommended | Useful ceiling | Serial work |
| --- | --- | ---: | ---: | --- |
| 0. Define the experiment | Now | 1 | 2 | Approve one capture format, fixture and comparison policy |
| 1A. Measure R4 | Phase 0 | 2 | 3 | Integrate hooks, run captures, establish noise |
| 1B. Standalone DX12 | Phase 0, concurrent with 1A | 2 | 3 | Device smoke test, first complete draw, backend choice |
| 2. Capture and replay on D3D11 | 1A profiling complete and PiP baseline accepted | 3 | 4 | Validate original draw order and fallback coverage |
| 3. Replay equivalent work on DX12 | 1B and 2 pass | 3 | 5 | Assemble one pass chain, resolve image differences |
| 4. GPU-driven comparison | Phase 3 parity | 3 | 4 | Freeze visibility rules, then run paired measurements |
| 4B. First runnable build | Phase 4 comparison complete | 3 | 4 | First complete frame, then exclusive hardware runs |
| 5. Decide | Phase 4B build validated and measured | 1 | 2 | One go, redirect or stop decision |

Phases 1A and 1B together can use four workers comfortably, six briefly. On this machine I would keep three. The fourth assignment can start as soon as the first worker hands off a tested component. With two workers, put one on each track, then pair the D3D11 reference owner with the DX12 owner. With one, finish 1A before spending time on 1B.

## Branch and integration rules

Write a checkpoint and ask for compaction only after a major phase or a verified milestone advances the tracker. Continue through individual tools, fixes, tests and reviews without pausing. Changes to dashboard wording or the milestone denominator alone do not trigger a checkpoint.

At every checkpoint, refresh the separate [progress tracker](DX12_PROGRESS.md) and record tested revisions, results, open issues and the next step in the [checkpoint](DX12_CHECKPOINT.md). Update the milestone checklist against verified evidence. Run `python docs/renderer/progress.py` and then `python docs/renderer/progress.py --check` from the repository root. The [chart](renderer/progress.svg) counts all 32 milestones across eight phases, including 4B. Commit the chart, tracker and checkpoint together with the phase work, push `dx12-research` to `origin`, verify that the remote branch matches the local commit, and check the pushed tracker URL and [checkpoint history](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commits/dx12-research/docs/DX12_CHECKPOINT.md). The [Pages workflow](../.github/workflows/dx12-pages.yml) checks the SVG and builds the dashboard from the checklist, next step, validation summary and evidence links. Keep those paragraphs together. The upstream site currently serves a different branch. While the [dedicated DX12 site](https://murzinio.github.io/ogsr-dx12-research/) is in use, run `python -B docs/renderer/publish.py --publish` after pushing each checkpoint. Once Pages deploys, run `python -B docs/renderer/publish.py --verify`. The publisher updates only `index.html` in [the dedicated Pages repository](https://github.com/Murzinio/ogsr-dx12-research). Verification compares the entire generated page with the live site. Leave upstream deployment disabled until the owner restores the Actions source and sets the repository variable `DX12_DEPLOY_UPSTREAM` to `true`. Report any push or verification failure explicitly.

- Start standalone work from `origin/pip-dlssg` in a separate `dx12-research` worktree. The research reports and probes are present at `9d07d8e4c`. Keep new code under `tools/renderer_research/` with its own build entry point. Leave the engine solution, shipping dependencies, presentation bridge and game assets alone in 1B.
- Give 1A a separate instrumentation branch from a pinned, buildable PiP optimization revision. Record the SHA, executable hash, data, settings and replay. Coordinate with the PiP owner before adding hooks. The owner authorized provisional R4 hooks and an isolated stationary smoke run at `d023920df` on 12 December. Keep this work on `dx12-r4-instrumentation` in a separate checkout with a disposable install. The owner subsequently gave explicit visual approval for `d023920dfb2d46fdd849715adb1f136cb0996006` as the [renderer baseline](renderer/phases/PHASE_1A.md#accepted-stationary-baseline) on 12 December. Keep uncommitted changes in the active optimization checkout outside this baseline. A shipping-branch build cannot stand in for the optimized control.
- Transfer manifests and captures between branches as versioned artifacts. Keep game content, shader caches and large captures local. Check in small synthetic fixtures. When PiP is accepted, bring the standalone commits onto that common base, port only the necessary hooks and recapture. While acceptance is pending, continue isolated instrumentation and offline checks. Reserve baseline qualification and real scene replay integration for the accepted revision.
- One worker owns shared headers and build registration per phase. Others own separate files and tests. Freeze interfaces before splitting work. The coordinator assigns work, checks evidence and orders merges. Workers implement review fixes. Use isolated build outputs and test installs. Reserve the GPU and game install for one operator at a time, including PiP and [#4](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/4) runs. Avoid builds during timing.

## Renderer documentation and attribution

Documentation is part of every phase, starting with the standalone code already on this branch. Each implementation worker updates the relevant code comments and module guide with the change. The coordinator maintains the architecture overview, decision records and contributor history. Reviewers check those documents against the implementation and flag omissions before the phase closes.

### What to maintain

- **Architecture and code map.** Use `docs/renderer/README.md` as the entry point. Trace one frame from input through view selection, pass ordering, draw submission, synchronization and output. Link to the owning files, key symbols and tests. Include diagrams for resource lifetimes, queue dependencies and the D3D11/D3D12 boundary as those systems appear. Distinguish implemented paths, experiments and proposals.
- **Module guides and source comments.** Document public interfaces, units, coordinate spaces, matrix conventions, ownership, thread and queue restrictions, resource states, descriptor and allocator lifetimes, failure handling and fallback behaviour. Explain non-obvious invariants beside the code that depends on them. Cover shader inputs and outputs, formats, supported permutations, invalidation and compatibility limits. Show how to add a pass or backend and which tests must change.
- **Decision records.** Keep dated, numbered records under `docs/renderer/decisions/`. For each material choice, record status, problem, constraints, options considered, chosen approach, rationale, trade-offs, rejected alternatives, evidence and conditions for reconsideration. Link to the implementing revision, relevant tests and measurements. Preserve superseded decisions and link their replacements. Mark reconstructed rationale as such and leave unknowns explicit.
- **Build, validation and troubleshooting.** Give reproducible clean-build and test commands, prerequisites, fixture and capture versions, expected outputs, fault cases, diagnostics and known limitations. Document how to reproduce a failure and how to distinguish software validation, hardware correctness and measured performance. Keep large captures external and record hashes and settings.
- **AI contribution history.** Maintain `docs/renderer/CONTRIBUTORS.md` by phase and revision. Record the exact provider and model identifiers as reported, effort where known, role, files or decisions affected, review findings and their resolution. Include planning, research, implementation, review, fixes, rechecks, verification and documentation. Credit human decisions separately. Distinguish actual contributors from approved options. Preserve visible model bylines on each AI-authored document and the writing model's commit trailer. Record unavailable details as unknown.

### Documentation check at each checkpoint

Start by covering the existing fixture, decoder, oracle, both WARP backends and DXBC probe. Explain the synthetic scope, target sharing, skip accounting, transform history, debug-layer requirements and fence retirement. Link the relevant decisions, contributor entries, test evidence and unresolved risks from the checkpoint. Verify links, run the documented commands from clean outputs and reconcile the model history with commit trailers and worker reports. Include documentation changes in the phase commit and verified push.

## Renderer autotests

**Harness assessment — GPT-6.1 Terra (Codex)** · **Integration plan — GPT-6.3 Astra (Codex)** · 12 December 2026

**Standalone now.** Run the [CTest suite](../tools/renderer_research/CMakeLists.txt) serially. Use the same [fixture](../tools/renderer_research/fixture/README.md) on D3D11 and D3D12 WARP. Each backend compares its own readbacks with the same independent expectations. Require the expected fallback records, clean debug checks and rejection of deliberate colour, order and history faults. Save both executable hashes, fixture hash, commands and adapter. The game harness expects a save, game window, replay completion log and benchmark CSV. An offscreen executable produces none of these. WARP results cover correctness only.

**Offline evidence tools.** Follow the [serial recorder procedure](renderer/README.md#record-a-run-and-check-grouping) for each clean build. Keep the fixture, executables, commands, adapter and logs tied to a single manifest. Run the separate fault suite with CTest. For phase 1A, use the [ordered export](../tools/renderer_research/grouping/README.md) only after reconciling its record count with the source. Keep fallback reasons and view boundaries. The [decision record](renderer/decisions/0004-evidence.md) lists the checks required before using real captures.

**First in-game control.** After PiP acceptance, pin the optimization harness and qualify stationary D3D11 against itself before comparing renderers. The baseline inspected was `pip-scope-optimization` at `d023920df`. Reuse its [paired launcher](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/d023920dfb2d46fdd849715adb1f136cb0996006/tools/immersion_test/run_scope_pair.ps1), [replay contract](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/d023920dfb2d46fdd849715adb1f136cb0996006/tools/immersion_test/CONTRACT.md) and stationary `tools/run_scope_bench.ps1`. Dry-run with `-WhatIf` where supported. Use isolated installs, identical saves, matched settings and fresh outputs. Preserve the completion log, CSV and PiP hooks. At integration, select the renderer at startup and verify the backend actually loaded. Record hashes for the executable, renderer DLLs, shaders and content alongside the driver, adapter and settings.

**Choose the right pair.** At inspection, `-TimingOnly`, `-ReverseOrder`, `-OptimizationPair`, `ScopeProfile.ps1` and `timing.py` were local changes outside the pinned revision. Pin a reviewed version before relying on them. Use ordinary paired mode for distinct binaries. Reserve `-OptimizationPair` for the same executable with seven PiP switches toggled. The local timing analyzer requires an aimed PiP pass and at least 100 counted frames. Add a general timing path for PiP-off and non-scope controls. Keep video capture separate from timing.

**Qualify visual comparisons.** The optimization worktree's local `tools/immersion_test/README.md` reported 431 of 600 flagged pairs on a repeated walk with the same build. Fixed input leaves physics and zoom on game time. Log frame, pose, view, zoom and presentation data, then measure A/A variation before using moving comparisons as a gate. Treat lens video as diagnostic. Use the phase 2 attachment comparisons for parity and separate CPU, GPU and presentation timestamps for attribution.

## 0. Define the experiment

One owner writes the versioned record layout and reader tests. An optional second owner specifies image comparisons and failure cases. Start with one indexed opaque mesh, two views, one shadow pass and a deliberately unsupported material. Include stable asset IDs, geometry ranges, current and previous transforms, per-view matrices and bounds, ordered pass state, resource versions, shader hashes and explicit fallback reasons. Keep API handles private.

**Gate.** Round-trip the fixture, reject an incompatible version and missing resource, and detect an intentionally changed draw order or stale history. Record image tolerances and the performance or density target before benchmarking.

## 1. First parallel assignments

| Worker | First assignment | Next assignment when free |
| --- | --- | --- |
| A | Own R4 instrumentation. Split the gap between G-buffer and lights in `r4_R_render.cpp`. Record per-view IDs, copy volume and worker joins. | Add sampled draw and binding capture at the draw funnel. Validate observer overhead with hooks off and on. |
| B | Own the standalone build, adapter selection, one direct queue, fence retirement, upload and readback. | Draw the fixture with depth and target reuse. Check resource lifetime under repeated frames and debug-layer validation. |
| C | Extend the existing DXBC probe against the fixture. Report missing stages, linkage, layouts, MRT and depth formats. | Build offline grouping and timing analysis, then check real manifests from A. |

With four workers, give C's offline analysis to D immediately. With five, split the draw funnel from A. With six, isolate an NVRHI trial using B's fixture and a separate build target. Otherwise B runs that trial after the direct draw works. Compare the same high-churn batch before choosing one implementation for phase 3. Avoid growing two full backends.

The [Phase 1A measurement guide](renderer/phases/PHASE_1A.md) records the historical trace coverage, source locations and rejection rules for the next capture.

**1A gate.** Explain the critical path across CPU recording, deferred execution, waits, GPU work and presentation. The earlier 0.746 ms gap was 45.1% of the measured PiP GPU interval. It includes several passes and possible idle time. Measure it again. Count existing draws (D), compatible ordered runs (B), and runs with indexed materials (M). Inspect view overlap and fallback frequency. D minus B and B minus M indicate grouping potential, not time saved.

The [Phase 1A review](renderer/phases/PHASE_1A.md#independent-phase-1a-review) cleared the ordered Phase 2 control on the approved baseline. That control needs a reproducible timing window and an accounting of the submitted calls. Before selecting an optimization workload, repeat the draw census across frames and launches. Resolve GPU occupancy before making any claim that a particular scheduling change removes idle time.

**1B gate.** Produce repeatable readback, clean validation and a shader compatibility report. Use Phase 1A measurements to select the workload for real scene replay. A cheap AA handoff in #4 settles only the interop question. An expensive one warrants testing simpler bridge improvements first.

## 2. Establish the D3D11 control

1. A owns asset and frame snapshots for one common opaque family and its shadow casters.
2. B owns view selection and ordered D3D11 replay. Share conservative candidates while retaining per-view clipping, LOD, history and visibility.
3. C owns differential tests, coverage and fallback reporting. Include stock assets, GA and an independent shader override.
4. Optional D owns an independently switchable batching or copy-elimination experiment after the original replay matches.

**Gate.** Compare legacy R4, unchanged replay and improved replay separately. Match IDs, draw order where required, depth, stencil, motion and final colour. Keep unsupported work on the legacy path and count it. Preserve tight lens bounds and record fallback at native and sub-native scale. Retain independently useful D3D11 improvements.

**Evidence boundary from the [Phase 2 review](renderer/phases/PHASE_2.md#independent-phase-2-review).** Compare pixels directly at the outputs of the changed work. The separate pre-Present A/A mirror checks the common output pass. Any final-colour equivalence inferred from identical inputs to that suffix depends on unchanged downstream state and deterministic processing. Preserve independent temporal and final-colour checks for Phase 3. Keep the comparison scoped to the tested family, assets and views.

## 3. Replay equivalent work on DX12

**First handoff.** Freeze a complete state record for one submitted opaque draw and reproduce it on D3D11 without relying on the original bindings. Capture shader bytecode and input declarations at creation, geometry data and ranges, SRV contents and views, samplers, versioned constants, fixed-function state, stencil reference, blend factors, sample mask, viewport, scissor and initial attachment contents. Preserve the actual view and draw IDs. Reject missing inputs. Keep game bytes local. Use the same frozen inputs on D3D12 and compare readbacks before expanding coverage. The Phase 2 log alone cannot drive this test.

**Temporal handoff.** Use at least two consecutive moving-camera frames. Drive the reference and replay from the captured current and previous per-view transforms, check main velocity and test stale history deliberately. Preserve the measured PiP target layout. Repeat across the tight and formula transitions before accepting moving output.

Split ownership into resources and barriers, PSOs and bindings, and pass recording. A fourth worker can own readback comparison. A fifth can own cache and lifetime stress tests. With three workers, assign those tests to the pass and resource owners respectively.

Integrate in order. Start with depth-writing opaque geometry, add a shadow or light pass, then a second view with the PiP geometry shader and target reuse, fullscreen combine and temporal output. Keep one queue and the D3D11 draw decisions fixed. Compare intermediate outputs after each addition. Fail explicitly on unavailable shader permutations.

**Gate.** Require image parity within the recorded tolerances, no unexplained missing draws, clean validation and stable memory across repeated frames. Report cold and warm PSO costs. Offscreen savings alone cannot authorize production.

## 4. Test the GPU-driven design

Freeze one candidate list and CPU visibility oracle. A implements D3D11 compute culling with fixed bins. B implements D3D12 counted indexed draws with `ExecuteIndirect`. C owns density sweeps, correctness checks and measurements. Optional D adds indexed materials behind an independent switch. Begin with frustum tests. Defer hierarchical depth, async compute and mesh shaders.

**Scoped entry after Phase 3 review.** Start with opaque main and PiP draws only. This deliberately excludes deferred shadows from the first implementation comparison. A result for that subset cannot close Phase 4. Before measuring the combined workload, qualify the shadow range with exact depth, omitted-draw and wrong-matrix controls, and reconcile every submitted caster and fallback. Phase 3 exercised the lighting alternative. It did not qualify shadow replay.

Use the same [precision overlay](renderer/decisions/0016-lens-precision.md) in R4 and both replay APIs for comparisons involving the lens. Measure original versus precision R4 separately before making a timing claim. Preserve the original shader failure. Neither the scope experiment nor the captured main-scene texture establishes end-to-end DLAA parity.

Compare the best validated R4 build, equivalent D3D11 and DX12 replay, then both GPU-driven variants. Toggle material indexing separately. Hold scene, quality, AA, visible geometry and camera motion constant. Measure main view, PiP and shadows together. Report where increasing density first breaks the agreed p95 budget.

**Gate.** Reject comparisons with missing casters, incorrect history, changed fallback rates that explain the gain or reduced quality. Record the result and proceed to Phase 4B regardless of speedup. If GPU-driven rendering regresses, use the validated Phase 3 DX12 path for integration. Repeat on a second representative workload before a speed-led production decision.

### 4B. First runnable build

Select one complete scene and estimate the missing passes. By milestone 3, the engine must launch with R5 selected and render that scene. A owns startup selection, device lifetime and presentation. B owns scene and pass integration. C owns paired replay, visual checks and timing. A fourth worker can take post-processing and history from B. Keep R4 selectable at startup. Check loading, resize, alt-tab and shutdown before timing. If the scene requires a broad migration, document the gaps and select a smaller complete scene. Record paired in-engine measurements at milestone 4 before starting Phase 5.

## 5. Decide whether to fund production

One owner compiles results and a second independently checks equivalence and noise. Use a stationary control, dense traversal, a portal-heavy interior, motion through PiP transitions and a high-draw PiP-off case. Start with five warmed paired launches per shortlisted comparison, alternate order, include A/A controls and separate cold starts. Disable FG and video capture for timing. Report real-frame p50, p95, p99, latency, CPU/GPU timelines, peak VRAM and per-run spread. Qualify NVIDIA, discrete Radeon and an older supported adapter before claiming broad coverage. Mark missing hardware unverified.

**Proposed speed gate.** Require at least 5% lower median whole-frame time in two CPU-limited workloads versus the fastest equivalent validated control, beyond repeat-run variation and without material tail or latency regressions. A capacity or feature case can qualify independently against its predeclared budget. Defer production approval until whole-frame evidence is available.

For production, write a separate estimate covering renderer ownership, hardware floor, mod support, fallback, presentation, ReShade, upscalers, FG and regression testing. The earlier 27–55 person-week migration estimate excludes much of the redesign. Dividing it by worker count would overstate parallelism.

## R5 retrospective and engineering handoff

After the Phase 5 decision, publish an [extensive retrospective](renderer/phases/RETROSPECTIVE.md) whether the decision is to expand, defer or stop R5. Cover the whole effort from the original DX12 and Vulkan investigations through the runnable build, including the R4 improvements worth keeping. This is a required closing deliverable outside the 32 implementation and research milestones.

At each existing major checkpoint, the coordinator adds evidence to the retrospective alongside contributor and decision records. Preserve failed attempts, costs, unexpected results and open questions while the context is fresh. At closeout, reconcile the record with actual runs and reviews, update the engineering guides, publish a prioritized follow-up list and link the finished report from the final checkpoint and tracker. Commit, push and verify the published links.

## Planning allowances

The long-term study suggests 3–5 engineering days for measurement, 1–2 weeks for the D3D11 control and 2–4 weeks for one bounded native experiment. The DX12 study separately estimates 2–5 weeks for an offscreen slice. These single-engineer ranges overlap. Charge early 1B work against the native experiment and reassess after the first real capture. Keep one family if setup consumes the budget. The main schedule risks are baseline acceptance, image debugging and exclusive access to representative hardware.
