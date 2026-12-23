# Ambient occlusion, indirect light, fog scattering and rain loops

*Written by Claude Opus 5.6.*

Branch `cop-melancholy-weathers`. Three render stages in the pass order of Screen Space Shaders 24 (ascii1457), so that shader packs built on them (Melancholy Weathers by PIPNIK) can run on OGSR. All of them are off by default. The branch also plays rain loops of three strengths.

**The shaders are not in this repository and must not be added**: their authors have not allowed publishing. Without them the engine creates no buffers and runs none of this code.

| Stage | Runs when | Where |
|---|---|---|
| Ambient occlusion | `ssfx_ao.s` exists and `ssfx_ao` y > 0 | before `combine_1` |
| Indirect light | `ssfx_ao.s` exists and `ssfx_il` y > 0 | before `combine_1` |
| Fog scattering | `ssfx_fog_scattering.s` exists and `ssfx_fog_scattering` > 0 | after `combine_tonemap`, before the upscaler |

## Console commands

| Command | Default | Values |
|---|---|---|
| `ssfx_ao` | `1,0,0,2.5` | resolution divisor, intensity (0 = off), min blur, radius |
| `ssfx_ao_setup1` | `150,1,1,0` | distance, HUD, flora, max occlusion |
| `ssfx_il` | `2,0,1,1` | resolution divisor, intensity (0 = off), vibrance, blur |
| `ssfx_il_setup1` | `150,1,0.5,0` | distance, HUD, flora, unused |
| `ssfx_fog_scattering` | `0` | strength 0 to 1 (0 = off) |

## What the shader pack has to provide

`ssfx_ao.s`, seven elements:

| Element | Pass | Reads | Writes |
|---|---|---|---|
| 0 | AO | `$user$position`, `$user$ssfx_pos_special`, `$user$velocity`, `$user$ssfx_ao`, `$user$ssfx_prev_p` | `$user$ssfx_temp` |
| 1, 2 | AO blur, run twice | `$user$ssfx_temp`, `$user$ssfx_temp3` | the other one |
| 3 | indirect light | `$user$position`, `$user$accum`, `$user$velocity`, `$user$ssfx_il`, `$user$ssfx_prev_p` | `$user$ssfx_temp2` |
| 4, 5 | indirect light blur, run twice | `$user$ssfx_temp2`, `$user$ssfx_temp3` | the other one |
| 6 | special position | `$user$position`, `$user$accum` (at that moment: the position without the HUD) | `$user$ssfx_pos_special` |

`ssfx_fog_scattering.s`, three elements: blur of `$user$generic0`, blur of `$user$blur_h_4`, and the mix that reads `$user$generic0` and `$user$blur_h_2`.

`combine_1` reads `$user$ssfx_temp` (w = AO) and `$user$ssfx_temp2` (rgb = indirect light). A stage that is off leaves `(0,0,0,1)` there, which must mean "no effect".

Differences from the original engine that the shaders have to handle:

- With a resolution divisor above 1 the pass fills the top left part of a full-size buffer. The vertex shader still outputs texture coordinates 0 to 1 over that part.
- `$user$velocity` holds only the motion in clip space (current minus previous, y up). There is no material id in it: the weapon in hand is where the position with and without the HUD differ.

The buffers cost 36 bytes per pixel of render resolution (about 130 MB at 2560x1440 without upscaling).

## Rain loops

When these files exist, `CEffect_Rain` plays the one that fits `rain_density` and fades between them. They sound on top of `ambient\rain`; a pack that wants only the loops ships a silent `ambient\rain.ogg`. The files are not in this repository either.

| File in `gamedata\sounds` | `rain_density` |
|---|---|
| `rain_loops\loop_weak\rain_loop_weak.ogg` | up to 0.4 |
| `rain_loops\loop_medium\rain_loop_medium.ogg` | above 0.4, up to 0.8 |
| `rain_loops\loop_storm\rain_loop_storm.ogg` | above 0.8 |

## Sun shadows up to 600 m

| Command | Default | Values |
|---|---|---|
| `ssfx_shadow_cascades` | `25,60,160` | width in metres of the near, middle and far sun shadow map; the far one goes up to 600 (300 before) |
| `r__smap_cascade2_size` | `1024x1024` | texels of the far map, now up to `8192x8192` (256 MB); needs a restart. `r__smap_cascade0_size` sets the other two |

- 600 m with 8192 texels has the same texel size (7 cm) as 300 m with 4096. The cost is mostly the trees drawn into the map.
- The light of the far map stands `max(500, 1.7 * width)` metres behind the camera, so that with a low sun distant hills still cast shadows.
- The depth bias of the far map is constant in metres (0.29 m, the value of the defaults) unless the texels are larger than the default ones.

## Weapon shadow map

The sun cascades do not hold the weapon and hands: these are drawn with their own FOV around a camera at the origin. So they had no shadow of their own except the 9 cm screen-space one.

`r_dsgraph_render_hud_shadow()` draws the models of `mapHUD` once more, from the sun, into `$user$smap_hud` (2048 x 2048, a box of 1.8 m in front of the camera, 0.9 mm a texel). It runs right before the main view draws them. `accum_sun_cascade0.ps` reads the map for the pixels in the first 2% of the depth range, which only the weapon and hands use. `m_shadow_hud` turns the position from the gbuffer, which is restored with the FOV of the scene, into a place in the map.

| Command | Default | Meaning |
|---|---|---|
| `r_smap_hud` | `on` | sun shadow of the weapon and hands on themselves; works at once |

- The weapon does not throw a shadow on the world, and the shadow is only from the sun or moon, not from lamps.
- Scope lenses are left out: the elements of their shader are not shadow passes.
- `accum_sun_cascade0.s` binds `$user$smap_hud`, so these shaders need an engine with this map.
