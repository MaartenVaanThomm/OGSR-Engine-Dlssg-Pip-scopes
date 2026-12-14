# N6.1 · Dynamic rigid meshes, engine side

**Author: Claude Sonnet 5.5 (Anthropic, `claude-sonnet-5-5`), 14 December 2026; revised the same day (issue order, empty-stream sentinel, rigidFrame gate).** Ported from the DX12 N6 M1 producer at `06b78850d` (DeepSeek V4.1 Flash producer and accounting, Muse Spark 1.3 issue observer and lifetime table, MiMo V2.6 Pro portable packet, Mistral Large 4 D3D11 diagnostic pass). Base: `vulkan-native` at `710da66d7`. Engine side only; the DLL side (ABI 8, `rigidFrame`, `main.rigid`) is a separate worker.

**Matched control (`-r4_rigid_control`) added by Claude Sonnet 5.5 (Anthropic, `claude-sonnet-5-5`), 14 December 2026**, on `vulkan-native` at `e8ea56c34`, porting the selection and restoration idea of the DX12 opaque control `c90b0abdc` (Muse Spark 1.3; see `87e2feb47:docs/renderer/N6_GAMEPLAY.md`). Engine side only, CPU checks only; not built or run in game.

## Command lines

Both extend the existing N5 atmosphere route and add exactly one switch.

| Run | Switches (added switch in bold) |
| --- | --- |
| Vulkan | `-renderer_r5_vk -vk_controls -vk_world -vk_live -vk_textures -vk_surface -vk_foliage -vk_atmosphere` **`-vk_rigid`** `-load <save>` (plus the usual N5 replay switches) |
| R4 control | `-r4_atmosphere -r4_foliage -r4_surface -r4_live_world` **`-r4_rigid`** `-start server(escape)` (plus the same replay switches) |

