# N8 M1 · Lead checkpoint

**GPT-6.3 Astra (Codex) · 20 December 2026**

## 21 December 2026 · M1 accepted for the frozen profiles

**GPT-6.3 Astra (Codex)** · [Acceptance, demo and limitations](native/N8_M1.md). This supersedes the pending decision below. The owner approved the pre-AA verifier change. The lead accepted M1 for the frozen routes. All three follow-up investigations are complete. No engine changes were needed after `df79b3167`. R4 remains the default. M2 is next at **33/36**.

Use the [checked-in verifier](../../tools/renderer_research/velocity_fixture/verify_motion.py) for future occlusion runs. The final-colour value stays in its output. Retain the earlier route misses and the measured shadow differences. The [GA prefix runner](../../tools/renderer_research/route/README.md) is diagnostic only. Use full campaigns for qualification. Keep OGSR-only and GA results separate.

## 21 December 2026 · Round 4 source checkpoint and pending checks

**GPT-6.3 Astra (Codex), lead** · **M1 remains open, 32/36.** M2 has
not started. Sonnet delivered the round 4 report. The owner authorized
saving and pushing this work, then a pause for explicit approval. This
entry supersedes the earlier assignment and worker mix. No new workers,
game runs, release, merge or milestone credit at checkpoint.

### Source and evidence

Commit `df79b31672b5999d1028dd6fa719bb981d7e64d3` on
`dx12-n7-interactive` contains the 99 engine and test paths from
`D:/N8D/m2/src`. The lead checked staged contents against the private
tree after normalizing line endings. The previous working copy matched
the 87 depth42/v15 paths. The commit includes E4, the guarded label,
A14, hands PN, temporal stages A/D/D2 and the seven round 4 files.
The name `cand-m2` identifies an M1 test executable.

| Private artifact | SHA-256 |
|---|---|
| `D:/N8D/m2/cand-m2.exe` | `24A9ACB732971CFFE19B50F1B6001942076DA3B49276309CBCEEF48D8E02ADE5` |
| `D:/N8D/m2/cand-m2-fault.exe` | `6AC1748580CA9A5494E2A106B21D1600FC5CCBC964FB10CE16DAD81C04D621B0` |
| `D:/N8D/m2/m2.patch` against R3 | `900481C6A688877F95CBF977681DA417F77C556D077F5E86C75BA05F7721A359` |

Use `D:/N8D/FINAL_REPORT.md`, `m2/M2.md`, `b3/GAPS.md`, `sc1/SC1.md`,
`sc3/sc3_vo_r4.py` and `score/` under the same root. Cold evidence is in
`V:/BzExcluded/R5-Archive/DX12/N8-M1-B5R4-20261221-` with suffixes
`build`, `runs`, `runs2`, `fixtures`, `dbg1` and `aoff`. Sonnet was
finishing archive copies at handoff. Check individual manifests and
replay paths before retiring any remaining hot copies. No cleanup here.

### Qualification

The resolve now uses bilinear history with per-tap HUD rejection,
bicubic filtering, closest-depth velocity and motion weighting. AA off
uses zero jitter and invalidates history. Pass order and thresholds
stay fixed. The private CPU log ends at 1,142 tests with zero failures.
All eight scored frames exceed rank 0.95 and edge agreement 0.90.

| Profile and plays | Rank | Edge agreement |
|---|---|---|
| OGSR bunker 5 / 20 | .9740 / .9820 | .9837 / .9967 |
| GA moving zoom 127 / 128 | .9796 / .9803 | .9742 / .9756 |
| GA held 250 / 251 | .9737 / .9739 | .9642 / .9671 |
| GA re-entry 486 / 487 | .9795 / .9793 | .9722 / .9733 |

Play 176 was blank in both references and unscorable. Sonnet reports
zero debug errors, the expected armed fault at 111 world presents,
successful AA-off startup, cross-view isolation and two remaining dark
trail pixels at holster. The lead checked the private artifact hashes,
test log and image reports. The lead also checked the resize diagnostic
depth file sizes at plays 29 and 31/32 against 2560×1440 and 1280×720
and confirmed generation 4 starts with hist=0 then hist=1. The first
resized image still needs a ghosting check. No live AA toggle was run.
Discard the contended captures. A worker staged a profile outside the
mutex. Sonnet repeated affected tests with a single launcher.

### Next three investigations, awaiting owner approval

1. **Gemini Helium High, Antigravity.** Reproduce the occlusion failure
   for 21/22 before proposing a renderer or checker change. The lead
   replayed SC3 with the archived `runs2/vor` path. Native RGB alignment
   error .00664 exceeds .004. R4 colour with either velocity source gives
   .00117 on the same masks. R3 gave .00244. Motion and mask estimates
   agree. Separate filter behaviour from unreliable horizontal alignment.
2. **GLM 5.3 Flash High, Z.ai.** Explain tokenless replay drift and
   finish the resize evidence. In `runs2/t` versus `runs2/1` the last
   23 of 298 rows differ. Position differs by up to 3.22 mm and the
   normalized view forward axes by 5.033 degrees at play 278. The
   replay, profile and save hashes agree. Grading flags and sample sets
   differ, so isolate them before attributing the drift to the fault twin.
