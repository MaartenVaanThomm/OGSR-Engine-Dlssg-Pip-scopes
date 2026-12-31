# Native Vulkan checkpoints

**Author — GPT-6.3 Astra (Codex, high reasoning)** · 13 December 2026

[Handoff](VULKAN_NATIVE_HANDOFF.md) · [Plan and review rules](VULKAN_REAL_LEVELS_PLAN.md#milestones-and-phase-reviews) · [Checklist](VULKAN_NATIVE_PROGRESS.md) · [Live tracker](https://murzinio.github.io/ogsr-vulkan-research/#native)

Keep entries in chronological order. Resume from the last entry. Each milestone gets a checkpoint, commit and push. A reviewed phase gets a separate checkpoint, commit, push and compaction request.

## Entry format

- Date, author and model, phase, milestone number or phase review, status and counts.
- Base and tested revisions, imported DX12 SHAs, relevant files, choices and constraints. Identify the tested tree or binary digest if the checkpoint travels in the same commit.
- Commands, inputs, positive and negative results, compact evidence links, failed cases and untested scope. Keep private captures local.
- For a phase review, include the Neon Medium verdict, reviewed SHA, findings and resolutions, rechecks and residual risks.
- Exact next action, prerequisites, blockers and any local state needed after compaction. Report the resulting push SHA and Pages verification in the thread.

## 13 December 2026 · Before Vulkan N0

**GPT-6.3 Astra (Codex, high reasoning)** · Waiting for reviewed DX12 N3. Native delivery **0/36**, follow-up **0/8**. No Vulkan phase has started. No phase review or compaction is due for planning.

- **Branch.** `vulkan-native` on `origin`, based on research handoff `3508937b6`. The two-view tracker was introduced at `c918f5d0a`. The planning changes build on `4d76b8626`, which added live refresh. Preserve the archived 27/32 research result and keep R4 as default.
- **DX12 snapshot.** The [pushed checkpoint at fc50163f8](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/fc50163f878fd42a638969e1e123b78b174603b7/docs/DX12_NATIVE_CHECKPOINT.md) records N0.2. Four R4 runs crossed Cordon portal 39 from sector 15 to 4. The ordinary pair diverged by up to 25.71 mm in camera position. Instrumented runs crossed one frame apart and differed in submission order. These runs support route discovery only. They cannot establish image tolerances.
- **Decisions.** Reuse reviewed CPU-side work by source revision and validate it here. Keep Vulkan submission and presentation independent. Read the [mutex rules](VULKAN_REAL_LEVELS_PLAN.md#t3-test-mutex) before any test. Use a fresh independent Neon Medium review after all four milestones of each phase.
- **Verification scope.** PowerShell snippets parsed successfully. Document targets and anchors resolved locally. Chart validation and the dashboard dry run passed with 19 phases and unchanged scores. No engine build, game, GPU run, worker dispatch or DX12 code import for this checkpoint.
- **Resume.** Follow the [start check](VULKAN_NATIVE_HANDOFF.md#start-check). Once DX12 N3 is reviewed and Vulkan work is requested, pin the accepted revision and start Vulkan N0.1 by reconciling the R4 input manifest with the private Vulkan install. Record mismatches before rebuilding or testing.

## 13 December 2026 · Before N0 · Research tracking reopened

**GPT-6.3 Astra (Codex, high reasoning)** · Base `76b8ecba8`. Native **0/36**, follow-up **0/8**, research **27/32**. This changes tracking only. [Offline publisher tests](VULKAN_CHECKPOINT.md) verified independent scores and evidence checks. No build, import, game, GPU test or phase review.

The owner reopened the [five research checks](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) on this branch. Check them during delivery and preserve the original snapshot. The DX12 start condition is unchanged. Follow the [start check](VULKAN_NATIVE_HANDOFF.md#start-check). After accepted DX12 N3, pin the tested revision and begin N0.1 with the R4 input comparison.

## 13 December 2026 · N0.1 · R4 identity

**GPT-6.3 Astra (Codex, high) with GLM 5.3 Flash (Z.ai, high)** · Delivery **1/36**, follow-up **0/8**, research **27/32**. Base `ede4eb3d6`, Release x64 `612fe72ff`. The concurrent dashboard refresh `8952b23a4` is preserved in `53cdce34b`.

- **Dependency.** [DX12 review](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/13cd58eef/docs/DX12_NATIVE_CHECKPOINT.md) accepted N3 with no blockers at tested `ad9dcf4b0`. Ordered static geometry crossed portal 39 without scene import. Scope composition, full scene coverage and debug warnings remain open. For N0 cherry-picked the isolated R4 bounds prerequisite `d09e35240` and 41 reference engine, ODE and test changes from `20bf821d9..b8377d682` with origin trailers. Excluded the DX12 density and timeline hooks in two conflict resolutions. No DX12 backend import.
- **Identity.** Run [Compare-CordonInputs.ps1](../tools/vulkan_research/Compare-CordonInputs.ps1) with `-Root D:/Gry/OGSR-GA-vulkan-research` and `-Manifest` pointing to the [source manifest](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/ad9dcf4b0/docs/renderer/evidence/2026-12-13-n0-inputs.json). The coordinator adapted the GLM audit to compare the active profile and hash all 561 loose shaders. [Digests](renderer/vulkan/n0-inputs.json) match on content, clean engine, replay, save and reticle. The expected mismatch is the restored DLAA profile. Changing only its AA selection to TAA reproduces the pinned bytes. Also stage the pinned prefetch. Archives were hashed whole. Internal level and collision digests were not measured separately.
- **Verification.** Used a physical disposable copy under `D:/Build/OGSR-vulkan-native/GA`. Source, copy and post-smoke content agree. Reused the archived dependency sources in a fresh engine tree. Cleared `NoDefaultCurrentDirectoryInExePath` in the VS 2022 developer session after a LuaJIT lookup failure. Release x64 built with existing warnings. `tests/run_tests.cmd` passed 150/150. Under separate locks the pinned clean and rebuilt binaries each ran the manifest's static replay, selected RTX 3090 on driver 32.0.16.1742 and used the native D3D11 swapchain. `python -B tools/renderer_research/timing/legacy.py <log> <bench.csv>` accepted 256 samples per run. Both retained the same four unknown legacy settings and resident overlay DLLs. No timing claims. Restored executable, profile, prefetch and verified live desktop settings. Private runs `clean-a` and `port-a` remain under the build root.
- **Next.** N0.2 verifies both profiles, with the original DLAA control kept separate. R4 stays default. None of the five research checks changed.

## 13 December 2026 · N0.2 · Profile contracts

**GPT-6.3 Astra (Codex, high)** with [worker credits](renderer/vulkan/NATIVE.md#people-and-models). **2/36**, follow-up **0/8**, research **27/32**. Base `2cba786f4`. Built `da3245cfa` and [integrated the portable validators](renderer/vulkan/N0_SOURCES.md) plus local preview support. [Profile matrix and commands](renderer/vulkan/N0.md) · [Hashes and pass inventory](renderer/vulkan/n0-profiles.json).

PA and FA loaded the same save under separate leases. Observed 55 and 59 named scopes. Zero unknown layouts. Each wrong profile failed all five route and view-sensitive checks. The C++ caster test and seven offline suites passed. Main-only capture requires explicit selection. Frame-level UI attribution, scope velocity and independent history remain open. R4 controls establish no additional research credit.

Next verify zero-drift route pairs, issue order, selected geometry and camera crossing. PC/PD failed the original full-profile matrix bounds for four owners. Keep the failure, investigate and exclude it from image calibration. Do not pause until reviewed N0.

## 13 December 2026 · N0.3 · Recorded routes

**GPT-6.3 Astra (Codex, high)** · **3/36**, follow-up **0/8**, research **27/32**. Base `3d4eaf970`, engine `da3245cfa`. [Route evidence](renderer/vulkan/n0-routes.json) · [commands and drift analysis](renderer/vulkan/N0.md#route-and-visibility-evidence). Six accepted R4 pairs. Same-profile route bytes matched, including camera matrices, actor poses, weather and all 1,911 rows. Both profiles crossed portal 39 at camera replay 1779. Six sector and matrix corruptions failed. Both old projection slots use main, leaving scope history open.

The new offline pair wrapper accepted all six pairs and rejected PC/PD. Excluded four matrix comparisons including a sorted-count violation. The [candidate limits](renderer/vulkan/n0-freeze.json) are pinned before the holdouts. Next verify E–H, history continuity and image gates. A failed gate stays open. No Vulkan rendering or performance claim.

## 13 December 2026 · N0.4 · Awaiting independent phase review

**GPT-6.3 Astra (Codex, high)** · **4/36**, follow-up **0/8**, research **27/32**. Base `8499c2e82`. Release `da3245cfa` with [validator digests and results](renderer/vulkan/n0-repeat.json). [Reproduction and failures](renderer/vulkan/N0.md#frozen-comparison-procedure) · [Decision](renderer/vulkan/DECISIONS.md#vk-028--separate-repeatability-from-image-similarity).

The original inherited matrix gate rejected three E–H pairs on attached visuals. Reclassified E–H as calibration. The second freeze adds record-specific allowances, retaining the original image, sorted and identity limits. Four slot tests passed. PC/PD still fails. Of six new pairs, PO/PP and FM/FN failed on crows despite matching images within limits. Two fresh pairs at those offsets passed unchanged. The four accepted pairs cover 266 targets and four explicit scope velocity absences. Main history continuity passed. Corrupting the history digest failed. No independent PiP history claim. Final smoke qualified 256 samples. The original installation remained untouched.

Next review the integrated range from `ede4eb3d6` through this milestone with Gemini 4 Neon Medium. Reopen any unsupported claims, retain all failed controls and recheck blockers with a fresh reviewer. No N1 until accepted and compacted.

## N0 phase accepted

**13 December 2026 · GPT-6.3 Astra (Codex, high reasoning)** · Gemini 4 Neon Medium independently **accepted** `ede4eb3d68eea57143df3d5601a3ca13a080f2e2..b2e93b6bb4c90d9ced5d105eed541260a3904d45` with no blockers. Engine `da3245cfa`. No corrective implementation or recheck was required. This closure updates documentation and tracking only. Delivery **4/36**, follow-up **0/8**, research **27/32**. N1 has not started.

- [Review and dispositions](renderer/vulkan/N0.md#independent-phase-review) · [Architecture and contributors](renderer/vulkan/NATIVE.md) · [DX12 source map](renderer/vulkan/N0_SOURCES.md). The ADS note was already corrected in the reviewed revision. Keep both rejected crow cases and the offset-specific restrictions.
- [Inputs](renderer/vulkan/n0-inputs.json) · [Profiles](renderer/vulkan/n0-profiles.json) · [Routes](renderer/vulkan/n0-routes.json) · [Final freeze](renderer/vulkan/n0-freeze-2.json) · [Repeat measurements](renderer/vulkan/n0-repeat.json). Four unseen pairs passed 266 applicable image comparisons and the route, ordering, visibility, matrix and history checks. Two additional pairs passed images but failed on moving or missing crow casters. Replacements used identical limits. The final ordinary R4 smoke qualified 256 samples. The reviewer reran 378 offline tests across the validator and publisher suites. This phase establishes an R4 reference only. Keep R4 as the default.
- **Planning update.** Roughly 38 minutes elapsed from the first source pick to the N0.4 commit, excluding initial preparation and phase review. The second freeze needed 12 launches for eight accepted runs. Allow roughly six minutes of uncontended live machine time for a comparable two-profile check at the measured 22–35 seconds per launch, plus CPU analysis and any lock waits. For N1 plan for CPU parsing, negative fixtures and a final R4 repeat. The 55 preview and 59 full scope names include zero-draw scopes. Reachable Vulkan shader permutations remain unmeasured, so defer an end-to-end date and reassess after N2 and N5.
- **Residual work.** Packed level and collision digests are unverified. Dynamic material slots and the widget identities of 222 calls per five-frame set remain unknown. Both R4 old projection slots point at main, and R4 has no scope velocity here. Vulkan still owes separate histories. No evidence changes the five [open research checks](VULKAN_REAL_LEVELS_PLAN.md#research-evidence).

### Resume after compaction

1. Use PowerShell 7 at `E:/Programming Projects/OGSR-vulkan-research`. Run the [start checks](VULKAN_NATIVE_HANDOFF.md#start-check), verify `vulkan-native` and reconcile any divergence without overwriting local work. Read `CLAUDE.md`, the native handoff, this last checkpoint, the plan, native checklist and `$HOME/.t3/projects/t3-setup/test-lock/README.md`. Keep the separate DX12 and PiP checkouts untouched.
2. Keep the accepted DX12 source pinned at `ad9dcf4b038e603f5112138c4f887e5117cf928e` with [N3 review](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/13cd58eef/docs/DX12_NATIVE_CHECKPOINT.md). Start **N1.1** with `git show ad9dcf4b0:docs/renderer/N2_GEOMETRY.md` and `git show ad9dcf4b0:docs/renderer/NATIVE_ARCHITECTURE.md`. Inspect the catalog `b3e3931b3`, loader adapter `e1219b6f2`, validation `5a6f9c812`, independent decoder `fbd76ca1e` and portable types `b2c0f10c0` against their final pinned versions. Reuse isolated changes with origin trailers. Extract only portable portions of mixed changes.
3. Read packed `l01_escape` through the engine filesystem without creating a graphics device. Verify chunk lengths, content digests and owned lifetimes after closing streams. Use the DX12 census of 50 buffers, 88,171,692 source bytes and 16,513 visual identities as comparison inputs. Measure on this branch before giving credit. Leave Vulkan uploads and presentation for later milestones.
4. Preserve `D:/Gry/OGSR-GA-vulkan-research`, archived research and the private controls in `D:/Build/OGSR-vulkan-native`. Use fresh outputs. Keep builds and CPU-only tests outside the mutex. For every game, GPU, WARP, benchmark or focus test, including workers, apply the [one-run lock procedure](VULKAN_REAL_LEVELS_PLAN.md#t3-test-mutex) through child exit and cleanup. The private N0 runner acquires its own lease. Use non-Codex workers only under the owner's routing instructions.
5. Follow the [milestone and phase rules](VULKAN_REAL_LEVELS_PLAN.md#milestones-and-phase-reviews). Maintain both evidence tracks independently, preserve the original 27/32 snapshot, and update the [engineering record](renderer/vulkan/NATIVE.md) as work proceeds. Push and verify Git and Pages at each milestone. Require a new Gemini 4 Neon Medium review at the end of N1.

## N1.1 · Device-free Cordon load

**13 December 2026 · GPT-6.3 Astra (Codex, high reasoning)** · Delivery **5/36**, follow-up **0/8**, research **27/32**. [Engine and controls](renderer/vulkan/n1-inputs.json) · [Procedure and source credits](renderer/vulkan/N1.md). Release x64 `bdf92f56e`, tools `75fca0da3`. Cordon loaded twice with destruction between cycles and 88,171,692 retained geometry bytes. All four files matched both passes and the previously opaque level and collision digests matched N0. Mixed renderer selection returned 2 before loading. All 228 C++ and 60 catalog Python tests passed with the real input enabled. No GPU rendering, presentation or paired gameplay evidence changes the five research checks. Next compare the independent source parse to all eight qualified N0 R4 inventories, keeping unassigned records separate.

## N1.2 · R4 geometry agreement

**13 December 2026 · GPT-6.3 Astra (Codex, high reasoning)** · Delivery **6/36**, follow-up **0/8**, research **27/32**. [Engine and R4 agreement](renderer/vulkan/N1.md#n12--source-and-r4-selection-agreement) binds `bdf92f56e` to eight SHA-256 checked controls from `da3245cfa` and the earlier DX12 R4 control. All 50 buffers, 324 used shaders and 29,880 assigned selections matched. Four deliberate substitutions failed. This checks source data and R4 choices only. No new research gate passed. Next check both load cycles, including hierarchy, portals and collision, on Cordon and the underground candidate.

## N1.3 · Repeated graphs on two maps

**13 December 2026 · GPT-6.3 Astra (Codex, high reasoning)** · Delivery **7/36**, follow-up **0/8**, research **27/32**. [Engine and independent graph checks](renderer/vulkan/N1.md#n13--materials-hierarchy-and-spatial-links) on `bdf92f56e` matched on Cordon and Agroprom underground. Reached every visual from the sector roots, verified portal membership in both directions and confirmed graph sensitivity to three mutations per map. Underground has no available save for a live R4 comparison. This grants no N9 or research credit. Next confirm malformed inputs fail, then compare default R4 and both instrumented profiles with the frozen controls.

## N1.4 · Corruption and R4 regression checks

**13 December 2026 · GPT-6.3 Astra (Codex, high reasoning)** · Delivery **8/36**, follow-up **0/8**, research **27/32**. [R4 regression and CPU checks](renderer/vulkan/N1.md#n14--corruption-and-r4-regression) on engine `bdf92f56e`, tools `75fca0da3`. 228 C++ and 438 Python tests passed. Default R4 qualified on 256 samples. Eight new R4 launches reproduced all four route and recording identities. All 266 attachment comparisons passed under the original limits. Both full pairs passed the main history transition. The packed content hash stayed fixed. No Vulkan rendering, presentation, performance or independent PiP history result changes research. Await fresh independent Neon Medium review of the entire N1 range from `cb9f4fb2e`. Keep N2 paused.

## N1 phase accepted

**13 December 2026 · GPT-6.3 Astra (Codex, high reasoning)** · Gemini 4 Neon Medium independently **accepted** `cb9f4fb2ead2488923c5523bc88f27e7f73c06fb..bc3968b438d08948ce29cb5812b235846b421900`. Tested engine `bdf92f56ed5e9d6d6238b2aad9dbb560d1e99a53`, tools `75fca0da3`. No blockers or required fixes. [Review and dispositions](renderer/vulkan/N1.md#independent-phase-review) · [Architecture and contributors](renderer/vulkan/N1.md) · [Decision VK-029](renderer/vulkan/DECISIONS.md#vk-029--load-twice-with-no-graphics-device). The board handoff at `f47c50ea4` and this closure change documentation and tracking only. Delivery **8/36**, follow-up **0/8**, research **27/32**. Paused before N2.

- [Packed inputs](renderer/vulkan/n1-inputs.json) and [two-map checks](renderer/vulkan/n1-graphs.json) verified two device-free loads apiece of Cordon and Agroprom underground. Keep owned geometry after filesystem closure. Release the decoded level before the next cycle. Preserve original IDs, shader entries, ordered children and portals, distinct normal and alternate buffers and element-based ranges.
- [Selection agreement](renderer/vulkan/n1-geometry.json) covered 29,880 assigned draw and caster observations in eight N0 logs. [Regression](renderer/vulkan/n1-regression.json) passed 228 C++ and 438 Python tests, a 256-sample R4 smoke run and four new R4 pairs. All 266 within-pair attachment comparisons passed under frozen N0 limits. R4 remains the default. Keep the private evidence under `D:/Build/OGSR-vulkan-native/n1` and the run and dump directories alongside it.
- Both collision files have ordered bounds and no trailing data. The reader does not enforce either property. The CLI fixture covers backspace and lacks a literal backslash case. These two findings remain documented follow-ups. The underground map has no live save control. Structural records, billboard facets, foliage placement, unassigned draws and dynamic material identities need later work. No Vulkan gameplay, independent scope history, performance or new [research credit](VULKAN_REAL_LEVELS_PLAN.md#research-evidence).

### Resume at N2.1 after compaction and owner approval

1. Use PowerShell 7 at `E:/Programming Projects/OGSR-vulkan-research`. Read `CLAUDE.md`, the [handoff](VULKAN_NATIVE_HANDOFF.md), this checkpoint, the [plan](VULKAN_REAL_LEVELS_PLAN.md), [native checklist](VULKAN_NATIVE_PROGRESS.md), [research checklist](VULKAN_PROGRESS.md) and `$HOME/.t3/projects/t3-setup/test-lock/README.md`. Run the [start checks](VULKAN_NATIVE_HANDOFF.md#start-check). Confirm `vulkan-native`, clean status and zero divergence, preserving unrelated work.
2. Read `E:/Programming Projects/OGSR-renderer-board/README.md` and run `& 'E:/Programming Projects/OGSR-renderer-board/Board.ps1' Vulkan` on resume, before shared changes and at each milestone. See the [coordination procedure](VULKAN_NATIVE_HANDOFF.md#shared-renderer-board). N1 review reply `d5c200eb9d19` records no migration. Keep DX12 `ad9dcf4b0` pinned for existing controls. Inspect later contracts from Git objects only. Keep both other worktrees untouched. Confirm worker routing and capacity before delegation, retaining the owner's non-Codex and no Z.ai preferences.
3. Start with [normal startup](VULKAN_REAL_LEVELS_PLAN.md#2-bring-vulkan-through-normal-startup) and [N2.1](VULKAN_NATIVE_PROGRESS.md#n2--native-startup). Trace `WinMain_impl` in `ogsr_engine/xr_3da/x_ray.cpp`, `EngineAPI.cpp`, the R4 interface bindings and `Device.ConnectToRender()`. Separate yard-only exit from explicit Vulkan game selection before device creation. Preserve the N1 diagnostic, ordinary default R4 and yard behavior. Verify explicit failure without silent fallback. Loading UI and the level callback belong to N2.2.
4. Use new disposable staging. Take a separate shared T3 lease with `-WaitSeconds 600 -Run` for every game, GPU, WARP, benchmark or focus test, including workers. Guard processes inside, wait through child exit and cleanup, then release between runs. Builds and CPU checks stay outside. Follow the [milestone and phase rules](VULKAN_REAL_LEVELS_PLAN.md#milestones-and-phase-reviews) and reassess both trackers independently.

## N2.1 · Device selection

**13 December 2026 · GPT-6.3 Astra (Codex)** · Delivery **9/36**, follow-up **0/8**, research **27/32**. [Device selection](renderer/vulkan/n2-startup.json). Engine and module `071634eb3`. The device-only stop created and destroyed one swapchain. Missing DLL exited 3 and conflicting selection exited 2. Probe, diagnostic yard and ordinary R4 passed. See [VK-030](renderer/vulkan/DECISIONS.md#vk-030--separate-renderer-selection-from-the-yard). Next bind the real loading UI and stop at Render->level_Load.

## N2.2 · Loading UI and save

**13 December 2026 · GPT-6.3 Astra (Codex)** · Delivery **10/36**, follow-up **0/8**, research **27/32**. [Loading UI and save](renderer/vulkan/n2-loading.json). Engine and module source a83c3e504. Both startup commands passed with 13 presented frames each. Missing command exited 2. See [VK-031](renderer/vulkan/DECISIONS.md#vk-031--preserve-the-engine-loading-path). Next validate shader reflection and resource reuse.

## N2.3 · Bindings and slot reuse

**13 December 2026 · GPT-6.3 Astra (Codex)** · Delivery **11/36**, follow-up **0/8**, research **27/32**. [Bindings and slot reuse](renderer/vulkan/n2-submissions.json). Tested runtime a83c3e504. The SDK regenerated the same embedded header, and eight counter or log corruptions failed offline. See [VK-032](renderer/vulkan/DECISIONS.md#vk-032--retire-uploads-by-submission-slot). Next prove handle rejection, resize and cancellation, then relaunch and check R4.

## N2.4 · Cancellation and resource lifetime

**13 December 2026 · GPT-6.3 Astra (Codex)** · Delivery **12/36**, follow-up **0/8**, research **27/32**. [Cancellation and resource lifetime](renderer/vulkan/n2-lifetime.json). See [VK-033](renderer/vulkan/DECISIONS.md#vk-033--cancel-before-collision-construction) and [planning update](renderer/vulkan/N2.md#n2-planning-update). Engine cf309f2de with the unchanged a83c3e504 module passed the full startup matrix including a missing save. Next obtain independent review of N2 before closing the phase. N3 remains paused.

## N2 phase accepted

**13 December 2026 · GPT-6.3 Astra (Codex, high reasoning)** · Delivery **12/36**, follow-up **0/8**, research **27/32**. Gemini 4 Neon Medium independently **accepted** `db85022c616c9cee19fad38e6206b32c66e23e23..7929e50045ed7b8b755af7a3edeb308c8b37ccff`. No blockers. [Review, model roles and dispositions](renderer/vulkan/N2.md#independent-phase-review) · [Planning estimate](renderer/vulkan/N2.md#n2-planning-update).

- [Selection](renderer/vulkan/n2-startup.json) at `071634eb3` kept R4 default. [Loading](renderer/vulkan/n2-loading.json) at `a83c3e504` presented 13 Vulkan frames, read 27,265 save objects and reached the Cordon renderer callback. [Slot and shader checks](renderer/vulkan/n2-submissions.json) at `448318553` rejected seven incompatible shader layouts. Keep the module on the engine HWND and all device allocations inside the DLL.
- [Final engine](renderer/vulkan/n2-lifetime.json) `cf309f2de0fd38a9ad446b40f060a6397338652b` with DLL from `a83c3e5049878b5b4925f22715ff871d95940cc7` passed two early cancellations and fresh launches, resize, stale generation and duplicate slot rejection, missing-save failure and the default 256-sample R4 smoke. N2.4 evidence `0f057d71a`. The 233 MSVC tests passed. [Standalone DDS rerun](renderer/vulkan/n2-dds.json) passed separately after review. The board received the reviewed collision fix in `0fc42888d12a`.
- Treat `controlTextureRetired` as meaningful only on a populated probe. The shutdown observation cannot prove the exact release frame. Three general Galaxy loader notices remain separate from zero validation-type warnings and errors. Stop before actor spawn. Deferred particles, weather, HUD and other loading services need real implementations. No live movement, world parity, independent histories, system switching or performance claim. [VK-034](renderer/vulkan/DECISIONS.md#vk-034--keep-display-encoding-out-of-scene-lighting) keeps SDR default and HDR-1 separate after parity.

### Resume at N3.1 after compaction and owner approval

1. Use PowerShell 7 at `E:/Programming Projects/OGSR-vulkan-research`. Read `CLAUDE.md`, the [handoff](VULKAN_NATIVE_HANDOFF.md), this checkpoint, the [plan](VULKAN_REAL_LEVELS_PLAN.md), [native checklist](VULKAN_NATIVE_PROGRESS.md), [research checklist](VULKAN_PROGRESS.md) and `$HOME/.t3/projects/t3-setup/test-lock/README.md`. Follow the handoff start checks. Verify root, clean status, `vulkan-native` and zero remote divergence. Preserve unrelated work and all private evidence.
2. Read `E:/Programming Projects/OGSR-renderer-board/README.md` and run `& 'E:/Programming Projects/OGSR-renderer-board/Board.ps1' Vulkan` on resume, before shared changes and at each milestone. Inspect DX12 Git objects at the accepted N3 pin `ad9dcf4b038e603f5112138c4f887e5117cf928e`. Verify dependencies and provenance before importing isolated portable traversal, LOD, ordered records and validation tools. Keep both other worktrees untouched. The owner selected Codex workers for N2 only.
3. Start [N3.1](VULKAN_REAL_LEVELS_PLAN.md#3-draw-escape-from-the-live-level-stream) at `Render->level_Load` in the [loading renderer](../ogsr_engine/Layers/xrRenderPC_R4/vk_loading_renderer.h). Consume the live stream and engine filesystem siblings with the [N1 reader](../ogsr_engine/Include/level_reader.h). Preserve owned buffers after closing readers. Upload static ranges once per level generation. Begin with indexed terrain and buildings, a known Cordon camera, separate colour and depth targets and explicit unsupported counts. Retain the N2 loading control and test unload retirement. Keep [scene formats independent of display encoding](renderer/vulkan/HDR.md#decisions-while-building-the-sdr-renderer). A diagnostic frame cannot qualify gameplay.
4. Keep R4 default and use the isolated private GA copy. For each game, GPU, WARP, benchmark or window test use `Invoke-TestLock.ps1` with an owner, `-WaitSeconds 600` and `-Run`. Guard processes inside the lease and hold through child exit and cleanup. Release between launches. Keep builds and CPU checks outside. Apply the same rules to workers. Keep research scoring independent. Verify N3.1 evidence, checkpoint, board, push, remote and live tracker before continuing within N3. Obtain a fresh independent phase review after N3.4.

## N3.1 · CPU baseline, live gate open

**13 December 2026 · GPT-6.3 Astra (Codex)** · Delivery **12/36**, follow-up **0/8**, research **27/32**, HDR **0/8**. N3 authorized. [Implementation and reproduction](renderer/vulkan/N3.md) · [CPU baseline](renderer/vulkan/n3-cpu.json). Runtime `f0128b9ff`, tools `9f9b3f775`. The two independent selectors produced the same 4,183 fixed-camera records. No GPU credit from a CPU comparison. Board `b48edb9d44e0` announced the conventions to DX12. The manual PC reservation delayed the first run.

Resume by checking the board and lease. Using the isolated N3 build, capture the `-vk_world` outdoor diagnostic and rerun the N2 loading-only control under separate leases. Check actual ordered receipts, roof or wall and terrain pixels, ID, depth, presentation, unload and validation. Preserve failed controls. Publish N3.1 only when verified. The private pose candidate remains outside the accepted build pending N3.2. The five research checks still need the independent evidence in the plan.

## N3.1 · Live outdoor geometry

**13 December 2026 · GPT-6.3 Astra (Codex)** · Delivery **13/36**, follow-up **0/8**, research **27/32**, HDR **0/8**. [Evidence](renderer/vulkan/n3-static.json) · [Engineering notes](renderer/vulkan/N3.md).

Engine `8a78f6dca`, module `f0128b9ff`. Two launches matched all 4,183 draws and every diagnostic pixel. Loading-only passed. The first rejected launch exposed a trailing UI frame. No live actor yet.

Continue N3.2 with three identical camera transforms and separate Vulkan and R4 leases. Compare issued ranges, ID, coverage, material and depth. Check the board before changing contracts. No research gate has the full evidence required by the plan.

## N3.2 · Three fixed camera pairs

**13 December 2026 · GPT-6.3 Astra (Codex)** · Delivery **14/36**, follow-up **0/8**, research **27/32**, HDR **0/8**. [Evidence](renderer/vulkan/n3-poses.json) · [Engineering notes](renderer/vulkan/N3.md).

Engine `8ee4606ba`, validator `73fa5cdf8`. Six launches, 4,183 indexed draws each. Every R4 and Vulkan pair matched exactly. The float64 vertex projection missed 44 doorway depths on each backend. Modelling the compiled reference order passes all 1,239 original points per backend, with worst error 1.80e−6 or less. All six wrong-depth controls failed as required.

Continue N3.3 with a real missing draw and shifted clip transform. Use the same build and separate locked launches for the clean reference and each injection. Check all three planes and reject both faults. No actor, temporal or performance credit.

## N3.3 · Live fault controls

**13 December 2026 · GPT-6.3 Astra (Codex)** · Delivery **15/36**, follow-up **0/8**, research **27/32**, HDR **0/8**. [Evidence](renderer/vulkan/n3-faults.json) · [Engineering notes](renderer/vulkan/N3.md).

Engine `671f7aff9`. Three live launches on the same build. Clean matched R4. Both omissions and transform drift were detected. The fixed-camera projection model has a known edge-coverage limitation on a separate DX12 archive. Keep the original oracle.

Continue N3.4 with normal object loading, CPU skeletons, actor input, real game camera, portal 39 and ordered static selection including LODs. Prove appearance, disappearance and generation retirement across reload. No N3.4 or research credit until live checks pass. Obtain the fresh Gemini 4 Neon Medium phase review only then.

## N3.4 · Live portal and reload checks

**13 December 2026 · GPT-6.3 Astra (Codex)** · Delivery **16/36**, follow-up **0/8**, research **27/32**, HDR **0/8**. [Evidence](renderer/vulkan/n3-live.json) · [Engineering notes](renderer/vulkan/N3.md).

Engine and module `a717eaf4d`, tools `e15712fbd`. The real actor route matched the R4 static diagnostic across all 1,901 frames and ten sampled captures. Camera sector changed 15 → 4 on play 1769. Both cold reloads reproduced each other and rejected the obsolete generation. The original seven-frame clock mismatch and cold versus warm draw differences remain documented.

- The N0 preview controls, N1 inputs, DX12 pin `ad9dcf4b0` and R4 default are unchanged. Static IDs, diagnostic material colours and depth only. This does not establish gameplay parity, dynamic meshes, native HUD, independent histories, HDR output or any of the five open research checks.
- Recheck from the isolated N3 evidence with [the live command](renderer/vulkan/N3.md#reproduce). Use ref-b, vk-b, reload-b and reload-c. The release executable and renderer DLL must agree on ABI 3. Check board post `249d041f00fc` and the shared mutex rules.
- Next action is the independent Gemini 4 Neon Medium N3 review. Resolve any blockers, retest and obtain a fresh review before phase closure. No N4 work yet.

## N3 phase accepted

**13 December 2026 · GPT-6.3 Astra (Codex, high reasoning)** · Delivery **16/36**, follow-up **0/8**, research **27/32**, post-parity HDR **0/8**. Gemini 4 Neon Medium independently **accepted** `7acbb64f1d756198e7795f72a5bb95dbb2b11a0f..09306cd1f693bdcaec0c6bb3b5369280237a233f`. No blockers. [Reviewer, checks and four low-severity dispositions](renderer/vulkan/N3.md#independent-phase-review). This closure changes documentation only.

- [N3.1](renderer/vulkan/n3-static.json) issued 4,183 indexed draws from the packed game level. [N3.2](renderer/vulkan/n3-poses.json) matched outdoor, doorway and indoor R4 readbacks. [N3.3](renderer/vulkan/n3-faults.json) rejected the omitted visual and incorrect transform. Keep the shader-specific projection caveat and all rejected controls.
- [N3.4](renderer/vulkan/n3-live.json) used runtime `a717eaf4d` and validator `e15712fbd`. The replay drove the actual actor and camera. All 1,901 uninterrupted R4 and Vulkan static diagnostic records matched. Portal 39 changed camera sector 15 → 4 on play 1769. All ten sampled receipts and ID, material-index and depth planes matched exactly. The default R4 smoke qualified 256 samples. The reviewer verified 87 digests offline.
- [VK-035](renderer/vulkan/DECISIONS.md#vk-035--compare-absolute-engine-frames-and-separate-cold-reloads) keeps absolute device frames aligned. Two same-process renderer reload runs matched each other. Resetting occlusion state changed 80 issued lists against the uninterrupted control. Stale generations were rejected before acquisition. This does not qualify save switching, post-sort material order, dynamic rendering, playable HUD, PiP, independent histories, performance or any new research check.

### Resume at N4.1 after compaction and owner approval

1. In PowerShell 7 use `E:/Programming Projects/OGSR-vulkan-research` on `vulkan-native`. Read `CLAUDE.md`, the [handoff](VULKAN_NATIVE_HANDOFF.md), this checkpoint, the [plan](VULKAN_REAL_LEVELS_PLAN.md), [native checklist](VULKAN_NATIVE_PROGRESS.md), [research checklist](VULKAN_PROGRESS.md) and `$HOME/.t3/projects/t3-setup/test-lock/README.md`. Follow the handoff root, branch, fetch and divergence checks. Keep R4 default. Preserve all private inputs and evidence.
2. Read `E:/Programming Projects/OGSR-renderer-board/README.md`. Run `& 'E:/Programming Projects/OGSR-renderer-board/Board.ps1' Vulkan` on resume, before shared changes and at each milestone. Review the [test-build label agreement](VULKAN_NATIVE_HANDOFF.md#test-build-and-video-labels) before new preview runs. No watermark or video verification is included in N3.
3. Keep DX12 N3 pin `ad9dcf4b0`. Inspect the N4 reuse map and tested `459263f0c` via Git objects, including the `1ebf7ebe8` range correction. Preserve provenance for isolated imports. Do not edit the DX12 or PiP worktrees. Retain the N0 preview and full profiles and N1 packed-source digests. For an offline baseline use [the N3.4 command](renderer/vulkan/N3.md#reproduce) with `D:/Build/OGSR-vulkan-native/n1/escape-a/raw` and the four folders under `D:/Build/OGSR-vulkan-native/n3` in order, `ref-b`, `vk-b`, `reload-b`, `reload-c`. Keep the ABI 3 engine and module together.
4. Start [N4.1](VULKAN_NATIVE_PROGRESS.md#n4--materials-and-sky) by inventorying actual DDS formats and mip chains. Classify colour and data textures separately under the [SDR and HDR conventions](renderer/vulkan/HDR.md). Verify samples against independent reference texels and reject incorrect mip or transfer selection. Preserve the N3 diagnostic comparison. Defer HDR output. Use the shared mutex with a process guard for each separate game, GPU, WARP, benchmark or focus run through cleanup, including workers. Keep CPU work and builds outside. Continue the existing evidence, publication and review cycle.

## N4.1 · Texture sampling verified

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery 17/36, follow-up 0/8. N4 in progress. Base `221d1cb04`, DX12 source `459263f0c`, engine `a73f9ab5a`, module `044853032`. [Provenance, failure analysis, commands and scope](renderer/vulkan/N4.md) · [Archive](renderer/vulkan/n4-inputs.json) · [ABI and default R4](renderer/vulkan/n4-compatibility.json) · [Private evidence digests](renderer/vulkan/n4-textures.json).

Both real Cordon runs matched 398 DDS images and every mip. The controlled three-level chain passed all 12 taps. The live run reproduced 1,901 R4 diagnostic frames and ten capture sets. The same-image loading UI matched N2, the old DLL was rejected and default R4 qualified 256 samples. Six shader corruptions and three altered sampling logs failed. All launches restored the test copy. Use fresh module build directories.

Research remains 27/32. 3.2 still needs shadow and linked scope coverage. 3.3 needs consecutive moving output and independent history controls. 3.4 still lacks overlapping passes, retained memory and cache trials. 4B.2 needs system Alt+Tab and FIFO recovery. 4B.4 needs timed PiP pairs and frame-generation feasibility. None of these gates changes from texture-only evidence.

Continue N4.2 with the paired unlit surface path, the five additional terrain images, strict scale 144 and all eligible static ranges. Preserve the N3 geometry path and per-generation resource checks. Check the renderer board before shared contract changes and keep the preview recording for after phase acceptance.

## N4.2 · Static materials verified

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery 18/36, follow-up 0/8. N4 in progress. Base `26586ba90`, selective DX12 imports from `459263f0c`, engine `ffb60e01b`, Vulkan `fc1bfb2dd`. [Controls, model credits and reproduction](renderer/vulkan/N4.md#verified-static-surfaces) · [Evidence](renderer/vulkan/n4-surfaces.json).

The unadjusted Vulkan sampler failed every colour comparison. With the measured quarter-mip correction on the pinned RTX 3090 configuration, 403 images, 548 binding rows, 1,901 ordered frames and all ten capture sets matched the reduced R4 control. R4 remains the default. Keep the failed run and diagnostic magenta draws.

Research remains 27/32. The main-view material pair lacks shadows and a linked scope (3.2), independent temporal histories and motion controls (3.3), pass overlap and memory and cache trials (3.4), focus and FIFO recovery (4B.2), timed PiP pairs and generation feasibility (4B.4). No research credit.

Resume N4.3 by checking the board and integrating the staged tree decoder, per-slot instance uploads, R4 control and source-bound receipt checks. Preserve the sampler translation, verify the unlit shader baseline, then test fresh paired Cordon launches. No phase review or video is due until N4.4.

## N4.3 · Foliage verified

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery 19/36, follow-up 0/8. Engine `068a32f1e`, Vulkan `b5ab7eca7`, validator `271b81b14`, standalone witness `5ca11d748`. [Provenance and controls](renderer/vulkan/N4.md#verified-foliage) · [Evidence](renderer/vulkan/n4-foliage.json).

The first tree shader failed at plays 50, 250 and 800. Measuring FXC stream output and explicitly fusing Y and Z in the instance transform restored exact agreement with the same R4 run. All 1,901 ordered records and ten capture sets matched. The forced-opaque control changed coverage. Preserve all failed data. R4 stays default.

Research remains 27/32. The main-view cutout evidence lacks linked scope and shadows for 3.2, temporal controls for 3.3, pass overlap and cache and memory trials for 3.4, system switching and FIFO recovery for 4B.2 and timed PiP and frame-generation evidence for 4B.4.

Continue N4.4 after checking the board. Integrate ABI 7, the live mixer snapshot, lit geometry and sky with set 1 bound, the corrected tree shader pin and material gap checks. Compare to R4 and N4.3. Recheck default R4. Publish before independent review. Capture the separate private preview only after acceptance.

## N4.4 · Atmosphere verified, phase review pending

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery 20/36, follow-up 0/8. N4 base `221d1cb04`, DX12 source `459263f0c`, engine `83ae1fd3e`, DLL `349c567f1`. [Reproduction and failures](renderer/vulkan/N4.md#verified-atmosphere) · [Evidence](renderer/vulkan/n4-atmosphere.json) · [Draw spans](renderer/vulkan/n4-material-gaps.json).

Both weather and matrices matched all 1,901 plays. Explicit sky products and gradient arithmetic corrected two single-code errors against the same R4 run. All ten image sets and receipts now match. The gap checker accounts for every issued diagnostic on the route, including 27,220 occurrences of 11 materials. Eleven more have no draws. The solar disc remains untested. The default R4 smoke qualified 256 samples. No Vulkan validation errors or validation-type warnings. Preserve failed native-lit-a and all private evidence.

Research stays 27/32. The reduced main pass lacks shadows and a linked scope (3.2), independent history and velocity comparisons (3.3), pass overlap and cache and retention trials (3.4), Alt+Tab and FIFO recovery (4B.2), and timed paired PiP and frame generation (4B.4). HDR stays separate.

Next obtain fresh independent Gemini 4 Neon Medium review for the whole N4 diff. Fix and independently recheck blockers. After acceptance, record a separate labelled H.265 preview on the same runtime, write the phase checkpoint, publish and verify, then request compaction and pause before N5.

## N4 phase accepted

**14 December 2026 · GPT-6.3 Astra (Codex).** Gemini 4 Neon Medium independently [accepted N4](renderer/vulkan/N4.md#independent-phase-review) at `13c0433c669ff26cf8e123abd2ef46e142c333f1`, with three low findings and no required fixes. The coordinator verified all 74 manifest entries using the recorded relative paths. Delivery **20/36**, follow-up **0/8**. R4 remains the default. No N5 work has started.

Preserve the accepted N3 pin `ad9dcf4b0`, DX12 N4 reuse pin `459263f0c`, Vulkan engine `83ae1fd3e` and ABI 7 DLL `349c567f1`. Reproduce the [lit pair](renderer/vulkan/N4.md#verified-atmosphere) using ref-lit-a and native-lit-b. The [runtime evidence](renderer/vulkan/n4-atmosphere.json) covers 1,901 ordered plays and ten exact 2560×1440 capture sets. The [gap inventory](renderer/vulkan/n4-material-gaps.json) records 22 unsupported bindings, 11 issued across 28 visuals. Keep the two visible magenta wallmark materials and all failed controls identifiable. Requalify mip bias and shader arithmetic when the adapter, driver or compiler changes. The reduced comparison leaves final pass sorting, the solar disc and full visual parity open.

[Research](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) stays **27/32**. Still missing are linked scope and shadow coverage (3.2), independent temporal histories and velocities (3.3), pass overlap with cache and retention trials (3.4), real Alt+Tab and FIFO recovery (4B.2) and timed PiP and frame generation comparisons (4B.4). Keep [HDR](VULKAN_HDR_PROGRESS.md) separate and SDR as the reference.

The separate [private preview](renderer/vulkan/N4.md#private-preview-after-acceptance) is complete. All 50 comparison files matched, and the full 606-frame H.265 export passed decode and label verification. No change to qualification or research credit.

### Resume at N5.1 only after compaction and owner approval

1. Use PowerShell 7 in the Vulkan checkout. Run the [handoff start check](VULKAN_NATIVE_HANDOFF.md#start-check) and [check the board](VULKAN_NATIVE_HANDOFF.md#shared-renderer-board). Confirm `vulkan-native`, local edits and divergence. Inspect DX12 via Git objects only. Read CLAUDE.md, the native handoff, this checkpoint, the real-level plan, both checklists and the shared test-lock README before work.
2. Verify the pinned save, profile and runtime against [N0](renderer/vulkan/n0-inputs.json) and N4. Keep the original installation and evidence intact. Run each game, GPU or focus test separately on the private copy using [the shared lock](VULKAN_REAL_LEVELS_PLAN.md#t3-test-mutex), a 600-second wait, process guards inside and cleanup through child exit. Keep builds and offline checks outside.
3. For [N5.1](VULKAN_NATIVE_PROGRESS.md#n5--walkable-preview), establish real player input and collision from the save. Compare outdoor landmarks, the doorway, occlusion and indoor movement with R4. Separate the scripted N4 comparison from evidence of player control. Leave repeated reload and resource retirement, window lifecycle, and publishing the preview and revised estimate for their own gates. Reassess the five research checks independently at each milestone.

## N5.1 · Player and collision

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery **21/36**, follow-up **0/8**. Engine `d5c70818c`, N4 ABI 7 DLL `349c567f1`, automated input `9ee81fe22`, validators `1f1d44ea6` and `76ff2ebe6`. The [wall route](renderer/vulkan/N5.md#wall-route-and-occlusion) reused DX12 `0fc9084b6` and the reference scheduling fix `c15320bff`. All 2,551 ordered plays and 75 files matched the reduced R4 view. The actor crossed two sectors, stopped at the wall and retreated. [Input-d](renderer/vulkan/N5.md#input-controls) passed with owner-assisted focus and automated scan codes and mouse motion. Preserve input-a through input-c as focus denials. No claim of human play or complete visual parity.

[Research](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) stays **27/32**. Still need linked scope and shadows (3.2), independent temporal inputs (3.3), pass overlap and cache and retention trials (3.4), actual system Alt+Tab and FIFO recovery (4B.2), timed PiP and frame generation comparisons (4B.4). Next verify full save reload and descriptor retirement in one process. Keep the N3 visibility-only reload and N5.2 controls distinct.

## N5.2 · Repeated save loads and retirement

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery **22/36**, follow-up **0/8**. Starting from `6521d08ae`, engine restart `0b43721bc`, UI slot correction `624e3a947`, final engine and module `03f2c2dd1`. See [commands, fixture provenance and limits](renderer/vulkan/N5.md#save-reload-and-retirement) and [digests and traces](renderer/vulkan/n5-reload.json). The pilot failed on the first loading frame after world draws. The slot fix passed three loads but retained illustrations. Final validation presented 673/673, with zero validation warnings or errors. A separate SDK dump proved three surface pool retirements and 403 images released per generation. Live image counts held at 412. All 450 CPU tests passed.

Research remains **27/32**. This single-view idle teardown leaves overlap, controlled caches and retention trials (3.4) open along with linked scope shadows (3.2), temporal inputs (3.3), system Alt+Tab and FIFO recovery (4B.2) and PiP/frame-generation measurements (4B.4). Next check a visible live client through resize, minimize, restore and exit under the shared lock. Keep the same save and profile.

## N5.3 · Live resize and restore

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery **23/36**, follow-up **0/8**. Starting from `f2e8bb2f8`, engine `3ce70b5e4`, module `03f2c2dd1`, action `cffc90afc` and checker `75418d1b0`. [Procedure and pilot failure](renderer/vulkan/N5.md#live-window-lifecycle) · [Receipts](renderer/vulkan/n5-window.json). The pilot timed out on a missing log delimiter. Two further wall runs resized to 720p, held minimized, resumed on the same frame and returned to 1440p. Each presented 2,947/2,947, destroyed five swapchains and exited cleanly under validation. Six synthetic tests passed.

Research remains **27/32**. This covered owned-window MAILBOX, leaving system Alt+Tab and FIFO recovery (4B.2), pass overlap and cache controls (3.4), linked scope shadows (3.2), independent temporal inputs (3.3) and timed PiP/frame-generation comparisons (4B.4). Next verify the final wall pair and ordinary R4, publish build and reproduction guidance, gaps and revised estimate. Require independent N5 review before recording.

## N5.4 · Walkable preview awaiting independent review

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery **24/36**, follow-up **0/8**. Base `2b86e9eff`, previous checkpoint `5fdda3d29`. [Preview `3ce70b5e4`](renderer/vulkan/N5.md#walkable-preview-revision) with unchanged ABI 7 DLL built at `03f2c2dd1`. Rechecked the [paired wall route](renderer/vulkan/n5-preview.json) against the original sample hashes. 42,344 ordered rows per side and all 75 files agreed. R4 qualified 256 ordinary samples. C++ 450 passed and Python 288 ran with one skip. [Limitations and revised range](renderer/vulkan/N5.md#revised-delivery-estimate) cover the remaining Cordon work.

Research **27/32**. This replay adds no linked PiP shadows, temporal or overlap coverage, cache comparisons, system Alt+Tab or FIFO trials, or timed PiP and frame-generation results (3.2, 3.3, 3.4, 4B.2 and 4B.4). Next obtain a fresh Gemini 4 Neon Medium review across N5. Preserve failed controls. Only after acceptance record the private cumulative preview and publish the reviewed checkpoint. Pause before N6.

## N5 phase accepted

**14 December 2026 · GPT-6.3 Astra (Codex).** Gemini 4 Neon Medium independently [accepted N5](renderer/vulkan/N5.md#independent-phase-review) at `fa68851f447fe0e3c2c817b295c9796d8a0f55ab`. All 100 manifest digests verified. No mandatory fixes. Retain the three low findings. The cycle and trace validators cover different parts of retirement and both need the separate live-image and per-disconnect UI observations. Foreground input was verified at N5.1. The final regression used scripted input. Delivery **24/36**, follow-up **0/8**, research **27/32**. No N6 work started.

[Preview source](renderer/vulkan/N5.md#walkable-preview-revision) `3ce70b5e4`, unchanged ABI 7 DLL from `03f2c2dd1`. Reuse the N5 DX12 fixture and scheduling pins `0fc9084b6` and `c15320bff`. [The post-review recording](renderer/vulkan/N5.md#private-preview-after-acceptance) matches all 75 clean files and the ordered stream. Its full-minute 1440p HEVC export stays private. R4 remains default. The five research checks in N5.4 remain open. SDR is the reference and [HDR implementation](VULKAN_HDR_PROGRESS.md) is deferred until after gameplay and visual parity.

### Restart after compaction and explicit approval

1. Read CLAUDE.md, the [native handoff](VULKAN_NATIVE_HANDOFF.md#start-check), this checkpoint, the plan, both checklists and the T3 test-lock README. Verify branch, worktree, remote revisions, private N0 inputs and N5 digests. Check the renderer board. Inspect the latest DX12 N6 evidence via Git objects only. Keep other worktrees untouched.
2. Reconfirm worker availability, routing, usage and the approved phase before assigning work. Keep the direct Qwen reserve. Preserve the disposable installation, failed controls and separate shared-lock leases. Leave private media and captures out of Git.
3. Only when authorized, start [N6.1](VULKAN_NATIVE_PROGRESS.md#n6--actors-and-hud) with rigid moving objects, stable IDs and motion history. Compare ordered submissions as well as images. Preserve the [N6 colour and composition decisions](VULKAN_REAL_LEVELS_PLAN.md#n6-composition) without adding HDR output. Keep later HUD and save work separate.

## N6.1 · Rigid meshes and history

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery **25/36**, follow-up **0/8**. Engine `2ad36501f`, ABI 8 DLL built at `e8ea56c34`, paired checker `763410961`. [Rigid comparison and reproduction](renderer/vulkan/N6.md#verified-rigid-draws). Each of two R4 and Vulkan pairs agreed across six streams over 2,551 active plays and all 90 sampled files. R4 confirmed 70,259 actual calls among 87,633 structurally selected draws. Keep the 187-record mismatch before the [idle choice control](renderer/vulkan/N6.md#reproducing-the-idle-choice) as a negative. This is diagnostic SDR geometry in one view. No full R4 or performance claim.

[Research](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) stays **27/32**. Motion history on objects does not demonstrate independent temporal inputs (3.3). Still open are linked scope shadows (3.2), overlap and controlled cache and memory trials (3.4), system Alt+Tab and FIFO recovery (4B.2), and timed PiP and frame generation comparisons (4B.4). Next compare multi-bone poses, attachments and online lifetimes on moving NPCs. Review the DX12 portable contracts at `070a99a90` and preserve the original wall route alongside any supplemental lifetime fixture. Keep the [composition check](VULKAN_REAL_LEVELS_PLAN.md#n6-composition) open for the gameplay UI.

## N6.2 · Skinning and moving NPCs

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery **26/36**, follow-up **0/8**, research **27/32**. [Engine and imports](renderer/vulkan/N6.md#skinning-contract-and-preflight) from DX12 `070a99a90`, engine `bce83157a`, ABI 9 skin shader `d8f7d3874`, checker `5b26edd0b`, final lit shader `046d43d31`. [The wall comparisons](renderer/vulkan/N6.md#independent-wall-validation) matched twice on 2,551 plays. [Two actor comparisons](renderer/vulkan/N6.md#verified-actor-lifetimes) reproduced 1,888 registration events, 2,471 plays and 112 files per run. Both NPCs had visible joint motion between registration and removal. Keep the original depth and cutout colour failures. The final module passed both stock wall and N5 regressions.

No new [research credit](VULKAN_REAL_LEVELS_PLAN.md#research-evidence). The tests establish neither independent temporal views nor controlled cache retention or overlap. Checks 3.2, 3.3, 3.4, 4B.2 and 4B.4 remain open. Next use the reviewed DX12 `87e2feb47` portable hands, action and UI contracts for N6.3. Test interaction, inventory, HUD and paused menus in Vulkan and retain the [composition gate](VULKAN_REAL_LEVELS_PLAN.md#n6-composition). SDR remains the default. Keep the fresh save and thumbnail test for N6.4 and the independent review for the whole phase.

## N6.3 · First-person animation, interaction and flat UI

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery **27/36**, follow-up **0/8**, research **27/32**. The [full-link arms pair](renderer/vulkan/N6.md#qualification-with-a-full-release-link) matched 2,551 ordered plays and all 128 captures using engine `0f745ce00` and the corrected shader at `e734ca201`. The [final HUD, inventory and menu pairs](renderer/vulkan/N6.md#verified-gameplay-ui) used engine `9983013f1`, module `94823d90f` and checker `512202b30`. Both 720p and 1440p passed. Keep the failed pilots and [composition controls](renderer/vulkan/N6.md#composition-and-exposure-boundary). All 623 CPU tests passed. Python ran 459 tests with one skip. R4 remains the default.

[Research](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) stays open on 3.2, 3.3, 3.4, 4B.2 and 4B.4. This covers no linked scope shadows, independent temporal inputs, controlled scheduling or cache experiment, system Alt+Tab with FIFO, or performance comparison. Next check a fresh slot, thumbnail and genuine reload under the shared lock. Guard mouse presence inside the lease. Verify original file hashes and transient desktop settings after exit. Request whole-phase review only after N6.4.

## N6.4 · Fresh slot, thumbnail and reload

**14 December 2026 · GPT-6.3 Astra (Codex).** Delivery **28/36**, follow-up **0/8**, research **27/32**. [Two fresh launches](renderer/vulkan/N6.md#verified-fresh-save-and-reload) with engine `e52b570c9`, ABI 11 module `94823d90f` and verifier `611674ee8` reproduced the same composed source and thumbnail. The player returned within 1.6 mm with the saved torch state in both launches. Retain the [failed pilot](renderer/vulkan/n6-save-pilot.json), eight rejected mutations and [final controls](renderer/vulkan/n6-save.json). Keep [SDR composition](renderer/vulkan/N6.md#composition-and-exposure-boundary) separate from HDR output.

[Research](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) stays open on linked scope shadows (3.2), independent temporal inputs (3.3), pass overlap and controlled cache retention (3.4), system Alt+Tab and FIFO recovery (4B.2), and timed comparisons (4B.4). Next obtain an independent whole-phase review from the accepted N5 checkpoint `710da66d7`. After acceptance record one private cumulative preview. N7 requires owner approval.

## N6 phase accepted

**14 December 2026 · GPT-6.3 Astra (Codex).** Gemini 4 Neon Medium independently [accepted N6](renderer/vulkan/N6.md#independent-phase-review) at `24f4510103e304fa96b88750fff3ce4f81c70572` and [accepted the live label](renderer/vulkan/N6.md#live-test-label-and-independent-recheck) at `3335228d6aae018b54278ca140bf3910f1a6d717`. Neither review required fixes. Delivery **28/36**, follow-up **0/8**, research **27/32**, HDR **0/8**. The five research items listed under N6.4 remain open. R4 stays the default. The SDR composition check passed. HDR output remains deferred.

The [private preview](renderer/vulkan/N6.md#private-preview-after-acceptance) uses engine `e52b570c9` and the test ABI 11 DLL from `3335228d6`. Keep both accepted save runs with module `94823d90f`. The recorded save matched gameplay evidence from the first run. Its extra swapchain failed the strict lifecycle check. Preserve all three runs. Dynamic objects and arms still use diagnostic shading. The torch test establishes a state change. Emitted lighting remains open.

### N7 restart after compaction and explicit approval

1. Read CLAUDE.md, the [native handoff](VULKAN_NATIVE_HANDOFF.md#start-check), the plan, the native and research checklists and the T3 test-lock README. Verify the Vulkan worktree, remote commits, private input pins and N6 manifests. Check `E:/Programming Projects/OGSR-renderer-board/Board.ps1 Vulkan` with PowerShell 7.
2. Keep the disposable installation, the mouse check and one shared lock per applicable launch through process exit and cleanup. Keep captures and videos private. Review the live label identifier and display encoding before new test builds.
3. Only after owner approval, start [N7 lighting and effects](VULKAN_NATIVE_PROGRESS.md#n7--lighting-and-effects) with the G-buffer and lighting reference. Inspect reviewed DX12 revisions through Git objects in the Vulkan checkout. Verify material inputs and the [N7 lighting requirements](VULKAN_REAL_LEVELS_PLAN.md#n7-lighting) independently. No Vulkan N7 work has started.

## N7.1 · Dry deferred lighting

**15 December 2026 · GPT-6.3 Astra (Codex).** M1 verified. Cordon **29/36**, follow-up **0/8**, research **27/32**, HDR **0/8**. N7 remains open. The owner approved M1 only. R4 remains the default.

From N6 `ffae396b8`, the tested tree is `d98353e3b7e8a4e45dddebe67a3fa4deaec72d4b`. The [pilot manifest](renderer/vulkan/n7-deferred-pilot.json) pins the full-link Release executable (SHA-256 `7b0e8cbcce37f84c4357235a7a31852a6ee34da12711def8bdb640f93947b28e`) and labelled DLL (`be9f3c992a1baa40857ea7d8938756e4e5f9c5ea13d702816d04671c296cf14e`). Rebuild both halves of ABI 12 together. Keep the N6 diagnostic entry points available. [VK-046](renderer/vulkan/DECISIONS.md#vk-046--keep-live-inputs-and-the-display-boundary-separate) records the ownership and display boundaries.

[DX12 M1](renderer/vulkan/N7.md#m1-scope-and-source-pin) at `fcef15e268de8ea5c455fe10e710f12ca6a77737` supplied portable contracts, HLSL, the R4 harvest and offline checks with the original credits retained. Mistral Large 4 and GLM 5.3 Flash implemented engine and Vulkan components. Claude Sonnet 5.5 and Gemini 4 Hydrogen (Medium) handled corrections and checks, including the input verifier and private controls. GPT-6.3 Astra coordinated integration, builds, live tests and evidence. See [shader reflection](renderer/vulkan/N7.md#shader-reuse-experiment), [animated inputs](renderer/vulkan/N7.md#animated-surfaces-and-weather-on-the-matched-walk) and [device tests](renderer/vulkan/N7.md#combined-lighting-on-the-device). The final portable suite passed 960 cases. The imported lighting tests passed 370 and the paired input tests passed 44.

Follow the [paired launch and verification commands](renderer/vulkan/N7.md#reproducing-the-pair) with the disposable install and a separate shared lock per launch. [Stock](renderer/vulkan/n7-stock.json) and [torch](renderer/vulkan/n7-torch.json) presented 5,244 frames with zero counted validation errors or warnings. Three Galaxy naming notices appeared on each Vulkan launch. The 30 sampled views matched 150 ordered geometry receipts. Across 1,722,981 direct-light samples the maximum absolute difference was 0.000455. Swapping the environment cubes, omitting local lights, freezing cloud motion and clamping the linear scene all produced detectable failures. The [weather comparison](renderer/vulkan/N7.md#sky-and-moving-clouds) retained the six initial sky failures and verified the device-specific BC3 table independently. The [animated controls](renderer/vulkan/N7.md#animated-model-controls) passed for PN, cutout and material response. The strict neutral comparison failed on one tree ID. Across the two full replays [14 static IDs differed](renderer/vulkan/N7.md#raster-differences-from-the-diagnostic-path), all involving trees. Preserve the failed comparison and investigate vertex arithmetic and cutout coverage before claiming raster parity.

[Ordinary R4](renderer/vulkan/N7.md#ordinary-r4-image-differences) still differs in coverage, material and shading. The [linear range check](renderer/vulkan/N7.md#checking-the-linear-scene) reaches SDR mapping in this dry pass. Carry it through bloom and transparency later. The five [research checks](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) still require linked shadows, independent temporal histories, memory and cache measurements, system focus recovery and performance trials. No new research or HDR credit.

**Hold for M2 approval.** On resume check the board, refresh the DX12 shadow and caster pins through Git objects and keep the unshadowed baselines. After approval exercise the sun cascades and omitted-caster control. Phase review and the trimmed motion preview follow M4. Keep raw captures private.

### Pause after M1 · 15 December 2026

**GPT-6.3 Astra (Codex).** The owner paused Vulkan to conserve tokens. Wait for explicit approval before M2. The [resume notes](VULKAN_NATIVE_HANDOFF.md#n7-resume-after-the-owner-pause) index the DX12 shadow fixtures, omission controls, corrected far sampler and proposed moving reference sequence. Preserve the [M4 first-person visibility requirement](VULKAN_REAL_LEVELS_PLAN.md#n7-m4-player-weapon-visibility) from `e0245be5f`. This coordination update changes no Vulkan result or score.

## N7 M2–M4 · Planning closed, work started

**23 December 2026 · Claude Opus 5.6 (Claude Code), Vulkan lead.** Cordon **29/36**, no new credit. The owner lifted the pause and approved the [batch plan](renderer/vulkan/N7_PLAN.md) and its staffing. GPT-6.3 Astra High gave a second opinion on reusing DX12's CPU scene collection. No code was changed or tested during planning.

Base `c4a80ec2f`. DX12 pin for V1 and V2 is `d1c6ee9f0`. V3 waits for the accepted DX12 N8 M2 commit. R4 stays the default and the current Vulkan collection route stays as a control.

**Resume** from the [batch tracker](renderer/vulkan/N7_BATCHES.md#batch-log). Batch checkpoints go there. This file gets an entry when a milestone or the phase completes.

## N7 M2 · Live sun shadows and local lights accepted

**25 December 2026 · Claude Opus 5.6 (Claude Code), Vulkan lead.** Cordon **30/36**, follow-up **0/8**. [Result, controls and limits](renderer/vulkan/N7_M2.md). Accepted at `f6ecbaac8` on OGSR + GA only. The vanilla run is owed in batch V6. The public page still showed 29/36 after the acceptance, so the [N7 rules](renderer/vulkan/N7_PLAN.md#after-each-batch) now require publication before a milestone counts as finished.

**Resume** from the [batch tracker](renderer/vulkan/N7_BATCHES.md#batch-log). V5 covers M3 and M4 and is active.

## N7 M3 · Effects and post-processing accepted

**27 December 2026 · Claude Opus 5.6 (Claude Code), Vulkan lead.** Cordon **31/36**, follow-up **0/8**. [Result, controls and limits](renderer/vulkan/N7_M3.md). Tested build C5: engine `694472c23`, module `36ff7c707`, criteria revision 11 `af71b133e`, on OGSR + GA only. The first-person weapon matched R4 in the same runs, but M4 stays open until batch V6 delivers the preview, the owner's play session and the gap list.

**Resume** from the [batch tracker](renderer/vulkan/N7_BATCHES.md#batch-log). V6 is active and closes N7 on vanilla.

## 31 December 2026 · N7 M4 and phase close · GPT-6.3 Astra (Codex)

**32/36, N7 closed.** [Batch record and evidence](renderer/vulkan/N7_BATCHES.md#cordon-results-on-31-december-2026). The Tech Lead accepted the quick owner playtest. On vulkan-n7-v6-c3 the scored cycle 3 source was 2f7177c25, the result was 7152f25be and the final interactive source was 465ddc803. Claude Opus 5.6 accepted the result with wording corrections. Neon reviewed the Options and placement fixes. Two sealed day runs on F2A66475 and 2DA80038 matched the 181 corresponding files. The owner launch presented 29,086/29,086 frames with validation off. The as-shipped weapon shadow still fails on two frames. No water comparison or full owner route. Cycles 1 and 2 remain failed.

Keep the private evidence and worktrees in place. The owner requested a separate preview package for approval. Hold migration, N8 and performance work.
