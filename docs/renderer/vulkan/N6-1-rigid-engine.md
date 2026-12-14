# N6.1 · Dynamic rigid meshes, engine side

**Author: Claude Sonnet 5.5 (Anthropic, `claude-sonnet-5-5`), 14 December 2026; revised the same day (issue order, empty-stream sentinel, rigidFrame gate).** Ported from the DX12 N6 M1 producer at `06b78850d` (DeepSeek V4.1 Flash producer and accounting, Muse Spark 1.3 issue observer and lifetime table, MiMo V2.6 Pro portable packet, Mistral Large 4 D3D11 diagnostic pass). Base: `vulkan-native` at `710da66d7`. Engine side only; the DLL side (ABI 8, `rigidFrame`, `main.rigid`) is a separate worker.

## Command lines

Both extend the existing N5 atmosphere route and add exactly one switch.

| Run | Switches (added switch in bold) |
| --- | --- |
| Vulkan | `-renderer_r5_vk -vk_controls -vk_world -vk_live -vk_textures -vk_surface -vk_foliage -vk_atmosphere` **`-vk_rigid`** `-load <save>` (plus the usual N5 replay switches) |
| R4 control | `-r4_atmosphere -r4_foliage -r4_surface -r4_live_world` **`-r4_rigid`** `-start server(escape)` (plus the same replay switches) |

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

## Limitations

1. **Selection is structural, not opaque-pass-0.** The CPU-only route has no shader or priority, so translucent or sorted skeleton parts are selected too; the R4 diagnostic draws them opaque. `LEVELRIGIDISSUE` therefore proves transforms and ranges of what R4 really issued, not the equality of both sets.
2. **Particles are excluded**, so `other` ignores particle visuals; other non-skeleton dynamic visuals count.
3. **Main view only**: no PiP rows, no HUD, first-person or multi-bone coverage (later milestones).
4. **Object attachments that repeat one model** on one owner share `(object, lifetime, model, child)` and fail the view closed, as in DX12.
5. R4 observer needs a Release (`NDEBUG`) build; a Debug build fails closed with `observer_missing`.
6. The DLL must treat the sentinel as unreadable (count 0); this worker only checks the engine side against the ABI header.
7. Not run in-game: this worker had no GPU, game or install access. Vulkan `frame()` and the R4 hooks are code-reviewed against the DX12 originals and the CPU tests below, and syntax-checked where the dependencies allowed. The CPU tests were rebuilt in isolation against the stock portable sources and the real ABI 8 `vk_game_api.h`; no engine or solution build was done.

## Tests

`tests\run_tests.cmd VkRigid`, `VkStartup`: accounting, canonical order, duplicate and malformed tokens, history over consecutive frames with animated motion, key hash and exact rows against an independent reference, issue matching in actual issue order (reordered legitimate calls change the hash but still verify), the non-null empty-stream sentinel, ABI 8 marshalling, mesh-cache aliasing, draw limit, and the new option combinations.
