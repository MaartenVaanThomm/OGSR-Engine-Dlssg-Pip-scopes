# N6.3 first-person hands, engine slice

**Author: Claude Sonnet 5.5 (Anthropic, `claude-sonnet-5-5`), 14 December 2026.** This note describes the Vulkan port of the reviewed DX12 N6 M3 implementation (DX12 `87e2feb47`, `docs/renderer/N6_GAMEPLAY.md` M3 on that branch). Credits of the ported parts stay with their DX12 authors: DeepSeek V4.1 Flash 1017 (producer), Muse Spark 1.3 (identity table, independent R4 observer), MiMo-V2.6-Pro (portable `level_hands.h`), Mistral Large 4 (R4 diagnostic hands pass). Status: written and unit tested on the CPU. The engine slice has not been compiled, built or run by the author.

## Switch

| Option | Meaning |
| --- | --- |
| `-level_hands` | Exact, case-sensitive. Adds `vk_startup::options.hands`. The same switch already gates the torch evidence rows in `ImmersionReplay.cpp` and `Torch.cpp`, which are unchanged. |
| Vulkan | Requires `-vk_skin` (so also the whole `-vk_rigid` chain). |
| R4 | Requires `-r4_skin` and `-r4_rigid_control` (so also `-r4_rigid`, `-immersion_reference`). |

`Select` rejects a duplicate switch, an orphan switch (no skin, rigid only, bare command line), `-skin_actor_route`, both skin backends, `-r4_rigid_control` together with `-vk_skin`, and R4 skin without the matched control. A rejected request clears every flag and never falls back to the skin mode. Without the switch every earlier mode is unchanged.

## Streams and rows

| Item | Rule |
| --- | --- |
| Source | The real main HUD map of the view, raw `traverse_left_right` order, `calcLOD(item.first)`. Only hardware-skinned `CSkeletonX` parts whose `CKinematics` parent is a live `player_hud` arm (`levelHandSlot` 1 or 2, nonzero pair lifetime). No held item draws in this pass. |
| Draw identity | Object = arm slot (1 `m_model`, 2 `m_model_2`), pair lifetime, model hash, child. The stream is not sorted. |
| Geometry and palette | Shared immutable geometry of the world skin cache, palette from `LL_GetTransform_R`, 1..4 influences, ST range or PM window. |
| History | A separate `level_skin::History`, main view only. A new pair lifetime, slot, child, model, palette size or mesh, a gap or a level load resets it. |
| Generation | The skin generation (ABI 10 `handsFrame`). |
| Projection | Bit copy of `Device.mFullTransform_hud`, validated by `level_hands::validate` (also against `Device.mFullTransform`). |
| Capture plays | `80,250,251,439,440,441,489,490,710,712,759,760,800,1769,2125,2500`, only with the switch. |

Rows (play ≥ 0 only, never before the replay starts, directly after the LEVELSKIN or LEVELSKINISSUE row of the view):

```text
LEVELHANDS <dev> main <selected> <history> <digest16> <keyDigest16> <16 hex8 projection words>
LEVELHANDSISSUE <dev> main <issued> <keyDigest16> <16 hex8 projection words>   (R4 only)
LEVELHANDS error <token>
LEVELHANDSISSUE error <dev> main <token>                                        (R4 only)
```

## Routes

| Route | Path |
| --- | --- |
| R4 matched control | `main_pass_dynamic` restores `g_hud->Render_MAIN` in this mode. `cordon_hands::onMainDynamicEnd` (in `r__dsgraph_render.cpp`) runs after the dynamic graph, twin seal and attachment snapshot, under `CHUDTransformHelper(true, true)` and `rmNear`. It packs each arm leaf and issues the real draw with the ROS main-pass update off. The independent `r4hands` observer (in `r4_draw_capture.cpp`, fed by the existing backend taps) records the actual indexed range, world matrix and palette. `LEVELHANDSISSUE` is the exact ordered equality of count, rows and projection with the selected stream. |
| Vulkan | `r_dsgraph_insert_dynamic` records each arm leaf of the main HUD root into a hand-only `xr_fixed_map` keyed by `dist_sqr` before shader selection. `main_pass_dynamic_cpu` walks `Render_MAIN`, then `cordon_hands::harvestList` offers the list in raw order. No D3D renderer, shader or `RCache` is touched. Submission is `handsFrame` after `skinFrame` data. |
| R4 diagnostic | `r4_level_diagnostic.h` issues `issueHands` right after skin: same depth buffer (LESS, write), viewport 0..0.02 and restored, ids `0xe0000000 | ordinal`, `main.hands` receipt, no clears. |

## Files

`ogsr_engine/Include/vk_startup_options.h`, `vk_hands.h` (new, portable), `Layers/xrRenderPC_R4/cordon_hands.h` (new), `cordon_rigid.h`, `cordon_live.h`, `r4_rigid_issue.h`, `r4_draw_capture.cpp`, `r4_R_render.cpp`, `r4_loader.cpp`, `r4_level_diagnostic.h`, `vk_world.h`, `xrRender_R4.vcxproj`, `Layers/xrRender/r__dsgraph_build.cpp`, `r__dsgraph_render.cpp`, `xr_3da/Device_create.cpp`, `xr_3da/xr_object_list.cpp`, `xrGame/player_hud.cpp`, `tests/test_vk_hands.cpp` (new).

## Known risks

- Not built or run. Compile errors in the engine files are possible.
- On the Vulkan route `Render_MAIN` also executes the held item's HUD code. Any `::Render->` call outside `add_Visual` in that code hits the loading renderer's unsupported path.
- An arm leaf that real shader selection would send to a map other than `mapHUD` cannot be detected without a shader on Vulkan. R4 fails closed on a leaf in `mapHUDSorted`.
- Plain `-level_hands` for the torch rows now needs the skin pairing in `Select`.
