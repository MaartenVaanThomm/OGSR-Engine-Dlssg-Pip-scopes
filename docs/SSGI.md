# Screen space global illumination

*Written by Claude Opus 5.6.*

Branch `cop-ee-look`. Light that surfaces on the screen throw on each other (one diffuse bounce), and the sky light they block. Off by default.

`combine_1` of OGSR does not use the result: a shader pack has to read it (see below). The stage itself is complete and all its shaders are in this repository.

## Console commands

| Command | Default | Range | Meaning |
|---|---|---|---|
| `r_ssgi` | `0` | 0 to 4 | strength of the bounced light, 0 turns the stage off |
| `r_ssgi_distance` | `30` | 1 to 100 | length of the rays in metres |

## Passes

`CRenderTarget::phase_ssgi` runs before `combine_1`, everything at half of the render resolution.

| Element of `ssgi.s` | Shader | Writes |
|---|---|---|
| 0 | `ssgi_pos.ps`: the closest of 4 pixels | `$user$ssgi_pos` |
| 1 | `ssgi_trace.ps`: 4 cosine weighted rays per pixel against the depth, colour from the previous frame | `$user$ssgi_temp` |
| 2 | `ssgi_accum.ps`: mixes 4 % of this frame with the previous frames, follows `$user$velocity`, drops the history where the depth changed | `$user$ssgi`, then copied to `$user$ssgi_history` |
| 3, 4 | `ssgi_blur.ps`: horizontal and vertical blur that stays on one surface | `$user$ssgi_temp`, `$user$ssgi` |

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
- The occlusion in `w` replaces SSDO and GTAO; using both darkens corners twice.

## Exposure in particle shaders

`CBlender_Particle` binds `$user$tonemap_src` as `s_tonemap`, so a pack can draw particles independent of the exposure. In the multiplicative blend modes the texture is not bound and reads as 0. OGSR's own particle shaders do not use it.

## Checks

- The result was compared with a direct integral in a test room (a 2 x 1 m bright patch on a wall, shaders compiled with FXC and run on D3D11 through Wine): the average on the floor is within 1 %, the remaining noise 9 % of the local value after 100 frames.
- Not measured: the cost on a real GPU.
- The unit tests and the replay harness of `pip-dlssg` are not ported to CoP, so the rules that need them could not be met.
