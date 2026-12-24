# N7 V1 · Imported formats and shader build

**Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker A · 23 December 2026.**

[Plan](N7_PLAN.md) · [Tracker](N7_BATCHES.md)

## Imported from `d1c6ee9f0`

Blob IDs are the working-tree files; each equals the blob at `d1c6ee9f0`.

| File | Blob |
|---|---|
| `ogsr_engine/Include/level_deferred_shader.h` | `9ab59b5e242f` |
| `ogsr_engine/Include/level_emissive.h` | `a020fb5737af` |
| `ogsr_engine/Include/level_emissive_shader.h` | `2a1491b7ef50` |
| `ogsr_engine/Include/level_equipment.h` | `958065753a6b` |
| `ogsr_engine/Include/level_exposure.h` | `e5c714e4c8b2` |
| `ogsr_engine/Include/level_flare.h` | `779b592dd0be` |
| `ogsr_engine/Include/level_forward.h` | `620734ce3be2` |
| `ogsr_engine/Include/level_forward_shader.h` | `1744e1b9ec82` |
| `ogsr_engine/Include/level_frame.h` | `f7b7f8fe0360` |
| `ogsr_engine/Include/level_gloss.h` | `5b2f62f86efc` |
| `ogsr_engine/Include/level_grade.h` | `4cf5c507d1d6` |
| `ogsr_engine/Include/level_grade_shader.h` | `349ff15c06f0` |
| `ogsr_engine/Include/level_hand_identity.h` | `cc19b9310561` |
| `ogsr_engine/Include/level_lens.h` | `a1cd2da75495` |
| `ogsr_engine/Include/level_live.h` | `a8dd67920894` |
| `ogsr_engine/Include/level_local.h` | `b64168da38f2` |
| `ogsr_engine/Include/level_meadow.h` | `1fb761822554` |
| `ogsr_engine/Include/level_meadow_shader.h` | `2a8bf8eb697d` |
| `ogsr_engine/Include/level_model_pn_shader.h` | `87d8715b3b46` |
| `ogsr_engine/Include/level_model_shader.h` | `17eaa96414e6` |
| `ogsr_engine/Include/level_model_surface.h` | `fa17f7283a7a` |
| `ogsr_engine/Include/level_motion.h` | `f4284d33f1da` |
| `ogsr_engine/Include/level_particle_shader.h` | `a206cfcad93b` |
| `ogsr_engine/Include/level_particles.h` | `a0d5432309d6` |
| `ogsr_engine/Include/level_pip.h` | `d7d543674309` |
| `ogsr_engine/Include/level_pip_wind.h` | `cfa97505689a` |
| `ogsr_engine/Include/level_post.h` | `4c1a5ffa1207` |
| `ogsr_engine/Include/level_post_bloom.h` | `0d3716091aae` |
| `ogsr_engine/Include/level_post_bloom_shader.h` | `4934ab1b21b8` |
| `ogsr_engine/Include/level_post_blur.h` | `c0b54d980151` |
| `ogsr_engine/Include/level_post_blur_shader.h` | `6655feba38ea` |
| `ogsr_engine/Include/level_post_dof.h` | `25204ee3b1f5` |
| `ogsr_engine/Include/level_post_dof_shader.h` | `97d806611c0a` |
| `ogsr_engine/Include/level_post_pp.h` | `00abcb4ca681` |
| `ogsr_engine/Include/level_post_pp_shader.h` | `8df892473f0b` |
| `ogsr_engine/Include/level_post_shader.h` | `5537925d07ab` |
| `ogsr_engine/Include/level_post_shafts.h` | `f6e4be8dfe91` |
| `ogsr_engine/Include/level_post_shafts_shader.h` | `f698df54578d` |
| `ogsr_engine/Include/level_preview.h` | `94a40e28372a` |
| `ogsr_engine/Include/level_r4_aces_shader.h` | `633a03cc01cb` |
| `ogsr_engine/Include/level_receiver.h` | `0d6f337e1c38` |
| `ogsr_engine/Include/level_reflection.h` | `006c3face964` |
| `ogsr_engine/Include/level_reticle.h` | `19d516b23efc` |
| `ogsr_engine/Include/level_rigid_shader.h` | `a6e943d46365` |
| `ogsr_engine/Include/level_shadow.h` | `fed83c85e25a` |
| `ogsr_engine/Include/level_shadow_layout.h` | `fec2be755d04` |
| `ogsr_engine/Include/level_shadow_model.h` | `8156337ada81` |
| `ogsr_engine/Include/level_shadow_model_shader.h` | `95ae1369c33e` |
| `ogsr_engine/Include/level_shadow_shader.h` | `4a62a45aebf6` |
| `ogsr_engine/Include/level_shadow_sizes.h` | `f5041d7080de` |
| `ogsr_engine/Include/level_shadow_tree_shader.h` | `2e9f60c6b2d1` |
| `ogsr_engine/Include/level_skin_shader.h` | `d19c96098292` |
| `ogsr_engine/Include/level_static_aref.h` | `3ebe583a959b` |
| `ogsr_engine/Include/level_surface_shader.h` | `832d4067107e` |
| `ogsr_engine/Include/level_targets.h` | `1abe5c9de79c` |
| `ogsr_engine/Include/level_transparent.h` | `f09f804d09b0` |
| `ogsr_engine/Include/level_transparent_shader.h` | `6ab8a8737c1e` |
| `ogsr_engine/Include/level_wallmark.h` | `8ff43d878a93` |
| `ogsr_engine/Include/level_wallmark_shader.h` | `009ab215ec95` |
| `ogsr_engine/Include/level_water_shader.h` | `12d4b1336e1e` |
| `tests/test_level_emissive.cpp` | `62eeed26b1de` |
| `tests/test_level_equipment.cpp` | `b6ad4fb61ce8` |
| `tests/test_level_exposure.cpp` | `cd84ebe7d68f` |
| `tests/test_level_flare.cpp` | `4f6be5255e3e` |
| `tests/test_level_forward.cpp` | `aa42cceab9a0` |
| `tests/test_level_frame.cpp` | `561a9b7170cf` |
| `tests/test_level_gloss.cpp` | `192e9812ac6d` |
| `tests/test_level_grade.cpp` | `15c90cd5aae5` |
| `tests/test_level_height_fog.cpp` | `62ffed2b8c23` |
| `tests/test_level_lens.cpp` | `f07841f520cf` |
| `tests/test_level_local.cpp` | `92014c6398c2` |
| `tests/test_level_meadow.cpp` | `95446b683824` |
| `tests/test_level_model_surface.cpp` | `6165b497fa04` |
| `tests/test_level_motion.cpp` | `1363328b10f3` |
| `tests/test_level_particles.cpp` | `23a5135dc824` |
| `tests/test_level_pip.cpp` | `0c2d568b7bac` |
| `tests/test_level_pip_wind.cpp` | `7029a0aed951` |
| `tests/test_level_point_transfer.cpp` | `1ae6d285070a` |
| `tests/test_level_post.cpp` | `37b08f58dae4` |
| `tests/test_level_post_bloom.cpp` | `c9ba1f672242` |
| `tests/test_level_post_blur.cpp` | `0dcdbb08a7ff` |
| `tests/test_level_post_dof.cpp` | `c9f0febae7ee` |
| `tests/test_level_post_pp.cpp` | `5d3ba6941ab6` |
| `tests/test_level_post_shafts.cpp` | `6e0624554598` |
| `tests/test_level_preview.cpp` | `6b136fc84a91` |
| `tests/test_level_receiver.cpp` | `ea4d541ecc76` |
| `tests/test_level_reflection.cpp` | `736d1a936b9e` |
| `tests/test_level_shadow.cpp` | `f0eaa56bd6eb` |
| `tests/test_level_shadow_layout.cpp` | `e75d4fc9f327` |
| `tests/test_level_shadow_model.cpp` | `92b9c8b2d238` |
| `tests/test_level_skin.cpp` | `0194e02a54f9` |
| `tests/test_level_static_aref.cpp` | `e4ef0d06e31c` |
| `tests/test_level_targets.cpp` | `b49d5d534768` |
| `tests/test_level_transparent.cpp` | `5af967e3c724` |
| `tests/test_level_wallmark.cpp` | `d9f9fa72672d` |

