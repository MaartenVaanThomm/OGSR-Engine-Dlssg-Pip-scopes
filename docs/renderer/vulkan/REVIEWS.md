# Independent review record

**Author — GPT-6.3 Astra (Codex, medium)** · 12 December 2026

At 1ed11743a the Vulkan branch has received lead integration checks and worker audits. No external model has reviewed it. Earlier DX12 reviews apply to the revisions they inspected. See the [contributor record](CONTRIBUTORS.md) for implemented work.

## Review points

The project owner requested agy Neon, Opus and Muse Wonder for independent reviews. Implementation workers use Claude Sonnet or Haiku, with Codex authorized when that capacity runs low. Assign reviews to fresh sessions that did not implement the work. An outside-model review is required after each of Phases 3, 4, 4B and 5. Record the reviewed commit, evidence, findings, fixes and unresolved issues before closing each phase. Use a fresh independent reviewer for Phase 5. Record the exact provider, executed model ID and effort from the actual run. Check availability, limits and current routing rules before dispatch. Choose independent expertise for the risk at hand. A repeated opinion on the same brief has less value than a separate reproduction or a concrete challenge to a decision.

| After | Review question | Requested evidence |
| --- | --- | --- |
| 1B, including 0 and 1A | Can the fixture pass with a wrong draw, view, history or reused allocation? Is the stationary scope defensible? | Oracle independence, negative controls, raw comparison, retirement and launch identities |
| 2 | Can an incorrect shader or resource silently match a draw? | Cache hit and miss records, hash collisions, issue order, detached D3D11 reference and corrupt cases |
| 3 | Can matching intermediate images conceal divergent final output? | Tolerance provenance, first divergent pixel, independent movement and history, caster and lighting controls |
| 4 | Does work reduction preserve the chosen workload? | Ordered selection, visibility extremes, fallback accounting, density sweeps and CPU/GPU timing separation |
| 4B | Can a user run, resize, recover and exit safely? | Complete scene inventory, device lifetime, fallback, presentation, paired clean measurements and hardware gaps |
| 5 | Is the recommendation supported even under a competing explanation? | Fresh independent outside review, production estimate and retrospective |

## Procedure and findings

Give each reviewer the pinned base and head, the original question, acceptance criteria, [architecture](ARCHITECTURE.md), [decisions](DECISIONS.md), evidence and known gaps. Ask for the strongest counterexample, file and line or evidence row, impact, confidence and a minimal falsifying test. Keep initial opinions independent. Reviewers work read-only by default. Share only relevant project material, never raw game content, credentials, private transcripts or local caches. The lead owns locked runs and supplies sanitized results.

Append a dated entry for each review, including a clean review or an unavailable reviewer. Give findings stable IDs. Record the model and role, scope, tested SHA, severity, claim, reproduction, disposition with rationale, fix SHA, independent recheck and residual uncertainty. Separate confirmed defects from scope requests. Escalate proposed changes to intended behavior to the owner. Reopen affected milestones if a finding invalidates evidence. Record disagreements and their resolution even when no code changes.

## Findings log

