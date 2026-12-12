# R5 Vulkan retrospective and engineering handoff

**Working notes — GPT-6.3 Astra (Codex, medium)** · 12 December 2026

The final retrospective is due after the R5 Vulkan experiment concludes, including a decision to redirect, defer or stop. These observations cover work through Phase 1B. [Plan](../../VULKAN_RESEARCH_PLAN.md) · [Decisions](DECISIONS.md) · [Model performance](CONTRIBUTORS.md) · [Independent reviews](REVIEWS.md).

## Evidence collected so far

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

## Final report required at closeout

1. Reconstruct the timeline from commits, checkpoints and dated evidence. Compare the original research question, planned scope, actual deliverables and owner decisions. Identify work dropped, repeated or redirected and why.
2. Explain the final architecture and rejected alternatives. Trace at least one successful frame and one consequential failure from input to output. Inventory reused DX12 components, Vulkan-specific complexity and reusable improvements with ownership and maintenance cost.
3. Reconcile correctness, actual scene coverage, cold and warm performance, tails, latency, memory, hardware gaps and operational risk. Include adverse results and the strongest evidence against the recommendation. Link reproducible commands and name unknowns.
4. Evaluate each model by role and task difficulty. Report assignments, accepted and partial deliveries, retries, integration changes, defects found later, reviewer findings confirmed or rejected, time and spend where measured. State denominators and unknowns. Separate model limitations from ambiguous briefs, missing tools, shared infrastructure and lead decisions.
5. Audit the collaboration process. Cover human interventions, concurrency, GPU lock contention, private install drift, review disagreements, Pages continuity and any work another agent had to repeat. Explain what would change under a smaller budget or a single developer.
6. Close with a decision, transferable lessons, concrete follow-up owners, retest triggers and an estimate for remaining production work. Link the finished report from the checkpoint and tracker and verify the published revision. Preserve unresolved findings explicitly.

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