Differs:

- `ogsr_engine/Include/level_view.h`: the `d1c6ee9f0` file with this branch's Vulkan port credits (three-way merge over `fcef15e26`, no conflicts).
- New, not at `d1c6ee9f0`: `level_distortion_shader.h` and `level_flare_shader.h`, the HLSL copied verbatim out of `r5_native_distortion.h` and `r5_native_flare.h`.

## Forced by dependencies

- Through `level_view.h`: exposure, lens, motion, pip, pip_wind, reticle, frame, weather, and through `level_post_bloom.h` grade.
- Through tests: `level_preview.h` (equipment and particle tests), `level_grade_shader.h` (bloom test).
- Already on the branch, unchanged: catalog, geometry, hands, lighting, model_assets, rigid, skin, surface, texture, weather.

Left out: temporal, lens/reticle/exposure/PiP/scope-depth shaders, velocity shaders, pda_visibility, pip_cutout, preview_lights, and their tests. `test_level_live.cpp` stays at this branch's version (the DX12 one needs `r4_live_issue.h`); `test_level_reticle.cpp` needs the reticle shader.

## M1 is unchanged

The new headers change the M1 deferred HLSL (shadow receivers add `b1`, `t8`–`t15` and `ImageQuery`) and classify more pixel shader names.

- `compile_deferred.py` now reads frozen copies in `tools/renderer_research/nativevk/game/m1_hlsl/`. Its 22-module header is byte-identical to the one built at `3cbf630b8`.
- `vk_m1_gate.h` keeps 15 new gloss names and model modes 10–12 unclassified in the Vulkan hosts and R4 reference code.
- `deferred_lighting.cpp`: `padFog0` became `heightFog`; still written as 0.

