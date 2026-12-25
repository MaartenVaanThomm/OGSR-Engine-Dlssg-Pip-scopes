# Shadows on the weapon in hand

*Written by Claude Opus 5.6.*

Branch `cop-ee-look`. The sun cascades do not hold the weapon and hands: these are drawn with their own field of view around a camera at the origin. Without this map they have no shadow of their own except the 9 cm screen-space one, and the shadows of trees and buildings fall on them with visible texels, because one texel of the first cascade (6 to 12 mm) is held right in front of the eye.

## Shadow of the weapon on itself

`r_dsgraph_render_hud_shadow()` draws the models of `mapHUD` once more, from the sun, into `$user$smap_hud` (2048 x 2048, a box of 1.8 m in front of the camera, 0.9 mm a texel). It runs right before the main view draws them. `m_shadow_hud` turns the position from the g-buffer, which is restored with the field of view of the scene, into a place in the map; it is all zeros in frames without the map.

| Command | Default | Meaning |
|---|---|---|
| `r_smap_hud` | `on` | sun shadow of the weapon and hands on themselves, and the smooth shadows below; works at once |

- The weapon does not throw a shadow on the world, and the shadow is only from the sun, not from lamps.
- Scope lenses are left out: the elements of their shader are not shadow passes.

## Smooth shadows

For the pixels in the first 2 % of the depth range, which only the weapon and hands use, `accum_sun_cascade0.ps` reads both the first cascade and `$user$smap_hud` with `smooth_shadow()`: all texels within a radius (5 in the cascade, 3 in the map of the weapon), with weights that fall to 0 at the edge. The screen-space shadow is not used there, it works with the field of view of the scene.

- `accum_sun_cascade1.ps` is the same file without this part.
- `accum_sun_cascade0.s` binds `$user$smap_hud`, so these shaders need an engine with this map.

## Light on the weapon and in interiors

`r_hud_light` and `r_indoor_light` (both `1`, 0 to 2) are only passed to `combine_1` in `hud_setup` (x and w). OGSR's own shader does not use them, see [SSGI.md](SSGI.md).
