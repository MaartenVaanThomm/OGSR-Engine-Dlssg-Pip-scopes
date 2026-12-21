# R5 retrospective and engineering handoff

**13 December 2026 · GPT-6.3 Astra (OpenAI Codex)**

## Decision in brief

Keep R4 as the default. Preserve the native R5 depot and deterministic
capture tools. Defer a full production port. The smallest runnable scene
missed its p95 target, and no equivalent native gameplay run demonstrated
a whole-frame win. The largest useful outcome for the current renderer
is a set of tests that can tell an accurate optimization from missing
work. The [production decision](PHASE_5.md#production-decision) and [migration estimate](PRODUCTION_ESTIMATE.md)
give the scope and conditions for reopening the decision.

## How the question changed

| Stage | Question and alternative | Evidence that changed the plan |
|---|---|---|
| Feasibility | Could a different API fix scope cost by itself? | The [Vulkan investigation](../../VULKAN_RENDERER_ASSESSMENT.md) showed shader feasibility. The [D3D12 assessment](../../DX12_RENDERER_ASSESSMENT.md) found a shorter Windows integration route through DXBC and existing presentation work. Neither supplied a whole-frame win. Portability remains a separate reason to consider Vulkan. |
| Design and profiling | Which shared work could remove a critical dependency? | [Phase 1A](PHASE_1A.md) located long sun intervals. Switching the dispatch path did not give a stable benefit. Separate per-view timing, executed draws and CPU waits became necessary. |
| Synthetic control | Can a replay detect work that should have changed a pixel? | The oracle first accepted broken cases. Explicit fallback pixels, output retention and fault injection exposed them. |
| Live control | Can the renderer choose and issue the same draws? | [Phase 2](PHASE_2.md) established ordered issue and same-frame comparisons. It also exposed why a stationary input recording alone is a poor image oracle. |
| Detached replay | Can fresh devices independently consume the captured state? | [Phase 3](PHASE_3.md) connected bounded real passes, with known precision, motion and unsupported-resource limits. Direct API experiments made descriptor and depth-plane assumptions observable. There was no comparative test of NVRHI. |
| GPU-driven proposal | Can one candidate set supply both views and shadows? | [Phase 4](PHASE_4.md) proved a small counted-indirect path. The full density gate remains open. R4-only repetition and omission-sensitive R5 samples do not form comparable workloads. |
| First build | Could a developer select an actual native path inside the engine? | [Phase 4B](PHASE_4B.md) delivered the looping depot, while the separate compatibility mode kept R4 scene submission. Keeping both paths identifiable prevented the native final draw from being mistaken for a native level port. |

The owner approved d023920df as the PiP baseline, made the runnable build
mandatory, selected R4 as the minimum performance target and authorized
the overnight decision process. The coordinator chose a 10% stretch
target, a smaller complete scene, matched TAA and the test exclusions
recorded in [overnight decisions](OVERNIGHT.md). No change to a default
production renderer follows from this report.

## What failed and how we detected it

### A passing replay initially hid incorrect work

An unsupported draw repeated opaque geometry at equal depth. Submitting it by mistake could leave the image unchanged. Copying expected skips into the reported result also hid the mistake. The team moved skip accounting to the submission branch and gave the skipped draw observable coverage. Deliberate submission then failed at pixel (8,16). See [decision 0002](../decisions/0002-observability.md) and the [fault runs](../../DX12_CHECKPOINT.md#reviewed-synthetic-replay-at-ed0bb7bf3).

For future renderer tests, identify the production defect each assertion is meant to detect and demonstrate that defect in a negative control. Credit the initial implementation, finding, fix and verification separately when evaluating agents.

### Independent review narrowed what the timing evidence supported

[Phase 1A](PHASE_1A.md#independent-phase-1a-review) records Claude Opus 5.5 reproducing the measured launch summaries and dispatch comparisons. The coordinator separately checked the GPU interval shares. The review cleared ordered D3D11 work while leaving GPU occupancy unresolved. Record which conclusions each reviewer actually tested, including objections that narrowed a claim without causing a code change.

The PiP sun interval accounted for a median 96.68% of the measured G-buffer-to-lights interval across five detailed launches. That denominator excludes the rest of the frame. Timestamps alone cannot separate execution from stalls. The [dispatch experiment](../decisions/0009-sun-dispatch.md) retained asynchronous recording. Revisit this with correlated queue evidence before attributing a scheduling gain.

### Two nominally identical launches disagreed

At play frame 314, two legacy launches differed in view matrices, draw counts and every attachment hash. The [same-frame comparison](../decisions/0011-same-frame.md) kept live inputs fixed and gave each route separate output resources. Across [12 positive launches](PHASE_2.md#formula-control-and-combined-result), all 168 intermediate attachment pairs matched. Deliberate depth corruption changed eight attachments. This evidence covers the observed intermediate outputs. A shared selection error or a downstream final-colour defect could still survive.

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

## Phase 3 · First detached submissions

The [frozen draw experiment](PHASE_3.md#validation-results) exposed three integration risks. Distinct workers could build capture, transfer and replay against one shared record, but agreement on the record did not verify hardware layout. The first hardware attempt stopped safely because the stencil plane was one byte wide. An isolated footprint query and a padded-row regression resolved it. A Release build also removed assertion-only tests. Keep negative controls active in optimized binaries and inspect real failure reasons.

Velocity differed in hundreds of thousands of pixels. Translating that difference to displacement and deliberately replacing a reflected matrix separated tiny numerical variation from the wrong-history failure. Carry both strict and numerical results forward. The stationary budget has no standing for moving scopes. Compare real depth coverage when classifying untouched pixels.

The shared lock allowed other projects to use the GPU between runs. Its wait time is coordination overhead. Keep that separate from compilation and renderer timing in the agent assessment. The [contributor log](../CONTRIBUTORS.md#phase-3--one-opaque-submission) records implementation and integration roles.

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


## Counted draw lessons

A valid mask and correct argument bytes did not guarantee the intended
raster output. Reading the ID at every rank exposed an instance-index
assumption that a visible-pixel count would have missed. Keep a small
GPU test with full, empty, partial and camera-swapped bins alongside a
real material test. Budget for driver validation when splitting work
between a shader author and a host author.

## Lessons from X-Ray and scopes

An aimed PiP frame contains more than a smaller second image. The inner
camera has a different projection, scissor, visible set and depth lifetime.
The two views can traverse some of the same static leaves. They do not
share a visibility answer or a complete pass history. The render graph
drops information after traversal, so instrument the actual draw and
the deferred list lifetime while the producer still knows its meaning.

~~~text
simulation and camera update
    ├─ PiP visibility → static and dynamic graphs → immediate G-buffer
    │                   → recorded sun lists → lighting → scope texture
    └─ main visibility → static and dynamic graphs → immediate G-buffer
                        → recorded sun lists → lighting → temporal AA
                        → lens reads scope texture → post effects → UI → Present
~~~

This is a dependency sketch for the measured path. A worker can record
a cascade before the previous GPU pass completes. List creation does
not fix execution time or execution order. Seal at FinishCommandList,
attribute at ExecuteCommandList and include repeated execution once per
play. An empty cascade and a skipped invocation require explicit records.
Binding counts, hardware instance counts and authored object counts have
different denominators.

### What the timing experiments ruled out

The original 0.746137 ms PiP interval and the 0.717016 ms CPU sun zone
overlap in unknown ways. On the repeated instrumented launches the median
sun share of the G-buffer-to-lights interval was 96.68% for PiP and
65.42% for main. That locates where to investigate. The available ETW
data could identify command lists but could not place each GPU execution
and stall on a calibrated common clock. Keep asynchronous sun recording
until repeated evidence beats the launch noise. Do not subtract CPU
zones from GPU timestamps or sum nested zones as independent work.
See [Phase 1A](PHASE_1A.md) and [the ETW limits](../../../tools/renderer_research/etw/OCCUPANCY.md).

At one stationary sample, 212 of 213 eligible PiP draws had a matching
main draw. Across both views, 629 of 1,505 calls still required fallback.
The eligible count fell from 876 calls to 487 contiguous compatibility
groups. Material indexing offered no additional reduction under that
model. These are incentives to share immutable geometry and reference
data first. They cannot justify dropping per-view culling, dynamically
selected LODs, or shadow-only casters. Actual near-plane exceptions in
[Phase 4](PHASE_4.md) confirm why the CPU fallback matters.

### Reusable experiments for R4

1. Preserve the stationary script, a clean executable, control profile
   and complete content identity. Track a fixed inner window and the
   full segment separately. Flag sensitivity to early or late frames.
2. Keep the shadow twin, negative controls and issue ledger as development
   diagnostics. They belong outside timing runs. Use an omission or
   incorrect transform to prove that a new check can fail.
3. Qualify changes to the tight lens with both the formula and tight
   paths. Include the settling transition. A stationary image alone
   cannot show a one-frame stale projection during zoom.
4. Retain the explicit vertex-output initialization. Keep the precision
   overlay opt-in until matched R4 profiles measure visual and timing costs.
   A driver accepting an incompletely written shader is weak evidence
   of portable semantics.
5. For a submission optimization, measure 1× first and keep visibility,
   draw order and depth work fixed. The 2× and 4× pressure experiments
   estimate sensitivity to repeated calls. They do not predict the
   savings from removing real objects or sharing shadow rendering.

## What the runnable build changed

The [native depot](PHASE_4B.md#native-yard-measurements) answered whether
the engine could select R5, draw a complete bounded scene directly,
survive changes in resolution and retire resources. It did. Its one
indexed batch also removed most of the submission pressure that was the
reason to investigate DX12. Even with identical sampled output, the p95
result of 1.7122 ms missed the R4 ceiling of 1.41265 ms. Only one of five
paired p95 penalties exceeded the largest R4 repeat difference. The
decision holds without claiming the APIs have a general performance
ordering. Keep this scene as a startup, precision and lifetime test.

The [full-game experiment](PHASE_5.md#stationary-gameplay) exposed a
different risk. Maintaining R4 submission through D3D11On12 kept a
playable path accessible but cost 19.4798 ms at stationary p95 against
7.7389 ms on R4. In one instrumented pair, the GPU timestamp span
before swap wait was slightly shorter on the translated route, while
CPU time before that wait rose by 6.88 ms and the presentation call
by 3.51 ms. A fast GPU span can coexist with slow frames. A useful
next trace would separate D3D11 command recording and translation,
resource handoff, queue waits and DXGI presentation on the CPU. Measure
residency events alongside it before blaming the higher sampled shared
memory. No measured number prices the cost of a native port of that level.

The [movement audit](PHASE_5.md#movement-and-scope-transitions) changed
the acceptance rule for future scope work. Sending the same recorded
mouse deltas and actions every 10 ms reproduced the unzoomed angles.
The zoom segment still differed on up to 12 of 400 PiP decisions, and
angle differences remained after the player left zoom. A frame mask
catches this even when total PiP counts differ by only a few frames.
Capture the mask and pose before comparing scope costs. If they differ,
first reproduce it on A/A, then identify the earliest difference among
input consumption, camera smoothing, zoom state and lens selection.
Discarding transition frames after seeing the results would remove
the case most likely to expose the bug.

The separate R4 reticle arms are useful for assessing risk. The
stationary launch-mean differences stayed within the sampled A/A
envelope. That does not validate stock images, prove the precision
overlay is free, or show which cached shader ran. Keep the override
opt-in until actual shader identity and both moving lens paths pass.

## Working with multiple models

The useful unit of parallelism was an interface with an independent test.
For the frozen GPU ranges the producer supplied real archive identities,
the compute code generated arguments, and a separate verifier checked the
ordered slots and omission results. Keeping those roles separate caught
failures that a direct replay could conceal. The same split worked for
the native scene geometry, two graphics hosts and launch evidence.

The shared index remained a source of interference. In 981f3a623 a
timing analyzer commit also collected the yard runner another worker
had staged. The earlier amend collision had the same cause. Require
path-limited commits even when staging is path-limited. Never amend a
shared branch while writers are active. A worker can own a header and
still invalidate another worker's build. Build only a named source state
and record the resulting executable hash.

The first version of the yard runner held the test lease around a loop.
Review moved the lease inside that loop before hardware execution. The
first device draft used the wrong wrapped-resource interface and accepted
a removal sentinel as completion. Source review corrected those before
hardware validation. One build then caught a Windows SDK macro collision.
These examples argue for keeping coordinator review, SDK compilation
and hardware checks even when individual model reports sound complete.
Do not score agents by commit count or extrapolate productivity from
elapsed time while the shared GPU was occupied.

### What the attribution record supports

The [contributor log](../CONTRIBUTORS.md) is the task and review record.
The following audit is deliberately narrower. Run
`python -B docs/renderer/model_inventory.py b44528bce` to count model
labels through the Phase 5 workload checkpoint. The script walks the first parent,
excludes merges and reads AI-Model, Model and co-author lines. It avoids
counting the unrelated PiP history imported at 8b70fb06b. These are
integration windows. Work on one phase sometimes started during another.

| Window ending at | Non-merge commits | Astra | Terra | Muse | Other or unlabelled |
|---|---:|---:|---:|---:|---:|
| e56c53247, prior research and Phase 1 | 92 | 36 | 55 | 0 | 1 |
| 712683f1d, live control | 40 | 8 | 32 | 0 | 0 |
| 8e14ed2e6, detached replay | 69 | 21 | 48 | 0 | 0 |
| 9e72afdcb, visibility and early build | 34 | 18 | 0 | 16 | 0 |
| b44528bce, engine through gameplay results | 26 | 20 | 0 | 6 | 0 |
| **Total** | **261** | **103** | **135** | **22** | **1** |

This audit omits read-only work, other branches, squashed contributions
and later closeout edits. One commit can contain two assignments. One
assignment can span several commits. Comparing commits per hour would
reward task splitting and misattribute integration work.

| Role | Actual assignments and effort where recorded | Assessment |
|---|---|---|
| Initial research | SubQ Savant 1.4 high supplied the inventory. GPT-6.3 Astra high led the API studies. Claude Opus 5.5 and Gemini 4 Neon medium challenged migration and interop assumptions. | Useful separation of platform choice, API overhead and feature value. Portability did not receive an in-game comparison. |
| Coordination | GPT-6.3 Astra, generally medium, maintained the plan, selected experiments, built the engine, isolated failures, ran hardware tests and published evidence. | One owner prevented accidental overlap of measured runs. That owner also introduced the missing sampler output path. Test exception paths before serial campaigns. |
| Early implementation | GPT-6.1 Terra, mostly medium, split capture, replay, validation and reporting. Early prerequisites used low effort. | Independent modules let capture and readers develop together. The changed command-list completion order and Windows CRLF handling both needed real archives. |
| Late implementation | Muse Spark 1.3, medium where recorded, implemented visibility, native graphics code, runners and checks. | Strongest results came from a fixed binary layout or a small API plus observable output. Shader syntax, device ownership and launcher cleanup still required integration work. |
| Phase review | Claude Opus 5.5 reviewed profiling, live replay and detached replay. Muse Wonder 1.0 medium checked Phase 4, the runnable scene and the Phase 5 gameplay and timeline archives. | Review altered attribution and coverage claims. Re-running raw data proved more informative than reviewing a summary alone. |

A small count with a known denominator is possible for the four linked
yard assignments. The scene generator, D3D12 draw, pixel reader and
timing analyzer all contributed to the delivered path. Three authored
outputs could be exercised as part of the first matching build, and the
analyzer was checked later against the full series. The first matching
build still had a visible sky defect. The art follow-up then failed FXC,
followed by two non-exact image pairs before the pixel-centre version
passed. This is a joint integration history. The tests do not isolate
individual author success rates. Two of two sampled early review
objections about target aliasing and fallback observability were confirmed
and fixed. The later demand to prohibit unwind even on confirmed device
removal was resolved by documenting and testing the narrower retirement
rule in [0003](../decisions/0003-retirement.md). A count of all delegated
tasks, first-pass acceptance by model, retries, escalations and escaped
defects over a common task population is unavailable. The models were
assigned different kinds of work at different phases. A ranking would
be misleading.

### Coordination cost and recovery

The audited commit timestamps span 12 December at 11:32:49 to
13 December at 02:21:23 local time. That is 14 h 48 min 34 s between
recorded commits, including unrelated waits and possible imported dates.
It is neither billable labour nor a total duration through the decision.
The original allowances were 3–5 engineering days for measurement,
1–2 weeks for a D3D11 control and 2–4 weeks for a bounded native
experiment. The implemented scopes, outstanding hardware tests and
unmeasured human effort prevent a defensible estimate-to-actual ratio.

The critical sequence was real capture, shader and resource inspection,
a linked binary, a hardware comparison, and then failure isolation.
For example, the revised sky passed FXC only after replacing a GLSL
intrinsic. The next comparison found 383, 173 and 639 mismatched
channel samples. Precise arithmetic reduced those counts to 5, 2 and
4. Computing rays at pixel centres removed all of them. A separate
debug run then found the surface ownership problem. Running more
implementers on the sky could not have replaced these serial observations.

The 17 yard launches used 53.08 aggregate process seconds. The 23
stationary launches added 410.11 seconds and the 23 motion launches
added 505.35. That totals 968.54 seconds for 63 launches, including
warmups. Exclude pilots, failures, memory samples and timing probes
from this subtotal. Wall time was longer with lock contention. The lock protects
other tests and releases after each process. Time between launches
includes scheduling and staging. No complete timestamps exist for
exclusive GPU use, builds, review or worker overlap across every phase.
There is no serial control project. Account-wide quota readings helped
route work, but project-specific token use, marginal charges, total
cost and hours saved are unknown.

A movement validator landed on the active optimization branch despite
an explicit path in the assignment. The coordinator copied that one
commit to research, confirmed its two files had no later changes, restored
the previous optimization tip and compared the unrelated working-tree
status before and after. The test runner separately lost its lock when
a sampler exception occurred before child cleanup. Both incidents were
corrected. The second needed a process identity check and file digests,
not just a clean Git status.

For the next project, bind each writer to a checkout in the task
configuration. Require the worker to assert the root, branch and allowed
paths before writing. Use one integration owner, one implementation
owner and one independent validation owner. Add a fourth writer only
for a genuinely separate producer or consumer. Record assignment,
model, effort, start, first integrated test, rework, final acceptance,
lock acquisition and release as events. Log one stable task ID across
retries. Store the next action and failing input alongside the build hash
before compaction. Have a different model challenge the acceptance test
before expensive hardware runs and reproduce the raw result again
before recording a major decision.

## Follow-up register

Estimates are initial engineering days for the next experiment only.
They are independent planning ranges, not additional production line
items. P0 blocks a new claim, P1 is useful at the next relevant change,
and P2 requires a new reason to prioritize the work.

| Priority and trigger | Benefit, evidence and confidence | Dependency, owner and effort | Next experiment and stopping rule |
|---|---|---|---|
| P0, before timing a moving scene as equivalent | Avoid a false win from different camera paths. Phase 2 A/A disagreements make the risk high. | Replay and QA, 3–6 days. Capture actor position, angles, viewport, zoom, selected LODs and camera cuts. | Measure same-build A/A first. Reject paired ranking if the trajectories or view membership diverge outside predeclared limits. |
| P0, before replacing the scope shader | Protect reticle colour and motion. The held-out precision result is strong for the tested permutation only. | Shader owner and visual QA, 3–6 days. Original failing archives plus matched stock inputs. | Check both scales, moving transitions, neighbouring pixels, shader cache invalidation and stock cost. Keep stock if the change regresses quality or falls outside the agreed budget. |
| P1, next R4 scope change | Reduce work outside the visible lens. High confidence that backing resolution alone overstates coverage. | R4 owner, 2–5 days. Lens path and scissor instrumentation. | Compare tight and formula paths during settle with a coverage mask. Require no clipped visible samples or unstable bounds. Preserve the formula fallback. |
| P1, before changing sun scheduling | Find a real wait or a serialized dependency. Timing identifies the region with high confidence, cause with low confidence. | Profiling owner, 3–7 days. Correlate GPU timestamps, queue identity and worker records. | Match executed lists and cascades in one calibrated trace. Stop attributing busy time if contexts or clocks cannot be matched. |
| P0, before expanding 11On12 | Avoid a residency or stability regression. High sampled shared-memory difference, low confidence in cause. | Device owner, 3–7 days. Repeat under equal duration and streaming, log allocations and budgets. | Soak reset, level changes and forced low budgets. Stop expansion if any resources remain unretired or paging spikes explain the tail. |
| P0, before reopening GPU-driven performance | Establish the actual break-even workload. Good evidence for ID and argument fidelity, none for combined throughput. | Scene and GPU owners, 8–15 days for the next slice. Common resource identities, all casters and fallback ledger. | Add distinct geometry and compare CPU, ordered GPU and counted paths with all views. Reject timing if one caster, history entry or fallback disappears. |
| P0, before changing defaults | Protect users on unsupported hardware or mod stacks. One NVIDIA system and one GA install are insufficient. | QA and release owners, 5–10 days after hardware and saves are secured. | Pair dense traversal and an interior on discrete Radeon and an older adapter. Test actual desktop Alt+Tab, window drag, fullscreen, ReShade, mods and rollback. Require the complete production gate. |
| P1, next multi-agent campaign | Reduce integration churn. Two shared-index collisions and one misplaced commit are reproducible process failures. | Tooling owner, 1–3 days. Isolated writer checkouts, job IDs and timestamped results. | Seed a wrong-root write, a sampler failure and concurrent staging. Require rejection before mutation, no orphan and intact independent history. |
| P2, on a platform or feature request | Explore native Linux, a portable backend or a higher scene ceiling. Feasibility exists, product demand is unknown. | Architecture owner, 3–5 days for scoping. Named user workload and target hardware. | Price the smallest end-to-end comparison first. Stop if the target has no acceptance metric or maintainer. |

## Reproduction map

Use the [engine launch and rollback instructions](PHASE_4B.md#runnable-scene)
and [Phase 5 evidence](PHASE_5.md) for final results. The
[decision history](../decisions/0020-production.md), [contributors](../CONTRIBUTORS.md)
and [checkpoints](../../DX12_CHECKPOINT.md) separate authorship from
verification. Keep raw captures in private storage. Recreate them from
licensed content when hashes, driver, shader cache or save state change.
The repository retains compact results and hashes. Without the matching
raw inputs, an outside reader can audit the arithmetic but cannot recreate
the private scene from the hashes.