A third, R4-only switch selects the matched control described in [Matched control](#matched-control): `-r4_rigid_control`, on top of the R4 control line and with `-immersion_sim -immersion_replay <file> -immersion_reference`. It is opt-in; the ordinary `-r4_rigid` full control is unchanged without it.

`-vk_rigid` requires `-vk_atmosphere`, `-r4_rigid` requires `-r4_atmosphere`. Duplicates, both rigid switches, a rigid switch on the other backend's atmosphere pair, or no atmosphere at all select `Mode::invalid`. Matching is exact and case sensitive. Without the switch nothing changes: R4 stays the default, and the 15 N5 samples and the 2551-play wall replay take no new branch.

## What runs

| Step | Vulkan (CPU only, no D3D device) | R4 control |
| --- | --- | --- |
| Level | `VkLevelWorld::loadVisibility` / `unloadVisibility` call `cordon_rigid::onLevelLoad/Unload` | `registerLiveReference` / `CRender::level_Unload` |
| Dynamic walk | `CRender::main_pass_dynamic_cpu` after `main_pass_static` | the normal `main_pass_dynamic` job |
| Entry | `VkLoadingRenderer::add_Visual` forwards to `CRender::add_Visual` only while `cordon_rigid::collecting` | unchanged |
| Harvest | `r_dsgraph_insert_dynamic` calls `cordon_rigid::observe` after the SSA discard and returns before any shader lookup | same call, then R4 continues and renders as before |
| Commit | `VkLevelWorld::frame` | `CRender::End` after `r_main.sync()` |
| Output | `rigidFrame(...same args as litFrame, rigid, rigidCount)`; the DLL writes `main.rigid`. An active view with zero draws passes a non-null sentinel `RigidDraw` and count 0 (`vk_rigid::rigidPointer`), because a null pointer means inactive in ABI 8 | `r4_level_diagnostic.h` appends the rigid pass after static on the same LESS depth buffer and writes `main.rigid` |

Candidates are the structural dynamic set, taken before shader selection, by one rule on both routes: immediate context, normal phase, not HUD, not invisible, above the SSA discard, first insertion per marker. Particle visuals (types 8 and 9) are not candidates. Classification is by the actual visual type and `CSkeletonX::RenderMode`: types 4/5 in `RM_SINGLE` are selected, other skeleton parts count as `multi`, everything else as `other`. A selected part carries the whole CPU vertex block (`vertBoned1W` position and normal), the whole `u16` index replica, the exact slide window `CSkeletonX_PM` selects for `calcLOD(ssa)` (or the full ST range) and `mul_43(xform, LL_GetTransform_R(bone))`. Identity is net id plus the per-registration lifetime from `xr_object_list.cpp` (mutex-guarded, cleared per level), model-name hash, child and bone. The stream is sorted into the canonical `(object, lifetime, model, child)` order, so submission order does not depend on traversal ties or addresses. `level_rigid::History` keeps continuity only over consecutive device frames of one generation and is cleared on unload.

## Log rows

One `LEVELRIGID <dev> main <total> <selected> <multi> <other> <history> <digest16>` per `CORDONLIVE` with `play >= 0`, on both sides, in device order, with `total = selected + multi + other`. Optional `LEVELRIGIDKEY <dev> main <selected> <hash16>` (26-word key rows, DX12 layout) on both sides. `LEVELRIGIDISSUE <dev> main <issued> <hash16>` on the R4 control only. Failures are `LEVELIVE error <token>`, `LEVELRIGIDISSUE error <dev> main <token>`; there are no other `LEVELRIGID*` lines. Any failure is sticky and fails closed: the Vulkan frame returns false, the R4 reference frame is refused.

## Independent R4 check

`r__dsgraph_render.cpp` brackets each real priority-0, pass-0 leaf; `dx10R_Backend_Runtime.h` reports the actual indexed range, applied world matrix and confirmation. Every really issued rigid call must equal exactly one selected draw (object, lifetime, model, child, bone, range, vertex bound, exact world bits) and no draw may be issued twice. The observer numbers the calls 0..n-1 as they happen; `vk_rigid::matchIssued` checks those ordinals and the one-to-one membership, and `LEVELRIGIDISSUE` hashes the rows in the actual R4 issue order. Nothing is sorted or renumbered. R4 groups by process-local addresses, so that order can differ from the canonical diagnostic stream and between launches: the issue digest is not launch-stable and must not be compared with `LEVELRIGIDKEY` or across runs. The canonical order is kept only for the submitted diagnostic draws and `LEVELRIGIDKEY`. The selected set may be larger than the issued set (see limitations).

## Dependencies

- `ogsr_engine/Include/vk_game_api.h` ABI 8 with `vk_game::RigidDraw` and `Api::rigidFrame` (DLL worker). `Device_create.cpp` rejects an ABI 8 module without `rigidFrame` at startup, like `litFrame`, whether or not `-vk_rigid` is given.
- Stock DX12 files, unchanged: `level_rigid.h`, `level_rigid_shader.h`, `level_object_lifetime.h`, `r4_rigid.h`, `tests/test_level_rigid.cpp`.
- New: `Include/vk_rigid.h`, `Layers/xrRenderPC_R4/cordon_rigid.h`, `r4_rigid_issue.h`, `tests/test_vk_rigid.cpp`.

## Matched control

**Why.** The first full R4 against Vulkan comparison over 2,229 plays gave 1,807 `LEVELRIGID` mismatches (908 count, 1,394 key). At play 50 the selected set was identical (64 draws) but the world transforms of objects 8485 and 8893 differed; at play 250 four transforms (8485, 8893, 8911, 34022) and 59 ID pixels differed. Static, tree and atmosphere streams matched exactly. The full R4 frame visits and updates objects that the CPU-only Vulkan route never touches. DX12 saw the same on its full control and fixed it with a separate opaque control. The cause of the pose differences is **not proven** here: this switch removes the workload differences listed below so a repeat comparison can show whether they were the cause.

**Gate.** `-r4_rigid_control` is accepted only with `-r4_rigid` (and so the R4 atmosphere chain and `-r4_live_world`) and `-immersion_reference`. `Select()` returns `Mode::invalid` for: a missing `-r4_rigid`, a missing `-immersion_reference`, a duplicate `-r4_rigid_control`, a duplicate `-immersion_reference` while the control is requested, `-vk_rigid` or a Vulkan game start, and another renderer. Matching is exact and case sensitive; lookalike tokens request nothing. At `Render()` time `ImmersionReplay::ReferenceActive()` must hold, otherwise the run fails closed once with `LEVELIVE error rigid_control_requires_reference`, no frame is committed, no sampled output exists, and the full path is never used instead. The marker `LEVELOPAQUE control=1` is logged exactly once per control process, at the first matched opaque view while the producer is healthy.

**What stays real R4.** Sky and base-target clear, `phase_scene_prepare` / `phase_scene_begin`, the static graph, the priority 0 dynamic graph with its per-leaf observer (`r4rigid`), the harvest, `commitControl`, `LEVELRIGID`, `LEVELRIGIDKEY`, `LEVELRIGIDISSUE` and the diagnostic pass after `CRender::End`.

**What follows the Vulkan task set.**

| Area | Full R4 control | Matched control | Vulkan route |
| --- | --- | --- | --- |
| Sun, light export, rain, weather, shadows | scheduled in `CalculateInternal` | not scheduled | none |
| Details | `OnFrame` starts the calculation job | not started | none |
| Asynchronous bones and particles | `calculate_bones_async`, `calculate_particles_async` | not scheduled; bones are computed by the walk (`add_leafs_dynamic`, `CalculateBones(TRUE)`) | by the walk |
| Sector update | async job from `CalculateInternal`, concurrent with the static pass | synchronous, at the start of the dynamic walk, after the static pass | synchronous, after the static pass |
| ROS and light tracking updates | in the dynamic job | skipped | none |
| HUD walk (`Render_MAIN`) | in the dynamic job | skipped | none |
| PiP lens pass (`RenderPipScopePass`) | runs before the main view | skipped | none |
| Dynamic list vs static graph | dynamic job runs while the static graph issues | dynamic list joined before any static draw | walked before submission |
| Frame tail | light export wait, occlusion, part 1, wall marks, rain, sun, lights, combine | return after `r4attach::gbuffer`, base target restored (`EndTemporalUpscaleInput`, `u_setrt`, `rmNormal`, `r4draw::finish`) | none |

HOM is unchanged: both routes dispatch it before the static pass and test it per object in the walk. Data races: with no asynchronous bone, particle, sun or rain jobs, the only thread that touches dynamic objects after the static join is the single dynamic job, and the render thread waits for it before issuing. The walk still runs on a pool thread, whereas Vulkan walks on the render thread; reference mode already removes the thread-dependent `::Random` draws in the skeleton bounds update.

**Files.** `Include/vk_startup_options.h` (option, `matchedRigidControl()`), `Layers/xrRenderPC_R4/cordon_rigid.h` (`matched()`, `checkMatchedRender()`, `markMatchedView()`), `r4_R_render.cpp`, `r2_R_calculate.cpp`, `r4.cpp` (every branch gated on `matched()`). No Vulkan files, no observer, producer, validator or diagnostic pass changes.

**Matched control limitations.**

1. Not built in the solution and not run in game: this worker had no engine build, GPU or install access. The engine edits are code-reviewed against `c90b0abdc` and this branch only; `VkStartup` is the only code that was compiled and run (19 tests).
2. Skipping the PiP lens pass, the HUD walk and the ROS updates goes beyond what `c90b0abdc` skipped. They are in the matched set because the Vulkan route has none of them. If a repeat comparison still differs, they are the first things to put back one at a time.
3. The matched control writes no PiP views and its G-buffer is never lit or combined; only the diagnostic pass output is meaningful.
4. The replay checkers and `startup.py`-style gates do not know the new switch or the `LEVELOPAQUE control=1` line yet; they were not changed.
5. Whether the matched control removes the 1,807 mismatches is untested.

## Limitations

1. **Selection is structural, not opaque-pass-0.** The CPU-only route has no shader or priority, so translucent or sorted skeleton parts are selected too; the R4 diagnostic draws them opaque. `LEVELRIGIDISSUE` therefore proves transforms and ranges of what R4 really issued, not the equality of both sets.
2. **Particles are excluded**, so `other` ignores particle visuals; other non-skeleton dynamic visuals count.
3. **Main view only**: no PiP rows, no HUD, first-person or multi-bone coverage (later milestones).
4. **Object attachments that repeat one model** on one owner share `(object, lifetime, model, child)` and fail the view closed, as in DX12.
5. R4 observer needs a Release (`NDEBUG`) build; a Debug build fails closed with `observer_missing`.
6. The DLL must treat the sentinel as unreadable (count 0); this worker only checks the engine side against the ABI header.
7. Not run in-game: this worker had no GPU, game or install access. Vulkan `frame()` and the R4 hooks are code-reviewed against the DX12 originals and the CPU tests below, and syntax-checked where the dependencies allowed. The CPU tests were rebuilt in isolation against the stock portable sources and the real ABI 8 `vk_game_api.h`; no engine or solution build was done.

## Tests

`tests\run_tests.cmd VkRigid`, `VkStartup` (the matched control adds `MatchedRigidControlNeedsRigidAndReferenceAndStaysOptIn`: accepted pair, opt-in, missing `-r4_rigid`, missing `-immersion_reference`, duplicates, mixed backends, other renderers, lookalikes, cleared flags): accounting, canonical order, duplicate and malformed tokens, history over consecutive frames with animated motion, key hash and exact rows against an independent reference, issue matching in actual issue order (reordered legitimate calls change the hash but still verify), the non-null empty-stream sentinel, ABI 8 marshalling, mesh-cache aliasing, draw limit, and the new option combinations.
