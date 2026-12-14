# N6.2 · Dynamic skinned meshes, engine side

**Author: Claude Sonnet 5.5 (Anthropic, `claude-sonnet-5-5`), 14 December 2026.** Ported from the DX12 N6 M2 producer at `070a99a90` (DeepSeek V4.1 Flash 1017 producer and packing core, Muse Spark 1.3 independent R4 observer and registration audit, MiMo V2.6 Pro `level_skin.h`, Mistral Large 4 D3D11 `r4_skin.h` diagnostic pass, Gemini 4 Hydrogen (Medium) ABI 9 `vk_game_api.h` by worker B). Base: `vulkan-native` at `2ad36501f` (N6.1, exact repeated 2551 plays). Engine side only. CPU checks only: not built as an engine, not run in game, no GPU, WARP, lock or delegation was used.

## Command lines

Each switch is added on top of the N6.1 rigid lines.

| Run | Added switches |
| --- | --- |
| Vulkan | `-vk_skin` (requires `-vk_rigid`) |
| R4 control | `-r4_skin` (requires `-r4_rigid`) |
| Supplemental route | `-skin_actor_route` (requires `-vk_skin` or `-r4_skin`) |

`Select()` returns `Mode::invalid` for skin without its own backend's rigid (the other backend's rigid does not count), both skin backends, a duplicate skin or actor-route switch, and the actor route without skin. Matching is exact and case sensitive. `-r4_rigid_control` and every earlier mode are unchanged and may carry skin.

## Capture selection

Both sides call `cordon_live::capturePlay`. Without skin it is the stock list, unchanged. With skin:

| Run | Plays |
| --- | --- |
| Wall route (default) | the 15 N5 samples (50, 250, 800, 1600, 1760, 1768, 1769, 1770, 1775, 1900, 1972, 2050, 2125, 2299, 2500) plus 251 |
| `-skin_actor_route` | only 80, 250, 251, 972, 973, 974, 975, 1020, 1342, 1400, 1500, 1950, 2142, 2143, 2144, 2420 |

The N5 copy in `vk_skin.h` is pinned by `tests/test_vk_skin.cpp`; it must follow `cordon_live.h`.

## What runs

Skin never opens its own traversal. `cordon_rigid::beginFrame` opens both halves of a view (same generation, same device frame), the Multi branch of `cordon_rigid::observe` offers every multi-bone candidate to `cordon_skin::observe`, and `cordon_rigid::commit` closes both.

| Step | Where |
| --- | --- |
| Candidate | exactly the rigid `multi` class: types 4/5, not `RM_SINGLE`, taken at `r_dsgraph_insert_dynamic` before shader selection |
| Geometry | `CSkeletonX::skinReplica` (typed `vertBoned1W..4W`, whole index replica, owning handle), packed like `FSkinned.cpp` builds `vertHW_1W..4W` (`vk_skin::core::packVertex`), cached once per replica identity in `vk_skin::GeometryCache` |
| Range | the slide window `CSkeletonX_PM` selects for `calcLOD(ssa)`, or the full ST range; `iBase` must be 0 |
| World | the object matrix inserted (skinning keeps the object world) |
| Palette | `boneCount = skinBones() = RMS_bonecount` (1..128), 3 float4 rows per bone from `LL_GetTransform_R`, the same source `fill_array` uploads |
| Identity | net id, per-registration lifetime, model hash, child |
| Commit | stable sort by `(object, lifetime, model, child)`, then `level_skin::History::resolve`, then `selected == offered == rigid multi` |
| Vulkan output | `vk_skin::marshal` then `skinFrame(…rigidFrame args…, skin, skinCount)`. An active view with zero draws passes `vk_skin::skinPointer` (non-null sentinel, count 0) |
| R4 output | `r4_level_diagnostic.h` runs `r4_skin.h` after the rigid pass and writes `main.skin` |

A part the paired profile cannot express (`RM_SKINNING_SOFT`, over 128 bones, any replica mismatch, a non-finite value, a full geometry cache) fails the view closed with one `LEVELIVE error <token>`; it is never skipped, truncated or approximated.

