# R5 retrospective and engineering handoff

**Working evidence log · 12 December 2026 · GPT-6.3 Astra (OpenAI Codex)**

The [research plan](../DX12_RESEARCH_PLAN.md#r5-retrospective-and-engineering-handoff) requires the full report after Phase 5, including a decision to defer or stop. The notes below cover work through the Phase 3 image tests. R5 game performance, the production decision and the value of the full AI effort remain open.

## What to preserve during development

At each major checkpoint, add the observations that changed a decision, saved work, caused rework or exposed a gap. Use the existing [contributor history](CONTRIBUTORS.md) for attribution and [checkpoint](../DX12_CHECKPOINT.md) for verified revisions. Link to evidence instead of copying raw logs. Record the following for each significant episode.

- **Intent and context.** Phase, expected outcome, owner, relevant human direction, inputs, build, hardware and constraints.
- **Execution.** Model and effort if known, task boundaries, concurrent work, serial dependencies, attempts, handoffs and observed time spent implementing, waiting, integrating and verifying.
- **Outcome.** Acceptance check, first failure, correction, independent recheck, residual uncertainty and the decision it changed. Include negative results and abandoned approaches.
- **Transferable lesson.** What to repeat or change, where it applies, a counterexample or limitation, and the next test that could overturn it.

Use recorded timestamps, usage exports and pricing applicable to the run where available. Mark missing data unknown. Separate project usage from account-wide readings and subscription allowance from billed spend. Exclude credentials, private conversation transcripts, identifying machine paths and proprietary game content from published evidence.

## Early observations to revisit

### A passing replay initially hid incorrect work

An unsupported draw repeated opaque geometry at equal depth. Submitting it by mistake could leave the image unchanged. Copying expected skips into the reported result also hid the mistake. The team moved skip accounting to the submission branch and gave the skipped draw observable coverage. Deliberate submission then failed at pixel (8,16). See [decision 0002](decisions/0002-observability.md) and the [fault runs](../DX12_CHECKPOINT.md#reviewed-synthetic-replay-at-ed0bb7bf3).

For future renderer tests, identify the production defect each assertion is meant to detect and demonstrate that defect in a negative control. Credit the initial implementation, finding, fix and verification separately when evaluating agents.

### Independent review narrowed what the timing evidence supported

[Phase 1A](PHASE_1A.md#independent-phase-1a-review) records Claude Opus 5.5 reproducing the measured launch summaries and dispatch comparisons. The coordinator separately checked the GPU interval shares. The review cleared ordered D3D11 work while leaving GPU occupancy unresolved. Record which conclusions each reviewer actually tested, including objections that narrowed a claim without causing a code change.

The PiP sun interval accounted for a median 96.68% of the measured G-buffer-to-lights interval across five detailed launches. That denominator excludes the rest of the frame. Timestamps alone cannot separate execution from stalls. The [dispatch experiment](decisions/0009-sun-dispatch.md) retained asynchronous recording. Revisit this with correlated queue evidence before attributing a scheduling gain.

### Two nominally identical launches disagreed

At play frame 314, two legacy launches differed in view matrices, draw counts and every attachment hash. The [same-frame comparison](decisions/0011-same-frame.md) kept live inputs fixed and gave each route separate output resources. Across [12 positive launches](PHASE_2.md#formula-control-and-combined-result), all 168 intermediate attachment pairs matched. Deliberate depth corruption changed eight attachments. This evidence covers the observed intermediate outputs. A shared selection error or a downstream final-colour defect could still survive.

The tighter PiP rectangle changed with scale even though the backing texture stayed at 2560 × 1440. At offset 64, one native run used 762 × 668 pixels and the reduced run used 500 × 436. Shadow-only leaves also survived outside both opaque selections. Record the effective lens region, actual fallback path and separate caster membership when comparing workloads. Scissor area alone cannot predict frame time.

### Parallel work depended on explicit handoffs

For the [twin experiment](PHASE_2.md#same-frame-intermediate-comparison), Terra workers split resource handling, draw-site wiring and offline verification. A freed slot covered lens diagnostics. The coordinator integrated the code and serialized live runs. The critical interface was the order of cloning and drawing. Copying after the first production draw would invalidate the initial conditions. Put ordering and ownership in future task briefs and test the integrated path before crediting a completed component. The available record establishes concurrency but provides no measured serial counterfactual.

### Separate file ownership still left a shared Git history

During the fence tests a worker reported amending its own whitespace cleanup after another worker had committed. The amend replaced the other worker's tip. The original local object `6f0b11bdc` and retained commit `ddcbfaa53` both have parent `e52424b32`. Their trees differ by one deleted line in `fence_tests.cmake`. The rendering changes survived, but the revision changed and attribution became harder to follow. The original object may be unavailable in a fresh clone.

For parallel workers sharing a checkout, use path-scoped commits and put cleanups in a new commit. Give independent history edits their own checkout. Record integration incidents even when all tests pass.

### A smaller ownership count answers one narrow question

A Terra worker reduced repeated COM ownership. The first implementation kept eleven empty pointer slots in every compact packet as well as a shared vector. A second pass removed the duplicate storage and used one indexed representation for both controls. The coordinator reconstructed the totals independently from live binding IDs. [Two measured frames](PHASE_2.md#final-comparison-results) retained 29.0% and 28.7% fewer references. Allocation capacity, CPU cost and game frame time remain separate questions. Before spending a benchmark series on this change, determine whether the candidate production path even needs persistent COM references per draw.

The six zoom traces all briefly returned to formula bounds after first acquiring tight bounds. A single settled sample would have hidden that switch. Compare the transition against actual lens coverage before treating it as a defect. The final image mirror caught a deliberate corruption after all intermediate checks passed, but still shares upstream postprocessing. Keep the first divergent output and the shared inputs explicit in every subsequent comparison.

### Review changed what the experiment measured

Opus identified that the compact bank never supplied bindings to the driver. Its host reference counts could not establish a replay command reduction. Terra split the follow-up between packet reconstruction and offline counting. Astra added the deliberate unbind case and independently counted matching groups from the archives. See the [review](PHASE_2.md#independent-phase-2-review) and [binding experiment](PHASE_2.md#packet-binding-experiment). Next time, specify which recorded values must drive an API call and which inherited state to disrupt before implementing the capture. A test that inherits the right state can pass with a broken reconstruction.

## Required final report

Write a short decision summary followed by detailed chapters and reproducible appendices. Replace provisional conclusions where later evidence changes them and retain links to the original findings.

1. **Outcome and chronology.** Compare the initial DX12, Vulkan and long-term assumptions with the delivered R4 and R5 capabilities. Explain scope changes, pivotal decisions, rejected designs, surprises, regressions, unresolved defects and the production recommendation. Separate the runnable scene from full-game readiness.
2. **AI usage and agent performance.** Break down planning, implementation, review, debugging, testing and documentation by phase, model, effort and human involvement. Include task counts and denominators, first-pass acceptance, retries, escalations, integration failures, review findings confirmed or rejected, escaped defects and maintenance burden. Compare similar tasks and explain selection bias. Include worked examples of good and poor handoffs, context loss, worktree collisions and recovery.
3. **Time, cost and parallelism.** Reconstruct elapsed time and the critical path, separating worker time from overlapping wall time. Report available usage, cost, quota constraints, coordinator effort, build waits and exclusive GPU time. Compare estimates with actuals. Label any modeled serial baseline and its assumptions. Recommend staffing and review placement for the next project.
4. **X-Ray engineering.** Trace one frame from visibility and graph construction through immediate and deferred submission, state and resource ownership, shader variants, barriers, history, presentation and recovery. Compare the actual R4 and R5 paths. Include annotated code links, diagrams, debugging recipes, tools worth retaining and failure symptoms.
5. **Scope and renderer performance.** Compare main, PiP and shadow work across validated builds. Cover lens bounds, resolution, transitions, off-screen casters, motion, copies, fallbacks and mod compatibility. Report warmed and cold results, distributions, A/A noise, input equivalence, instrumentation effects and hardware gaps. Distinguish frame time, latency, throughput and GPU occupancy. Include regressions and null results alongside improvements.
6. **Reproduction and maintenance.** Refresh the build, launch, capture, validation, troubleshooting and rollback guides against the final revision. Publish the tested configuration matrix, artifact hashes, known limitations and links to decisions. Have a fresh reviewer follow a representative reproduction and record discrepancies.
7. **Follow-up register.** For each remaining question, record priority, expected benefit, evidence and confidence, dependency, effort range, suggested owner, next experiment, acceptance or stop condition and a decision date or trigger. Separate changes useful to R4 today from R5 production work and longer-term research.

## Phase 3 · First detached submissions

The [frozen draw experiment](PHASE_3.md#validation-results) exposed three integration risks. Distinct workers could build capture, transfer and replay against one shared record, but agreement on the record did not verify hardware layout. The first hardware attempt stopped safely because the stencil plane was one byte wide. An isolated footprint query and a padded-row regression resolved it. A Release build also removed assertion-only tests. Keep negative controls active in optimized binaries and inspect real failure reasons.

Velocity differed in hundreds of thousands of pixels. Translating that difference to displacement and deliberately replacing a reflected matrix separated tiny numerical variation from the wrong-history failure. Carry both strict and numerical results forward. The stationary budget has no standing for moving scopes. Compare real depth coverage when classifying untouched pixels.

The shared lock allowed other projects to use the GPU between runs. Its wait time is coordination overhead. Keep that separate from compilation and renderer timing in the final agent assessment. The [contributor log](CONTRIBUTORS.md#phase-3--one-opaque-submission) records implementation and integration roles.

## Phase 3 · Ordering and temporal evidence

The first pair looked suitable on paper. In the PiP graph its second draw
changed no output. Issued calls, visible contributions and detectable faults
are different counts. Retain the rejected ranges in the evidence. A later
pair passed on both APIs and detected omission of the second draw.

The GS runs during composition. Matching the source by identity at the
consumer and poisoning it after the first pass made the dependency observable.
Both detached APIs shared the only component beyond the numerical limit at
offset 319. Comparing only the two new implementations would have missed
the divergence from the original. Preserve all three images when diagnosing
[linked colour](PHASE_3.md#the-direct-tonemap-and-lens-connection).

Splitting the engine and log validator across workers exposed an ordering
assumption. The producer waited for the second caster ledger before marking
completion. The validator expected an earlier marker. Check a full live log
before relying on synthetic tests. Repeated lock contention also showed why
each independent launch should release immediately after child cleanup.
Move the large install hashes outside that interval. Builds in separate output
directories allowed work to continue without replacing a queued executable.

## Phase 3 · Why the second probe mattered

The grouped lens test alternated between exact results and 296 changed
pixels. Four live controls interleaved with single replacements ruled out a
simple odd/even effect in the second launch. A newly created pixel shader
alone changed 288 pixels. Keep the driver explanation open. Pixel counts
alone cannot establish that two discrepancies have the same location.

The validator worker initially omitted the literal VS record from a list
that both the test and parser shared. Comparing the implementation against
the producer caught the error. The fixture now enumerates the independent
sequence and tests rejection when the VS line is missing. In future, use
producer output or a separately written example for each handoff.

## Phase 3 · Keep the original frame

A new launch with a different way to sample the exposure texture passed
at offset 319. Substituting that exact shader on the original failed
frame reproduced the 18-step error on both APIs. The live game had
changed between launches. A replay offset alone cannot control those
inputs. Archive the failing frame before editing shaders, keep the same
reference image, and check the candidate on that frame as well as a fresh
capture. Separate identical mismatch counts from identical locations
and pixel values. Here an image hash confirmed that four substitutions
produced exactly the same bytes.

For shared depth, the readback immediately after the clear matters.
A later draw can hide a missed clear by replacing the affected pixels.
Both omission controls failed at the intermediate check, before the
second draw could change the evidence.

### Observable draw coverage

An eight-entry ledger can cover just one visible draw. The first wide main
range changed depth only on its first submission. Index count was a poor
proxy for visibility. Query the actual depth-passing samples to nominate
ranges, then test each prefix with its last draw removed. Compare immediately
so a later occluder cannot hide the error. This deliberately selects visible
work and cannot estimate the fraction of visible geometry in a typical scene.

## Starting follow-up register

| Priority | Question and suggested owner | Next evidence and decision trigger |
|---|---|---|
| Before extending temporal output | Does formula fallback track actual coverage through the brief tight-to-formula switch? Renderer and validation owners | The [stationary series](PHASE_2.md#final-comparison-results) observed the transition in both scales. Compare coverage on the moving frames and instrument history validity before accepting temporal parity. |
| Before selecting a scheduling change | How much of the sun interval is execution versus waiting? Profiling owner | Correlate queue activity and cascade playback in one clock domain. Leave attribution open if identity or clock alignment fails. |
| Before generalizing compatibility | Do stock level geometry and other mod stacks behave like the tested GA scene? Content test owner | Qualify a separate reproducible scene with known asset provenance and check equivalent work across views. |
| At closeout | Which worker splits reduced elapsed time after integration? Coordinator | Reconcile task histories and build and run timestamps. Report qualitative findings where matched comparisons are unavailable. |

At closeout, reconcile every open item against the final decision. Link any retained work to the relevant implementation and test. Publish the report, updated guides and follow-up register from the final checkpoint and progress page.
## Counted draw lessons

A valid mask and correct argument bytes did not guarantee the intended
raster output. Reading the ID at every rank exposed an instance-index
assumption that a visible-pixel count would have missed. Keep a small
GPU test with full, empty, partial and camera-swapped bins alongside a
real material test. Budget for driver validation when splitting work
between a shader author and a host author.
