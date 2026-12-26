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
| `r_leaf_depth` | `0` | 0 to 2 | deeper and smoother shade on plants: the open part of the sky is raised to the power 1 + value, up to 1 it also replaces the shading of single leaves by that of clumps and drops the bounced light on plants. For packs that pass `plant` (0 to 1) to `ssgi_get()`. Plants under a roof live on bounced light, a pack should pass 0 there |
| `r_hud_light` | `1` | 0 to 2 | light on the weapon in hand; only passed to `combine_1`, OGSR's own shader does not use it |
| `r_indoor_light` | `1` | 0 to 2 | sky and bounced light in interiors; only passed to `combine_1` in `hud_setup.w` |

## Passes

`CRenderTarget::phase_ssgi` runs before `combine_1`, everything at half of the render resolution.

| Element of `ssgi.s` | Shader | Writes |
|---|---|---|
| 0 | `ssgi_pos.ps`: the closest of 4 pixels, w = 1 for the weapon in hand (from `$user$zbuffer`: the weapon uses the first 2 % of the depth range), 0.5 for plants (alpha 2 of 255 in `$user$heat`, or alpha 0 and the material number of plants). A pack can mark bark with the 2: it has the material number of a wall | `$user$ssgi_pos` |
| 1 | `ssgi_trace.ps`: 4 cosine weighted rays per pixel against the depth, colour from the previous frame | `$user$ssgi_temp` |
| 2 | `ssgi_accum.ps`: mixes 4 % of this frame with the previous frames, follows `$user$velocity`, drops the history where the depth changed | `$user$ssgi`, then copied to `$user$ssgi_history` |
| 3, 4 | `ssgi_blur.ps`: horizontal and vertical blur that stays on one surface, on plants with `r_leaf_depth` on one clump: weights by depth, not by the normal | `$user$ssgi_temp`, `$user$ssgi` |

The colour of the previous frame is `$user$generic_temp`, the copy that OGSR makes right after `combine_1` for the water. It has no particles, water or weapon glass in it.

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

In Enhanced Edition crowns have dark hollows between bright clumps. Its accumulation lets rays that hit something bright weigh more in the occlusion and less in the light. In a model of bushes and of a willow made of single leaves this hides 55 to 58 % of the sky from the leaves, a plain average of the rays 29 to 34 %. `r_leaf_depth 1` gives 49 to 57 % there; grass, which sees most of the sky, changes little (5 to 9 %).

## Exposure in particle shaders

`CBlender_Particle` binds `$user$tonemap_src` as `s_tonemap`, so a pack can draw particles independent of the exposure. In the multiplicative blend modes the texture is not bound and reads as 0. OGSR's own particle shaders do not use it.

## Checks

- The result was compared with a direct integral in a test room (a 2 x 1 m bright patch on a wall, shaders compiled with FXC and run on D3D11 through Wine): the average on the floor is within 1 %, the remaining noise 9 % of the local value after 100 frames.
- Not measured: the cost on a real GPU.
- The unit tests and the replay harness of `pip-dlssg` are not ported to CoP, so the rules that need them could not be met.
