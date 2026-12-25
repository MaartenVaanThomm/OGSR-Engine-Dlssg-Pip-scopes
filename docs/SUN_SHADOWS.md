# Sun shadows: distance and clouds

*Written by Claude Opus 5.6.*

Branch `cop-ee-look`. All of it is off or as in OGSR by default.

| Command | Default | Values |
|---|---|---|
| `ssfx_shadow_cascades` | `25,60,160` | width in metres of the near, middle and far sun shadow map; the far one goes up to 600 (300 before) |
| `r__smap_cascade2_size` | `1024x1024` | texels of the far map, now up to `8192x8192` (256 MB); needs a restart. `r__smap_cascade0_size` sets the other two |
| `r_cloud_shadows` | `0` | strength of the cloud shadows, 0 to 1 |

## Distance

- 600 m with 8192 texels has the same texel size (7 cm) as 300 m with 4096. The cost is mostly the trees drawn into the map.
- The light of the far map stands `max(500, 1.7 * width)` metres behind the camera, so that with a low sun distant hills still cast shadows.
- The depth bias of the far map is constant in metres (0.29 m, the value of the defaults) unless the texels are larger than the default ones.

## Clouds

The original game multiplies the sun by the alpha of the texture `sunmask`, one tile is 500 m, and `accum_direct_cascade` moves it with the wind of the weather. OGSR kept the code but switched it off in `shadow.h`. `sunmask()` works again with the strength of `r_cloud_shadows`: 1 is the original game. The mask lets through 71 % of the sun on average and has nothing to do with the clouds seen in the sky.
