# R5 Vulkan research and work split

**Author — GPT-6.3 Astra (Codex, medium reasoning)** · 12 December 2026

**Reopened by GPT-6.3 Astra (Codex, high reasoning) · 13 December 2026.** The original study closed at [27/32](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/3508937b6b3f753b27856d7b743a1a99cb534178/docs/VULKAN_PROGRESS.md) on `vulkan-research`. Continue the five [open checks](VULKAN_PROGRESS.md) on `vulkan-native` alongside Cordon. Follow the [evidence mapping](VULKAN_REAL_LEVELS_PLAN.md#research-evidence), [current review rules](VULKAN_REAL_LEVELS_PLAN.md#milestones-and-phase-reviews) and current worker routing instructions. The original assignments and review schedule below document the study. The Phase 5 decision stands.

## Decision to make

Can native Vulkan render the same complete Windows scene as optimized R4, and is there a measured reason to maintain it alongside R5 DX12? Deliver an opt-in `renderer_r5_vk` game build for one scene even if the offscreen speed result is negative. Keep R4 selectable and leave `renderer_r5` to DX12. Record blockers explicitly if correctness prevents integration. Linux, wholesale engine abstraction, DXVK, full mod coverage and shipping feature parity are outside this experiment.

The [Vulkan investigation](VULKAN_RENDERER_ASSESSMENT.md) validated 323 unmodified modules against 332 FXC successes and demonstrated a controlled depth/stencil draw. Neither result covers live permutations. The [DX12 study](DX12_RENDERER_ASSESSMENT.md) and [stationary measurements](renderer/phases/PHASE_1A.md) show why submission time alone cannot predict a frame win. The [long-term strategy](RENDERER_LONG_TERM_STRATEGY.md) motivates shared scene data, independent per-view selection and a separate test of indirect drawing. Follow the [DX12 plan](DX12_RESEARCH_PLAN.md) and [checkpoint](DX12_CHECKPOINT.md) for comparable experiments.

## Reuse and ownership

Paths below are relative to [tools/renderer_research](../tools/renderer_research/) unless stated otherwise.

| Existing work | Vulkan action | Owner |
| --- | --- | --- |
| R4 opt-in hooks, replay scripts, timing, intervals, queries, ETW, overlap, grouping, override and caster checks | Pin accepted R4 `d023920df` and the instrumented build separately. Verify manifests and reuse stationary evidence within its coverage. Recapture changed inputs, motion and missing controls only. | A |
| Fixture, reference11, validation, replay, CMake and CTest | Consume the same records, negative cases and expected images. Add Vulkan targets behind an option. Keep existing DX12 tests working without the Vulkan SDK. | A and C |
| DX12 Phase 3 frozen draw, detached replay11, issue ledger and replay12 | Adopted published `cd3c4f40f` at `7443098cb`. See [detached evidence](renderer/vulkan/HANDOFF.md). Import reviewed dependencies by SHA and record provenance. Never copy a dirty tree or fork the serializer. If delayed, continue synthetic and shader work. | A |
| [Shader sweep and depth probe](../tools/vulkan_research/) plus caps | Reuse compiler invocation, corpus and known pixels. Replace fixed offsets with reflected stage-specific writes. Keep the original probe as an independent control. | B |
| DX12 dashboard, progress checks, decisions, evidence and retrospective | Parameterize the generator inputs and links. Keep independent scores, bylines, history and evidence. | Lead |

**Critical handoff.** The current frozen stage carries shader bytes and D3D11 bindings. DXBC alone does not supply the HLSL permutation for DXC. A links the bytecode digest to a versioned local manifest containing entry point, stage, source and include hashes, macros, flags, compiler identity and layout. Cover cache hits. B maps reflected names, registers and constant offsets to captured data and checks stage linkage. Reject ambiguous or missing inputs. Compare detached D3D11 first. Match launch, frame, view and submission ordinal, since the same replay offset can produce different draws. Keep raw resources, game files and caches local.

## Phases and acceptance

Each numbered item in a row is one independently evidenced milestone. The denominator is 32. Inherited DX12 results earn no automatic credit.

| Phase | Four milestones in dependency order |
| --- | --- |
| 0 · Contract | 1. Pin revisions, toolchain, hardware and test install. 2. Agree fixture, shader manifest, scene, tolerances and timing protocol. 3. Run shared CPU tests and inject corrupt records. 4. Publish and verify both dashboard paths. |
| 1A · R4 evidence | 1. Audit Phase 1A archives and overhead. 2. Reconcile draws, fallback counts and main, PiP and shadow IDs. 3. Check stationary versus moving coverage and capture gaps. 4. Freeze the stationary opaque family and baseline workloads with measured noise. |
| 1B · Vulkan standalone | 1. Reproduce the sweep and classify failures with DXC HLSL 2018 and SPIR-V validation. 2. Recheck adapter features and depth/stencil probe under synchronization validation. 3. Draw the shared indexed fixture on one graphics queue across two views and frames. 4. Match reference11 readbacks, detect order/history faults and stress descriptor and upload retirement. |
| 2 · Identical inputs | 1. Adopt the published frozen format and verify the issue ledger. 2. Reproduce one real draw in detached D3D11. 3. Resolve its exact HLSL and verify reflection against the captured bindings. 4. Reject missing resources and wrong permutations, then freeze the input hash and D3D11 outputs. |
| 3 · Equivalent Vulkan replay | 1. Match the opaque draw including initial contents and fixed state. 2. Add shadow and PiP with geometry stage, clipping and target reuse. 3. Add combine, velocity and independent temporal and final output over consecutive moving frames. 4. Check validation, memory growth, cold and warm pipelines and compare matching DX12 captures where available. |
| 4 · GPU-driven comparison | 1. Freeze a shared candidate list and CPU visibility oracle. 2. Compare ordered direct draws with counted indexed indirect draws, including full, one and zero visible. 3. Toggle indexed materials separately and verify casters, IDs and history. 4. Measure density at fixed p95 and quality against available shared controls. Carry the correct direct path into 4B if faster or simpler. |
| 4B · Runnable build | 1. Select the smallest complete scene and inventory missing passes. 2. Implement opt-in startup, acquire, present, resize, alt-tab, retirement and shutdown. 3. Launch OGSR and render the complete scene with main and PiP on Vulkan. 4. Run paired game measurements and a bounded presentation and frame-generation feasibility test. Report unsupported features and hardware gaps. |
| 5 · Decision | 1. Recheck a second workload and hardware coverage. 2. Audit parity, timing, latency, memory, mods and feature gaps. 3. Obtain a fresh independent review and resolve findings. 4. Publish go, redirect or stop, retained shared improvements, a separate production estimate and the final engineering and AI retrospective. |

Run 1A and 1B concurrently after 0. Start 2 preparation as soon as the shared handoff exists. Require both tracks and detached reference parity before real Vulkan comparisons. Keep API equivalence separate from work reduction. Use simple native Vulkan for the standalone test and revisit NVRHI against the DX12 choice before game integration. Avoid a dependency on vendor-specific descriptor heaps, async compute or mesh shaders.

## Worker assignments

From Phase 3.2 onward use up to three Claude Sonnet or Haiku workers plus the Codex lead, switching workers to Codex when Claude capacity runs low, with a fresh reviewer reusing a freed slot. Confirm availability before launch. The lead owns integration, build registration, shared interfaces, hardware scheduling, phase reviews, tracker and pushes. Workers own disjoint files and CPU tests. No worker changes the DX12 checkout.

| Wave | A · capture and reference | B · Vulkan backend | C · independent checks |
| --- | --- | --- | --- |
| 0–1 | Inventory shared tests, verify archives and fixture reader | Audit sweep, depth probe, SDK and device requirements, then implement nativevk device and draw | Specify expected pixels and tolerances before results, extend fault tests and coverage audit |
| 2–3 | Adopt frozen reader and manifest, verify detached reference | Implement SPIR-V pipelines, resource transitions, descriptors and pass replay | Compare attachments and temporal output, inject binding and lifetime faults |
| 4–4B | Reuse visibility oracle, integrate scene and view data | Indirect commands, device and swapchain | Density sweeps, paired game checks, reset and fallback matrix |
| 5 | Reconcile provenance | Document backend costs and feature gaps | Independently reproduce summaries |

First synchronization point is one fixture hash, accepted reference output, manifest example and tolerance table. Review the integrated revision at every phase boundary. Record contributor models, findings and rechecks. Do not start a parallel implementation of a missing shared component while DX12 owns it.

## Dedicated local game install

Phase 0 provisions `D:/Gry/OGSR-GA-vulkan-research` exclusively for this branch from a verified clean GA source. Use independent copies, with no hard links or junctions to other installs. Start with fresh logs, screenshots and caches. Copy only the required profile, saves and replay inputs. Check free space before staging and each capture series, keeping 20 GiB free on each drive. Keep binaries, gamedata, mods, profiles, saves, logs and shader caches private to this install. Check the resolved fsgame paths and content hashes before the first launch.

Keep the Git worktree on E:. Put standalone builds, frozen captures, traces and evidence archives under `D:/Build/OGSR-vulkan-research/`. Use the same D: install for paired runs to control for storage differences.

The lead and every worker must pass this root explicitly to staging, launch and cleanup scripts, including R4 control runs. Reject defaults or paths that resolve outside the dedicated install for game writes. Never run from or modify the original GA, DX12 or optimization installs. Reuse their evidence read-only. If the private install is unavailable, stop live testing and continue offline work.

## Test discipline and decision thresholds

- Every operator reads `C:/Users/kpawe/.t3/projects/t3-setup/test-lock/README.md`. The lead runs live tests by default. Every game, GPU, WARP, adapter probe, GPU CTest, benchmark or focus test uses the same PowerShell 7 wrapper. Check for surviving games, runners and capture tools inside the block. Run synchronously, check exit codes, wait for children, restore files and verify hashes in finally before releasing. Release immediately after each test and cleanup. Reacquire for each separate run. Keep idle sessions, readiness waits, retries and reporting outside. Only an uninterrupted benchmark series constitutes one test. Apply the same rule to workers. Never nest locks or bypass a busy holder. Build, run CPU-only tests and analyze offline outside the lock. Avoid concurrent builds during timing.

  ```powershell
  $mutex = "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1"
  & $mutex -Owner 'OGSR R5 Vulkan / single replay' -WaitSeconds 600 -Run {
      # Check processes, run one test, wait and clean up here.
  }
  ```

- Require exact IDs, order where significant, stencil and deterministic fixture pixels. Set numerical tolerances by attachment from reference repeats before viewing Vulkan results. Test viewport orientation, depth, sampling, stale history, native and 0.65 scale, tight and formula transitions and an independent shader override. Shared downstream history cannot establish independent temporal parity. Reject unexplained mismatches, missing draws and validation errors.
- Use isolated installs and matched scene, camera, quality, resolution, AA, caps, queue depth and overlay state. Start with FG off. Separate diagnostic captures from clean timing. Alternate at least five warmed runs per configuration with PiP off/on. Report real frame median, p95/p99, spread, CPU critical path, GPU, presentation, latency where measurable, VRAM and stalls. Compare best validated R4 and matched DX12 when available. Mark unavailable comparisons open.
- Proposed Windows production bar from the Vulkan study is at least 10% lower median real frame time versus optimized R4 in two CPU-limited workloads beyond noise, no material tail or latency regression in GPU-heavy controls, and credible benefit over DX12. Require representative NVIDIA and discrete AMD evidence before production. An integrated Radeon is functional coverage only. Report capacity separately. SDK linkage alone cannot qualify FG, pacing or recovery.

## Engineering record and independent review

At each major phase, update the [architecture](renderer/vulkan/ARCHITECTURE.md) with implemented boundaries, ownership, synchronization, failure paths and remaining proposals. Record alternatives, evidence, consequences and reversal criteria in the [decision log](renderer/vulkan/DECISIONS.md). Preserve earlier entries and credit every contributing model.

Record actual assignments and acceptance outcomes in [model performance](renderer/vulkan/CONTRIBUTORS.md). Capture attempts, integration work, escaped defects, reviewer accuracy, time and cost when available. Add a lesson, limitation and next falsifying test to the [working retrospective](renderer/vulkan/RETROSPECTIVE.md). Link supporting revisions and evidence.

After each of Phases 3, 4, 4B and 5, require an independent outside-model review. Use the [review schedule](renderer/vulkan/REVIEWS.md) to select independent challenges from fresh agy Neon, Opus or Muse Wonder sessions with no implementation role. The first combined review follows 1B. Record availability, actual model identity, findings, dispositions and rechecks. Use a fresh reviewer for Phase 5. Review activity alone earns no milestone.

After the final experiment and decision, complete the detailed retrospective even if the result is to stop. Include the engineering handoff, model-by-role analysis, lessons and counterexamples, reviewer value, costs and verification gaps. Publish it with the closing checkpoint as part of Phase 5 milestone 4. Keep the 32-check denominator.

## Publishing and checkpoints

Use `docs/VULKAN_PROGRESS.md`, `docs/VULKAN_CHECKPOINT.md` and `docs/renderer/vulkan/` for the chart, phase reports, decisions, evidence, contributors and retrospective. Track current phase, blockers, tested SHAs, run manifests, failures, next dependency and last verified deployment.

The [DX12 dashboard](https://murzinio.github.io/ogsr-dx12-research/) and [Vulkan tracker](https://murzinio.github.io/ogsr-vulkan-research/) now use independent Pages repositories. Keep upstream Pages on GitHub Actions. Selecting a source branch for legacy deployment replaced the root with a 404 during Phase 3. The Vulkan deployment rule alone does not partition a shared artifact. Separate sites prevent either deployment replacing the other. The Vulkan publisher uploads only generated HTML. It needs no shared workflow edits, deploy keys or game files.

Run `python -B docs/renderer/progress.py --vulkan`, then `python -B docs/renderer/vulkan/publish.py` to validate. After pushing use the same publisher with `--publish`. It checks the public branch head and uses the existing page blob SHA to reject concurrent changes. Run it with `--verify` after Pages deploys and check the scores on both sites. The Pages site updates at publication, not on arbitrary source pushes.

Record assumptions, alternatives and decisions in [the decision log](renderer/vulkan/DECISIONS.md). Use the [two-view publication procedure](VULKAN_REAL_LEVELS_PLAN.md#updating-the-tracker) on `vulkan-native` for every milestone. Leave `vulkan-research` at the original handoff. Its old publisher would overwrite the native view. Report failed deployments separately from renderer results.
