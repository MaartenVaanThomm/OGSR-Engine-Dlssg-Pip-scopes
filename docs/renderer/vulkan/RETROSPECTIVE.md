# R5 Vulkan retrospective and engineering handoff

**GPT-6.3 Astra (Codex, medium)** · 12–13 December 2026

The Windows recommendation is **redirect**. Comparative speed is inconclusive. Start with the [decision and handoff](#decision-and-handoff) or follow the experiments in order. [Plan](../../VULKAN_RESEARCH_PLAN.md) · [Decisions](DECISIONS.md) · [Model performance](CONTRIBUTORS.md) · [Independent reviews](REVIEWS.md).

## Phases 0–1B · Establishing credible controls

### The same game directory name did not guarantee the same inputs

The original copy produced a different content digest. Three shader files accounted for the difference. Restoring those files in the private install reproduced the accepted identity before any launch. Preserve a per-file comparison when a composite hash fails. Recheck after staging because the executable and profile can change independently. [Private control](../../VULKAN_CHECKPOINT.md#private-stationary-control).

### The replay offset is insufficient to identify work

Seven logs at three offsets contained different call counts and shadow-only leaves. A single main-camera list would miss hundreds of casters. Preserve launch, frame, scope, submission ordinal and content digest together. Test that assumption again with movement and changed sun settings. [Stationary workload](../../VULKAN_CHECKPOINT.md#stationary-workload).

### Reusing the oracle accelerated setup but leaves correlated risks

The same fixture and comparisons let the Vulkan implementation exercise two frames and three passes without another file format. Both backends depend on the decoder. A shared error can survive two successful runs. Direct readbacks matched byte for byte. The centered geometry masked a Y flip, so a separate shifted control was necessary. The skipped draw fault changed both the fallback list and real pixels. [Contract](CONTRACT.md) and [standalone evidence](STANDALONE.md).

### Parallel work produced different kinds of evidence

Two waves separated offline audit, specification and implementation from live verification. The worker that built the backend disclosed unimplemented stress cases. Keeping milestone 1B.4 open prevented successful compilation and eight serialized repeats from being counted as proof of in-flight safety. For future assignments, split positive-path delivery and negative controls into independently testable tasks. Measure coordination and rework before claiming a speedup.

### Binary equality can hide source ambiguity

The [handoff preflight](HANDOFF.md) found two differently preprocessed VS candidates with the same DXBC. A lookup by bytecode digest alone cannot recover the selected source. Retain the identity of the creation event and match it to the bound object.

### Shared machine scheduling

The lead cancelled a pending wait when the shared instructions changed. The new runner acquired the mutex per process. Other OGSR work acquired it between controls. Offline comparison still used a single fresh evidence directory. Keep preparation independent of lock availability and never count queueing as GPU time.

### A passing fault test can exercise the wrong layer

The lead initially mutated order and history after readback. Neon caught that the tests never changed runtime behavior. The revised tests change scheduling and retained state before use. For future gates, identify the operation a fault must disturb and verify that the observed result is collected downstream of that operation. [Review findings](REVIEWS.md#findings-log).

## Phase 2 lesson · Separate shader and draw identities

The two candidate VS paths really do rebuild to identical DXBC. A cheap source audit caught the ambiguity early enough to instrument the wrapper setter before pointer suppression. The next trap was using the same stationary play frame as an image key. RT2 already differed before the draw, and the engine and replay indices also differed between runs. Keep input identity, wrapper identity and the final readback tied to the same launch. Reuse this separation for moving history and PiP. The [team log](CONTRIBUTORS.md) distinguishes worker implementation from integration and execution.

## Phase 3.1 lesson · Test before and after each pipeline boundary

A clean offline shader validator missed the runtime extension requirement. Identical stencil coverage in the warm draw concealed nearly a million different depth pixels. Observing the real VS output identified a matching accumulation order without tuning to final images. The matched linear sampler experiment then separated a large filtering discrepancy from much smaller arithmetic residuals. Retain the failed original test beside every simplified control.

## Phase 3.1 lesson · Assert the intervention

A mode name in a directory cannot prove the sampler changed. The first sampler sweep exercised linear filtering repeatedly. Require evidence of the edited descriptor before accepting a derived archive. Also compare bit patterns upstream of filtering. Explicit coarse gradients matched while the samples still diverged. The earlier linear success alone could not distinguish these cases.

## Phase 3.1 lesson · Test sampling with constant mip colors

Constant colors separated level selection from local texture detail. The grid reproduced the issue even at ratio one, despite the captured failures clustering around elongated footprints. Changing only the sampler was a useful diagnostic. Keeping the final correction in the pinned shader made the state boundary explicit. The historical DX12 input provided a third test after choosing the pair. It remains the same workload. Future portability tests need independent scenes and adapters.

## Phase 3.2 lesson · Compare both ends of a dependency

Removing the scissor changed more than three million producer pixels without altering the lens. Poisoning the producer changed the lens, even though strict comparison already failed on the baseline. Require per-stage readbacks and compare a fault with its ordinary run. The same failure exit on both runs cannot show that a fault was detected.

## Decision and handoff

Close this research cycle. Keep the R4 gameplay path and pursue the common measurement and correctness work. Retain the opt-in yard, replay programs and negative controls on vulkan-research. Do not schedule a Windows production Vulkan backend on this evidence. We demonstrated rendering and integration. We never obtained comparable full-game frames from which to measure a gain or loss.

The [audit](AUDIT.md) is the decision record for parity, timing, memory, mods, inputs and hardware. The test score counts evidence. A native two-camera yard and a functional integrated Radeon run each earn one scoped check. The original Escape game scene, physical Alt+Tab, independent temporal rendering and discrete AMD performance remain unverified. Subtract both scoped checks if evaluating gameplay readiness. Even that adjusted count cannot estimate port completion.

### Timeline and changes of direction

| Boundary | What changed | What the next phase inherited |
| --- | --- | --- |
| 12 Dec · e519efc48 to 8a0635bb8 | The owner requested an isolated install, an independent tracker and maximum reuse. Moved private work to D: and checked content before launching. | A known input set and publication path independent of DX12. |
| 1ed11743a to 59f1942cd | Reconciled stationary logs, then built the indexed runner. Neon exposed post-readback metadata faults. | Runtime order and history probes, separate attachments and last-use ownership checks. |
| 7443098cb to 3fa49fece | Reused DX12 capture, issue verification and reference replay. Alias analysis forced source tracking before bind suppression. | The archive, its launch and its wrapper proof travel together. |
| 183f8e471 to c5228e853 | One opaque family converged. The linked lens and combine failed. Moving captures inherited shared history. | Keep per-stage evidence. The serial lifetime result lost credit after independent review. |
| c58ac7bdf to 5982cf70a | A new box population exposed a binary32 false rejection. Additional full, one and zero cases reached the GPU after review. | Direct execution remains the simple control. The compaction path needs new math and a scalable scan. |
| dac4b2261 to 05226e21b | A later DX12 commit supplied a complete procedural scene. The native startup branch bypasses normal level initialization. | Two cameras, actual presentation and a separate in-process game twin. Only R4 supplies live Escape pixels. |
| ebd61575d to 710f22006 | AMD recheck, corrected WSI, qualification of workload credit, and external decision challenge. | Keep uncertainty visible. Stop before a second vendor presentation stack. |

### Two traces worth retaining

**Successful draw.** At cold offset 64, frame 896, the game selects main-view terrain. The setter records the wrapper even when the pointer cache suppresses a hardware call. The freeze bridge writes the geometry, resources, before images, bytecode and after images. The synchronous twin checks the pinned shader pair, rebinds the translated resources by their verified mapping and issues the indexed draw. Color and packed depth/stencil readbacks matched all five captured targets. The DLL unloaded before R4 continued. This validates a dependency boundary at high cost. It supplies neither previous-frame ownership nor a frame-time estimate.

**Failure that survived a plausible fix.** The first NVIDIA FIFO presenter missed four progress checks around minimize and focus changes. Mailbox succeeded. An old swapchain was a plausible explanation. The revised engine recreated the chain at the same extent on restore and resized again. The last part of the 120-frame sequence still took roughly 29 seconds. Four chains were destroyed, counters were clean and the executable returned success. The progress failure survived. Time each blocking call and repeat with controlled validation and layers before attributing it to a vendor. Keep an independent progress budget in addition to the correctness assertion.

### AI work and supervision

The [contributor ledger](CONTRIBUTORS.md) records assignments and integration changes. The following comparisons are observations about these briefs. No two models received randomized identical assignments, and model billing, total token cost and comparable active time are unavailable. Meter percentages covered other sessions and cannot establish project cost or productivity.

| Model and role | Result that changed the investigation | What needed human or lead judgment |
| --- | --- | --- |
| GPT-6.1 Terra, low and medium, Codex workers | Low-effort archive audits reproduced 32 launch validations and 96 hashes. A source audit found the alias. Medium workers supplied the indexed renderer, reflection and four motion variants. One variant resolved the frozen motion error. | Offline SPIR-V validation missed a device metadata issue. The first indexed implementation serialized passes. Those were lead integration tasks. Narrow file boundaries and known failing examples worked well. |
| Claude Sonnet 5.5, Claude Code implementation workers | Delivered the paired comparator with 12 CPU cases, linked state, deferred capture support, moving launcher, lighting, visibility, WSI and yard code. The fog reciprocal suggestion survived an explicit comparison. | The lead replaced a deferred state getter with setter tracking, corrected two launch serialization issues and replaced a conflicting compaction fault with a rotation. The inset subtraction needed a signed bound after review. First compile success was a weak predictor of runtime coverage. |
| GPT-6.3 Astra medium, Codex lead | Integrated the backends, exercised the private install, developed targeted probes, ran the shared-lock tests and published the evidence. | Initially changed expected metadata instead of runtime order, ran a sampler sweep with the wrong active mode, overcredited serial lifetime and removed a needed fog conversion. External review, descriptor logs and paired readbacks caught these mistakes. The first yard teardown crashed before static interface initialization was corrected. |
| Gemini 4 Neon medium, Antigravity review | Three review points covering fixture, real replay and presentation. Found the order/history loophole, challenged serial retirement and identified small-window underflow and benchmark retries. | The separate-launch lock objection conflicted with the owner's explicit rule. Keep per-launch locking and disclose gaps between launches. The review did not execute GPU tests. |
| Claude Opus 5.5 medium, Antigravity review | Two fresh reviews covering indirect execution and the production decision. Required actual GPU cardinality edges, narrowed density interpretation and identified the missing DX12 alternative. | Layer warnings warranted a confound disclosure. They do not prove an active overlay or explain the stall. The final review examined the proposed decision before this retrospective. |

Five outside reviews covered 1B, 3, 4, 4B and 5. Phase 2 had a lead integration check. Neither Muse Wonder nor Haiku contributed a result. The owner changed worker preference to Claude and authorized a Codex fallback. Earlier Terra results remained in place. The owner also tightened the lock rule, requested milestone publication and allowed autonomous decisions overnight. The lead used separate test acquisitions and independent CPU work during contention. No worker had to maintain a second GPU environment. Reusing the DX12 inputs still required rerunning source contracts, rebuilding stage maps and checking subsequent DX12 revisions. Only the Vulkan Pages repository received dashboard writes.

### Maintenance and reversal criteria

| Proposed owner | Keep and maintain | Reopen when |
| --- | --- | --- |
| R4 scene maintainer | Audit independent prior matrices and lens coverage. Preserve moving cases, per-view IDs and the shader alias regression. Refresh pins when shaders change. | A fresh moving pair proves independent history and full target coverage. |
| Shared research tools maintainer | Carry the freeze schema, attachment comparator, fault controls, CPU oracle and timing validators across branches with versioned fixtures. Keep shader rewrites isolated. | An unseen holdout passes with preregistered tolerances and portable lowering. |
| Presentation maintainer | Keep WSI, peer focus and retirement smoke checks. Track driver, layer, queue mode and progress separately. | Controlled FIFO traces, genuine application switching and discrete Radeon tests pass. |
| Renderer lead | Use R4 and DX12 matched workloads to identify an addressable bottleneck. | Two CPU-limited game workloads show a repeatable 10% median real-frame saving over optimized R4, no material tail or latency regression, and incremental value over DX12. A new platform mandate merits a separate study. |

One experienced graphics engineer would still face the low-confidence 42–80 person-week envelope in the audit, with risk above it and recurring support outside it. A smaller team should first fund the shared history fix and a matched timing harness. Under a tighter research budget, keep one representative replay, the first linked failure and a presentation control. Drop per-module patch searches once their poor portability is demonstrated. Require each worker to hand off a failing test alongside a positive path. Keep independent review before crediting milestones whose evidence is easy to misread.
