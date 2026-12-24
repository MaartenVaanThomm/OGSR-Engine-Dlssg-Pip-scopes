# Moving R5 DX12 and R5 Vulkan into one repository

**Author — GPT-6.3 Astra (Codex) · 20 December 2026**

**Replaced by the newer `R5_MIGRATION_PLAN.md`, not on this branch yet (24 December 2026, Claude Opus 5.6). Kept for history.**

**Proposal for after both N10 reviews.** First complete the [shared view layer, issue #18](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/issues/18) inside OGSR. Prove that both backends can run behind the same interface before deciding whether to split the repositories. This proposal adds no requirements to N8–N10 and authorizes no release or history rewrite.

## Why consider a separate repository?

R5 currently spans engine headers, R4 scene collection, backend code, shaders, replay tools and tests on divergent branches. A change to how the engine describes a view can affect both backends. Today the second backend may have to rediscover the assumptions behind the first implementation. Moving files alone would preserve that coupling and make fixes span two repositories.

The main engineering benefit comes from a shared interface and test suite. A separate repository becomes useful once renderer changes can be developed, reviewed and shipped independently. OGSR would be the first consumer. Support for other X-Ray forks is a possible benefit, contingent on each fork supplying an adapter.

| Expected benefit | How to demonstrate it before extraction |
|---|---|
| Less duplicate DX12 and Vulkan work | Implement one change to view validation or history reset once and exercise it against both backends. |
| Faster debugging | Reproduce a rendering defect with a small recorded input or synthetic scene without booting the game. Keep live gameplay checks for integration. |
| Safer upgrades | Pin OGSR to a tested renderer revision, test an upgrade in CI and roll back by reverting the pin. |
| Clearer ownership | A backend-only fix builds and passes renderer tests without editing engine source. A gameplay change that leaves the contract intact needs no renderer release. |
| Independence from OGSR internals | A minimal test host renders a frame using only public headers, documented services and redistributable assets. |

**Cost and decision rule.** Separate repositories add dependency setup, version skew, two CI pipelines and coordinated changes when the interface evolves. Measure clean build time, test turnaround and how often recent changes would have required paired PRs. Record examples and the two maintainers' recommendation. If routine work still needs simultaneous edits, keep the library in OGSR and revisit after the interface stabilizes. A repository split alone provides no FPS gain.

## 1. Establish the boundary inside OGSR

Start from the accepted [DX12 plan](../../DX12_NATIVE_PLAN.md) and [Vulkan plan](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/vulkan-native/docs/VULKAN_REAL_LEVELS_PLAN.md) results. Record each backend's supported profiles, known gaps, matched R4 controls and performance variation. Keep R4 independently buildable throughout.

| Owner | Responsibilities |
|---|---|
| OGSR and its adapter | Simulation, game objects, input, window lifecycle, asset lookup, game settings and conversion of engine data into renderer inputs. Retain the R4 path here. |
| Shared view preparation in OGSR | Camera requests, portal traversal, visibility candidates, LOD policy, object poses, light collection and UI draw data. Produce immutable per-view packets. Keep X-Ray callbacks and world access here. |
| R5 public interface and common code | Packet definitions and validation, resource handles, frame submission, history rules, material semantics, diagnostics and capability reporting. |
| R5 DX12 and Vulkan backends | API devices, pipelines, allocation, synchronization, GPU culling, shader execution and presentation. Share code where behavior actually agrees. |

Use the off-screen lens reflection example from issue #18 as a boundary test. OGSR prepares a third camera with its own visibility set. R5 renders it into a texture. A target outside the main frustum must appear there without changing main or PiP visibility, exposure or temporal history. Disabling the view must remove its work.

Document stable view and object identities, previous transforms, jitter, exposure, color space, reset events, resource lifetimes, threading and error handling. Define who owns packet memory until GPU retirement. Keep engine globals, engine allocators and private X-Ray types out of public headers. Prefer a source-built library first. Decide on a stable binary ABI only if a consumer needs one.

## 2. Prove the library before moving it

1. Inventory both branches by responsibility. Under `ogsr_engine`, inspect `Include/level_*`, `Layers/xrRenderDX10/r5_*` and `Layers/xrRenderPC_R4/*`. Separate DX12's `level_view_bridge.h` and `level_live_bridge.h` and Vulkan's `vk_*` adapters from portable code. Compare both versions of `level_view.h` field by field. A shared filename does not establish compatible semantics.
2. Introduce an in-tree library with `include/r5`, `src/common`, `src/dx12`, `src/vulkan`, `shaders`, `tests`, `tools` and `docs`. Keep the dependency direction OGSR → adapter → R5. Split mixed files in reviewed commits. Separate mechanical moves from behavior changes so reviewers can follow their origins.
3. Build DX12 alone, Vulkan alone and both together. Build a minimal host without OGSR include paths or private game data. Test packet validation, synthetic replay, resource retirement, scene changes and error paths. Keep game fixtures in the engine integration suite.
4. Compare each backend against its own frozen pre-refactor build and R4 controls. Check main and PiP images, animated equipment, zoom transitions, TAA, post effects, UI, reload, resize and shutdown. Retain the existing tolerances and negative controls. Check HDR only for configurations already qualified.
5. Repeat the accepted N9/N10 workloads at matched quality. Compare median and p95 frame time, CPU submission cost, memory and loading against measured run-to-run variation. Investigate regressions before proposing extraction. Keep clean timing runs separate from instrumented correctness runs.

**Decision point.** Proceed only after both backends pass the same contract tests, OGSR integration still meets the accepted baselines, the minimal host works and the owner approves the repository split. Record the repository owner, name, visibility, license review, maintainers and supported build matrix at that point.

## 3. Preserve Git history

The two development paths already share a Git graph. At planning time `dx12-n7-interactive` at `e67c85aba` and `vulkan-native` at `6371688d2` shared merge base `712683f1d`. These are orientation points only. Recompute the graph and use the accepted revisions at migration time.

1. **Freeze sources.** Inventory remote and local branches, tags, worktrees, submodules, LFS objects and unpublished changes. Include research, R4 instrumentation, native development, interactive and later integration branches that contributed to either backend. Resolve private patches and uncommitted inputs with their owners. A mirror clone cannot capture a dirty working tree.
2. **Back up and rehearse.** Save full ref IDs, create and verify a restorable Git bundle of approved refs, and back up any required LFS objects separately. Keep the original OGSR history intact. Rehearse on a disposable mirror and restore the backup into a second checkout to prove recovery.
3. **Map historical paths.** Trace renames, copies, deleted prototypes and split files back to initial research. Inspect `tools/dx12_research`, `tools/vulkan_research`, `tools/renderer_research`, tests, shader sources, design decisions and attribution records. Record include, exclude and mixed-file decisions per historical path. Audit historical blobs for distribution rights, secrets, private captures, game assets and third-party SDK binaries before publication.
4. **Filter once across both lineages.** Run a pinned version of `git filter-repo` on the disposable mirror with the reviewed historical paths and refs. Preserve original paths initially to avoid collisions. Keep each backend tip on a distinct import branch. Reconcile divergent common files with explicit merge commits and reviewed resolutions. Use ordinary follow-up commits for the final layout. Avoid squashing, copying only the latest tree or flattening the two branches.
5. **Account for changed identities.** Retain the tool's commit and ref maps, complete path rules, source ref list, tool version and reproducible commands. Record every omitted or collapsed commit and why. Preserve authors, committers, dates, messages, AI model trailers and document bylines where retained. Rewritten hashes change and original signatures cannot authenticate rewritten objects. Keep original signed refs in OGSR and sign new release tags separately.
6. **Verify provenance.** Run `git fsck --full` and compare exported source trees against the approved file inventory by content hash before layout changes. Trace representative DX12, Vulkan, shared and renamed files from research to the accepted tips. Verify shared ancestors, retained merge parents and intentional exceptions. Review mixed engine/renderer commits against the originals. Publish a migration manifest linking old and new full IDs, source repositories, tags and verification results. Keep sensitive audit details private.

Retain original issues, PRs, reviews and historical build references in OGSR. Link them from the new documentation and provide a lookup for old hashes. Git filtering does not transfer GitHub discussions, CI artifacts or release downloads.

## 4. Switch OGSR to the extracted library

1. Create a private staging repository after approval. Push only reviewed refs. Give both backends one main development branch and keep historical import refs available. Build from a clean clone with no dependency on the developer's local paths.
2. Start with an exact Git submodule pin at the proven library path. Document recursive checkout, offline dependency preparation and the local development workflow. Test fresh clones, CI, packaging and shader deployment before adopting the pin. If the submodule disrupts existing source archive builds, evaluate a versioned source package with a recorded digest instead.
3. Run renderer CI for portable tests and each backend. Run OGSR integration CI against the pinned revision and candidate upgrades. Exercise OGSR-only gameplay and separate GA scope fixtures. Require matched gameplay, desktop recovery and a manual play check before switching the default. Keep private captures outside Git.
4. Land the engine switch as a reversible change that replaces the in-tree library with the tested dependency. Tag the last in-tree OGSR build, the initial standalone R5 release and the first OGSR consumer. Record the exact engine, renderer, shaders and build tool versions together. Keep the existing R4 fallback available.
5. After cutover, land compatible renderer changes first, then update the OGSR pin in a separate tested PR. For breaking changes, support the old and new contract during the transition or coordinate a versioned adapter update. Record supported engine/renderer pairs and ownership of cross-repository defects.

## Rollback and completion

Before cutover, discard a failed staging import and repeat from the frozen backup. After cutover, revert the OGSR integration change to restore the last tested in-tree build. For a later renderer regression, revert the dependency pin and matching shaders together. Rehearse both recoveries from clean checkouts and verify launch, gameplay and R4 selection.

Close the migration only when both backends pass the agreed baselines, history and attribution checks are signed off, a fresh OGSR checkout builds from its pin, and a maintainer has reproduced the rollback. Keep the original OGSR repository and its historical tags accessible.

## Optional future idea — R5 as a rendering framework for X-Ray forks

**Exploratory only · 21 December 2026.** This idea has no approved scope, schedule or milestones. Repository extraction can succeed with OGSR as the only consumer. Supporting another engine, publishing a stable API or shipping a viewer would each require a separate decision.

R5 could eventually let X-Ray forks share DX12 and Vulkan rendering while keeping their own gameplay, simulation, scripting and mod behavior. OGSR would be the first consumer. Each participating fork could maintain an adapter that supplies views, scene data, lights, animation and UI to R5. A fix to temporal reconstruction or scope composition could then reach several forks through a renderer update.

The main question is how much existing content would work across forks. Optional compatibility modules could handle common X-Ray mesh, material and texture conventions. Each adapter could retain its fork's rules for visibility, weather and weapon behavior. Differences in shaders and mod assumptions could make compatibility expensive to maintain.

One possible experiment is a standalone **R5 Viewer** built on the existing replay tools. It could replay a small redistributable scene, compare DX12 and Vulkan at the same frame and inspect individual passes without loading a save. Measure whether this shortens debugging while still reproducing defects seen in live gameplay.

If another fork's maintainers express interest, a small joint experiment could test one representative scene through their adapter. Record which changes stay in the adapter, which require changes to R5 and how much ongoing testing each side would own. Use that evidence to decide whether broader support is worth pursuing.
