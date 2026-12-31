# R5 migration plan: a clean OGSR fork for the renderers

**Author: Claude Opus 5.6 (claude-opus-5-6, Claude Code), Tech Lead · 23 December 2026, last updated 31 December 2026**

**Status: started on 31 December 2026 with the owner's approval.** The owner chose the direction on 23 December 2026 and settled the name, documentation and dashboard questions on 24 December ([Decisions](#decisions)). See [State on 31 December 2026](#state-on-31-december-2026) and the [progress table](#progress). This plan replaces the post-N10 schedule and the separate-library layout proposed in `docs/renderer/guides/R5_REPOSITORY_MIGRATION.md` on `dx12-n7-interactive`.

## Goal

One repository, forked from the original [OGSR Engine](https://github.com/OGSR/OGSR-Engine), containing only:

- R5 DX12 and R5 Vulkan, with R4 kept as the default renderer and the reference;
- the engine changes, autotests, CI and documentation they need;
- the full commit history, with unchanged commit IDs.

PiP scopes, body cam and weapon motion effects, DLSS-G and scope content stay in the current repository.

## Names

| Name | Meaning |
|---|---|
| **R5** | The whole project: both backends and the shared code |
| **R5 DX12** | The Direct3D 12 backend. Documents before this plan often call it just "R5" |
| **R5 Vulkan** | The Vulkan backend |

Use these in new documents, thread titles and releases. Do not rewrite historical documents. Do not rename `-r5` flags, `r5_*` files or branches before step 7, because that would add churn to work in progress.

## When

**The owner approves the start (28 December 2026).** Meeting the two conditions below does not start the migration by itself.

Ask for that approval when **both** are true:

1. R5 DX12 has closed N8, including the owner's playtest, the independent review and a pass of the final build on vanilla OGSR for everything N8 claims that vanilla OGSR contains.
2. R5 Vulkan has closed N7, including V6 on vanilla OGSR.

If one track finishes first, it does not start its next phase (DX12 N9, Vulkan N8) in the current repository. It can work on the [preparation](#preparation-allowed-now) instead.

### State on 31 December 2026

| Condition | State |
|---|---|
| R5 DX12 N8 | Closed on 30 December (36 of 36 criteria) and published as [n8-vanilla-20261230](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/n8-vanilla-20261230) |
| R5 Vulkan N7 | Closed on 31 December (32 of 36 criteria) after a quick owner playtest, and published as [vulkan-n7-vanilla-20261231](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/vulkan-n7-vanilla-20261231). Result branch `vulkan-n7-v6-c3`, `dab916d06` |
| Owner's approval to start | Given on 31 December |
| Before step 3 | Rehearse it on the closed Vulkan branch |

**The two branches have drifted further apart since 23 December**, mostly because both finished a phase: 235 merge conflicts instead of 96, and 44 of 84 shared `level_*` headers now differ ([numbers](#watch-item-renderer-drift)). The migration handles each renderer alone, so it is not affected. Combining them is now [separate work after the migration](#after-the-migration). It is larger than the five or six batches estimated on 23 December and needs a new audit and estimate before it starts.

### Progress

| Step | State |
|---|---|
| 1. Freeze | Started 31 December |
| 2. Create the repository | Not started |
| 3. Remove the unrelated features | DX12 rehearsed on 30 December, Vulkan rehearsal next |
| 4. Re-test each renderer | Not started |
| 5. Update to current OGSR | Not started |
| 6b. Document the code | Not started |
| 6c. Clean up the existing documentation | Layout approved, drafts exist |
| 7. Move the project setup | Not started |
| 8. Close the old location | Not started |

## Starting point

Measured on 23 December 2026 with trial merges that changed no branch. Repeat them on the accepted revisions.

| Fact | Value |
|---|---|
| OGSR revision the current fork is based on | `034e05a791f6c3d19debe24b40ac141eb9e6b609` |
| Fork revision both renderer branches grew from | `d023920dfb2d46fdd849715adb1f136cb0996006` |
| Fork commits between those two | 82, touching 186 files |
| Renderer commits after `d023920df` | 974 on `dx12-n7-interactive`, 561 on `vulkan-native` (some shared) |
| Files changed by both the fork and the renderer | 34 for DX12, 26 for Vulkan |
| Conflicts when undoing the fork's changes | 18 for DX12, 17 for Vulkan |
| Conflicts when merging the two renderers | 96 |
| OGSR `main` ahead of `034e05a` | 51 commits; at least 43 of its changed files are also changed by DX12 (GitHub's list stops at 300 files) |

## Why the history is not rewritten

Replaying the renderer commits onto original OGSR would change every commit ID. The DX12 documents alone cite about 500 of them as evidence. Many old versions would also stop building, because they were written against the fork's code.

So the branches move unchanged and the unrelated features are removed in new commits. The code ends up clean. The log still shows the earlier PiP and body cam commits with their original authors.

## What stays and what goes

First pass, to be completed file by file in the preparation step.

| Item | Decision | Note |
|---|---|---|
| `ImmersionReplay.*`, `immersion_replay_script.h`, `immersion_sim_clock.h`, related tests and `tools/immersion_test` runners | Keep | The renderer autotests and many engine files depend on replay and its fixed clock. Rename later if wanted |
| `tests/` framework (`main.cpp`, `mini_test.h`, `run_tests.cmd`, `test_env.h`) | Keep | |
| Renderer code, `tools/renderer_research`, `tools/vulkan_research`, renderer documents | Keep | |
| `ImmersionMotion.*` and its hooks in weapon, HUD and actor code | Remove | Replay refers to it, so separate the two first |
| PiP: second scope render, eyecup, `pip_*` shaders, `pip_scopes.ltx`, `s3dss.script`, scope optimizations | Remove | Replaced in tests by the [second camera](#second-camera) |
| `pip_bench.*` | Remove or reduce | Replay, `r2_R_calculate.cpp` and level loading refer to it. Check what the renderer tests use |
| `pip_dlssg_math.h` | Split | Shared code uses it. Keep only the helpers the renderers need |
| DLSS-G bridge (`dx11_dlssg_bridge.*`, `dlssg_ngx_wrapper.*`) | Remove | Skipped when R5 is active |
| 3DSS shaders that already exist in OGSR | Restore OGSR's version | |
| Scope, SWR and GA documents, tools and profiling reports | Remove | They stay in the current repository |

## Second camera

**Decided by the owner on 23 December 2026.** Both renderers support a second view with its own culling, targets and history, and PiP is what exercises it today. The new repository gets a small test-only second camera instead. Real scope tests stay in the PiP repository.

- It must be able to prove separate visibility, history and exposure, and that switching it off removes its work.
- Reword Vulkan's N8 criteria from PiP to the second camera before Vulkan N8 starts.
- DX12's accepted N8 scope results stay valid as a record of the old repository.

## Steps

### Preparation (allowed now)

None of this needs the game lock or touches active checkouts. Use a separate clone on D:.

1. Complete the keep/remove list for all 186 fork files.
2. Rehearse step 3 on both branches and record the real conflicts and compile errors.
3. List which autotests and evidence need PiP or OGSR + GA.
4. Done: the PiP repository receives renderer updates as [pull requests](#updates-to-the-pip-repository).

**Finished DX12 work that is not in the final N8 build (list for later, not part of the move).** Branch `n8-ga-track` (`2b563dc19`), made for Gunslinger (GA) content: left-hand HUD attachments and the detector screen (`d8b23a748`), scripted HUD overrides and skinned consumables (`a8e3cc476`), R4 packing for malformed GA skin normals (`08c230b4c`), launcher UV words (`5e316bc83`), the source-colour blend for one artefact (`2b563dc19`), the animated detector numbers (part of `b40ec29d3`), and uncommitted bullet tracers in the scope image (not validated). The branch is on no remote. A bundle and a patch are in `D:\R5-Records\uncommitted-worktrees-20261230`.

### 1. Freeze

- Commit all accepted work, then tag both branches in the current repository.
- Create a Git bundle of all branches and tags on V: and prove it restores into an empty folder.
- Each lead lists where the evidence for every accepted phase is, and archives on V: whatever exists only on D: or E:. A first search did not find an archive copy for Vulkan N0-N2 or DX12 N0-N6 (`D:/R5Lead/phase-summaries/REVIEW.md`).
- Record tags, commit IDs, executable hashes and evidence locations in this file.

### 2. Create the repository

- The owner's archived fork `Murzinio/OGSR-Engine-Dlssg-Pip-scopes` was deleted on 23 December 2026. All four of its branches are contained in `origin`. GitHub users report a limit of one fork per account in a fork network, so it could have blocked the new one.
- Fork `OGSR/OGSR-Engine` as `OGSR-R5`.
- Push both renderer branches and their tags unchanged.
- **Set the default repository for `gh` in every checkout.** In a fork, pull requests target the parent by default, so an agent could open one on the original OGSR by mistake.
- Enable issues and Actions, which GitHub turns off in forks. Leave CI off until step 3 builds.
- A fork of a public repository is public from the start. Rehearse locally, not there.

### 3. Remove the unrelated features once

- Create `r5-strip` from `d023920df`. Restore OGSR's files from `034e05a` and keep the exceptions above. Use small commits per feature.
- Build it and run the CPU tests and an R4 smoke run.
- Merge `r5-strip` into both renderer branches. Fix the conflicts and the renderer code that still calls removed functions.

**Result of the DX12 rehearsal, 30 December 2026** (Release build and 1,307 CPU tests passed, no game run; report `D:/R5Lead/docs-migration/REHEARSAL-DX12.md`):

- Before restoring OGSR's files on `r5-strip`, make the replay tool independent of the scope and frame generation code. Keep the helpers it shares with them: screenshot, exposure, frustum and token helpers, back-buffer guards and replay timing.
- Expect about 16 merge conflicts for DX12, and changes in about ten files outside the 186-file list, five of them test routes.
- The old timing reader needs the output of the removed bench. Replace it before measuring routes.
- The rehearsal didn't build `r5-strip` on its own. That still has to be proven in the real step.
- The Vulkan rehearsal follows after N7 closes.

Working from the common starting point means the removal is written once and Git applies most of it to both branches.

### 4. Re-test each renderer

Against R4 from the same build, on vanilla OGSR: CPU tests, the replay routes with their existing thresholds, planted-fault controls, debug or validation layers, reload, resize and exit. Compare R4 itself before and after the removal to show that the reference did not change by accident. Do not carry old GA scope results over as proof for the new repository.

**Before the references are captured again:** copy the replay clock fix from Vulkan's V6 cycle 3 to DX12. Until that fix, reference replays depended on how long the PC had been running, because the sound clock started from the uptime. DX12 uses the same sound code.

**Two DX12 checks carried over from N8, first in line:**

- HDR readiness in the shipped native-only mode. The current tool needs a D3D11 reference picture, which that mode doesn't make, so the tool has to be extended.
- Done on 30 December: the debug layer start without RivaTuner's hooks (`RTSSHooksCompatibility=0` in the game's own environment) had 0 errors, 0 warnings and 0 live objects. The earlier 11 warnings and 39 live objects came from RivaTuner (ruling 652, one run against three).

### 5. Update to current OGSR

A separate change after step 4 passes, so a regression can be traced to either the removal or the update. Repeat the step 4 tests. Resolve the update once on `r5-strip`, then merge it into both renderer branches.

### 6b. Document the code

**Decided by the owner on 29 December 2026.** **Confirmed as part of the migration on 31 December 2026.** Runs after step 5, on both renderer branches, and finishes before performance work starts.

**The renderers are still separate then, so:**

- Shared files that are identical on both branches are documented once, and the same text goes into both.
- For shared files that differ, one worker does both versions together. The same function gets the same description, and a real difference is named.
- This also produces the list of shared files whose meaning differs, which the later combination needs.

**Who:** a GPT-6.3 Astra coordinator with Muse workers. Start with Muse Spark 1.3 Medium, and use High for the hardest files (frame order, GPU memory lifetime, scene collection). The owner allowed Muse Wonder for difficult tasks on 31 December. Check Muse's remaining usage before the start.

**What:** all code we added or changed for R5 DX12, R5 Vulkan and the shared part. Original OGSR code stays as it is.

- Every class, struct and function gets a short description: what it does and, where it matters, who owns the data, which thread calls it, what has to happen first and what a failure does. One line is enough for simple ones. Overloads and trivial accessors can share one.
- Lines that aren't obvious get a comment that says why: formulas, fixed numbers, barriers, ordering, and intended differences from R4 with the R4 source named.
- No comments that only repeat the code.
- Notes about phases, batches and workers ("N7 M4, Worker L") are replaced by what the code does. Author credits move to a contributors page and are not lost.
- One short, current architecture page per renderer, as the approved documentation layout already plans.

**How:**

1. Astra writes a one-page comment style with examples and tries it on three files of different kinds. The Tech Lead reviews them before the rest starts.
2. Work goes by module, one worker per file. The worker reads the callers and the R4 counterpart first.
3. Only comments change. A script compares every file with comments removed before and after; any difference fails.
4. Shader source inside C++ strings needs care: a comment there changes the text that shader hashes and the prebuilt shader table can depend on. Put comments above the string unless it is shown that the hash ignores them.
5. Astra checks a fresh random sample of every module against the code and sends the module back if a description is materially wrong. In the first pass of the code index, 29 of 35 sampled automatic descriptions were wrong, so this check is required.
6. A script lists classes and functions without a description. It has to report none, apart from a named list of exceptions, and runs in CI afterwards.
7. At the end: build, CPU tests and one smoke run per renderer.

Splitting very large files such as `r5_native_live.h` (about 11,000 lines) is separate work with its own tests and is not part of this step.

### 6c. Clean up the existing documentation

**Part of the migration.** The owner approved the layout on 29 December 2026: proposal `D:/R5Lead/docs-migration/PROPOSAL.md`, with drafts of the index, the rules in force and the code map in the same folder.

- One current page per topic on `main`, for both renderers: architecture, build, test, tools, rules, roadmap, evidence. One design page per renderer.
- An agent reads only the start page, the rules and the one page it needs. The proposal sets the size limit.
- Tool instructions stay beside their tool.
- Of 474 different documents, 135 stay, 91 are merged into the current pages, 191 are kept only at the archive tags and 56 stay in the PiP repository. One is undecided. These are the numbers of 30 December; refresh them after the freeze.
- Before a page is removed, check that its original can be opened at a frozen tag. Limits, failed tests and author credits are never dropped in a merge.
- Refresh the Vulkan drafts first, because they were written before N7 closed.
- At the end: every link and cited commit resolves, and no private path or name is left on a public page.

### 7. Move the project setup

The two renderers stay on their own branches and have separate builds until they are combined. `main` holds the cleaned OGSR code with R4, the project pages and links to both branches.

- One dashboard for both renderers, without the closed research views. The current public pages stay as the record.
- CI, release packaging and the Drive uploader with its secrets.
- Open R5 issues (#18, and the R5 parts of #12), recreated with links to the originals.
- `README`, `CLAUDE.md`, `AGENTS.md` and a short architecture page that uses the new names.
- Links that point to `main` or to moved files. Links to a commit in the current repository keep working.
- T3 project, agent memories, worktrees and test installs.
- Old releases stay where they are, with a link from the new `README`.

### 8. Close the old location

- Mark the renderer branches in the current repository as moved. Do not delete them.
- Close pull request #17 once its replacement download exists.

## After the migration

**Decided by the owner on 31 December 2026:** the renderers are not combined during the migration. Step 6 keeps its number, because other documents refer to it, but it is separate work that starts after step 8. Documentation (6b and 6c) stays in the migration.

**Order recommended by the Tech Lead, not decided yet:** combine first, then performance work. Shared repairs are then written and tested once instead of twice.

### 6. Combine the renderers

- Remove Vulkan's old collection route first.
- Merge both into one `main` with R4, R5 DX12 and R5 Vulkan selectable at startup.
- Use one copy of the shared scene collection, behind the small backend interface that Vulkan V3 introduces.
- Prove that each renderer still matches its result from step 5.
- Until then, a fix to shared code goes into both branches, with its comments, and the drift numbers are checked at every phase close.
- **Before starting:** repeat the drift audit on the closed N7 and N8 revisions and estimate the step again.

This is the largest piece of work here. It gets its own batch plan and needs the owner's separate approval.

## Risks

| Risk | Handling |
|---|---|
| **Merging R5 back into the PiP repository deletes PiP there**, because the removal is part of the history | First merge the frozen pre-removal branch normally. Then record `r5-strip` as merged with `git merge -s ours`. Later merges bring only new work. Rehearse this before promising it to Maarten |
| Uncommitted candidate work gets lost | Freeze only accepted, committed revisions |
| Evidence stops being reproducible | Keep the original tags, bundle, executables and V: archives |
| GitHub's email privacy check rejects the push | Per GitHub's documentation only the newest pushed commit is checked. Make that commit with the noreply address |
| Licence | OGSR's licence forbids commercial use. Keep `LICENSE.md` and all author credits |

## Done when

- A fresh clone of each renderer branch builds in CI and passes the CPU tests.
- R5 DX12 and R5 Vulkan each start on vanilla OGSR from their own build, with R4 as the default in both, and pass step 4's tests again after step 5.
- No PiP, body cam, DLSS-G or scope content remains, apart from the listed exceptions.
- Commit IDs cited in the documents resolve in the new repository.
- Every R5 class and function has a description, and the approved documentation layout is in place.
- The owner has played both renderers and approved the switch.

Until then, the frozen branches in the current repository are the fallback.

## Watch item: renderer drift

Not an action for now. Check it at each phase close and record the numbers here.

| Date | Revisions | Merge conflicts | Shared `level_*` headers in `ogsr_engine/Include` |
|---|---|---|---|
| 23 December 2026 | DX12 `d1c6ee9f0`, Vulkan `dc6aa230d` | 96 (55 of them files added separately on both sides) | 78 identical, 1 different (`level_view.h`, comments only), 7 only on Vulkan, 13 only on DX12 |
| 31 December 2026 | DX12 `cfda15cf5`, Vulkan `42ea14b84` (cycle 2, not closed) | 235 (158 of them files added separately on both sides) | 40 identical, 44 different, 17 only on Vulkan, 33 only on DX12 |

The portable data formats are nearly aligned, because Vulkan V1 imported them from DX12. The drift is mostly in how each branch is wired into the engine. DX12's uncommitted N8 M2 work is not counted and will add to it.

That paragraph describes 23 December. On 31 December, the 44 differing headers differ by 604 added and 2,716 removed lines from DX12 to Vulkan: 8 by up to 20 lines, 27 by 21 to 100 and 9 by more than 100. Whether a header only gained features on one side or changed its meaning has not been checked. That is the first task of the new audit.

**Drift audit, 23 December 2026** (Claude Opus 5.6, reading only, nothing built or run): `D:/R5Lead/drift-audit/REPORT.md`, with `drift.py` to repeat the numbers.

- 95 files conflict: 72 mechanical, 23 need judgement. The count rises with every file one side imports from the other, so watch the headers and one-sided fixes instead.
- Another 20 engine files merge without a conflict although both sides changed them. At least two of those merges would not compile or link, so check all 20 by hand.
- Six defects are fixed on one side only. Both leads have the list.
- Step 6 is estimated at five or six batches if Vulkan's old collection route is removed before the merge and both renderers share V3's backend interface.

**Act before step 6 if** a shared header changes meaning on one side only, the same collection bug has to be fixed twice, or DX12 cannot adopt Vulkan V3's backend interface. The audit found the second case already, which is why the leads were told now.

## Test resolution

Tests run at 2560x1440, which doesn't fit the second test monitor (DELL P2423, 1920x1200). **Decided by the owner on 24 December 2026:** switch to **1920x1080** at step 4, not earlier.

- Before then, a new size would invalidate the stored R4 captures, byte-identity checks and pixel counts that N8 and N7 are measured against. Some scripts also have 2560x1440 written in.
- In step 4 every R4 reference is captured again anyway.
- 1920x1080 keeps the 16:9 shape, so the camera sees the same objects as today. 1920x1200 is 16:10: the engine keeps the vertical field of view and narrows the horizontal one, which changes what is drawn.
- Image limits were chosen at 2560x1440. Score both sizes once in step 4 before relying on the smaller one, and keep one 2560x1440 run per renderer.

## Updates to the PiP repository

**Recommended by the Tech Lead on 24 December 2026, approved by the owner on 31 December 2026.**

- `OGSR-R5` is the only place where renderer code is developed. The PiP repository receives it and keeps ownership of PiP, DLSS-G and scope content.
- Updates arrive as one pull request per accepted R5 milestone or release, not continuously. Maarten decides when to merge.
- GitHub allows this because both repositories are forks of `OGSR/OGSR-Engine`. For the first update, push the prepared branch to the PiP repository itself (we have push access) and open the pull request there, because its merge setup only makes sense in that repository.
- The first pull request does the one-time setup described under [Risks](#risks), so the removal of PiP is never merged there. We prepare it and test PiP and DLSS-G with R4 before handing it over.
- Renderer bugs found in the PiP repository are fixed in `OGSR-R5` and come back with the next update. Fixes to the PiP integration stay there.
- PiP support inside R5 DX12 and R5 Vulkan is a separate piece of work for the PiP repository. It is not promised as part of an update.

## Decisions

| Decision | Outcome | Date |
|---|---|---|
| Repository name | `OGSR-R5` | 24 December 2026 |
| Old notes | Readable only at the archive tags, not in a folder on `main` | 24 December 2026 |
| Dashboard | One for both renderers, without the closed research views; current public pages stay | 24 December 2026 |
| Phase summaries | Drafted by Claude Sonnet 5.6 Low and checked by Claude Opus 5.6 on 24 December, in `D:/R5Lead/phase-summaries`. The overflow files move with them | 24 December 2026 |
| Owner playtests | At the end of each phase, not during it | 24 December 2026 |
| Test resolution | 1920x1080 from step 4 ([reasons](#test-resolution)) | 24 December 2026 |
| Gunslinger (GA) install for DX12 | Allowed for the rest of N8 beyond scopes, for content vanilla OGSR doesn't have. Everything must later be shown to run on vanilla OGSR. The Tech Lead made that a condition for closing N8 | 25 December 2026 |
| Start of the migration | Only after the owner's explicit approval, also when both phases are closed | 28 December 2026 |
| Scope | Cordon working and optimized first. Other levels are out of scope until the owner asks for them | 28 December 2026 |
| Pause before the migration | Each track stops all work when its phase closes (DX12 N8, Vulkan N7) and waits for the migration | 28 December 2026 |
| Freezes in DX12 | Freezes during play are fixed within N8. Low frame rate is N9 work, after the migration | 28 December 2026 |
| Documentation layout | Approved as drafted by GPT-6.3 Astra in `D:/R5Lead/docs-migration/PROPOSAL.md`: one current page per topic, tool notes beside their tools, a size limit on what each role reads at the start, everything else unchanged at the archive tags. Nothing moves before the migration is approved | 29 December 2026 |
| Code documentation | During the migration, on both branches, by an Astra coordinator with Muse workers: a short description for every function and class, and comments on lines that aren't obvious ([step 6b](#6b-document-the-code)) | 29 December 2026 |
| Combining the renderers | Not during the migration. [Separate work after it](#after-the-migration) | 31 December 2026 |
| Start of the migration | Approved | 31 December 2026 |
| Workers for the migration | Mistral 5 Flash (high) by default, Muse Wonder for more difficult tasks | 31 December 2026 |
| Renderer updates for the PiP repository | [Pull requests from `OGSR-R5`](#updates-to-the-pip-repository) | 31 December 2026 |
| Performance work | After the migration: measure first, then Gemini Neon and Astra review the code with the results ([plan](R5_PERFORMANCE_PLAN.md)) | 29 December 2026 |

## Open decisions

| Decision | Recommendation | Needed by |
|---|---|---|
| Order after the migration: combining or performance work first | Combine first | When the migration is done |
