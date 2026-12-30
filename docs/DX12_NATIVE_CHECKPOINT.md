# Native DX12 delivery checkpoints

**Author — GPT-6.3 Astra (Codex) · 16 December 2026**
**Updated — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**

[Implementation plan](DX12_NATIVE_PLAN.md) · [Native milestones](DX12_NATIVE_PROGRESS.md) · [Research handoff](renderer/HANDOFF.md)

## 30 December 2026 · N8 M4 accepted, N8 closed

**Claude Opus 5.6 (lead), Claude Sonnet 5.6 (coordinator and workers), fixes and independent review GPT-6.3 Astra** · [Final record, gaps and limits](renderer/N8_M4.md)

**36/36 milestones.** Cordon runs on native D3D12 from launch to exit on plain OGSR, with the Gunslinger scopes covered on the same level. The owner played it on 29 December and passed it, desktop Alt+Tab included. Release SHA-256 `3164bbb4c13b…`, source `5eb9085e8`, 1,432 CPU tests.

**Limits that matter in play** — no frame generation or vendor upscalers. Native takes about 1.8 to 3 times as long per frame as R4, and large fights are about ten times slower. A light stutter every 0.6 s, in R4 too, is the first item for N9. Other levels are not qualified. R4 stays the default. The [public N8 build](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/n8-vanilla-20261230) was released on 30 December 2026.

**Next** — pause. No migration, new repository or N9 work before the owner approves it.

## 28 December 2026 · N8 M3 accepted

**Claude Opus 5.6 (lead), Claude Sonnet 5.6 (coordinator and workers), independent review GPT-6.3 Astra** · [Result, failed rows and limits](renderer/N8_M3.md)

**35/36 milestones.** R5 on native D3D12 passes the paired R4 checks on plain OGSR for Cordon and the Agroprom water view, and survives resize and reload. All 13 device failure runs ended as designed; a lost device closes the game with a named error. Release SHA-256 `a53108b6c2f6…`, source `24277aefe`, 1,257 CPU tests. The frozen pass has 146 rows: 142 ran clean and 4 failed. The failed rows stay listed as failed.

**Limits that matter in play** — frame generation is missing and gives no warning. Large fights are about ten times slower than R4. X18 and five other levels do not start. GA scopes, menus and thermal pictures are not claimed.

**Not done yet** — the owner's playtest and the two desktop Alt+Tab checks. By the owner's decision of 24 December they happen once, on the final N8 build, and N8 cannot close without them.

**Next** — M4: plan reviewed by GPT-6.3 Astra before work starts, then a start sweep over the 18 plain levels, the remaining limits that normal play can meet, the launcher, the final build and the owner session. The final build must pass on plain OGSR without GA files. Keep the storage and AgentMutex rules below.

## 24 December 2026 · N8 M2 accepted