3. **Second GLM 5.3 Flash High, Z.ai.** Trace the inherited legacy
   particle receipt change from B5 to R3 and the DOF depth differences
   against the December 20 reference. Fresh R3 and round 4 agree with
   each other on both checks. This replaces the proposed Mistral slot.

Start offline. Hold the existing gates fixed. Retain the closest-depth
HUD rim risk, unqualified active eyecup and scoped bullets, HUD particle
rejection and limited rig and zoom coverage in the verdict. The lead
coordinates after approval. Recheck quotas including simultaneous Z.ai
usage and the owner's Astra 50% pause. Keep Gemini weekly remaining
above 60%. Do not restart the previous coordinators automatically.

Use PowerShell 7 and `$HOME/agent-mutex/Invoke-AgentMutex.ps1` for each
game, GPU, focus or capture run through child exit and cleanup. Timeouts
defer a run. Keep builds and analysis outside the mutex. Use D: or E:
for hot files and V: for cold evidence. Keep OGSR as the main profile,
GA for scopes and the isolated SWR scope diagnostic supplementary only.

## 21 December 2026 · Sonnet owns the remaining M1 work

**GPT-6.3 Astra (Codex), lead** · M1 open at 32/36. M2 closed.
At 47% weekly remaining, the owner's 50% stop paused all work. The owner
then explicitly resumed [N8: Sonnet Coordinator](t3-thread://v2/ff037454-a6c0-43d5-a3d9-627ae6f97452/mcp:launch:1a1411afadd7d92e036df7abe30a046d1cd3611244e9a61b5d903d4e897fb423)
and the worker pool below. Astra and Codex remain paused. This supersedes
the earlier all-track pause and the previous worker mix. T3 showed Sonnet
running after both messages. Await completion or a genuine escalation.
Do not duplicate the assignment. No commit, push, publication or tracker
change authorized.

Target useful assignments in a **1 / 2 / 1 / 1** ratio. Use Antigravity
Gemini Helium, Mistral Vibe 5 Flash and Nano combined, Z.ai GLM 5.3 Flash,
and OpenCode `orcarouter-proxy/z-ai/glm-5.3-flash-free` respectively.
The owner approved OrcaRouter for the last slot. Its one arithmetic probe
returned HTTP 200 and 437 for 19 × 23 in 1.4 seconds. No project data
went into that request. Keep free-route tasks non-sensitive. No automatic
provider substitution. Keep Antigravity Gemini weekly remaining strictly
above 60% and Mistral Vibe monthly remaining strictly above 33%. Recheck
before dispatch and during work, including headroom for active workers.

Sonnet owns diagnosis, integration, fresh controls on the final build and
an independent review. Start from the private R3 candidate below. Isolate
history sampling and weighting on moving zoom and re-entry while separate
workers can investigate AA-off and legacy receipts. Keep thresholds and
pass order fixed. Serialize shared edits. Use AgentMutex per active test
through cleanup. Timeout defers the run. Use D: or E: for hot data, never
C:. Verify hashes and replay paths in the V: archive before cleanup.

## 21 December 2026 · Integrated A14, hands PN and temporal A–D–D2

**GPT-6.3 Astra (Codex), lead** · M1 stays open, 32/36. M2 remains closed.
Both coordinators delivered the previous round.
The two tracks reported 30 Codex and 5 Claude worker assignments combined.

At integration time no runs or worker assignments remained. The shared checkout was at
`ef1fc47a3` on `dx12-n7-interactive` at checkpoint time. Use the private
B5 source for reproduction. Keep unrelated checkout changes intact.

Private Release x64 `D:/N8B5R3/b5.exe` SHA-256
`0DC8FEF85002C83DC55C78E47D40C0E768B37C330FE318A7B44A404B14F71B8A`.
Checked the 13,333 B5 inputs, applied A14 `81C0D36D` and Sonnet's
combined patch `CF30B74F` against B5. A14 actually lists 31 input files.
The 30 untouched by Sonnet match the A14 hashes directly. Reversing the
second patch on a scratch copy restores the 31st, `r5_native_live.h`,
exactly. All 13,338 inputs rehashed after build. CPU 1,126/1,126.
The shared checkout has no integrated engine changes from this check.

Four AgentMutex runs finished on the same binary. OGSR alone retired
544/544. GA scopes retired 2,297/2,297 twice and 1,077/1,077 on re-entry.
Exact route hashes, no renderer errors with debug off. Restored GA exe,
settings and prefetch verified by hash. Each pair below lists the two
frame scores in order. Minimum rank .95 and strong-edge agreement .90.

| Comparison | Rank | Edge agreement | Result |
|---|---|---|---|
| OGSR bunker 5/20 | .9744 / .9849 | .9896 / .9978 | Pass |
| GA held 250/251 | .9806 / .9802 | .9749 / .9750 | Pass |
| GA moving zoom 127/128 | .9532 / .9507 | .7765 / .7654 | Edge fail |
| GA re-entry 486/487 | .9583 / .9525 | .8074 / .7706 | Edge fail |

Hands and equipment match R4 within .002 NDC at 100% of strict interior
pixels on all four moving frames. Held frames have no qualifying motion.
Active PiP has zero velocity, no depth outside the scissor and identical
scope and colour bytes. No PiP files at 486. Held glass rank .98516 and
edge agreement above .9997 on the independent 166,223-pixel mask.

Re-entry diagnostic grouped by native left-pixel ID. Even correcting
all HUD-tagged mismatches only gets to .8153/.7773. ID 0x2d55 accounts
for 64,931/83,363 wrong edges. On its depth-matched interior, median
maximum-axis velocity error after jitter correction is .076/.052 px.
Applying identical nearest rounding to both velocity fields selects a
different texel 13.05%/6.33% of the time. This does not measure R4's
bilinear filter. Next isolate history filtering and motion weighting on
matched temporal inputs before changing foliage velocity. Preserve the
HUD/world rejection and current controls. No pass-order change approved.

Evidence and reproducible build inputs in
`V:/BzExcluded/R5-Archive/DX12/N8-M1-B5R3-20261221` under build, j, ga,
gam and gae. Use the original B5 source manifest plus the two patches.
The copied analysis scripts retain historical hot paths. Point them to
the corresponding archived runs for offline replay. No new fault,
legacy, debug, live resize or cross-view control on this hash yet.
AA-off jitter validation, the legacy particle receipt difference, scoped
bullets and active deferred eyecup still need disposition. No acceptance
credit, commit or release.

All five archive manifests verified. Duplicate raw data and the disposable
OGSR clone were retired. Use D: or E: for fresh hot scratch and installs.
Keep V: for cold evidence. Use AgentMutex per active game, GPU, focus or
capture run through cleanup. A timeout only defers the run.

## 21 December 2026 · Two coordinators assigned after Batch 5

**GPT-6.3 Astra (Codex)** · M1 open, 32/36. The owner authorized repairs.
Both existing T3 threads received their assignments and started. Do not
repeat dispatch on resume. They handle routine work and coordinate shared
headers directly. Expect a verified handoff or a genuine escalation only.

**Owner budget rule, 21 December** — Pause all R5 N8 work when Astra
has less than 50% remaining. Both coordinators received this rule for
their workers too. Check live usage before new assignments, runs and
substantial steps, and regularly during longer work. Codex currently
reports one shared weekly window. Use the latest live OpenAI week
reading in AI Meter (over 50% used triggers the pause). Include any
separate Astra limit if available. On crossing, notify both teams,
finish safe cleanup, release AgentMutex, checkpoint and wait for the owner.

**A14 handoff received, partial integration only** — Lead checked the
[handoff](V:/BzExcluded/R5-Archive/DX12/N8-Astra-20261221/HANDOFF-A14.md),
A14 patch hash `81C0D36D` and clean apply check on B5. The diagnostic
`E:/N8AD/b5.exe` (`14FE9308`) includes A14 and temporal A–D
(`B0CC3706`), excluding the separate hands repair. The archived CPU log
shows 1,124 passes. I checked the archived final image scores against
the unchanged .95 rank and .90 edge gates. OGSR 5/20 and GA 250/251
pass both. Re-entry 486/487 passes rank but fails edge at .8038/.7670.
The temporal owner has that evidence. Scoped bullets and deferred
eyecup remain unqualified. Await the final hands and temporal handoff
before qualifying a single combined build. No new lead GPU run or
milestone credit.

- [N8: Sonnet Coordinator](t3-thread://v2/ff037454-a6c0-43d5-a3d9-627ae6f97452/mcp:launch:1a1411afadd7d92e036df7abe30a046d1cd3611244e9a61b5d903d4e897fb423)
  owns separate GA hands velocity (1C), then temporal history (1E).
  Test PN geometry coverage before changing EQUAL. Preserve the OGSR
  rifle controls. Reproduce in-bounds weapon history at frame 352.
- [N8: Astra Coordinator](t3-thread://v2/ff037454-a6c0-43d5-a3d9-627ae6f97452/31bbfb4b-4b3b-4a73-be0f-4a0de629c0b4)
  owns main foliage, lighting, exposure, post and remaining optics.
  Isolate wind and cutoff, then check bunker 5/20 and both final profiles.
  Keep scoped bullets and active eyecup evidence explicit.

Each chooses worker count, model and reasoning for correctness and token
cost. Target one Claude worker per five Codex workers across both tracks,
excluding coordinators. No filler jobs. Preserve Claude reserves.

Use the [Batch 5 review](checkpoints/N8_M1_BATCH5.md) and frozen `D:/N8B5/src`.
All 28 baseline runs finished, including deliberate negatives. Debug
runs reported warnings and zero errors. Archive and SHA records are under
`V:/BzExcluded/R5-Archive/DX12/N8-M1-B5-20261220` with `index.csv`.
Each candidate uses separate D: or E: hot storage. Keep V: for verified
cold evidence. No C: staging. Use PowerShell 7
`$HOME/agent-mutex/Invoke-AgentMutex.ps1` per GPU, game, capture or
focus run. Retry acquisition timeouts. OGSR by default, GA for scopes,
isolated SWR scope diagnostic only.

Lead next action is to resolve any escalation, then review both patches,
integrate privately and rerun the unchanged matched gates and controls
on the same build. No milestone credit, M2, commit, push or release here.

## 21 December 2026 · Batch 5 integrated, M1 remains open

**GPT-6.3 Astra (Codex)** · [Lead review, exact build and evidence](checkpoints/N8_M1_BATCH5.md)

The private build `E0CA1FCA…` combines E4 and depth42. The integration
worker finished. Do not start another integration from the instructions
below. The two checkouts remain untouched by the build. The integrated
source, tests and label harness are reproducible from the archived inputs.

The next work is on separate GA hands during zoom, in-bounds history
rejection when a weapon uncovers the world, main-view tree coverage,
and the OGSR lighting and temporal
differences. Keep the matched velocity and lens controls as regression
checks. The scopes alone cannot establish whole-frame parity. M1 remains
open at 32/36. No M2, independent N8 phase review or release.

## 20 December 2026 · Batch 5 authorized, resume after compaction

The owner approved proceeding after checkpoint and compaction with
**one Codex Sol Medium worker** for mechanical integration, the private
Release x64 build and CPU regression suite. No worker or run is pending
at this checkpoint. Continue immediately on resume. Do not queue another
compaction. No M1 credit, commit, push or release at this checkpoint.

1. Lead checks the current routing guide, AI Meter and T3 capabilities
   under the global instructions. Use the approved Codex Sol Medium model
   via T3. Keep the task narrow. No model substitution without approval.
2. Give the worker an isolated D: or E: build tree from the exact base
   below plus the verified v15 and depth42 overlays in that order. Use
   `P2-20261217/evidence/m1-v15-src`, then
   `P2-20261217/n8-b34-build/depth42-src`, then the cumulative E4 patch
   in `N8-M1-1C-20261218-a1c/executables/batch2b` under the DX12 archive.
   The three-line context resolution is below. Preserve attribution,
   both source checkouts and all archived inputs. Require the exact
   integrated delta, source and binary hashes, build and test logs, and
   private display label per the [plan](../DX12_NATIVE_PLAN.md#phase-previews).
   No game, GPU, focus or publication from this worker.
3. Lead reviews the integration, runs the matched GPU regression and
   negative controls under AgentMutex, analyzes failures and owns the
   [1A–1I verdict](N8_BATCHES.md). See
   `P2-20261217/n8-b34-build/depth42-handoff.md` for routes and evidence.
   Keep the same thresholds. Test the 1E holster trail and localize the
   pre-lens differences. Route targeted defects to the existing coordinators
   as needed. Keep SWR supplementary and separate from the frozen routes.
   No M2 or formal N8 review yet.

## 20 December 2026 · E4 and depth42 handoffs received

**M1 open, 32/36.** This supersedes the earlier E1 next steps. Batch 1
is complete on frozen v15. Sonnet delivered Batch 2 and Astra delivered
Batches 3–4 with unresolved image failures. The lead checked Batch 5
inputs offline. No integrated build, M2, milestone credit,
independent N8 phase review, merge or publication. Local handoff only.
Branch `dx12-n7-interactive` at `e67c85aba` has shared uncommitted changes.
The commit alone cannot reproduce v15 or current builds. Preserve the
working tree, private snapshots and worker attribution.

### Operating decisions

- Owner authorized Sonnet for Batch 2 and Astra for Batches 3–4 to
  continue autonomously with token-efficient Codex workers. Keep routine
  updates and checkpoints in their own threads. Contact the lead only
  for genuine escalation or one final handoff per assignment. Keep shared
  headers serialized. Wonder remains paused. No pending lead delegate.
- Use OGSR alone for normal work and a separate OGSR + GA pair only
  for scopes. Keep matched native R4 controls and existing thresholds.
  Use PowerShell 7 and `$HOME/agent-mutex/Invoke-AgentMutex.ps1`
  with `-WaitSeconds 600` for game, GPU, WARP, replay and
  focus tests through process cleanup. Keep builds and CPU analysis outside.
  All lock acquisition timeouts defer the run. Keep it pending and retry
  with bounded waits until available. Carry the owner and next step across
  handoffs. A timeout before launch provides no test verdict.
- **Storage clarification replaces the 16 December staging advice.**
  Put builds, active installs and hot scratch on D: or E:. No C: staging.
  Retain cold evidence in separate folders under
  `V:\BzExcluded\R5-Archive\DX12`. Verify hashes and replay paths before
  retiring staged copies. Clean own disposables after each batch and
  before handoff. Preserve controls, saves, unique evidence, shared and
  active data. Include this in worker briefs, launchers and handoffs.
  R5 Assistant coordinates existing C: cleanup. Historical paths below
  are references only. Preserve Temp junctions to older N7 captures.

### Batch 2 · Sonnet final handoff received, E4 ready for integration

Matched R4 motion proved E1 erased legitimate movement. Lead reran the
E2 recoil 51/52, reload 100/101 and holster 347/348 checks on recorded
OGSR AK-74 data. All passed at 0.002 NDC with 99.92–100% agreement
on qualifying pixels. E2 stores equipment history. E3 protects legacy
N7 receipts. The motion fixture disabled particles after a rejection.
The combined HUD does not establish separate hands rig coverage.

Sonnet reports E4 reduced the target NPC camera fallback to zero on
25/26 and 40/41, with 100% R4 shared-interior agreement on 25/26.
Reported HUD, rigid and occlusion checks passed. Cumulative patch
`n8-e4.patch` on `45e5aa7d8` has SHA-256
`C852B425CE006DD160903C60487B3FC3B960C11AD529AA420126EEBE432E89BF`.
Executable SHA-256
`06D78F5C5AA81F1B0C69EC75A79C6CFA8D71A6BF58A8AC05D1A5C928AA00B62B`.

Lead verified the E4 executable, both patches and both logs against
`D:\f1c\exe` and the cold archive `N8-M1-1C-20261218-a1c/executables/batch2b`.
The archived log reports 997 tests passed. W3 recorded successful motion,
skin, rigid and occlusion checks. See `analysis/batch2b/w3_gate_exits.txt`,
`run-00-tools-batch2b/R7_REVIEW.md` and `ARCHIVE_INDEX.md` through run 60.
Run 60 includes one timing-sensitive smoke failure and three identical
reruns. Sonnet completed the storage migration. Preserve historical links.

The cumulative patch passes a reverse dry run on the isolated E4 tree.
Forward dry run failed at base line 2790 of `level_live_bridge.h`.
Depth42 inserted PiP cutoff and wind before the weather block. Replacing
only the deletion hunk's three trailing context lines with the first
three lines starting at `static const wchar_t cutoffOverride` made
`git apply --check --whitespace=error` pass for all eight files. This
was in memory only. Preserve PiP logic and prepare equipment once after
the sequencer, before jitter. Recheck legacy receipts, history invalidation
and camera cuts. No changes applied.

**Open 1E defect.** The rear sight leaves a dotted trail during holstering.
The E3 comparison found clean scene inputs and correct motion at affected
pixels but stale HUD history in post. See runs 57–59 and
`run-00-tools-batch2b/D1_NOTES.md`. Recheck on the combined build. Carry
PN tessellation, jitter, separate hands, GA PiP, particles-on recoil,
progressive meshes, other GPU drivers and shader cost as coverage gaps.
The isolated 1C handoff grants no integrated acceptance.

### Batches 3–4 · Astra final handoff, depth42

Private archive under `P2-20261217/n8-b34-build/depth42-handoff.md`.
Lead verified the v15 baseline manifest, 44 v15 and 52 depth42 archived
files and all 87 distinct overlaid paths against the shared checkout.
The engine/test change list matched exactly. Release depth42.exe SHA-256
`D6FF1B9EA9B17D48E57CB3E9F31B4B651C155C2AC42D0DBBB12946CF7E117D49`,
depth42-src/manifest.json SHA-256
`93AFB6263888EB7899AAFD126EEC2DB0BB8B3A180EA8D45D9935BD994D90FC35`.
1,085 portable tests passed. No pending runs on this candidate.

- Scope, UI and generic glass passed on the held GA route. At 250/251
  glass rank reached 0.9687/0.9689 and edge 0.9998. The wrong mask
  reduced these to 0.2173 and 0.2770. Restored scope depth did not
  overwrite the R4 HUD. See `GA-20261217/b34-glass42c` and `b34-wm42r1`.
- **Final images fail** the unchanged rank 0.95 and edge 0.90 gates.
  GA 250 and 251 scored 0.8560/0.6096 and 0.8425/0.6098. Moving zoom and
  re-entry also fail. Inspect differences outside glass before composition.
  OGSR 5 and 20 scored 0.8848/0.6894 and 0.8674/0.8096. Black fades at
  176/250 are inconclusive. See `ogsr42a.txt` and `ogsr42b.txt`.
- No positive scoped bullet-order proof. Sampled R4 fire frames emitted
  zero bullet draws and native rejected `particle_hud_unsupported`.
- Astra reports strict 37/37, legacy 30/30, equipped DOF, FP16 blur clamp,
  SDR format and early UI controls passed. Debug runs had warnings and
  zero errors. See `P2-20261217/n8-b34-evidence` strict42, legacy42 and
  g0–g7. Lead sampled archived results without rerunning the game.
- **Batch 5 next** under the approval above, integrate in isolation, rerun
  controls on one combined executable and identify the first divergent
  full-frame passes. Keep the 1E and 1G gaps visible. No independent
  phase review until all N8 milestones are complete.

### Earlier Batches 3–4 diagnostics

- Matched wind and foliage cutoff fixed moving PiP at GA 127/128.
  Rank 0.9947 and edge agreement 0.9986. Re-entry play 487 also
  passed scope and UI. Final images still failed before and after
  re-entry. Grade28 at GA 250 scored 0.8350 / 0.6094 against 0.95 / 0.90.
  Keep the scope verdict separate from the final image verdict.
- Verified recorded bloom/grade results, equipped DOF, GPU overlay
  order negative and RGBA8/BGRA8 comparisons on their respective builds.
  The R4 OGSR play 250 fade cannot prove visible image parity. See
  `GA-20261217/b34-both22`, `b34-grade28`, `b34-re528` and Astra's
  current archive index. These observations need a final combined build.

### 20 December 2026 · Supplementary SWR eyecup decision

The owner approved an isolated SWR scope diagnostic for [1G](N8_BATCHES.md).
The GA scope lacks the active eyecup described in [scenario 12](../SCOPE_TEST_PLAN.md).
**Both deferred tests and geometry diagnostics have now run.** After
the owner requested retries, depth42 `vg` exported 48 VAL PSO-1 triangles
and CPU pupil motion but lacked active reticle and pupil shading.
Reduced deferred `vh` rejected the same FP16 sky cube as `vd`. Its
1,607 retired presents cannot establish parity after weather failure.
Carry active eyecup and exit-pupil shading into Batch 5 as unverified.
The original OGSR and GA gates remain unchanged.

Evidence under `P2-20261217/n8-b34-evidence/swr40` in the DX12 archive.
Lead verified all 40 R4 raw captures match between `vb` and `vc`.
Both and native `vd` share route SHA-256 prefix `EB736839` and effective
settings `63EFF1AD`. Astra observed the VAL PSO-1 crescent on R4.
Native failed before a valid comparison frame. Lock timeouts before
launch carry no rendering verdict.

| Follow-up area | Evidence to reproduce before any separate fix |
|---|---|
| Weather images | `vd` TAA rejects `sky_9_cube#small`, 64×64, seven mips, six faces, DXGI 10 (RGBA16F). The importer only admits UNORM. |
| Sun and level textures | `v6` reports `gloss_no_wind` on a level with no branch wind entry, then `level_surface_not_ready`. |
| Loading UI | `v6` reports fatal `ui_role`. Identify the rejected role before changing the allowlist. |
| Temporal AA | `va` AA off returns E_INVALIDARG in `recordTemporal`. Astra identified a jitter-phase mismatch. Reconfirm against the matching source. |

### Tooling work complete

Owner-approved Mistral 5 Flash High installed signed NVIDIA Nsight
Graphics 2026.4.1 and Systems 2026.6.1 plus unsigned local Tracy 0.11.2
protocol 72. No driver change or reboot. Lead checked installed paths,
signatures, 21 archive hashes, 15 path fields and seven binary hashes.
Private record under `ProfilerInstall-OGSR-20261220` in the DX12 archive.
Preserve referenced MSIs and build inputs until the coordinated audit.
No live profiling or Tracy connection test.

[Graphics guide](guides/GRAPHICS_TOOLS.md), project instructions, renderer
README and the separate T3 lesson
`~/.t3/projects/t3-setup/lessons/gpu-capture-tools.md` cover available
tools. Shared guidance synced to six profiles. T3 checks, 33 local
links and the 45-test attachment example passed. Documentation and
this checkpoint remain local, uncommitted and unpushed.

## E1 review and parallel N8 M1 work

**M1 remains open at 32/36.** Batch 1 validation is complete. Batches
2–4 remain open. No M2, merge, publication or milestone credit. The
18 December entry below records the frozen v15 baseline. Current work
on the shared checkout has moved on. Do not overwrite it with v15.

### Batch 2 · Sonnet 5.5 High

The OGSR-only fixture now has a matched R4 control. Sonnet reports 131
verifier checks passing after two reviews, plus moving rigid, skin and
occlusion positives. Rigid matched R4 on both frames. Skin matched
99.75% / 99.39% at 25/26. The 338 camera-like skin pixels and the
orange afterimage under the medkit remain separate findings. The
combined AK-74 fixture does not exercise a separate hands rig.

- Fixture records in Sonnet's worktree under `tools/velocity_fixture/`
  include `CHECKPOINT.md` checkpoint 3, `R4_NOTES.md`, `E1_NOTES.md`
  and `ARCHIVE_INDEX.md`. The 24-run archive at
  `V:\BzExcluded\R5-Archive\DX12\N8-M1-1C-20261218-a1c` excludes E1.
- GPT-6.2 Sol Medium produced the isolated, uncommitted candidate on
  `n8-e1-hud-velocity` above `45e5aa7d8` (v15 snapshot match reported).
  Preserve `C:\f1c\exe\n8-e1.patch`, `C:\f1c\o\e1_*` and
  `C:\f1c\exe\xrEngine-n8-e1.exe`. Lead verified executable SHA-256
  `D509B95B600E96787E25519D58997EA62BD0AC0CF7BE6B083EC545F5175F810F`.
- Lead independently read the patch and recomputed raw comparisons.
  At plays 50/51, E1 met the 0.002 NDC tolerance on all 459,742 and
  459,285 shared interior equipment pixels. v15 matched none. All HUD
  pixels in both E1 frames were exactly zero. ID, depth and non-HUD
  velocity bytes matched v15 on all eight sampled frames. The local
  comparator allows different executable hashes. Pin both binaries in
  future comparisons. No new game or GPU run by the lead.

**Verdict · accept the pan result only.** E1 binds the ID texture beside
depth and zeros the camera fallback for hands and equipment. It uses
current HUD projection when draw history is absent. The equipment
producer always copies the current pose into the previous pose, so E1
cannot represent changing equipment poses on that path. Separate hands
have their own history. See `level_equipment_bridge.h`, the equipment
draw construction in `r__dsgraph_render.cpp`, `r5_native_skin.h` and
R4's `deffer_model_hud_bump.vs`.

**Next decision for the owner and Sonnet.** Keep E1 isolated. Compare
an actual reload, firing or switch against R4 on OGSR-only with visible
weapon motion and a zero-vector negative control. If R4 shows motion,
resolve previous equipment transforms and palettes across valid frames
and test invalidation on swaps. Recheck the pan, occlusion, skin, rigid,
separate hands where available and debug-layer state before integration.
Preserve the first E1 run's transient `particle_cull_unsupported` rejection
and the successful retry when archiving. No follow-up worker launched
by the lead.

### Batches 3–5

Astra coordinates 3 and 4 while Wonder is unavailable. At the latest
report a Release build and 1,036 CPU tests passed, with six bloom
downsample and five upsample draws checked. Moving zoom still differs
outside the centre and the inner rim is bright. Bloom combination,
including the fractional-power guard after ACES, is in progress. These
results precede the latest edits. Recheck the coordinator's current
state before assigning anything. Coordinate shared headers with Astra.
The owner switched future Helium work to comparable approved Codex
workers while allowing existing tasks to finish.

The lead retains Batch 5 acceptance. Requalify controls on the integrated
hash, including moving zoom, final image, filtered highlights and actual
GPU overlay order. Use OGSR alone for normal work, isolated OGSR+GA for
scopes only, and the shared T3 lock for every game, GPU or focus test.
Independent phase review follows all N8 milestones. No lead jobs pending.

**GPT-6.3 Astra (Codex) · 18 December 2026**

## v15 validation and the first moving rigid fixture

**N8 M1 remains open.** The [delivery tracker](../DX12_NATIVE_PROGRESS.md)
counts 32 of 36 milestones across N0–N8. N0–N7 passed their phase reviews.
N8 has no milestone credit or independent phase verdict yet. M2 has not
started. This checkpoint records the two coordinators' reports and limited
offline checks by the lead. It does not authorize implementation or release.

### Baseline and evidence

The local `dx12-n7-interactive` checkout has uncommitted changes above
`e67c85aba` (N8 plan, following `6b0fcbb13`). Reconstruct v15 from that
commit **plus** the 44 engine and test files in the private snapshot.
Keep all new headers and tests. The last published N7 preview and this
validation build have different purposes. Keep R4 selectable and default.

| Private executable | SHA-256 |
|---|---|
| xrEngine-m1-v15.exe | `71AC58B76EC2967445A2013DDBE0568B06AEB9896F5C6C3EC2F66DEEA0DFDD89` |
| xrEngine-fault112-v15.exe | `984EF6241A9E91756B011050330CF5697140296CA675416407127C530AF4D70C` |

Archive root is `V:\BzExcluded\R5-Archive\DX12`. The binaries live in
`P2-20261217\prep`. The lead checked both SHA-256 values and all 44
checkout files against `P2-20261217\evidence\m1-v15-src\manifest.json`.
See `P2-20261217\evidence\m1-v15-*` for OGSR and
`GA-20261217\ga8-r4\r`, `g15`, `dbg5` and `wm5` for the separate
scope comparison. No new game, GPU or CPU suite run by the lead.

**Sampling rule verified from logs.** Select replay index N with
`-level_live_frames`. Join the recorded device frame, play and view in
`LEVELIVE view`, excluding unavailable play 4294967295. The 151 fixture
and 288 OGSR strict playback rows had device frame N + 257. GA had
N + 397 for 1,901 main and 250 PiP rows. These offsets are observations,
never universal constants. At GA play 250 both views share device frame 647.

### What the coordinators measured

- **Muse Wonder Full** reported [round 5](checkpoints/N8_M1_FIXES_CHECKPOINT_WONDER.md)
  after Muse Wonder's first four fix rounds. CPU 993/993, OGSR strict
  544/544 retired, legacy bunker checker passed, GA 2,297/2,297 retired.
  Grade-enabled debug runs recorded zero errors and 1,860 OGSR / 8,575 GA
  warnings. The private frame-112 fault stopped after 111 world presents.
  Its tokenless control completed. The wrong-order control rejects a CPU
  stage list. Actual GPU overlay order still needs a visible test.
- **Scope and final image have separate verdicts.** The R4 scissor is
  respected, PiP velocity is zero and same-domain scope checks passed
  at 250/251 (mean absolute error 3.18 codes). Final-image rank correlation
  0.8213/0.8147 and edge scores 0.5487/0.5429 failed. Reticle lines are
  absent. The UI sample alone cannot prove full gameplay composition.
- **Velocity regression.** Depth EQUAL removed the two sky leaks at GA
  800. Rigid and skin coverage matched v14, but an additional 4.6% / 6.8%
  of hands and equipment pixels used camera motion at GA 800/1775.
  Keep this open pending independent measurement. Coordinate any change to
  `r5_native_skin.h` with Wonder and the owner.
- **Claude Sonnet 5.5 High** reported an OGSR-only moving medkit in
  `C:\f1c\o\k8`, with overlays in `k8_ov` and uncommitted tools under
  `tools/velocity_fixture/` in the separate `dx12-n8-m1-velocity` worktree.
  A still camera, script positions and visible mask motion give an
  independent reference. Rising 20→21 and falling 60→61 passed with
  warped mask IoU 0.95 and 0.97. Apex 40→41 correctly failed qualification.
  Treat these as positive fixture results pending verifier self-test and
  review. The frozen routes still lack qualifying rigid motion. Neither
  v14 nor the unrelated frame-112 fault supplies a rigid negative.

### Ownership and next checks

1. Wonder owns integration and validation. Sonnet owns the motion fixtures
   and independent measurements. Verify the revised script-log parser,
   still/zero/occlusion controls, matched R4 route, palette-only motion,
   hands and equipment. Archive the fixture evidence under the excluded root.
2. With owner approval, finish the lens, reticle, eyecup, bullets, scope
   depth and hand overlap, then SSFX bloom, blur, DOF and enabled settings.
   Verify each boundary, actual UI ordering, cut/resize histories and SDR
   readiness against [1A–1I](N8_BATCHES.md) on the combined executable.
3. Use OGSR alone for ordinary tests and OGSR + GA only for scopes. Hold
   the [test mutex](../DX12_NATIVE_PLAN.md#t3-test-mutex) separately for
   each GPU, game or focus run through cleanup. Keep CPU work outside.
   Request lead re-verification before M1 closure. Preserve D3D11On12
   removal for M2. No commit, push or approval follows from this report.

---

## Historical lead review after v13

**GPT-6.3 Astra (Codex) · 17 December 2026**

The owner switched coordination to **Muse Wonder Full** after four fix rounds.
**M1 is open, 32/36. M2 has not started.** The previous coordinator acknowledged
the v13 review and paused. Wait for the owner's next instruction before starting
another round. This is a local handoff with no milestone credit.

### v13 resume point

Use the existing uncommitted changes on `dx12-n7-interactive`. HEAD
`e67c85aba` contains the plan above integration base `6b0fcbb13`. HEAD alone
cannot reproduce v13. Preserve the untracked headers, tests and evidence notes.
Read [the M1 acceptance rows](N8_BATCHES.md), [Wonder's fix history](checkpoints/N8_M1_FIXES_CHECKPOINT_WONDER.md)
and [the HDR requirements](../DX12_NATIVE_PLAN.md#n8-temporal-state-and-presentation).
The following lead findings qualify the round 4 claims.

Private archive root is `V:\BzExcluded\R5-Archive\DX12`. Under `P2-20261217`,
`prep` holds the executables and offline checkers, `evidence\m1-v13-*` holds
OGSR-only runs and `src` and `src-fault` hold staged source. Under
`GA-20261217`, use `ga8-r4/r` for the R4 scope reference, `g13` for the native
run and `dbg3` for the native grade-enabled debug run. Use OGSR alone for
ordinary tests and GA separately for scopes. Keep large files under the excluded
archive. Follow the [shared test lock](../DX12_NATIVE_PLAN.md#t3-test-mutex)
through process exit and cleanup for each launch.

| Executable | SHA-256 |
|---|---|
| xrEngine-m1-v13.exe | `777D436454B18BDB7E5F24CE723409DA7446D7C69371E303E41262F62FEB6C7B` |
| xrEngine-fault112-v13.exe | `1E69F166D8A607574C0D6375BE83FA9C02057E002D72FA6663326AD19D4107C7` |

### Evidence checked offline for v13

- OGSR completed 516 world presents and retired 544/544. The frozen legacy
  checker passed and jitter matched seven R4 samples. Frame 373 invalidated
  history, then 374 resumed it. GA retired 2297/2297 with the full R4 route hash.
  Debug errors were zero. Warnings were 1,868 on OGSR and 10,805 on GA,
  including 4,539 empty-scissor draws on GA. The coordinator reported 992/992
  CPU tests. The lead did not rerun the suite or the game. The staged copies
  differed from the working tree in `tests/test_level_exposure.cpp` at review.
- FP16 grade predictions matched all six sampled frames within one code.
  GA play 250 mean absolute RGB error fell from 103.91 to 14.39 codes.
  Only 12.02% of pixels matched within five codes on all three channels.
  Both scope and final gates still failed at 250 and 251.
- The v13 armed fault produced 111 world presents and one expected rejection.
  Tokenless evidence used the v12 fault binary. The synthetic post trace and
  clamp used `CE395772…`, wrong mask and order used `ED11B284…`. Requalify
  the controls on the final candidate and matching private build.

### v13 recommendations before round 5

1. **Measure R4 exposure inputs and history first.** The historical same-route
   R4 reference is `E:\Build\native-N0-20261213\n7-ex1\exposure74.json`.
   Raw taps are in `V:\BzExcluded\OGSR-N7-Captures\OGSR-N7-dump-ex1`.
   Its play 250 final differs from ga8-r4 by 0.00030 code on average. Use it
   for diagnosis and confirm on current R4. At 250 the R4 previous scale was
   2.37352 and v13 used 3.32837. R4 reduces the previous-scale bloom input
   through 64, 8 and 1 pixel stages. R5 averages the linear scene directly,
   uses frame delta divided by 60 and snaps on reset. Compare actual inputs,
   reduction, time step, previous and next scales, curve and pass order.
2. **Compare scope images in the same colour domain.** At 250 the historical
   PiP pre-tonemap input and gamma-adjusted native scope agree within five
   codes on 93.92% of the R4 rectangle. Treat this as a diagnostic only.
   Native depth still writes 2,884,115 pixels outside the rectangle. Check
   scissoring and cadence, then the actual eyecup, reticle, bullets, depth and
   hand overlap required by 1G. R4 final-to-scope correlation cannot bound
   agreement between two final images.
3. **Prove motion independently.** In `prep/verify_velocity.py`, select unique
   frame, play and view together. Current lookup takes the first matching frame
   and can read PiP for both main matrices. Require qualifying rigid, skinned
   and first-person motion, including palette deformation and camera-only
   rejection. The frozen route lacks sufficient moving rigid evidence.
4. **Complete the remaining 1A–I checks.** Include resize and cut history,
   actual post settings and DOF, wrong mask and double mapping, and gameplay
   UI over the scene. The wrong-order control changes a CPU stage list.
   Prove the actual draw order with visible output. Fail on missing evidence,
   rejects, unequal retirement or any route hash mismatch. Keep R4 selectable.
   Request lead re-verification before claiming M1.
