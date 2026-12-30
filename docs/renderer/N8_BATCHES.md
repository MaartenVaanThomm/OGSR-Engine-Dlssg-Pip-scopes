# N8 work plan for a Muse Wonder coordinator

By GPT-6.3 Astra (Codex), 17 December 2026.
**Updated — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**

**Historical — P1–4 completed with limits.** See [preparation checkpoint](checkpoints/N8_PREPARATION_CHECKPOINT_WONDER.md) Keep the [four scored milestones](../DX12_NATIVE_PROGRESS.md#n8--first-native-level) and the [N8 acceptance criteria](../DX12_NATIVE_PLAN.md#n8). Each row below is a separate assignment with a result another person can check. A successful batch earns no milestone credit on its own. Implementation and worker dispatch await owner approval

**N8 M1 · 21 December 2026 · GPT-6.1 Terra (Codex)** — The lead verified [M1](native/N8_M1.md) on `df79b3167` for the frozen OGSR-only and OGSR + GA scope paths only. N8 remains open at 33/36. M2 starts with the service removal and coverage audit. R4 remains the default and the public N7 preview is unchanged.

## First assignment

Use the [preparation handoff](N8_PREPARATION_HANDOFF.md) for the starting revisions, evidence and first response.

Start with **P1 only** (historical). The original P1 read-only branch audit is complete. See [preparation checkpoint](checkpoints/N8_PREPARATION_CHECKPOINT_WONDER.md) for the integration base and P2 brief. The original P1 task: give Wonder the latest checkpoint, this page and the two local branch names. Ask for the proposed base SHA, the exact differences that must survive integration, and the commands that will prove the build came from that tree. Stop before changing branches or running the game

| Pilot | Assignment | Required result |
|---|---|---|
| P1 | Read-only branch audit | At planning time `dx12-native-level` was at `f72ac24ee` and `dx12-n7-interactive` at `6b0fcbb13`. Recheck both tips and the remote. Local history differed by 1 and 30 commits respectively, although the two files touched by the single commit had identical contents at both tips. Account for the OGSR fixes, both launch modes and strict validation. Never merge the Drive distribution workflow into the engine by accident. |
| P2 | Establish the integrated N7 control on the agreed base | Record source and optimized x64 build hashes, CPU results and a short equipped OGSR replay. Check terrain, hands, weapon, UI and actual world presents. Run one known strict failure and prove interactive omission handling cannot turn it green. |
| P3 | Freeze the comparison inputs | Repeat each R4 control before comparing R5. Record data, save, settings, route, camera, sample IDs, dimensions, temporal settings, pass order and existing tolerances. Match OGSR alone for ordinary play and OGSR + GA only for scopes. Never transfer saves or counts between them. |
| P4 | Measure the two outstanding inventories | Produce one row per required render operation and one per legacy service from startup to exit. Include jobs, direct API calls, copies, dispatches and work outside both views. Attribute each to an owner, a test and an open batch. Block an intentionally missing row. |

Use the [installation split](native/N7_INSTALLATIONS.md), [OGSR regression gaps](native/N7_OGSR_BUNKER.md#limits-and-further-tests) and [historical N7 ledger](native/N7_EFFECTS.md#accounting-for-the-n0-calls). The latter includes 10 lens entries, 182 display/scope/post calls and 222 unattributed screen draws. Those counts describe the old fixture. They are leads for P4, never expected counts for a new OGSR session.

## Working rules

* **Wonder coordinates.** Freeze one interface at a time, assign paths, integrate finished commits, operate the test machine and check the evidence. Route implementation and repair work to writers. Keep one current batch and at most one independent measurement task in flight.
* **Use up to three workers.** A owns D3D12 resources and commands. B owns scene data and CPU services. C owns the independent reference, checks and negative tests. When C writes production code, another worker checks it. Start with one writer and one checker. Add the second writer only when the interface is frozen and files are disjoint.
* **Control shared files.** One named writer per batch owns integration in `level_view.h`, `level_live_bridge.h`, `r5_native_live.h`, `r5_native_deferred.h` or device startup. Use separate worktrees and build outputs. Publish the data layout and lifetime tests before dependent writers start. Keep reusable interfaces separate from backend code and share settled contracts with Vulkan.
* **Limit each brief.** Give the base SHA, allowed files, one result, inputs, positive check, deliberate failure and stop condition. Split a row again for each independent pass, service or unresolved family. Return a commit, commands, observed values, evidence paths and remaining risks. Keep large logs out of the coordinator context.
* **Stop on uncertainty.** If the R4 pair disagrees, the expected result is unknown, or the same failure survives a targeted repair, isolate it in a small reproducer. Ask for a design decision or specialist review before widening scope. Never silence warnings, loosen tolerances or count a dropped draw as native.

## M1 · Views, temporal state and final image

Follow the measured [R4 combine order](../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp) during rendering. The rows describe development order. Keep the N7 diagnostic path available during bring-up.

| Batch | Writer and task | Evidence before moving on |
|---|---|---|
| 1A | B defines per-view frame, projection, jitter, history owner, validity and exposure records | CPU sequence tests cover moving frames, missed PiP frames, zoom, cuts, reload and resize. Reject stale generations and swapped view IDs. |
| 1B | A allocates independent targets and histories | Alternate main and PiP across frame slots. Prove no overwrite before retirement and no reuse after invalidation. Poison the other view and check isolation. |
| 1C | B supplies current and previous camera and object transforms. A adds velocity output in a separate change | Compare camera-only, moving rigid, skinned, vegetation and first-person motion independently. Preserve the reference's explicitly unbound PiP velocity where applicable. A swapped previous matrix must fail. |
| 1D | A implements exposure and luminance history | Compare reductions and consecutive scales with R4. Check first frame, rescaling and reset. Reject a stale scale. Record unity when unscaled. |
| 1E | A implements the main temporal resolve | Compare still, pan, disocclusion and camera cut. Reject wrong jitter phase and history reuse after a cut. A short test must warm history first. |
| 1F | A implements the scope view's actual resolve | Match GA scissor, sampling bounds, update cadence and the measured filtering path. Verify zoom out and re-entry. Never assume PiP runs main TAA. |
| 1G | B supplies lens geometry and masks. A composites the lens in a separate change | Check moving zoom, eyecup, reticle, bullets, scope depth and overlap with hands. A wrong mask or double tone map must fail inside the lens. |
| 1H | A ports enabled bloom, blur and remaining post passes, one pass per brief | Compare each input and output before adding the next pass. Trace a changed FP16 highlight through actual filtering and detect an injected clamp. Account for conditional skips. |
| 1I | A completes grading, display mapping and encoding. B reconciles HUD and UI order | Compare scene, lens and UI separately and together. Detect a reordered overlay. Demonstrate independent scene and presentation format selection. Run the [N8 HDR readiness check](../DX12_NATIVE_PLAN.md#n8-temporal-state-and-presentation) in SDR. |

**M1 closes** on both complete paired profiles with moving histories, transitions and intermediate plus final image checks. Carry the independent checks forward to the final executable.

## M2 · Remove D3D11On12 and account for every submission

**M2 was accepted on 24 December 2026.** See the [M2 tracker](N8_M2_TRACKER.md) for evidence and the [M2 plan](N8_M2_PLAN.md) for the sequence. Preserve the separately selectable R4 control.

| Batch | Writer and task | Evidence before moving on |
|---|---|---|
| 2A | C instruments whole-process ownership | Detect a known hybrid launch even with zero imported world frames. Detect an unclassified background submission and a missing shutdown record. Module lists alone are insufficient. |
| 2B | B separates CPU startup and scripting from device creation | Prove game factory, allocator, VM and shader/material metadata initialize before legacy device use. Check [the known allocator dependency](native/NATIVE_ARCHITECTURE.md#legacy-startup-dependency-discovered-by-vulkan) and R4 startup. |
| 2C | B replaces loader dependencies, one resource family at a time | Check geometry, texture, state and shader descriptions against live inputs, including both shader library formats. Detect an unexpected legacy allocation. |
| 2D | A replaces residual GPU services, one caller at a time | Check streams, queries, visibility, background work and deferred lists identified by P4. Compare actual visibility and draw order. Reject a translated call. |
| 2E | A and B complete loading, menus, pause, overlays and UI in separate briefs | Attribute outside-view work. Exercise cold launch, real loading frames, menus, text, cursor, reticle and return to gameplay. Detect a missing widget or blank substitute. |
| 2F | One assigned writer closes each remaining ledger gap | Compare required materials and effects against R4, including terrain, first-person variants and transparent colour. Explain native equivalents with pixel evidence when call counts differ. Reject an omitted required draw. |
| 2G | A cuts over native device creation, presentation, reset and teardown | From process start through exit require zero 11On12 creations, translated draws, imported R4 images and unclassified work. Prove the counters with a failing hybrid control. Check ordinary R4 separately. |
| 2H | A resolves debug diagnostics by message ID and source | Run strict startup and lifecycle checks with the debug layer. Preserve unsuppressed messages and reject a warning injection. Zero errors with warnings still fails. |

**M2 closes** only when both the service trace and coverage ledger pass on the same integrated build. Recheck M1 after cutover. The interactive recovery path may remain useful for diagnosis but cannot excuse missing work.

## M3 · Play and recovery

**M3 was accepted on 28 December 2026.** See the [result and limits](N8_M3.md). By the owner's decision of 24 December, desktop Alt+Tab (3C) and the owner's playtest (3D) moved to the final N8 build in M4. GA zoom, motion and history checks (3B) continue in the separate Gunslinger track. — Claude Opus 5.6

| Batch | Operator and task | Evidence before moving on |
|---|---|---|
| 3A | Wonder runs the full paired OGSR route | Match R4 and R5 through bunker exit, village, interior, moving actors, pickup, equip, switch, fire, knife, HUD and menus. Include the known terrain and restart regressions. Use supplemental segments for uncovered events. |
| 3B | Wonder runs the separate paired GA scope route | Check repeated zoom, motion, lens, reticle, history isolation and return to main. Keep the GA verdict separate. |
| 3C | Wonder tests the window and reload lifecycle | Prove actual desktop Alt+Tab and return, resize in both directions, reload, exit, clean debug run and separate R4 recovery. Check live frames, restored desktop settings, resource generations and fence retirement. Minimize alone is insufficient. |
| 3D | Owner plays the exact candidate | Record the build digest and human verdict. Cover ordinary play and the separate scope check. Record any black frame, missing effect or input failure with the first relevant log event. Keep M3 open until human acceptance. |

## M4 · Delivery and review

**M4 was accepted on 30 December 2026 and N8 is closed.** See the [final record](N8_M4.md). — Claude Opus 5.6

| Batch | Task | Evidence before moving on |
|---|---|---|
| 4A | Freeze and reproduce the candidate | Verify optimized binary, source, package hashes, launch instructions, installation split and clean install. Requalify affected checks and controls after any engine change. |
| 4B | Assemble the evidence | Include commands, paired metrics or images, pass and service ledgers, warning totals, human verdict, SDR/HDR readiness controls, limitations and a combined [private preview](../DX12_NATIVE_PLAN.md#phase-previews). Check the package against the tested binary. |
| 4C | Publish the approved delivery record and request the independent phase review | Follow [checkpoint and review rules](../DX12_NATIVE_PLAN.md#phase-reviews). Use a fresh Gemini 4 Neon Medium reviewer for N8. Route findings back to the responsible batch and recheck fixes. Keep footage and game assets private. |

## Handoff after each batch

Record one short entry with batch ID, base and result SHA, owned paths, build hash where applicable, positive and negative outcomes, evidence folder, open blockers and next brief. Resume from that entry and the relevant row. Update the scored tracker only at the [existing checkpoints](../DX12_NATIVE_PLAN.md#checkpoint-cadence). Stop after independent phase review and checkpoint for owner approval.

Use the [shared T3 lock](../DX12_NATIVE_PLAN.md#t3-test-mutex) separately for each game, GPU or focus test. Keep builds and offline analysis outside it. Use short runs only when they exercise the same state and dependencies. Keep full routes for milestone and final checks. Store large outputs under `V:\BzExcluded\R5-Archive\DX12\<run>`. Verify hashes and replay paths before removing local staging. Keep links out of guarded installs.

Performance parity and the NPC-facing slowdown belong to N9. HDR display output, vendor upscalers and frame generation are outside N8. Report observed performance and remaining limitations without changing the acceptance criteria.