**Claude Opus 5.6 (lead), Claude Sonnet 5.6 (coordinator and workers), review Claude Opus 5.6 (Low)** · [Result, evidence and limits](renderer/N8_M2_TRACKER.md#integrated-acceptance)

**8/8 M2 batches verified, 34/36 milestones.** With `-r5_native_only`, R5 runs both frozen profiles from launch to exit on D3D12, with no D3D11On12 device, translated draw or imported R4 image. The paired OGSR and GA scope routes pass the M1 image gates. The debug layer reports no errors or warnings on the required runs. Candidate cand17, release SHA-256 `88f5ca24f309…`. R4 stays the default, and there is no public release.

**Correction to 2F** — "sun flare" below means the gradient flare only. The shader lens flare and the sun disc are not drawn yet.

**Limits that matter in play** — tracers, the detector and the 3D PDA stop the game, and rain with visible water may. Rain effects, bullet holes and many first-person weapon parts are missing. M3 works on these.

**Next** — M3: complete drawing on Cordon, recovery after device errors, and our own replay and recovery tests. The owner's playtest and two Alt+Tab checks happen once, on the final N8 build. Keep the storage and AgentMutex rules below.

## 22 December 2026 · N8 M2 through 2F

**GPT-6.3 Astra (Codex) and GLM 5.3 Flash (Z.ai)** · [Source da7e8b177](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/da7e8b1778d4c38113feb02a4fa025bfcb6a8c03) · [Decision and evidence](renderer/N8_M2_TRACKER.md#lead-decision-on-2f)

**6/8 M2 batches verified, 33/36 milestones.** The accepted hybrid build restores the loading UI, CAS sharpening and the sun flare. Candidate 4 passed five UI scenarios and rejected seven injected faults. The 24 coverage tests passed. The matched PiP fault run failed only for the 250 injected history writes. All 288 paired visibility views passed under the repeat rule. Only the particle count at play 73 varied within R4. Ordinary visibility still differs, and the extra CDB submission in `m1` remains unexplained despite the clean `z4` rerun.

**Next** — Claude Sonnet 5.6 coordinates 2G and 2H from the accepted snapshot. Verify native R5 startup, reset, presentation and shutdown without D3D11On12, keep R4 default, and require zero unsuppressed debug warnings and errors. Retain the ordinary and paired controls, the standalone console and tutorial test gaps, and the sampled draw coverage limits. Claude Opus 5.6 Low reviews the integrated changes. M2 credit requires integrated qualification.

**Handoff** — After each accepted batch, commit and push its verified changes and checkpoint, verify the remote revision, then compact the lead thread. Keep active work separate. Use AgentMutex for each game, GPU, focus or capture run. Keep active data on D: or E: and verify archived hashes and replay paths on V: before retiring copies.

## 22 December 2026 · N8 M2: 2E Verified; 2F ready for lead review

**Claude Sonnet 5.6** · **5/8 M2 batches verified, 33/36 milestones**, no M2 credit. The lead verified 2E on `5872c03b…`; its unexercised console/tutorial arms and unreachable 3D PDA/detector carry to cutover. 2F is Active and ready for lead review: the checker now rejects history-fault runs, positives pass and the negatives fail for their stated causes. Ordinary R4 against hybrid is still **DIFFERENT**; the paired replay is equal with one R4 repeat difference. Uncommitted on `7021d752c`, patch `D:/N8M2/EF/integrated-final-2f.patch`. [Results and limits](renderer/N8_M2_TRACKER.md#lead-review-of-2e-and-2f-follow-up). No commit or cutover without approval.

## 22 December 2026 · N8 M2: 2E and 2F ready for lead review

**Claude Sonnet 5.6 (coordinator), two Claude Sonnet 5.6 Low workers, review Gemini Neon (Medium)** · **4/8 M2 batches verified, 33/36 milestones.** 2E and 2F are Active and ready for lead review, not Verified. Gemini Neon approved both. M2 reaches 6 of 8 only if the lead approves them.

Uncommitted on `7021d752c`. Exe `5872c03bea1a7f2ba15d3a96dfebe3b21524e4a1c028a45d0c174de9d50efdb8`, source `D:/N8M2/EF/integrated-review.patch` (`ff0f0e69a4eb4ca082f0c3992a53f993193c0a90412fcc0cb61b59d5f4b9ebbf`). CPU 1,165, coverage 23, UI checker 7, audit 165 tests.

* **2E** — the black R5 loading screen is fixed. The checked R4 comparisons match and 7 injected faults are rejected.
* **2F** — CAS and the sun flare were missing and are now drawn. OGSR and GA coverage pass.
* **Controls** — 81 2A–2D checks pass on this exe; the failures are explained. The ordinary R4-against-hybrid visibility comparison is still different.

[Results, limits and evidence](renderer/N8_M2_TRACKER.md#round-3-2e-and-2f-candidate-4). **Next** — the lead reviews 2E and 2F. No commit or cutover without approval.

## 22 December 2026 · N8 M2 lead review of 2C and 2D

**GPT-6.3 Astra · 4 of 8 M2 batches verified · 33/36 milestones.** [2C passed on candidate 8 for the tested resource families](renderer/N8_M2_TRACKER.md#lead-review-of-2c). The ordered catalogs matched across all three modes. Independent reconstruction of the one- and two-link vertex streams matched the R4 and hybrid readbacks for both the original and corrupted meshes.

**[2D passed for service removal on a paired reference replay](renderer/N8_M2_TRACKER.md#lead-decision-on-2d).** On `8ff1ae39` we advanced flying crows before traversal and used only sector frustums from the current shadow walk in both renderers. All 288 views, 864 sun cascades and 3,367 shared local faces matched, with one observed R4 particle variation at play 73. Both real caster omissions were detected in both renderers. The hybrid default remained identical to the pre-2D visibility baseline. CPU tests 1,159 passed. Audit tests 165 passed.

**Open parity issue.** The ordinary R4 comparison still differs on sun, local shadows, crow timing and particle counts. The paired test changes the reference for diagnosis only. Keep both tests for integration. The hybrid still uses 11On12 and no-legacy stops at `render_target`. No cutover or full M1 requalification. Two Claude Sonnet 5.6 High workers handled engine and checker work. The engine worker used Low for the replay timing control. GPT-6.3 Astra ran the GPU controls under AgentMutex and rechecked the archived verdicts.

**Saved revision** · `d5be6a74e59666220bc6f4449dcfdb96f66ec595` on `dx12-n7-interactive`. Its Git tree matches the archived 106-file patch applied to `09df80cf2`. Evidence and reconstruction instructions are in `V:/BzExcluded/R5-Archive/DX12/N8-M2-lead-20261222/reports/lead2`. Keep active work on D: or E: and verify archived hashes and replay paths before retiring staged copies.

**Paused at the owner's request.** No workers, tests or pending runs. Keep 2E and later on hold until the owner resumes work. Start 2E with a focused loading and menu comparison on vanilla OGSR, including missing-widget and blank-screen controls. Use AgentMutex for each run. Keep the ordinary and paired comparisons for integration.

## 22 December 2026 · N8 M2: 2A and 2B Verified; 2C ready for lead review; 2D not verified

**Coordinator Claude Sonnet 5.6, workers Claude Sonnet 5.6 (two), review Muse Wonder 1.0** · **33/36**, no milestone credit. 2 of 8 M2 batches are verified.

The lead (GPT-6.3 Astra, 03:24 Warsaw) marked 2A and 2B Verified for candidate 3 (`d0916ce8…`) at the documented scope and authorized 2C and 2D: [decision record](renderer/N8_M2_TRACKER.md#lead-decision-22-december-2026).

2C and 2D are in candidate 8, uncommitted on `09df80cf2`: exe `b9feb7a7d2e06e5228fadfadcd917596b56786aad15d04218168ebecbca477a7`, engine source `D:/N8M2/integrated-final.patch` (`917d873fd1669eb587fe2e391ad93dab6022c64c158854b67e25bb7fd5273d8c`). CPU tests 1,158, tool tests 123. The matrix `D:/m2r/l*` and `j*`, judged by `D:/N8M2/verify4.py` into `D:/N8M2/verify-l.txt`, has 86 passes and 1 fail, the 2D R4-against-hybrid gate. [Results, evidence and limits](renderer/N8_M2_TRACKER.md#round-2-2c-and-2d).

* **2C** — asset records, texture format included, are equal in R4, hybrid and no-legacy over reload on vanilla and GA data. Loaded bytes of one non-skinned and one skinned model equal the file bytes; an altered byte is detected.
* **2D, not verified** — R4 and hybrid lists differ in 288 of 288 paired views. All 77 one-sided sun casters at the four traced plays come from sectors the sun walk did not reach. The R4-only casters add no depth in those plays, and no receiver flips against hybrid. Engine-level depth sensitivity for dynamic casters is not shown.
* **Decision for the lead** — matching R4 exactly means reproducing its leftover-frustum behaviour or changing R4.
* **Audit** — `h5` reconciles and accepts. The extra record in `wb` did not reproduce and stays unexplained.
* **Limits** — the skinned hardware vertex buffer is checked for reload identity only, two model assets are covered, and the menu is not reached. See the tracker.

E/F were held: 10:00 passed. Nothing is committed.

**Next** — the lead reviews 2C and decides 2D. No 2E work without the lead's go-ahead.

## 22 December 2026 · N8 M2 batches 2A and 2B ready for lead review

**Coordinator Claude Sonnet 5.6, workers Claude Sonnet 5.6 (two), review Muse Wonder 1.0** · **33/36**, no milestone credit. 0 of 8 M2 batches are verified. [Results, evidence and limits](renderer/N8_M2_TRACKER.md#round-1-2a-and-2b). Uncommitted on `09df80cf2`; exe `d0916ce855ecf63fa2810773c2c9f3b94480eaf7b15bd3f8dc1e0caca2e32d56`, engine, test and tool patch `8903bf6b5baa74e9b51a20a8e0ed867661dc02b678546ed376b4823f499a1b10`. The matrix passed 46/46 checks.

* **Results** — hybrid and R4 audits accept with external CDB reconciliation (2,347 = 2,347 submissions; R4 0 = 0) and a 0/0 teardown tail. Vanilla metadata digests are identical across R4, hybrid and no-legacy startup; the GA `shaders.ltx` digest matched between R4 and no-legacy (a later hybrid run also matched). No-legacy startup stops at the dynamic vertex stream.
* **Controls** — the injected submission and stray call, the damaged logs and the 2B negatives are all rejected or stop as intended. Clean hybrid and R4 runs match the frozen route, and 112 dumps are byte-equal to the preparation probe build.
* **Limits** — native-only success is not claimed. The menu is not reachable yet. Window close during loading is ignored, as before. Abandoning a live load is untested. Audit runs are not timing runs. See the tracker for the rest.

**Next** — the lead reviews 2A and 2B and decides their status. No 2C or 2D work without the lead's go-ahead.

## 21 December 2026 · N8 M2 preparation complete

**GPT-6.3 Astra (Codex)** · The owner approved [M2 preparation](renderer/N8_M2_TRACKER.md) only, based on `eb0a4b3aa`. Claude Opus 5.5 High completed the Vulkan reuse and DX12 dependency audits. Gemini Helium High owns private instrumentation and Muse Spark 1.3 High owns offline tests. Use Opus 5.6 for new Opus work. No Codex workers. Service migration and final cutover remain on hold. M1 stands at **33/36**.

The [hybrid control](renderer/N8_M2_TRACKER.md#control-record) retired 544/544 frames on the same route as R4. CDB observed one 11On12 device creation despite zero imports. The [CPU reuse trial](renderer/N8_M2_TRACKER.md#reuse-decisions-from-the-two-audits) passed all 60 geometry checks. Four of 38 Vulkan material tests failed with DX12 headers. Preserve DX12 shader selection and both library formats.

The [private probe](renderer/N8_M2_TRACKER.md#first-dependency-and-measured-calls) stopped before the first deferred context. Neither monitored D3D11 creation export fired. On the matched bunker route, hybrid R5 recorded zero enabled occlusion starts versus 4,258 on R4. Both recorded 13,268 UI draw attempts. All 112 sampled files matched with the counters enabled and disabled.

The [corrected offline checker](renderer/N8_M2_TRACKER.md#offline-verification) passed 28 tests and produced all 16 expected verdicts. The lead inspected the contact sheet. Play 176 remained unscored because the final colour pass zeroed the scene before UI. Private evidence is under `V:\BzExcluded\R5-Archive\DX12\N8-M2-Prep-20261221`. No runs or workers are pending.

**Hold for owner approval.** All eight batches remain open. The next step is to attribute queue submissions in 2A and separate startup in 2B. The [remaining estimate](renderer/N8_M2_TRACKER.md#planning-estimate-after-the-first-probe) is 32–58 hours. Revisit it after the first menu and real material comparison.

## 21 December 2026 · N8 M2 planning hold

**GPT-6.3 Astra (Codex)** · M1 remains accepted at **33/36**. **M2 is on hold, including preparation and worker dispatch.** The [execution plan](renderer/N8_M2_PLAN.md) records the M1 lessons, Gemini Neon High and Claude Opus 5.5 High review findings, and [provisional staffing](renderer/N8_M2_PLAN.md#provisional-staffing). One lead would coordinate complementary audits, one integrated candidate and a single GPU queue.

For [focused diagnostics](renderer/N8_M2_PLAN.md#diagnostics-and-test-cost), stop after the relevant event and observation window, inspect paired screenshots and short clips, and reuse raw captures offline. Keep the full paired qualification and negative controls. No engine changes, active assignments or pending runs. The public vanilla preview remains at `f37f0f23c`.

Wait for owner approval. Then pin the base, map Vulkan reuse and live DX12 dependencies, and probe startup without 11On12 before assigning replacements. Use AgentMutex per active run, D/E for hot data and verified V archives for retained evidence.

## 21 December 2026 · N8 M1 accepted

**GPT-6.3 Astra (Codex)** · **33/36**. [Player features, qualification, build and limits](renderer/native/N8_M1.md). The optimized private build at `df79b3167` passed all eight scored frames and 1,142 CPU tests. The corrected occlusion test measured .00117 against .004 using pre-AA albedo. Its .00664 final-colour result remains visible as a diagnostic. Both fresh tokenless replays matched all 298 route rows. The archived misses and shadow differences remain recorded.

The accepted scope is OGSR alone for the main route and OGSR + GA for optics. R4 remains the default. Native delivery still requires M2 service removal and submission accounting, M3 lifecycle and play tests, M4 delivery evidence and independent phase review.

## 21 December 2026 · N8 M1 round 4 checkpoint

**GPT-6.3 Astra (Codex)** · [Source, controls and pending investigations](renderer/N8_M1_LEAD_CHECKPOINT.md)

Source `df79b3167` matches the engine and tests for the private round 4 candidate after line-ending normalization. All 1,142 CPU tests and eight scored frames passed. Occlusion failed and the tokenless replay diverged over the last 23 rows. M1 remains open at 32/36. Await owner approval for the lead and three proposed workers. No release or M2 work.

## 21 December 2026 · N8 M1 handoff to Sonnet

**GPT-6.3 Astra (Codex)** · [Current assignment and limits](renderer/N8_M1_LEAD_CHECKPOINT.md)

The owner resumed Sonnet with a new worker pool for moving-frame parity,
remaining controls and final qualification. Astra and Codex remain paused.
Private R3 remains the baseline. M1 stays open at 32/36 and M2 stays closed.

## 21 December 2026 · N8 M1 integrated repair results

**GPT-6.3 Astra (Codex)** · [Lead checkpoint and next test](renderer/N8_M1_LEAD_CHECKPOINT.md)

Both coordinators finished. Private Release `0DC8FEF8` passed 1,126 CPU
tests and the bunker and held-scope comparisons. Moving zoom and scope
re-entry still fail whole-frame edge agreement. M1 remains open at 32/36.
Check the owner's Astra reserve before resuming.

## 21 December 2026 · N8 M1 Batch 5 integration review

**GPT-6.3 Astra (Codex)** · [Full review and evidence](renderer/checkpoints/N8_M1_BATCH5.md)

The owner authorized two parallel repair assignments after this review.
See the [lead checkpoint](renderer/N8_M1_LEAD_CHECKPOINT.md) for active
ownership, worker routing and the next integrated regression.

The private E4 + depth42 build passed 1,089 CPU tests. Matched R4 checks
confirm moving weapon velocity and the scoped image. Separately drawn
hands lose motion in GA during zoom. History still carries
the previous weapon onto newly visible world pixels. Final frames fail
on both OGSR and GA. M1 stays open at 32/36. No M2, merge or publication.

## 18 December 2026 · N8 M1 v15 validation (M1 OPEN 32/36, M2 not started)

[Lead checkpoint](renderer/N8_M1_LEAD_CHECKPOINT.md) · [Wonder round 5](renderer/checkpoints/N8_M1_FIXES_CHECKPOINT_WONDER.md#fix-round-5-v14-gated-v15-validated-2026-12-18) · [Decision 0022](renderer/decisions/0022-n8-m1-decisions.md)

- Private `dx12-n7-interactive` at `e67c85aba` with 44 uncommitted files above `6b0fcbb13`. v15 Batch 1 validation only. M1 OPEN 32/36 across N0–N8. M2 not started
- CPU 993/993. OGSR 544/544 and GA 2297/2297 retired. GA same-domain scope passes at plays 250/251, final-image gate fails
- Velocity EQUAL fix removes sky leaks, hands/equipment fall back 4.6%/6.8% at GA 800/1775. Moving rigid truth and palette-only skin proof remain OPEN. No frozen route has qualifying rigid motion
- Debug enabled separately: 0 errors, 1860 OGSR warnings, 8575 GA warnings
- Owner decisions pending v15 commit, handling hand motion, batches 3/4

See [lead checkpoint](renderer/N8_M1_LEAD_CHECKPOINT.md), [decision 0022](renderer/decisions/0022-n8-m1-decisions.md), [Wonder round 5](renderer/checkpoints/N8_M1_FIXES_CHECKPOINT_WONDER.md#fix-round-5-v14-gated-v15-validated-2026-12-18).

---

## 16 December 2026 · N7 graphics settings

[Tested revision ec14c2163](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/ec14c216355ef7df2c7415900cb8d2d464a03990) · [OGSR-only preview](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/n7-ogsr-settings-20261216) · [Settings regression](renderer/native/N7_OGSR_BUNKER.md#graphics-settings-and-restart)

The previous kit could lose the world after a live sun quality change or during startup with high terrain enabled. The interactive renderer now applies five sun filters and collects all four terrain detail maps. Windows startup also handles an unregistered mouse. The owner confirmed the default settings work.

All 931 CPU tests passed. Four 3840 × 2160 runs covered Extreme startup, a live preset change, restart with the saved profile and a sun quality sweep. All 2,222 presents retired with zero D3D12 debug errors. Warnings remain. All 144 strict replay files matched the previous Recovery build. The settings tests kept TAA selected. Native DLSS, DLAA and SSFX effects remain outside this test. N8 awaits approval.

## 16 December 2026 · N7 interactive draw recovery

[Tested revision 6183811fc](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/6183811fc5a1d45f0f5cf82fc79428f1cfa5ab75) · [Playable OGSR-only preview](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/n7-ogsr-recovery-20261216) · [Regression evidence](renderer/native/N7_OGSR_BUNKER.md#interactive-recovery-from-rejected-draws)

The black screen reported during an equipment switch began with a missing particle distortion binding. One stock effect reproduced the failure without a switch. Interactive collection now logs recoverable omissions before submission and retries the content on the next view. Optional lists can be cleared only if the unchanged validator accepts the original header with an empty list. Model rollback requires proof of a single unpaired draw. Strict replay and backend errors remain strict.

On OGSR alone, 929 CPU tests passed. The clean optimized build retired 441 of 441 presents on Extreme at 2560 × 1440 during repeated slot changes and four effects, with zero debug errors and 1,173 warnings. A private fault run retired 460 of 460. Strict replay rejected the injected failure at frame 112. With the clean build, the 281-frame equipped replay matched the earlier route and every sampled image. Only the allowed ordering of additive particle groups differed.

This is a maintenance release within N7. A skipped mesh or effect can still be visible as a gap. For new reports, preserve the affected session log and use the first `N7OMIT` or `LEVELIVE error` to identify the failing content. Continue ordinary checks on OGSR alone and reserve GA for scopes. N8 awaits owner approval. The NPC-facing performance investigation remains scheduled for N9.

## 15 December 2026 · N7 interactive performance follow-up

The owner reported low FPS when looking at NPCs in the Cordon interactive preview (fix 1, engine `5cea1a3a7`). The size and cause of the slowdown are unverified. Track this separately from the unsupported material that stopped world rendering at frame 2561.

For [N9 profiling](DX12_NATIVE_PLAN.md#n9), repeat a turn toward the NPCs and back from a fixed position in the village. Match the save, camera path, actors, shadows and settings across R4 and R5. Compare warmed median and p95 frame times facing toward and away from NPCs with captures disabled. In separate diagnostic runs, time CPU pose and palette preparation, shadow caster collection, draw submission and GPU skinning and shadow passes. Check how the cost scales with visible NPCs and shadow casters.

## 15 December 2026 · N7 phase review

**N7 passed.** Claude Opus 5.5 at Medium independently reviewed `87e2feb47..31388b4c2` and passed all four milestones. The initial review blocked HDR readiness because the stock highlights avoided transparent draws and the clamp predated integration. A fresh Claude Opus 5.5 Medium review of `31388b4c2..48df86481` cleared both findings and confirmed the phase verdict. The production engine remains Release x64 `567c564de`. The two additional tests used private overlays. See [review scope](renderer/native/N7_EFFECTS.md#independent-review-and-additional-controls), [independent recheck](renderer/native/N7_EFFECTS.md#independent-recheck) and [preview measurements](renderer/evidence/2026-12-15-n7-preview.json).

**N7 HDR readiness passed.** Reproduce the [additive test](renderer/native/N7_EFFECTS.md#additive-sprite-over-a-live-highlight) and [distortion control](renderer/native/N7_EFFECTS.md#requalifying-the-distortion-clamp) with the short 2560 × 1440 route through play 251. The reviewer compared 407 files per pair. Four red samples gained exactly 1.0 at transparent composition and retained it through bloom input and scene. Capping the blended result caused all 12 expected failures. Rebuilding the distortion clamp on the final engine caused eight. Every SDR image matched. This verifies linear FP16 range at unity pre-exposure. HDR display and native bloom filtering are still open.

**Remaining differences.** Five [animated shadow receipts](renderer/native/N7_EFFECTS.md#animated-sun-receipts) changed with no confirmed cause. All 21 sun depths matched the earlier native runs. Keep the [dry-profile residuals](renderer/native/N7_EFFECTS.md#moving-spotlight-and-final-stock-repeat), two-texture spotlight GPU case, sprite and transparent colour matching, grass differences and redundant volume-limit diagnostic visible. The preview uses a recorded route, provisional SDR mapping and D3D11On12. R4 remains the default.

**Pause for owner compaction and approval.** N8 has not started. Resume on `dx12-native-level`, read the shared board and keep the N7 replay as a rollback control. Follow the [N8 acceptance criteria](DX12_NATIVE_PLAN.md#n8) and [temporal readiness check](DX12_NATIVE_PLAN.md#n8-temporal-state-and-presentation). The tracker remains at 32 of 36 milestones.

## 15 December 2026 · N7 milestone 4

**32 of 36 milestones verified. N7 awaits independent review.** Release x64 `567c564de` completed the [dry Cordon effects runs](renderer/native/N7_EFFECTS.md#moving-spotlight-and-final-stock-repeat). See [architecture](renderer/native/NATIVE_ARCHITECTURE.md#projected-local-lights), [reproduction](renderer/native/N7_EFFECTS.md#reproduce-the-final-checks), [stock and moving evidence](renderer/evidence/2026-12-15-n7-torch.json), [preview verification](renderer/evidence/2026-12-15-n7-preview.json) and [N0 workload accounting](renderer/native/N7_EFFECTS.md#accounting-for-the-n0-calls).

Add `-level_fx` to the M2 inputs. The private labeled binary retired 2,297 stock, 2,947 moving and 2,962 combined presents. The final uninstrumented build compiled separately. All 900 C++ tests and 1,916 Python tests passed. The [first-person comparison](renderer/native/N7_EFFECTS.md#native-first-person-coverage-and-hand-depth) matched 90 transforms across earlier paired captures. The private preview shows the attached model in motion and the paused menu. The checker rejected the archived [clamped control](renderer/native/N7_EFFECTS.md#live-highlight-control) from `0256137b6` eight times. See [final-build requalification](renderer/native/N7_EFFECTS.md#requalifying-the-distortion-clamp).

Stock receiver checks passed at 494,418 sampled positions. The ideal moving calculation missed five samples. A separate RTX 3090 sampler and precision diagnostic explains those misses. Projected depth, animation, grass, mask and scene differences remain. Full lens composition, postprocessing, interactive play and removal of D3D11On12 are open. R4 remains the default.

**Next action** — independent Claude Opus Medium review of N7 from `87e2feb47`, including HDR readiness. Resolve blockers and record a phase checkpoint before owner compaction. Keep N8 paused.

## 15 December 2026 · N7 milestone 3

**31 of 36 milestones verified.** Renderer `b879b7411` and tools through `ef00e6112` passed the [six shadow controls](renderer/native/N7_SHADOWS.md#m3-result). [Machine-readable evidence](renderer/evidence/2026-12-15-n7-sun-controls.json) · [Reproduction](renderer/native/N7_SHADOWS.md#reproduce-the-controls) · [Architecture](renderer/native/NATIVE_ARCHITECTURE.md#n7-m3--shadow-controls).

The blind equality check rejected every fault on depth alone or alongside a missing receipt. Separate checks identified the off-camera alternate mesh, 51-instance branch batch, skinned caster and three +16 texel matrix shifts. Only 15 depth values changed for the skinned omission. All camera files stayed exact, including FP16 highlights above 1.0 in both views. The two full positives matched all 180 sampled files. The verified replay prefix kept each negative under 64 seconds. Stock Release x64, 668 C++ and 1,265 Python tests passed.

**Stop after M3 at the owner's request.** Keep the [M2 depth differences](renderer/native/N7_SHADOWS.md#m2-result) visible. No receiver shadowing or filtering is active. The remaining N7 work includes those passes, decals, particles, sorted transparency, bloom, profile reconciliation and the [HDR readiness check](DX12_NATIVE_PLAN.md#n7-lighting). Preserve the stock build without diagnostic selectors. Requalify controls if the binary or inputs change. The phase preview and independent Neon Medium review are pending.

## 14 December 2026 · N7 milestone 2

**30 of 36 milestones verified.** Release x64 `e5b8c63ea` completed the [sun cascade comparison](renderer/native/N7_SHADOWS.md#m2-result) on dry Cordon. [Architecture](renderer/native/NATIVE_ARCHITECTURE.md#n7-m2--sun-cascade-depth) · [R4 pins](renderer/evidence/2026-12-14-n7-sun-reference.json) · [Native runs](renderer/evidence/2026-12-14-n7-sun-models.json) · [Reproduction](renderer/native/N7_SHADOWS.md#reproduce-the-comparison).

Keep the M1 stock route at 2560 × 1440, add `-level_sun`, disable sun sharing and use the `--wind` lifetime profile. Sample main at plays 80, 250, 251, 800 and 1775, with PiP first at 250 and 251. Select casters before the dynamic camera pass and read poses afterwards. At play 250 both R4 captures matched 3,706 static draws, 1,359 tree batches with 4,167 instances and all 510 ordered animated draws. The static lists included 1,245 submissions outside and absent from the camera view. All 910 uniquely linked animation poses were current across the sampled views.

Both labeled hardware runs matched on all 180 sampled files and 6,453 sun summaries. Each retired all 2,297 presents. The separate clean Release build, 668 stock C++ tests and 1,249 Python tests passed.

All 21 transforms matched. Of 60,237,834 jointly covered texels, 56,431,281 matched exactly and 51,117 differed by more than four D24 codes. R4 alone covered 32 texels and native alone covered 16. The depth comparison records these differences. The deferred receiver still uses unshadowed direct light.

**Pause here for owner compaction and worker redistribution.** Keep Qwen assignments stopped and aim to keep Z.ai five-hour usage below 50%. After redistribution, M3 needs independent omission and wrong-transform controls. Preserve the verified inputs and the residuals above. Sun visibility and filtering, M4 effects, bloom and the HDR readiness checks remain open. N7 requires independent Neon Medium review before phase closeout.

## 14 December 2026 · N7 milestone 1

**29 of 36 milestones verified.** Release x64 `bd2070313` and the offline checks through `de9280529` passed the dry, unshadowed Cordon lighting milestone. [Architecture](renderer/native/NATIVE_ARCHITECTURE.md#n7-m1--deferred-lighting) · [Evidence](renderer/evidence/2026-12-14-n7-animated.json) · [Full R4 comparison](renderer/native/N7_LIGHTING.md#final-dry-lighting-comparison) · [Hardware controls and rollback](renderer/native/N7_LIGHTING.md#hardware-patch-controls-and-rollback).

Use the pinned N6 hands path with `-level_light_inputs -level_deferred`, 2560 × 1440, stock Cordon and the torch walk. At 25 sampled views, independent checks covered 1,428,886 direct-light positions and 1,336,574 scene resolves within 0.001 linear RGB. All 601 C++ tests and 1,112 Python tests passed. Startup, retirement and unload passed. A standalone patch probe passed on hardware. Disabling both switches restored all 142 sampled files on two runs. Only the second matched every pose marker.

**Limits and next work.** This is a partial hybrid preview. Keep the recorded pose variation, R4 lamp timing, reduced first-person coverage, PiP mask, material and visibility differences open. Native shadows, transparency and bloom still need verification. For M2, measure the three R4 depth maps and matrices separately for each main and PiP view. Build each caster list independently of the camera list. Keep the omission and transform controls for M3 and the full lighting readiness check for phase review.

## 14 December 2026 · N7 reference measurements

The owner approved N7. These preliminary measurements precede the milestone 1 check. The [full R4 measurements](renderer/native/N7_LIGHTING.md) establish the input formats, light counts and points to compare. The two final instrumented repeats passed the original image gate against each other. Both failed six temporal checks against the uninstrumented control. Archived N0 parity also remains open. Keep all original bounds. The [reduced live input pair](renderer/native/N7_LIGHTING.md#live-lighting-inputs) passed at `669738fa1`. Full R4 still differs in three LOD words. [Lamp update timing](renderer/native/N7_LIGHTING.md#animated-lamp-timing) explains six differing issued colour words. Restoring the per-view sun update reproduced the pose changes. The [foliage test](renderer/native/N7_LIGHTING.md#local-light-response-on-foliage) isolates a missing material response. These input checks alone did not earn milestone credit.

The [native deferred build](renderer/native/N7_LIGHTING.md#deferred-coverage-and-lighting-on-hardware) at `0bb013751` reproduced the input-only IDs, depth, geometry receipts and lighting inputs across 25 sampled views on two routes. All 508 C++ and 888 Python tests passed. Disabling both new switches preserved the previous route, 11 marker streams and all 142 sampled files. The [load-time inventory](renderer/native/N7_LIGHTING.md#load-time-texture-inventory) identified the exact pixel texture slots on all 4,889 sampled static draws. The [static gloss build](renderer/native/N7_LIGHTING.md#static-gloss-on-hardware) at `3bbe03ac8` reproduced coverage across the same 25 views. The 519 C++ tests and 939 Python tests passed with the offline verifiers through `e91e97de1`. The [foliage and terrain normal comparison](renderer/native/N7_LIGHTING.md#foliage-and-dry-terrain-normals) at `56a1e58ea` preserved coverage, albedo and gloss. All 524 C++ tests passed. The [static detail build](renderer/native/N7_LIGHTING.md#static-bump-normals-and-detail-colour) at `7f25564c0` preserved all 25 sampled geometries. Full-stream pose differences remain at plays 1125–1183 on stock and 1090–1173 on the torch route. [Targeted repeats](renderer/native/N7_LIGHTING.md#targeted-pose-repeats) matched on both routes with nine added samples each. The original variation remains unexplained. [Parallax](renderer/native/N7_LIGHTING.md#static-parallax) at `aecb7cf70` preserved coverage across 25 sampled views and reduced the mean normal error from 10.57° to 5.67° on a fixed set of 4,719,642 pixels. Direct signed-normal measurements resolved all 25 apparent depth-sign mismatches. The [R4 cloud pilot](renderer/native/N7_LIGHTING.md#r4-cloud-motion-and-channel-order) identified the wind byte order. [Native sky and clouds](renderer/native/N7_LIGHTING.md#native-sky-and-moving-clouds) at `fdea8755f` preserved all sampled foreground scene pixels. A single-channel clamp failed despite identical SDR output. [Environment lighting](renderer/native/N7_LIGHTING.md#environment-lighting-cubes) at `2a2a305c4` reduced mean RGB error from 0.07466 to 0.03592 on 10,767,199 fixed static pixels. [Direct lighting](renderer/native/N7_LIGHTING.md#direct-sunlight-and-local-lights) at `2f915f84d` fixed an observed GGX normalization error and passed 1,428,730 sampled positions across both routes. Two torch repeats matched all 250 files but differed in loading and gameplay pose markers. Keep the replay failures open. The [permanent direct-light check](renderer/native/N7_LIGHTING.md#direct-light-regression-check) rejected the original GGX error in all five views and passed four corrected captures. All 1,008 Python tests passed. The [animated surface inventory](renderer/native/N7_LIGHTING.md#animated-surface-inventory) matched all 258,713 draw counts in aggregate and all 250 sampled files. Four skin rows differed during loading. The [animated material calibration](renderer/native/N7_LIGHTING.md#animated-material-calibration) preserved coverage. Uploading view columns corrected a large normal error. Both [incremental replay controls](renderer/native/N7_LIGHTING.md#link-mode-controls) failed full-route comparisons. [Full Release linking](renderer/native/N7_LIGHTING.md#full-release-replay-and-animated-coverage) restored both camera routes. Stock passed. Five torch skin receipts differed on object 8499, including 17 depth pixels. [Animated cutouts](renderer/native/N7_LIGHTING.md#animated-alpha-cutouts) at `fbfd25412` passed 25 sampled views and a separate 1,536-pixel alpha sweep. The full torch replay differed on plays 1255–1295. A repeat matched all 250 files and the uncut marker streams. Keep both pose failures open. The [PN build](renderer/native/N7_LIGHTING.md#animated-pn-triangles) passed 601 CPU tests. Two launches stopped during mouse initialization before renderer startup. With a mouse present, the same executable passed [PN comparisons](renderer/native/N7_LIGHTING.md#pn-replay-and-r4-depth) and [dry lighting checks](renderer/native/N7_LIGHTING.md#final-dry-lighting-comparison) on both routes. The unarmed replay matched all 142 sampled files but differed in unsampled pose markers. The [R4 sky pilot](renderer/native/N7_LIGHTING.md#sky-texture-and-direction-check) checks the source cubes and PiP bounds. Keep the unresolved R4 coverage, material, light timing, sky and weather differences visible.

## 14 December 2026 · N6 phase review

**N6 passed.** Gemini 4 Neon at Medium independently reviewed `48a0e1daa..009684955`. Release x64 `442e43264` matches the reviewed engine sources. The reviewer reproduced the reduced opaque comparisons, NPC registration and removal, first-person motion, input, HUD and paused menu checks. All 708 Python tests passed again. The reviewer inspected the archived 443 passing C++ tests and hardware results. No blocking fixes or tolerance changes were needed. See [findings and disposition](renderer/native/N6_GAMEPLAY.md#independent-review).

**N6 HDR readiness passed.** On the same build, replay the [display checks](renderer/native/N6_GAMEPLAY.md#reproduce-the-display-checks) at 1440p and 720p. The [composition evidence](renderer/native/N6_GAMEPLAY.md#composition-evidence-for-independent-review) separates the main scene or black clear from ordered overlays. Reversing layers, premultiplying incorrectly or changing coverage failed the independent pixel calculation. Neon also reproduced rejection of a rehashed menu order swap and an identical alpha error in both gameplay images. [Measurements](renderer/evidence/2026-12-14-n6-ui.json) cover the SDR path. HDR output remains deferred until after parity.

**Resume after owner approval.** Start on `dx12-native-level`, read the shared board and retain N6 as the rollback control. Begin [N7](DX12_NATIVE_PLAN.md#n7) with G-buffer and lighting comparisons against the pinned R4 workload. Track the eight divergent full-R4 rigid receipts as the omitted passes return. Preserve scene highlights through bloom and transparency for the [N7 lighting review](DX12_NATIVE_PLAN.md#n7-lighting). N7 has not started.

## 14 December 2026 · N6 milestone 4 · HUD, text and paused menu

[Reproduction](renderer/native/N6_GAMEPLAY.md#reproduce-the-display-checks) · [Measurements](renderer/evidence/2026-12-14-n6-ui.json) · [Pilot](renderer/evidence/2026-12-14-n6-ui-pilot.json) · [Composition evidence](renderer/native/N6_GAMEPLAY.md#composition-evidence-for-independent-review). Release x64 `442e43264` drew the flat interface after the scene or clear at 2560×1440 and 1280×720. The two short runs each issued 17,011 native draws. The complete walk issued 131,933. All 14 sampled outputs matched the isolated D3D11 reference byte for byte. Original CPU submissions matched the HUD and menu probes. The independent blend calculation caught reversed order, incorrect premultiplication and gamma applied to coverage. The offline validator rejected all 12 changed copies.

All 443 C++ and 708 Python tests passed. The isolated native hardware check passed. The paired test matched all 36 outputs but failed strict debug with two warning 1328 messages after translated D3D11 work. The original calls and D3D11On12 services still run. The two sizes used the same paused movie image. Loading pose variation and full R4 parity remain open. Submit all four milestones and the mandatory [N6 composition check](DX12_NATIVE_PLAN.md#n6-composition) to independent Neon Medium review before closing N6. No HDR display code or output change is included.

## 14 December 2026 · N6 milestone 3 · First-person animation and reversible input

[Method and limits](renderer/native/N6_GAMEPLAY.md#first-person-geometry-results) · [Measurements](renderer/evidence/2026-12-14-n6-hands.json) · [Pilot](renderer/evidence/2026-12-14-n6-hands-pilot.json). Release x64 `4ccb32594` matched the reduced opaque R4 control in two paired runs, each with 142 identical sampled files. The two arm poses responded to input. The actor's torch switched on and off 50 simulation ticks after each respective press. Both hands-disabled runs reproduced all 126 earlier files. The isolated depth test reported zero faults. All 428 C++ and 676 Python tests passed.

A private camera trace diverged on 43 world skin records. Its projection measurements passed independently. The uninstrumented repeat covered the affected interval and matched throughout. The extra R4 runs differed only before playback, on loading frame 88 in one run and frames 224–225 in the other. Keep these discrepancies open. Full R4, production shading and torch illumination remain outside this result. Next verify native HUD, text and menus, including the [composition criterion](DX12_NATIVE_PLAN.md#n6-composition), before independent N6 review.

## 13 December 2026 · N6 milestone 2 · Animated NPCs

[Reproduction](renderer/native/N6_GAMEPLAY.md#matched-stock-poses) · [Stock results](renderer/evidence/2026-12-13-n6-skin.json) · [Registration and removal](renderer/evidence/2026-12-13-n6-actors.json) · [Rejected pilots](renderer/evidence/2026-12-13-n6-skin-pilot.json). Release x64 `070a99a90` restores the CPU lighting update that can refresh collision poses. Two native and two reduced opaque R4 launches agreed on all 22,183 ordered rows, 126 files and the wall route. The separate 30 m route verified two visible multibone NPCs between registration and removal within a single level. A hardware overlap test checked depth and animation. Eight corruptions failed. Both backends reproduced all 108 M1 files with skinning disabled. All 405 C++ and 613 Python tests passed.

**Limits.** The pose tint is diagnostic. The original full R4 workload discrepancy remains open. The 30 m pre-play order difference on one early repeat is recorded separately. No production HDR output, performance claim or N6 review is included.

**Next** use the main-view HUD projection and actual first-person animation, trace an input through a reversible interaction and preserve the world and PiP checks. The [HDR composition criterion](DX12_NATIVE_PLAN.md#n6-composition) remains mandatory at phase review.


## 13 December 2026 · N6 milestone 1 · Rigid objects

[Implementation and reproduction](renderer/native/N6_GAMEPLAY.md) · [Final comparisons](renderer/evidence/2026-12-13-n6-rigid.json) · [Physics trace](renderer/evidence/2026-12-13-n6-physics.json). Release x64 `06b78850d` initializes the shared physics sleep latch. Two native and two reduced opaque control launches matched all 3,169 ordered single-bone keys, 108 sampled files and the wall route. All 67 adjacent previous transforms matched. Six corruption tests failed as required. All 90 N5 files survived rollback. The full R4 control still differs in 1,908 keys and eight sampled receipts. Keep that failure open for the complete workload. The [composition review](DX12_NATIVE_PLAN.md#n6-composition) remains mandatory before closing N6.

**Next** implement multi-bone draws and validate poses, occlusion and real registration changes. At device frame 238 the two workloads disagreed on three excluded multi-bone calls before playback. Check each R4 submission against its own producer throughout loading. Preserve all active-play comparisons, separate main and PiP histories and the original SDR gates.

## 13 December 2026 · N5 phase review

**PASS · Gemini 4 Neon, Medium.** The independent reviewer examined `4fd0ab4b8..039a2565e` against the [N5 criteria](DX12_NATIVE_PLAN.md#n5). Engine and ODE sources match tested Release x64 `5364e539e`. No blocking fixes or changes to thresholds were required. The reviewer reproduced the archived walk, lifetime, window, isolation and rejection checks. [Review findings and disposition](renderer/native/N5_WALKABLE.md#independent-review) cover failed-wait fence accounting, stale identity beyond the first buffer, live-only arena peaks, precache scheduling and the window probe. The coordinator also recorded the [Vulkan startup dependency](renderer/native/NATIVE_ARCHITECTURE.md#legacy-startup-dependency-discovered-by-vulkan).

**Resume after approval.** Start from this checkpoint on `dx12-native-level`, read the shared board, confirm the tested tree and use the [N5 preview](renderer/native/N5_WALKABLE.md#reproduce-the-preview) as the rollback control. The first N6 objective is portable rigid-object identity with current and previous transforms. No N6 work has started. The static preview retains D3D11On12 services. Strict debug runs still fail on warnings. Human play and desktop Alt+Tab remain N8 acceptance work.

## 13 December 2026 · N5 milestone 4 · Reproducible preview

[Preview and rollback](renderer/native/N5_WALKABLE.md#reproduce-the-preview) · [Revised estimate](DX12_NATIVE_PLAN.md#n5-revision--13-december-2026). Release x64 `5364e539e` reproduced the 3,169 views, 90 sampled files and route exactly against the reduced control. Default R4, compatibility and hybrid isolation passed. The ordinary-clock preview retired all 2,999 presents. Keep the 25.52 s HEVC recording private. Assets, binary and video are excluded from the published evidence. Budget 36–76 further elapsed AI hours through N8 under the stated assumptions. Full debug, gameplay and human play remain open. Next action is the independent N5 review.

## 13 December 2026 · N5 milestone 3 · Window transitions

[Measured window results](renderer/native/N5_WALKABLE.md#window-results) · Tested `5364e539e` with the helper in `ef9cba822`. Confirmed minimize and restore at 720p, a return to 1440p, continued movement and clean exit. All 6,263 normal and 1,328 debug-layer presents retired. Four in-level drains retained level resources and released frame targets. The short debug attempt was inconclusive. The longer run had zero errors and 2,561 warnings. Preview instructions, exclusions, estimates and independent review remain.

## 13 December 2026 · N5 milestone 2 · Lifetime

[Reload evidence](renderer/native/N5_WALKABLE.md#reload-results) · Tested `5364e539e` with the corrected offline checker `cf98d96a4`. Across six loads each inventory matched, both level heaps and all tracked level and target resources returned to zero, and four stale-handle lookups failed as required. The normal and debug-layer runs retired 2,425 and 1,208 frames. The strict debug gate still rejects 3,944 warnings. Window changes and preview packaging remain.

## 13 December 2026 · N5 milestone 1 · Collision and landmarks

Release x64 `c15320bff` passed the [pinned and extended walk](renderer/native/N5_WALKABLE.md#walk-results) and the [movement gate](renderer/evidence/2026-12-13-n5-walk.json). The first pre-fix pair failed at loading frame 51. After deferring reference precache collection, loading, playback and all 90 sampled files agreed. The real-time input script measured 7.204 m displacement. Human play is still untested. The next check is repeated unload and save reload in one process. Concurrent lifetime work is outside this milestone's tested revision.

## 13 December 2026 · N4 phase review

**PASS · Gemini 4 Neon, Medium.** The independent reviewer examined `13cd58eef..fcd874f60` against the [N4 criteria](DX12_NATIVE_PLAN.md#n4). The engine and ODE sources match tested Release x64 `459263f0c`. Subsequent changes document the review, [recording method](renderer/native/N4_MATERIALS.md#recording-provenance) and [backend reuse](renderer/native/NATIVE_ARCHITECTURE.md#reuse-from-a-vulkan-backend). No blocking fixes or changes to the acceptance thresholds were required.

The reviewer reran 369 Python tests, both final comparisons, startup checks and all seven isolation checks. It verified all 65 sample files per API and nine log hashes against the [manifest](renderer/evidence/2026-12-13-n4-atmosphere.json), reproduced the 4,703 conditioned lighting hits and confirmed that all eight negative mutations failed. The two early lighting pairs each failed at 29 pixels. The first foliage pilot matched every receipt but differed on all 39 pixel planes. The review used archived hardware results. GPT-6.3 Astra ran the hardware tests, engine build and 350 C++ tests separately.

### N4 review follow-ups

* Investigate the two pre-replay tree differences during N5 load and reload testing. The measured playback interval matched exactly. Camera, visibility and level readiness at the first differing loading view are useful starting points. The cause remains unknown.
* The R4 reference reflects the shared shader interfaces. Add equivalent validation in the native surface pipeline before expanding its shaders. Check the 176-byte constants, six texture slots, sampler, vertex attributes and sky outputs.
* Review the two texture readback error paths that omit the empty CPU write range on unmap. The verification path waits once per image during loading. Measure that cost separately from rendering before using the loader for timing.
* Terrain selection recognizes the Cordon family prefix. Generalize it and the independent decoder together before extending level coverage.
* The sky oracle runs on the primary side. Exact image and input agreement connects the second side. The lighting reconstruction uses the observed surface ID, depth and earlier unlit colour. Neither result independently proves full-scene visibility.

The [materials report](renderer/native/N4_MATERIALS.md) records the contributor roles, exclusions and reproduction steps. The 22 unsupported bindings had zero sampled coverage. Full-process debug cleanliness and removal of the remaining translated services stay open. N5 awaits owner approval after compaction.

## 13 December 2026 · N4 milestone 4 · Sky, sun and fog

Release x64 `459263f0c` passed the [lit-world comparison](renderer/native/N4_MATERIALS.md#atmosphere-results). The live camera and environment matched across 2,151 playback views. All 65 files from 13 sampled views agreed byte for byte. There were no diagnostic pixels among 47,923,200 sampled pixels. One loading view before play 0 differed in both tree grouping and instance count. See [measurements and controls](renderer/evidence/2026-12-13-n4-atmosphere.json).

An [environment snapshot](renderer/native/NATIVE_ARCHITECTURE.md#d14--snapshot-the-environment-with-each-camera) travels with each view. Passing clip W fixed the near/far fog test. A guarded reciprocal square root removed the 29 one-code pixel differences without changing the comparison. The separate CPU checks examined 4,703 geometry hits and 2,164 sky points. The active path used zero surface imports.

The four N4 milestones now have evidence. Independent review remains open. This preview covers static level geometry with reduced lighting. It excludes dynamics, shadows, clouds, wind, detail grass, sorted transparency and post-processing. Free movement and lifecycle qualification belong to N5.

## 13 December 2026 · N4 milestone 3 · Instanced vegetation

Release x64 `2d2bb3a32` matched all 65 [foliage files](renderer/evidence/2026-12-13-n4-foliage.json). All 2,151 playback views agreed across D3D11 and D3D12. Original level chunks accounted for 4,278 sampled instances, including 319 progressive instance keys seen with multiple LODs. The independent R4 observer agreed with the selector across 2,519 views. One [pre-replay difference](renderer/native/N4_MATERIALS.md#foliage-results) remains outside the cross-run playback check. Frame 51 grouped the same instance count into 288 versus 289 batches.

The [instance contract](renderer/native/NATIVE_ARCHITECTURE.md#d13--keep-tree-instances-attached-to-the-ordered-draw) associates a compact payload with an ordinal in the complete draw list. The pilot submitted the correct instances on D3D11 with the wrong vertex shader. Image checks caught what the matching receipts missed. Rebinding the vertex shader on every draw fixed all 13 views. A one-bit instance mutation still failed.

Next, light the surfaces and add sky and distance fog from the live environment. Grass, wind, shadows, dynamics, full-process debug qualification and Vulkan execution remain open.

## 13 December 2026 · N4 milestone 2 · Terrain and static surfaces

Release x64 `55cdbccc2` rendered textured terrain, buildings, fences and progressive geometry on the live D3D12 path. The reduced D3D11 reference matched all 52 files in 13 sampled views. The independent R4 observer agreed across all 2,519 views, including the loading rotation. Both routes retained the N3 camera trace. The native run retired 2,297 frames with no legacy surface import. See [measurements and controls](renderer/native/N4_MATERIALS.md#surface-results) and the [evidence record](renderer/evidence/2026-12-13-n4-surfaces.json).

The [two integration failures](renderer/native/N4_MATERIALS.md#two-discrepancies-during-integration) exposed a one-byte terrain arithmetic difference and a stock tree shader on a static mesh without its instance attributes. The fix keeps every frame and compares every output byte. The independent observer rejects both an unexpected call on that incompatible layout and a missing call on valid geometry. The [binding contract](renderer/native/NATIVE_ARCHITECTURE.md) uses portable image IDs and geometry, leaving API handles in the adapters.

Next, compare actual instanced vegetation draws, transforms, cutouts and LOD transitions. Sky, final lighting, dynamic objects, full-process debug qualification and Vulkan execution remain open.

## 13 December 2026 · N4 milestone 1 · Texture upload and sampling

Release x64 `5076f741b` matched all 398 Cordon textures, 3,736 mips and 203,479,052 active bytes against independently resolved DDS sources, R4 decode and native readback. The [texture report](renderer/native/N4_MATERIALS.md#texture-upload-results) describes the sampler checks, [hashes](renderer/evidence/2026-12-13-n4-textures.json), worker roles and reproduction steps. Both route captures matched N3 across 2,519 views and 52 sample files. Native legacy imports stayed at zero. Plain R4 passed 256 samples. The before/after session settings matched for all three launches. CPU checks passed 239 C++ and 35 Python tests.

Keep logical mip sizes and active rows in the [portable contract](renderer/native/NATIVE_ARCHITECTURE.md#d10--preserve-the-original-material-table-and-logical-mip-dimensions). D3D12 block-rounded extents remain local to the copy code. Hardware probes covered 24 formats and linear versus sRGB sampling. A zero-bias control failed as intended. `1ebf7ebe8` also fixed the progressive absolute index end guard from the N3 review.

Next, bind actual base textures, terrain masks and details and compare the reduced R4 and native passes in real traversal order. The current level image is still the N3 diagnostic. Trees, sky, fog, full-process debug qualification and Vulkan execution remain open.

## 13 December 2026 · N3 phase review

**PASS for partial live geometry.** Gemini 4 Neon at Medium independently reviewed `2a2a394e4..648466791` against all four N3 milestones. Engine, ODE, test and tool sources match the tested Release x64 revision `ad9dcf4b0`. The reviewer repeated 287 offline tests, checked both live routes against R4 and repeated the original-file projection checks. All 52 files matched in the control, both native runs and both debug runs. The reviewer also reproduced the wrong path, old marker order, swapped receipt, omitted geometry and shifted camera failures. The review used archived hardware results and ran CPU checks only.

No N3 blockers remain. Both [strict debug runs](renderer/native/N3_LIVE_CAMERA.md#debug-layer-limits) still fail on warnings. The native image covers one diagnostic static family. Progressive meshes have selection evidence only. Materials, actors, a composited scope and removal of translated services remain open. See [review follow-ups](renderer/native/NATIVE_ARCHITECTURE.md#n3-review-follow-ups), [ordered geometry](renderer/evidence/2026-12-13-n3-order.json) and [direct output](renderer/evidence/2026-12-13-n3-direct.json).

Pause after this checkpoint for owner compaction. N4 starts with preserving DDS formats, colour spaces, mip chains and sampling at upload.

## 13 December 2026 · N3 milestone 4 · Direct output with import disabled

Release x64 `ad9dcf4b0` showed the selected Cordon geometry moving with the actor camera. With import disabled, 2,269 direct frames and 28 black clears accounted for all retired frames. Zero unwraps and zero legacy composition calls occurred. All 52 files agreed with R4 and ordinary live mode. See the [direct output checks](renderer/native/N3_LIVE_CAMERA.md#direct-output-with-import-disabled) and [run evidence](renderer/evidence/2026-12-13-n3-direct.json).

Default R4, compatibility, the original hybrid and an ordinary-clock live run each qualified 256 PiP samples. Both full-process debug variants had zero errors and failed on warnings. The native image is still diagnostic and partial. R4/11On12 services remain. Next, submit the integrated phase and the open debug findings for independent review.

## 13 December 2026 · N3 milestone 3 · Ordered live geometry

Release x64 `ad9dcf4b0` matched R4 through the turn and portal 39 on the pinned Cordon replay. All 52 files agreed, including ID, colour, depth and ordered draw receipts. Original level chunks resolved 2,969 main draws. The corrected projection check passed 2,774 well-conditioned points without widening any threshold. All nine negative controls failed as intended. See the [comparison and commands](renderer/native/N3_LIVE_CAMERA.md#ordered-draw-and-image-comparison) and [file digests](renderer/evidence/2026-12-13-n3-order.json).

This comparison covers the selected static family. Ordinary live mode can still import the R4 surface when there is no world view. Next, disable import for the entire session and repeat the route.

## 13 December 2026 · N3 milestone 2 · Visibility and LOD

Release x64 `ad9dcf4b0` preserved sector changes, portal clipping, HOM traversal, scope bounds and progressive range choices. The ordered [visibility report](renderer/evidence/2026-12-13-n3-visibility.json) covers all 2,519 views. Eleven instrumented frames had zero translated backend draws inside main and scope views, with 504 frame-level calls retained. See [CPU scheduling and ownership](renderer/native/NATIVE_ARCHITECTURE.md#n3-world-scheduling-and-ownership) and [verification](renderer/native/N3_LIVE_CAMERA.md#visibility-results).

The earlier `846638153` pair failed the shutdown marker sequence. Copilot MAI Code 2 at Low corrected the message order in `ad9dcf4b0`. The real log remains a negative control. The new build matched 3,545 staged files. All 208 CPU tests and 566 offline tests passed. Progressive ranges have selection evidence only. Next, reconcile ordered draws and pixels through the turn and doorway.

## 13 December 2026 · N3 milestone 1 · Live actor camera

Release x64 `eae6f434c` passed the [live camera comparison](renderer/native/N3_LIVE_CAMERA.md#live-camera-results). The route bytes, 2,151 gameplay view records, eleven sampled frames and N2 anchors agreed. The real-time scripted smoke also produced live frames with no fixed clock, sample flags or one-shot capture. All 201 CPU tests passed. See the [run evidence](renderer/evidence/2026-12-13-n3-camera.json) and [ownership map](renderer/native/NATIVE_ARCHITECTURE.md#n3-camera-implementation-and-checks).

The pilot still runs the R4 scene and receives no native world credit. Two independent CPU depth checks failed with a double-precision camera product. Reproducing the engine's float32 operation order fixed the discrepancy at the two affected samples without widening limits. Verify the corrected full oracle with the next comparison. Next, preserve visibility, LOD and synchronization while bypassing unused world work.

## 13 December 2026 · N2 phase review

**PASS · N2 closed · Delivery 12/36, follow-up 0/8.** Gemini 4 Neon at Medium reviewed `8a99915b1..fdf0fdeb5` against all four [N2 criteria](DX12_NATIVE_PLAN.md#n2). No blockers. The reviewed engine and ODE sources match the final tested build `65a5c9816`. The updated estimates, troubleshooting guide and this handoff were added after review.

- **Evidence.** All 50 Cordon buffers matched 88,171,692 source bytes on readback. At each of play frames 250 and 251, the native path issued 161 PiP and 438 main draws. All 12 ID, colour and depth plane comparisons matched the isolated R4 diagnostic byte for byte. The independent projection check passed 207 rays per frame. The [live omission and transform controls](renderer/native/N2_GEOMETRY.md#fault-results-at-65a5c9816) failed even with clean logs substituted. PiP remained unchanged.
- **Independent verification.** Neon reran 28 catalog and 17 draw tests, both positive pairs, the marked and blind faults and the absent-ordinal check. It checked the three source digests, all 20 log references and 84 output and receipt hashes, rechecked projection and sampled the startup, catalog and ordered inventory controls. It inspected the debug preflight logs. The original builds and hardware runs remain coordinator evidence.
- **Limits and decisions.** Only the untextured static `default/` family reached the offscreen diagnostic. Each sample excludes 738 static calls, all dynamics and shadows. R4 still presents the game. The N1 hybrid debug failure remains open. No engine change was required for N2. Track [failed queue drains, alternate LOD parsing, readback hints and repeated use](renderer/native/NATIVE_ARCHITECTURE.md#n2-review-and-integration-risks) before expanding coverage. See the [revised estimates](DX12_NATIVE_PLAN.md#revision-after-the-n2-runs).
- **Resume after compaction.** Start [N3 milestone 1](DX12_NATIVE_PROGRESS.md#n3--live-camera) on `dx12-native-level`. Extract ordered portable records before D3D11 binding in the normal frame loop. Keep the actor camera, portal traversal, occlusion, LOD and worker joins intact. Compare moving native geometry with R4 scene import disabled. Preserve the default R4 control, [test mutex](DX12_NATIVE_PLAN.md#t3-test-mutex) and [desktop safeguards](renderer/native/N1_RESOURCES.md#desktop-session-safeguard).

## 13 December 2026 · N2 milestone 4 of 4

**Both live fault controls detected.** Release x64 `65a5c9816` reproduced the two clean API pairs at play 250 and 251. At play 250, omitting main ordinal 341 removed exactly one issued call and changed 175,631 IDs. Shifting the main transform retained every receipt and changed 602,972 IDs. PiP remained exact. Both failed again with a clean log substituted for the faulty arm. An absent ordinal produced an error with no output directory. See the [fault record](renderer/evidence/2026-12-13-n2-faults.json), [results](renderer/native/N2_GEOMETRY.md#fault-results-at-65a5c9816) and [coverage gaps](renderer/native/N2_GEOMETRY.md#geometry-gaps-and-next-integration-boundary).

The offline suites passed 188 C++ and 400 Python tests. Three ordinary startup controls each qualified 256 PiP samples without draw traces. R4 still presents the game. The full-process debug issue remains open. Next obtain independent Gemini 4 Neon Medium review before closing N2.

## 13 December 2026 · N2 milestone 3 of 4

**Matched diagnostic comparison passed.** The same build at `10841c38c` ran four times, once per API at each of play frames 250 and 251. Both views agreed on input matrices, transform bits and all 1,198 ordered calls per API. Every ID, colour and depth plane matched byte for byte. The checker at `01478a5aa` passed 17 synthetic tests and rejected ten real-input mutations including identical wrong material colours in both arms. See [comparison](renderer/native/N2_GEOMETRY.md#matched-r4-comparison) and [evidence](renderer/evidence/2026-12-13-n2-comparison.json).

The pass covers a single opaque family offscreen. Next omit one real main-view call and use a wrong transform in a second run. Keep both inputs and the PiP control intact.

## 13 December 2026 · N2 milestone 2 of 4

**Native indexed geometry passed for one opaque family.** Release x64 `10841c38c` at Cordon play 250 issued 161 PiP and 438 main calls on the N1 native list using original level buffers. The call receipts matched N0 and the decoded ranges. All 207 independent ray samples agreed within the preselected bounds. The game retired 2,297 frames and reproduced the complete N0 route. R4 still renders the visible game.

The isolated debug preflight first caught a bad pixel-stage binding assumption, then four missing optimized clear warnings. After correction it completed without diagnostic faults. The hybrid game used the normal device. See [results](renderer/native/N2_GEOMETRY.md#native-draw-results), [evidence](renderer/evidence/2026-12-13-n2-geometry.json) and [ownership](renderer/native/NATIVE_ARCHITECTURE.md#d07--separate-api-recording-and-compare-outputs). Next compare the complete planes and receipts against the matching D3D11 reference at both play frames.

## 13 December 2026 · N2 milestone 1 of 4

**Verified · Delivery 9/36.** The Release x64 engine at `338dfbf2c` loaded the full pinned Cordon geometry. Read the [loader notes](renderer/native/N2_GEOMETRY.md#loader-results), [evidence](renderer/evidence/2026-12-13-n2-catalog.json) and [architecture and model index](renderer/native/NATIVE_ARCHITECTURE.md#n2--implementation-index).

- The R4 catalog control and native hybrid matched all 1,911 route rows and the N0 ordered level inventory at play 250. All 50 native GPU readbacks matched 88,171,692 source bytes. The level kept normal and alternate ranges, 549 shader entries, 16,513 visual identities and 450,887 resolved windows, including 26 empty selections.
- The resize replay recorded one level catalog through three probe epochs. Thirteen corruptions of the real native log failed validation. All 178 C++ and 383 Python tests passed. Keep the N1 hybrid debug limitation open.
- Next, select the ordered static opaque `default/` family, bind the actual camera and material id for each view, then draw into dedicated native ID, colour and depth targets. R4 still renders the visible scene. No native scene coverage or performance claim.

## 13 December 2026 · N1 phase review

**PASS · N1 closed · Delivery 8/36, follow-up 0/8.** Gemini 4 Neon at Medium reviewed `79712f8b0..e58e79218` against all four [N1 criteria](DX12_NATIVE_PLAN.md#n1). No blockers. The final tested engine is `b9da3306e`. Its engine sources match the reviewed revision. Subsequent documentation changes add tested reproduction commands and the [desktop session safeguard](renderer/native/N1_RESOURCES.md#desktop-session-safeguard).

- **Independent verification.** Neon reran the 121 startup tests, verified raw evidence hashes, reproduced the positive replay checks and all twelve log mutation failures, and confirmed rejection of the debug resize replay with and without strict warning handling. It checked the native debug logs for 235 pipeline checks, 112 lifetime checks and 59 resource checks each on hardware and WARP. The coordinator repeated the four standalone runs from the documented commands and checked the eleven passing game logs across all four manifests. See [startup](renderer/evidence/2026-12-13-n1-startup.json), [memory](renderer/evidence/2026-12-13-n1-memory.json), [pipeline](renderer/evidence/2026-12-13-n1-pipeline.json) and [lifetime](renderer/evidence/2026-12-13-n1-lifetime.json).
- **Scope.** The clean debug results apply to the standalone native code. R4 still renders the world, PiP and UI through D3D11On12 in hybrid mode. The game debug resize replay recorded three vertex-to-hull linkage errors and 12,834 warnings. No native probe uses a hull shader. Check each adopted permutation independently. Keep the failed debug verdict and require a clean full process and device lifetime report before native acceptance. Both overlay DLLs remained resident. No native world, image parity or performance claim.
- **Nonblocking findings.** The parent ring stops reuse on signal or storage commit failure, but the draw object does not independently record both failures. The PSO key can miss on equivalent Boolean encodings or unused slots. Final destruction is best effort after the checked normal drain. Keep those cases visible when expanding submission and teardown. No review fix was required. The initial cache supports a shared b0, pixel t0 and static s0. Persistent textures currently support a single RGBA8 mip.
- **Estimate.** N1 took about 70 minutes of elapsed AI time with up to three Muse workers, one coordinator and a shared GPU. Allow roughly 3–5 additional AI hours for N2, subject to layout and material coverage. Re-estimate the [delivery range](DX12_NATIVE_PLAN.md#parallel-ai-elapsed-time) after real geometry comparisons.
- **After compaction.** Resume on `dx12-native-level` at [N2 milestone 1](DX12_NATIVE_PROGRESS.md#n2--level-geometry). Preserve both geometry sets, source layouts, 16-bit indices, ranges and slide windows before the loader frees CPU buffers. Build on the N0 portable geometry types. Keep scene extraction, material descriptions, visibility, per-view draws and validators API-independent in separate commits where practical. Isolate D3D12 resources and submission. No Vulkan implementation. Keep R4 selectable and default. Use one [T3 lease](DX12_NATIVE_PLAN.md#t3-test-mutex) per GPU, game or focus test, with live session checks in the private guarded runner. Continue the [checkpoint cadence](DX12_NATIVE_PLAN.md#checkpoint-cadence).

## 13 December 2026 · N1 milestone 4 of 4

**Resource lifetime checks passed · Delivery 8/36, follow-up 0/8.** [Evidence](renderer/evidence/2026-12-13-n1-lifetime.json) covers the hardware test at `ac576c139`, resource harness at `5fa919011` and game at `b9da3306e`. All 112 lifetime assertions passed on the RTX 3090. The debug layer reported no live device children. Hardware and WARP each passed 59 resource checks.

- **Integration.** Cordon resized to 720p and back to 1440p with 684 verified native draws. Both legacy controls qualified 256 PiP samples each. The 160 C++ and 355 Python tests passed. The installation digest still matched N0.
- **Failures retained.** The first isolated resize test queued a present after drain and failed with error 921. Removing that present and requesting the complete live-object report fixed the test. The [hybrid debug replay](renderer/native/N1_RESOURCES.md#game-controls) still failed strict validation on three translated shader linkage errors and 12,834 warnings. R4 renders the world and UI.
- **Next.** Request independent Gemini 4 Neon Medium review of all four N1 milestones before closing the phase.

## 13 December 2026 · N1 milestone 3 of 4

**Pipeline checks passed · Delivery 7/36, follow-up 0/8.** [Release x64 b9da3306e](renderer/evidence/2026-12-13-n1-pipeline.json) verified all 3,381 offscreen draws across the stationary PiP and full Cordon runs. Both launches created one pipeline and reused it. The route matched N0 byte for byte.

- **Checks.** All 262 cached permutations passed reflection validation, with 982 bindings cross-checked independently. The [standalone test](renderer/native/N1_RESOURCES.md#standalone-indexed-draw) passed 235 checks on the RTX 3090. The startup validator passed 121 tests and rejected twelve mutations of the real log.
- **Limits.** One real shader pair drew synthetic geometry. The hybrid game used a diagnostic triangle, with R4 still responsible for world rendering. The first root signature supports only a subset of the cache.
- **Next.** Check resize and shutdown with three submissions held pending. Keep the integrated debug verdict separate from the isolated D3D12 checks.

## 13 December 2026 · N1 milestone 2 of 4

**Persistent storage verified · Delivery 6/36, follow-up 0/8.** [Release x64 d17468ddd](renderer/evidence/2026-12-13-n1-memory.json) verified 3,370 GPU readbacks and descriptor allocations. Each launch uploaded two buffers and a 13 × 7 texture once. The full route matched all 1,911 N0 rows exactly. R4 still renders the world.

- **Checks.** At `cad8a7e53`, the RTX 3090 and WARP each passed 59 standalone debug checks, including a deliberately blocked queue, stale generations and exhaustion. All 96 startup tests passed and seven altered real logs failed. See [memory results](renderer/native/N1_RESOURCES.md#memory-results).
- **Limits.** The [hybrid debug replay](renderer/native/N1_RESOURCES.md#hybrid-debug-investigation) showed zero remaining state mismatches after the post-unwrap flush. It still failed on translated shader linkage errors and warnings. Keep this failure visible.
- **Next.** Validate reflected bindings, pipeline identity and changing constants on the GPU. Shader and pipeline code prepared in parallel receives credit only after integrated checks. Keep GPU launches separate under the T3 mutex.

## 13 December 2026 · N1 milestone 1 of 4

**Startup verified · Delivery 5/36, follow-up 0/8.** [Release x64 c322aff4e](renderer/evidence/2026-12-13-n1-startup.json) passed default R4, R5 compatibility and both hybrid selectors. The D3D12 frame ring verified 1,073 stationary and 2,297 full-route GPU serials after retirement. The full route matched all 1,911 N0 rows exactly. R4 still renders the world through D3D11On12 in hybrid mode. No native level credit.

- **Checks.** All three stationary runs qualified 256 PiP samples. Two conflicting launches exited 1 before adapter selection. Four altered logs failed. See the [startup report](renderer/native/N1_RESOURCES.md#startup-results) for CPU tests, commands and scope. The allocator and registry are being prepared in parallel and remain unqualified.
- **Failures.** Fixed the conflict-path crash from `cd2ae8b5f`. Its debug pilot also failed during diagnostic retrieval after completing the replay. The validator rejected it despite exit 0. Keep debug sign-off open and investigate the six additional D3D11 shader linkage texts. Both overlay DLLs remained resident.
- **Next.** Exercise persistent buffers, textures, frame storage and descriptor retirement. Continue under the shared T3 mutex for all game and GPU work.

## 13 December 2026 · N0 phase review

**PASS · N0 closed · Delivery 4/36, follow-up 0/8.** Gemini 4 Neon at Medium reviewed `603941c09..49844fb60` against all four [N0 criteria](DX12_NATIVE_PLAN.md#n0). The tested R4 engine is `b8377d682`. The reviewer found no blockers. The [Cordon reference](renderer/native/N0_CORDON.md) qualifies one R4 profile. Native implementation starts in N1.

- **Independent verification.** Neon reran 234 offline tests, checked the six published JSON records against the private copies and reproduced the route, ordered draw, level, layout, batch, matrix and geometry checks on BS/BT and BU/BV. It inspected the [image results](renderer/evidence/2026-12-13-n0-repeat.json), integrity counts and ordinary R4 smoke. Each pair passed 78 applicable image comparisons. The reviewer used existing captures and made no new GPU runs.
- **Negative controls.** Neon reproduced rejection of the invalid sector, swapped tree groups, owner 8455 drift without its allowance, and the AO/AP lighting change with 31 failed metrics. Keep the 16 calibration launches separate from the four holdout launches.
- **Review follow-up.** Clarified both colour maxima, the wider intermediate combine2 pixel allowance, capture flags and the Python 3.11 invocation in the [reproduction guide](renderer/native/N0_CORDON.md#reproduction). Recorded the smoke digests below. Engine, validators, raw data and frozen limits are unchanged.
- **Carry forward.** The [inventory](renderer/native/N0_CORDON.md#pass-and-service-inventory) leaves 679 dynamic material slots and eight accumulation identities open per ordered sample. It establishes per-context CPU order. GPU execution order and attribution of 222 screen draws to individual widgets remain open. Check the [existing R4 warnings](renderer/evidence/2026-12-13-n0-debug.json) before adopting shader permutations. Both overlay DLLs remained resident after the owner disabled overlays. In N6 scrutinize owner 8455 separately because its 12.807 mm allowance also covers the root. Use the clean R4 revision `d023920df` for performance controls.
- **Estimate.** N0 took about three elapsed AI hours. Across the last 20 launches the median interval from the game log timestamp to the archived executable hash was about 28 seconds. This measures test throughput only. With three worker slots, one coordinator and one shared GPU, allow another 2–5 hours for N1. Retain the [60–120 cumulative AI hours through N8](DX12_NATIVE_PLAN.md#parallel-ai-elapsed-time) pending real material coverage and removal of legacy dependencies. Revisit after N2 and N5.
- **Resume after compaction.** Use `dx12-native-level`. Begin [N1 milestone 1](DX12_NATIVE_PROGRESS.md#n1--native-resources) with an opt-in native path and distinct markers for R4, R5 compatibility and native startup. Report any hybrid services. Keep R4 selectable and default. Keep geometry extraction, material descriptions, visibility, per-view draws and validators API-independent, with separate reusable commits where practical. Isolate D3D12 resources and submission. No Vulkan implementation. Use the [T3 mutex](DX12_NATIVE_PLAN.md#t3-test-mutex) separately for each game, GPU or focus test. Follow the [checkpoint and review cadence](DX12_NATIVE_PLAN.md#checkpoint-cadence).

### Ordinary R4 smoke digests

The run used the same executable with diagnostics off. The legacy check qualified 256 samples and the log contained no reference capture markers. Raw files stay private.

| Artifact | SHA-256 |
| --- | --- |
| Executable | `d9ecf01896cbd2340ebaa97d569f8cf8ee1e5f6362c7104567d3d7c6c6aad13e` |
| Engine log | `a9b71742ab8d815cf45975a2b35106edabac9c76fee8ee04cadf127591d1ee27` |
| Replay CSV | `b09e3802450eb402050a1f7eed77458f52c2464ae1abaa1384cd5446b9c74289` |
| Benchmark CSV | `a22fe5efaf3c0264c13f836cecf13b5b569d7f5cf82b32036957eb51a5087455` |
| Legacy qualification JSON | `a8bdfea4414183778ba7c4dd8e004056a4d4ed32f68ca3769cb46ed661ebd607` |

## 13 December 2026 · N0 milestone 4 of 4

**Delivery 4/36, follow-up 0/8. N0 awaits independent review.** [The inventory](renderer/evidence/2026-12-13-n0-inventory.json) comes from the same four R4 launches on `b8377d682` that passed the [frozen checks](renderer/evidence/2026-12-13-n0-repeat.json). See the [required features and exclusions](renderer/native/N0_CORDON.md#coverage-and-exclusions) and [ownership map](renderer/native/N0_CORDON.md#pass-and-service-inventory).

- **Verification.** Both pairs agreed on all five recorded frames across 59 named scopes, 16 layouts and 34,940 backend calls. The ordered samples at 250 and 251 each covered 1,506 opaque and 5,583 cascade submissions. Offline checks against the level confirmed 4,724 level references per sample and all 5,824 progressive tree batches across the five frames.
- **Limits.** Per-context recording order leaves GPU scheduling across contexts open. The 222 unscoped calls use the 28-byte screen layout outside the views. The 679 dynamic material slots and eight accumulation resource identities per sample remain unresolved. Keep these cases visible in subsequent work. The baseline establishes no native rendering or performance claim.
- **Next.** Review the integrated N0 diff from `603941c09` with Gemini 4 Neon at Medium. Resolve blocking findings and publish the separate phase checkpoint before N1. Preserve API-independent engine data and validators in separate commits where practical.

## 13 December 2026 · N0 milestone 3 of 4

**Delivery 3/36, follow-up 0/8.** [R4 build b8377d682](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b8377d682) passed [two independent holdout pairs](renderer/evidence/2026-12-13-n0-repeat.json) after calibration on 16 launches. Keep the approved clean R4 build as the smoke baseline. Only the diagnostic path supplies fixed-clock controls.

- **Verification.** Use the [reproduction commands](renderer/native/N0_CORDON.md#reproduction) and the frozen [image](renderer/evidence/2026-12-13-n0-images.json), [owner](renderer/evidence/2026-12-13-n0-matrix.json) and [sorted-item](renderer/evidence/2026-12-13-n0-sorted.json) limits. BS/BT captured the ordered lists at 250 and BU/BV at 251. Each pair passed 78 image comparisons at five frames, exact route and recording order, level geometry, tree instances, sorted items and object checks. The ordinary R4 smoke passed 256 samples over 400 counted frames with diagnostics off. All 150 CPU tests and 234 tests in the six validation suites passed. Every game launch had a separate T3 lease.
- **Limits.** [Earlier holds](renderer/evidence/2026-12-13-n0-first-gate.json) exposed motion and scope differences. Exceptions are numerical only. Four owners have nonzero bounds. Gameplay and performance require separate testing. The [R4 debug baseline](renderer/evidence/2026-12-13-n0-debug.json) has existing warnings. The owner disabled overlays but the two hook DLLs remain resident. PiP has no TAA or motion buffer here. The old projection in both scopes is the previous main projection.
- **Next.** Publish the per-view pass inventory, fallback accounting and scope limits. Then request Neon Medium review before closing N0. Native implementation and Vulkan remain outside this checkpoint.

## 13 December 2026 · N0 milestone 2 of 4

**Delivery 2/36, follow-up 0/8.** The [route evidence](renderer/evidence/2026-12-13-n0-route.json) records four completed R4 runs of the [same replay](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/tools/renderer_research/route/fixtures/cordon.imr). Use [6018b0b42](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/6018b0b42) for the diagnostic engine. Keep the clean [milestone 1 reference](renderer/evidence/2026-12-13-n0-inputs.json) separate.

- **Route.** Each launch recorded 10 flash and 1,901 play frames at 10 ms per simulation step. All four held still, entered PiP at play frame 127, exited at 377, walked, turned approximately 90 degrees, and crossed portal 39 with the actor and camera inside the opening. The camera changed sector from 15 to 4 on the crossing frame every time. The [route checker](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/route) rejected the earlier invalid-sector control. Claude Sonnet 5.5 added the simulation clock, camera-sector query, R4 capture adapter and offline route checks. Claude Haiku 5.5 tightened the sector gate and fixed nonfinite ray reports. The 141 CPU tests, 237 existing renderer-tool tests, 91 route tests and 34 attachment tests passed. Keep the shared code free of graphics API types.
- **Reproduction.** Stage the pinned profile, replay and diagnostic executable in the private GA copy from milestone 1. Use the manifest arguments, one T3 lease per launch. In the native checkout run `python -B tools/renderer_research/route/route_validator.py <route.csv> --profile tools/renderer_research/route/profiles/cordon.json --portal tools/renderer_research/route/portals/l01_escape_portal39.json`. The two ordinary runs used `route-a` and `route-b`. The two instrumented runs used `capture-a` and `capture-b` with private attachments in `dump-a` and `dump-b`.
- **Rejected comparisons.** The two ordinary runs completed the same route but reached 25.71 mm of camera separation. The two diagnostic runs crossed one frame apart. At play frame 250 the total opaque count was 1,507 in both runs, but the per-view counts and ordered submissions differed. The six shadow lists contained 5,574 and 5,575 submissions. Do not accept image tolerances from these pairs. Investigate initial simulation state, weather and ordering. The PiP pass exits before main TAA, so account for its view transforms and scope output separately from main colour history. No phase review yet.

## 13 December 2026 · N0 milestone 1 of 4

**Owner approved implementation. Delivery 1/36, follow-up 0/8.** The [input manifest](renderer/evidence/2026-12-13-n0-inputs.json) pins R4 [d023920df](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d023920dfb2d46fdd849715adb1f136cb0996006), GA Cordon, the 2560×1440 stock TAA profile, shaders, cache policy, save, replay, adapter and driver. R4 stays default. Keep [shared work](DX12_NATIVE_PLAN.md#shared-engine-work) independent of the graphics API and split backend commits where practical.

- **Verification.** Use the private root `E:/Build/native-N0-20261213`. Launch only the disposable `GA/bin_x64/xrEngine.exe` under the T3 mutex. The [matched TAA runner](../tools/renderer_research/timing/RUN_R5.md) with `-MatchedTaa -Order 0s` identifies the same inputs. In `ref-clean` the approved clean binary loaded Cordon on the RTX 3090 with native D3D11, FG disabled and exit 0. [legacy.py](../tools/renderer_research/timing/legacy.py) accepted 256 samples from 400 counted PiP frames. The original executable and profile were restored. The content digest matched both before and after. Keep private captures local.
- **Limits.** The owner disabled overlays. RTSS configuration has hooking disabled for the executable. Module sampling still saw the RTSS and NVIDIA capture DLLs. The clean build fixes the replay clock at 10 ms while simulation follows wall time. SWTC restored factor 5 and randomized wind and sun shafts. No image or draw equivalence claimed.
- **Route work in progress.** Claude Sonnet 5.5 added opt-in route telemetry at `e46dd55dc`. Its isolated Release x64 build produced SHA-256 `e1f4f07b0671dc0405e485a3fc977b69a8274a44343e6ca685723fa685f129bf`. The `pilot2` run confirmed R4, 1,599 TAA passes and zero other AA passes. Reject its sector evidence because the actor reported the invalid sentinel throughout. The later clock, sector and readback work requires integrated validation.
- **Next.** Verify actual movement from the save to portal 39, sectors 15 to 4, using the camera sector and the opening in the level data. Repeat the route before assessing A/A tolerances. No phase review yet.

## 13 December 2026 · Before N0

**Paused for compaction and owner approval.** No phase has started. Delivery stands at 0/36 milestones, with 0/8 follow-up milestones. No workers, engine builds, game launches, GPU tests or phase reviews have run for native delivery.

- **Checkout.** Resume in `E:/Programming Projects/OGSR-dx12-native-level` on `dx12-native-level`. Verify the root and `git status -sb` before editing. The original PiP checkout is independent. Research base `20bf821d9` and planning commit `c4099a2c3` are on origin. Keep the public tracker on `dx12-research`.
- **Target.** Deliver the existing Cordon save through normal startup, gameplay, PiP, TAA, UI, reset and shutdown on native D3D12. Phase N8 requires manual play and zero translated draws, D3D11On12 creation or imported R4 images. Keep R4 as default. The yard and compatibility runs are historical controls.
- **Evidence so far.** The planning checks matched the [archived hashes](renderer/evidence/2026-12-13-game-inputs.json) for the candidate save, both replay files, archived TAA profile, stock reticle shader trio and historical executable. The chart check and local dashboard render passed at `c4099a2c3`. R4 repeatability, full content identity and doorway coverage remain unverified.
- **Staffing.** One coordinator and up to three concurrent workers from Claude Sonnet, Claude Haiku, Muse Spark and Muse Ember. Check live availability and quota before dispatch. The [estimate](DX12_NATIVE_PLAN.md#parallel-ai-elapsed-time) is 60–120 elapsed AI hours through N8. Re-estimate after N0, N2 and N5.
- **Operating rules.** Use the [T3 mutex](DX12_NATIVE_PLAN.md#t3-test-mutex) for every game, GPU and foreground test. [Checkpoint and push](DX12_NATIVE_PLAN.md#checkpoint-cadence) each milestone and continue. After every phase, complete independent Neon Medium review, resolve blockers, checkpoint and push, then ask for compaction and pause.
- **Next action after approval.** Pin the [N0 reference](DX12_NATIVE_PLAN.md#n0) from R4 `d023920df` using the disposable install and a fixed TAA profile. Extend the route to verify a doorway crossing and measure repeated R4 runs before setting comparison tolerances. Independent N1 device work and N2 loader analysis can proceed alongside N0 as [planned](DX12_NATIVE_PLAN.md#parallel-work).
