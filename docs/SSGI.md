# Screen space global illumination

*Written by Claude Opus 5.6.*

Branch `cop-ee-look`. Light that surfaces on the screen throw on each other (one diffuse bounce), and the sky light they block. Off by default.

`combine_1` of OGSR does not use the result: a shader pack has to read it (see below). The stage itself is complete and all its shaders are in this repository.

## Console commands

| Command | Default | Range | Meaning |
|---|---|---|---|
| `r_ssgi` | `0` | 0 to 4 | strength of the bounced light, 0 turns the stage off |
| `r_ssgi_distance` | `30` | 1 to 100 | length of the rays in metres |
| `r_ssgi_occlusion` | `1` | 0 to 1 | how much of the sky light the stage takes away |
| `r_leaf_depth` | `0` | 0 to 2 | shade of clumps instead of single leaves on plants, without bounced light, see below. For packs that pass `plant` (0 to 1) and `tree` to `ssgi_get()`. Grass under a roof lives on bounced light, a pack should pass 0 there |
| `r_hud_light` | `1` | 0 to 2 | light on the weapon in hand; only passed to `combine_1`, OGSR's own shader does not use it |
| `r_indoor_light` | `1` | 0 to 2 | sky and bounced light in interiors; only passed to `combine_1` in `hud_setup.w` |
| `r_outdoor_shade` | `0` | 0 to 2 | light of the sky in shaded places that have no roof above; passed to `combine_1` in `outdoor_shade.x`, 0 turns the map from above off |

## Passes

`CRenderTarget::phase_ssgi` runs before `combine_1`, everything at half of the render resolution.

| Element of `ssgi.s` | Shader | Writes |
|---|---|---|
| 0 | `ssgi_pos.ps`: the closest of 4 pixels, w = 1 for the weapon in hand (from `$user$zbuffer`: the weapon uses the first 2 % of the depth range), 0.5 for trees (alpha 2 of 255 in `$user$heat`, set by a pack, bark has the material number of a wall), 0.25 for grass (alpha 0 and the material number of plants) | `$user$ssgi_pos` |
| 1 | `ssgi_trace.ps`: 4 cosine weighted rays per pixel against the depth, colour from the previous frame | `$user$ssgi_temp` |
| 2 | `ssgi_accum.ps`: mixes 4 % of this frame with the previous frames, follows `$user$velocity`, drops the history where the depth changed | `$user$ssgi`, then copied to `$user$ssgi_history` |
| 3, 4 | `ssgi_blur.ps`: horizontal and vertical blur that stays on one surface, on plants with `r_leaf_depth` on one clump: weights by depth, not by the normal | `$user$ssgi_temp`, `$user$ssgi` |

The colour of the previous frame is `$user$generic_temp`, the copy that OGSR makes right after `combine_1` for the water. It has no particles, water or weapon glass in it.

Up to build 3.588 `ssgi.s` asked for `$user$ssgi_color`, a texture that this branch never creates, so the rays read black: the occlusion worked, the bounced light was always 0. Only the shader script had to change, the engine is the same.

The buffers cost 10 bytes per pixel of render resolution (about 37 MB at 2560x1440).

## Reading the result

In `combine_1.ps`, with `s_ssgi` bound to `$user$ssgi` and `s_ssgi_pos` to `$user$ssgi_pos`:

```hlsl
#include "ssgi.h"

if (ssgi_setup.x > 0.0)
{
    float4 ssgi = ssgi_get(I.tc0, P.z, N.xyz); // full resolution, strength already applied
    hdiffuse = hdiffuse * (1.0 - ssgi.w) + ssgi.rgb; // before the multiplication by the albedo
}
```

- `ssgi_setup.x` is 0 when the stage is off; the buffer then holds old data.
- `ssgi_trace.ps` expects linear light in `$user$generic_temp`. A pack that stores the image after a tone curve or in sRGB has to undo that in its own copy of the shader.
- `w` is the share of rays that hit anything within `r_ssgi_distance`, times `r_ssgi_occlusion`. At full strength interiors come out darker than in Enhanced Edition, because the hemisphere light baked into the levels already leaves out the sky that walls hide. It replaces GTAO and SSDO, using both darkens corners twice.
- The weapon gets zero light and zero occlusion, and no ray hits it. It is drawn with its own field of view, so rays built from its position would go astray. `combine_1` gets what it needs to do better in `hud_setup`: x = `r_hud_light`, y = tangent of half the field of view of the weapon divided by that of the world (multiply x and y of the view space position by it), z = frame number, 0 without temporal anti-aliasing. `$user$zbuffer` below 0.02 marks the weapon.

## Plants

In Enhanced Edition crowns have dark hollows between bright clumps. `r_leaf_depth` does the same in two ways:

- Trees: at 1 the rays start 0.5 m from the leaf, go 20 m at most and count what is up to 0.4 m + 0.3 m per metre behind the edge of a clump (0.2 m, `r_ssgi_distance`, 0.1 m + 0.1 m otherwise). Values above 1 raise the open part of the sky to that power.
- Grass: the rays stay as they are, the open part of the sky is raised to the power 1 + 0.5 * value.

The numbers for trees come from one willow of the level Zaton: its real mesh was drawn from the camera of a screenshot of each game, the occlusion of ours was taken out of our screenshot and that of the candidates put in. With the values above the brightness of the crown is within 7 % of Enhanced Edition from the darkest tenth of the pixels to the brightest; before, the darkest tenth was 17 % too bright and the brightest 10 % too dark.

## Exposure in particle shaders

`CBlender_Particle` binds `$user$tonemap_src` as `s_tonemap`, so a pack can draw particles independent of the exposure. In the multiplicative blend modes the texture is not bound and reads as 0. OGSR's own particle shaders do not use it.

## Checks

- The result was compared with a direct integral in a test room (a 2 x 1 m bright patch on a wall, shaders compiled with FXC and run on D3D11 through Wine): the average on the floor is within 1 %, the remaining noise 9 % of the local value after 100 frames.
- The whole loop (trace, accumulation, blur, `combine_1`, its output fed back to the rays) was run with the shaders of the Enhanced Edition look pack, `r_ssgi 1`:
  - a wall in the shade opposite a sunlit one gets 9 steps of 255 brighter, a lamp-lit room with `r_indoor_light 0.05` at most 2, a night scene none;
  - the light fed back settles in about 100 frames, also in a room with an albedo of 0.8;
  - the flicker on a high-contrast texture is 0.13 steps, as much as without the light (0.12), so a half-resolution copy of the scene would gain nothing;
  - NaN and infinity in the lit scene are gone one frame after their source.
- Not measured: the cost on a real GPU.
- The unit tests and the replay harness of `pip-dlssg` are not ported to CoP, so the rules that need them could not be met.

## Shaded places outside

The level keeps in the alpha of the g-buffer normal how much sky a place sees. Walls in the shade outside can have as little as a room, so `r_indoor_light` dims them too.

With `r_outdoor_shade` above 0 `render_roof` (`r4_R_rain.cpp`) draws the static level from straight above into `$user$smap_roof`, 200 x 200 m around the camera, 1024 x 1024. It is drawn again after 5 m or 2 seconds, not every frame. `combine_1` gets the matrix from the world to the map as `m_roof`: a point in front of a wall with nothing above it is outside.