12 December 2026 · Antigravity requested gemini-4-neon medium, reported gemini-4-neon-medium. Read-only review of 712683f1d through 48c7fdbc7. GPT-6.3 Astra evaluated the findings and reran the [paired suite](STANDALONE.md#review-correction) at 59f1942cd. No independent recheck of the fixes has been performed.

| ID | Finding and disposition | Reproduction and verification |
| --- | --- | --- |
| VK-R1 · high | Confirmed inadequate order and history controls. Reopened 1B.4. The original loop already unpacked by submission slot, so a simple reorder could also misroute pixels. The old post-readback mutations still proved only that the comparator worked. | Submit main first and clear each runtime history independently. All three now fail from real schedule or state changes. Restored 1B.4 after rerun. |
| VK-R2 · medium | Positive logs could contain warnings. Error checking existed, but its callback lacked a negative control. | Require PASS and no validation diagnostics for both positive Vulkan logs. An injected debug-utils error must reach the callback and fail verification. |
| VK-R3 · medium | The previous guard tracked writers only. Full batch draining prevented unsafe reuse in the measured run. | Transfer ownership at bind. The wrong-binding control checks that after ticket 2 retires, ticket 3 still owns both resources, then requires the wrong PiP pixel. |
| VK-R4 · low | Original audit notes predated the wider census and conflicted with the tracker. | Aligned timing, coverage, plan and tracker with the seven-launch stationary scope. No additional workload credit. |

## Phase 2 integration review · GPT-6.3 Astra (Codex)

At 8c79f88a7 the lead checked the two wrapper setters and raw invalidation paths against the source audit, compared the private sidecars and reproduced the alias with FXC. The [paired controls](OPAQUE.md) exercise all five attachments per archive. The cache and wrapper claims are limited to the recorded opaque path. No external Phase 2 review has been performed. Review the later DX12 linked capture changes before import, especially any changes to the freeze bridge or issue parser.

## Phase 3.1 integration checks · GPT-6.3 Astra (Codex)

The lead checked binding names, accepted the two worker contributions after the runtime metadata fix and tested [the replay and controls](OPAQUE_REPLAY.md). The linear archive is diagnostic only. No external assessment of the vertex lowering, filtering differences or remaining precision policy has been made.

## Phase 3.1 · 183f8e471

Lead verification covered five exact runs, three skip controls, nine CPU suites, source revalidation and ledger regeneration. No independent review yet. At the Phase 3 boundary ask reviewers to check the scope of the mip correction, historical source ambiguity, driver guard and independence of the linked views.

## Phase 3 · c5228e853 · Gemini 4 Neon medium via Antigravity

Read-only review by an outside model. No private reruns. The reviewer challenged two credits and agreed that the lens, lighting and temporal work remains incomplete.

* **3.1 qualified.** Retain exact attachment matching for the pinned hand-lowered shader and driver only. The original task asks whether a frozen draw matches. No ordinary DXC or portable compiler claim survives the empirical mip adjustment. Shader-specific numeric IDs are unsuitable for production.
* **3.4 reopened.** Serial wait-idle cycles exercise creation and destruction but cannot exclude slower growth, test real multi-frame fence retirement or isolate a cold driver cache. A flat local-memory series and the exact DX12 archive comparison remain valid. Repeat with overlapping linked work and separate timing before reclaiming broader credit. Do not clear shared driver caches.
* **Provenance corrected.** The original moving validator only checked DXBC and a partial sidecar. The lead reran all eight through verify_proof.parse, pinned source/include and compiler identities, compared complete stages with opaque_proof.json and reproduced both stages with FXC per launch. The updated manifests record compiler, FXC, sidecar and canonical stage digests. All 15 CPU tests passed. The old DX12 capture still lacks source identity.
* **Diagnostics.** Shared Vulkan code now counts warning callbacks as failures in addition to the launchers checking full process logs. The original validated runs already used the launcher gates. Direct command-line binaries still depend on external manifest checks for translated module identity.
* **Open.** Moving skip controls, independently accumulated prior images, real multi-pass retirement, driver-cold timings and portable shader policy remain unresolved. The zero-difference rule stays conservative. A new tolerance would require fresh reference calibration and unseen holdouts. No recheck requested.

## Phase 4 independent review · c58ac7bdf

Claude Opus 5.5 medium via Antigravity accepted the frozen oracle and identified missing GPU cardinality tests, limited indexing coverage and confounded throughput. The six [edge cases](edges/none.json) now pass on RTX 3090 with synchronization validation. GPU compaction produces zero, one and full lists at both 64 and 128 leaves. The one in the larger case is in group two. [Undercount](edges/undercount.json) lost draws in both nonempty cases. [Reversal](edges/reverse-slots.json) and [rotation](edges/rotate.json) failed order checks at both full sizes even when the images matched. The lead replaced a proposed cross-group write collision with a cyclic permutation before execution. See run_edges.ps1 and the input hashes.

Legacy direct_commands and direct_ids_equal_counted fields refer to the fixed indirect buffer. The CPU direct raster path issues individual draws. The separate material fixture only exercises a dynamically uniform index across two descriptors. Material selection under counted indirect submission remains untested.

The frozen copy at 70c6f65fe and current shader source differ by the optional VISVK_DOUBLE path. The default source path remains binary32. The [density correction](DENSITY.md) records the false rejection, asymmetric workloads, drift and limited image quality evidence. The offline reducer now verifies both published limits from 9,600 samples. No production visibility claim.

## Phase 4B · 05226e21b · Gemini 4 Neon medium via Antigravity

The outside reviewer correctly flagged narrow-window underflow, an abort below 64 pixels, possible timing contamination, FIFO stalls and the mismatch between global Alt+Tab and thread focus. The branch now computes inset space in signed arithmetic, draws only main for tiny extents and rejects unsuccessful acquire or present statuses in benchmarks. A positive surface still gets a complete command buffer. The original ten timing launches predate that guard. The outlier cannot be diagnosed retroactively. Separate lock acquisitions followed the project owner's explicit rule for separate launches. Treat the results as uncontrolled for other load between launches.

The presenter already logged its FIFO fallback. Forcing a fresh swapchain on restore did not eliminate the slow path. [RTX FIFO retest](yard-fifo-e.json) restored at 01:47:23.373, returned to 1280×720 by 01:47:23.451 and destroyed the four chains by 01:47:52.488. It passed validation and exited cleanly but failed the practical progress requirement. This rules out keeping an old minimized swapchain as the sole cause. This happened with validation enabled and Galaxy layer names reported by the loader. Neither driver nor layer causality was isolated. The original [AMD yard](yard-amd-a.json) already exercised actual FIFO on the integrated adapter. Physical Alt+Tab, natural out-of-date and driver-level diagnosis remain open. See [the audit](AUDIT.md) for conditional yard credit and withdrawal of lifecycle credit.

### Post-fix controls

[Mailbox NVIDIA](yard-mailbox-e.json) and [FIFO integrated AMD](yard-amd-e.json) presented 120 frames each with four swapchain creations and destructions, a forced recreation at the restored extent and a subsequent resize. All eight raw frame digests matched their respective pre-fix captures. The [updated benchmark](yard-bench-e.json) completed 1,200 presents as a smoke check. No replacement timing series or stall explanation is inferred. Extremely narrow window handling was checked by inspection only.

## Phase 5 decision challenge · 422b8e3fd

Claude Opus 5.5 medium via Antigravity, fresh read-only session. Verdict to close the research and redirect, with comparative speed inconclusive. The reviewer did not repeat hardware tests or review the subsequent retrospective.

| ID | Finding | Disposition |
| --- | --- | --- |
| VK-5-R1 | Speed question unanswered | Accepted. State explicitly that a gain or loss could not be measured. A/A quantifies reference noise only. |
| VK-5-R2 | Overlap with DX12 | Accepted. Compare the published 58c4b10c7 status, distinguish native yard from compatibility rendering and require incremental benefit before supporting three backends. |
| VK-5-R3 | Second workload | Qualified. Only moving versus stationary camera coverage and integrated AMD functionality. No production benchmark credit. |
| VK-5-R4 | Overlay or validation confound | Accepted. The log shows layer naming warnings. That alone cannot establish that the overlay intercepted presents. No controlled overlay or validation A/B was performed. |
| VK-5-R5 | Three warnings versus zero | Explained. [Context::onMessage](../../../tools/renderer_research/nativevk/wsi/vkwsi_context.cpp#L29) counts every error and WARNING messages with the VALIDATION type. GENERAL naming diagnostics print but do not increment that counter. VK-R2 remains strict for the fixture. The yard is not a warning-free loader run. |
| VK-5-R6 | Early estimate too optimistic | Accepted as upside risk to effort. Highlight exposed shader, pass, presentation and QA liabilities. Ongoing parallel maintenance is separate. No defensible narrower schedule follows. |