## Log rows

| Row | Side | Notes |
| --- | --- | --- |
| `LEVELSKIN <dev> main <selected> <history> <digest16> <keyDigest16>` | both | each active play, directly after `LEVELRIGIDKEY`; `selected` equals the `LEVELRIGID` multi count |
| `LEVELSKINISSUE <dev> main <count> <keyDigest16>` | R4 only | after `LEVELRIGIDISSUE`; `LEVELSKINISSUE error <dev> main <token>` on failure |
| `LEVELACTOR <dev> add\|remove <object> <lifetime>` | both | `xr_object_list.cpp`, only with `-vk_skin` / `-r4_skin` |

`LEVELACTOR` is written outside the lifetime mutex, only for a real new registration or a real matching unregistration, never for a zero lifetime and never when the same pointer registers again. It can come from the `seqParallel` spawn worker.

## Independent R4 check

`r4_draw_capture.cpp` extends the N6.1 observer. For a multi-bone leaf in an exact `-r4_skin` run it takes identity from the leaf, the actual indexed range and world matrix from the backend tap, and the palette from `r4rigid::skinPalette`, which `CSkeletonX::_Render` calls right after a successful `fill_array` (the actual CPU rows, never a mapped read). `vk_skin::matchIssued` then verifies that every issued skin call is one selected draw by identity, `first`/`count`/`vertices`, influences, bone count, exact world bits and exact current palette bits, each draw at most once. The list is a verified subset (R4 issues only the priority 0 pass 0 part of the selection). `LEVELSKINISSUE` hashes the rows in the actual issue order; nothing is sorted or renumbered, so that digest is not launch-stable and is not comparable with `LEVELSKIN`'s `keyDigest`.

## Files

| Path | Change |
| --- | --- |
| `Include/vk_skin.h`, `Layers/xrRenderPC_R4/cordon_skin.h`, `tests/test_vk_skin.cpp`, this file | new |
| `Include/vk_startup_options.h`, `Include/level_view.h` | skin options, `View::skin` |
| `Layers/xrRender/SkeletonX.h`, `SkeletonX.cpp` | `skinInfluences`, `skinBones`, `skinReplica`; palette hook after `fill_array` |
| `Layers/xrRenderPC_R4/cordon_rigid.h`, `cordon_live.h`, `r4_rigid_issue.h`, `r4_draw_capture.cpp`, `r4_level_diagnostic.h`, `r4_loader.cpp`, `vk_world.h`, `xrRender_R4.vcxproj` | wiring |
| `xr_3da/Device_create.cpp`, `xr_3da/xr_object_list.cpp` | `skinFrame` gate, `LEVELACTOR` |

Needed from the coordinator, unchanged from `070a99a90`: `Include/level_skin.h`, `Include/level_skin_shader.h`, `Layers/xrRenderPC_R4/r4_skin.h`, `tests/test_level_skin.cpp`. Needed from worker B: ABI 9 `vk_game_api.h` (`version = 9`, `SkinDraw`, `Api::skinFrame`).

## Assumptions and risks

- Only the palette reads `LL_GetTransform_R` at insert time. R4 reads the same call at render time. Equality relies on the bones being final before `r_dsgraph_insert_dynamic`, as for N6.1 rigid. The matched control keeps the pose controls; the full R4 control is still expected to differ.
- `RM_SKINNING_SOFT` parts fail the view. If Cordon has such a part the producer will report `skin_mode_unsupported` instead of continuing.
- The geometry cache fails at 4096 entries (the DX12 bound). Cordon is expected to be far below it; unverified.
- `validate` re-hashes every distinct mesh per view, as in DX12. That is the intended mutation guard, and also a CPU cost proportional to the vertex count of the skinned models in view.
- Nothing in this change has been compiled as part of the engine. The CPU tests cover `vk_skin.h` and the options only; `cordon_skin.h`, the observer and the hooks are reviewed by reading.