Remove the frozen copies and the gate when V2/V4 adapt the hosts.

## Shader build

`python -B tools/renderer_research/nativevk/game/compile_n7.py D:\VKN7\V1\n7spv [--self-test]`

102 modules, pinned in `n7_shaders.manifest.json` (source and SPIR-V hashes, bindings, interface). N7 uses `t+16`, `s+48` because `t0..t15` and `s0..s2` overlap under the M1 shifts. Planted faults rejected: a moved texture register, an inverted cutout test, an undeclared identifier and a corrupted SPIR-V id bound.

No Vulkan host consumes these modules yet. Bindings, vertex layouts and formats belong to V0b and the pass hosts.

## Expected DX12 follow-up (candidate 6)

| File | Pending change |
|---|---|
| `level_particles.h` | `Cull` enum, `Draw::cull`, validation |
| `level_particle_shader.h` | `PSMain` stops linearizing; new `VSFull`, `PSEncode`, `PSDecode` for gamma-space blending |
| `level_targets.h` | `historyClearColor` |
| Tests | `test_level_particles.cpp`, `test_level_targets.cpp`, `test_texture_meta.cpp` |

Re-import, add the three entry points to `compile_n7.py` and `n7_dump.cpp`, and update the manifest.

## Open

- A full `Engine.sln` x64 Release build succeeded on 2026-12-23 with the frame format changes, including the R4 code that uses these headers (added by Claude Sonnet 5.6).
- No GPU run. M1 behaviour is argued from identical SPIR-V, the gate and CPU tests.

## V5 display units

Added 24 December 2026 by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D. The build now pins 114 modules. New: `level_display_shader.h` with `lum_build`, `lum_first`, `lum_filter`, `lum_adapt`, `tonemap` and `combine`, translated from the R4 shaders. The DX12 headers reduce exposure in one pass (`level_exposure_shader.h`) and fuse tone mapping with the final combine (`level_grade_shader.h`); neither is imported.
