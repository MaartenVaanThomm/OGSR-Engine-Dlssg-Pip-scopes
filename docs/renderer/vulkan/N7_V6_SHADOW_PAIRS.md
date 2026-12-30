# V6 · Cordon shadow shaders

GPT-6.3 Astra (Codex), 30 December 2026. Code census by GPT-6.2 Sol (Codex), C++ cases by GPT-6.1 Terra (Codex), initial material extraction by Muse Spark 1.3. Vanilla OGSR only. This is a CPU check. It earns no comparison credit.

The sun uses element 2 and local lights use element 3. Both go through `collectShadowGraph`. The table lists pass zero with no hull or domain shader. Each row gives the only allowed pixel shader for that vertex shader. Geometry, wind, texture, layout and pass checks still apply.

| Vertex shader | Pixel shader | Selection and result |
|---|---|---|
| `shadow_direct_base` | `dumb` | 250 default and 54 vertex entries, plus four terrain entries with parallax off. Opaque. |
| `shadow_direct_base_aref` | `shadow_direct_base_aref` | Four def_aref and three def_aref_v entries. Cutout. |
| `shadow_direct_tree_s` | `shadow_direct_base` | 37 def_objects_lod entries. Still. |
| `shadow_direct_tree` | `shadow_direct_base` | Five trunk_wave entries. Wind. |
| `shadow_direct_tree_aref` | `shadow_direct_base_aref` | Nine leaf_wave entries. Wind and cutout. |
| `shadow_direct_terrain` | `shadow_direct_base` | Four terrain entries compiled with parallax on. Refuse the view before the first shadow walk. The shader lowers the caster by 0.1. Substituting flat depth would change its shadow. |
| `shadow_direct_model_0` through `_4` | `dumb` | Opaque model, rigid or one to four weights. |
| `shadow_direct_model_aref_0` through `_4` | `shadow_direct_base_aref` | Cutout model, same five suffixes. |

## What the install selects

The level file SHA-256 is `959b2d8711ceaac8a1e2c911cb3abd650226dfa995ad77908792463b9a3cdb98`. Shader data came from `shaders.xr` with SHA-256 `9cd3a50db05d346f49a9c40b8594388e6f0dbd0a2535053db3871ab9d953e8dc`. There was no overriding `shaders.ltx`. The counts above refer to shader entries, not draws or distinct visible materials.

Of 396 slots in level chunk 2, slot zero is empty. The 11,538 visual headers in chunk 3 reference 392 nonempty entries. Three glow entries at indices 1–3 have no visual references. Their screen pass is outside the caster table. Of the 392, 366 select the first six rows above across the two parallax settings. Ten def_trans and def_trans_v entries have `Alpha-blend` set and only normal passes. The scripts for wallmarkblend (11), selflight (3), lightplanes (1) and details/lod (1) define no shadow elements. The case and hyphen in `Alpha-blend` matter when reading the binary properties.

Both `Object LOD` and `Alpha-blend` would have to be set for `shadow_direct_tree_s_aref`. No tree in the level table has both. The existing pending-singleton layout proof still applies only to the exact branch pair. Model coverage uses the union of both model blenders and all skeletal modes. No assumption about an individual spawn or save is needed. A bare unsuffixed model name is rejected. Strictly sorted and certain alpha-blended models emit no shadow pass.

## Options and other paths

Terrain parallax changes both caster elements at shader creation. For interactive Vulkan alone the blender uses the ordinary surface and caster passes regardless of this setting. The log names the missing effect as `terrain_parallax` while the switch is on. A comparison still selects the original passes and rejects the setting. If a high pass nevertheless reaches interactive collection, the earlier safety check keeps the UI over black until the player switches off and reloads. Any unrecognised caster still fails collection. The log records the offending pair and first failure. A foreground player sees a rendering error before exit. Background tests get no dialog.

Sun and shadow quality, detail textures, bump and tessellation settings introduce no further caster names. The tessellated shadow block in `uber_shadow` is commented out. Low shadow LOD changes the selected window, two-sided settings change culling, and actor shadows change model inclusion. Grass shadows for sun and local lights draw outside the collected graph using `deffer_grass`. Their omission remains visible to the settings checks. Particle, screen and lmapE passes have no permission to enter the caster table. Rain occlusion is a separate unsupported path.

## Recheck

Run `tests/run_tests.cmd` and `python -B tools/vulkan_research/test_shadow_producers.py`. The C++ cases call the same classifier as both collectors. They cover 15 drawable pairs, one named refusal, wrong pixel combinations, invalid stages, out-of-family passes and malformed names. The Python check reads the producers and the VS suffix rule, compares their union with the C++ cases and injects a new pair in memory to prove that it fails. It checks the listed producers, so a change of install, shader scripts or blender families requires another material inventory. The private evidence is in `D:/VKN7/V6c2/resume-29/census-data`.
