# Sun, lamps and reflections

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

## Position of the sun

`r_sun_original` (`0`, 0 or 1). The original game has the sun on the wrong side of the sky: in the west in the morning, in the east in the evening. `calculate_dynamic_sun_dir` corrects this with half a turn, 1 takes the correction away. The height of the sun is the same.

## Light through leaves

`r_leaf_light` (`0`, 0 to 2) is only passed to the shaders of the sun as `leaf_light.x`, for shader packs. OGSR's own light model has a term of its own for leaves. `L_material.z` is never 0 on moving objects, so a shader can tell them from plants with the same material number.

## Screen space shadows of far plants

`r_far_leaf_shadows` (`1`, 0 or 1). In the far cascade Screen Space Shaders adds two samples along 2.5 m towards the sun, for plants only, each fully lit or fully dark. In a model of bushes with a low sun it took 14 to 22 % of the sunlight that really reaches the leaves. 0 leaves only the shadow map. The finer shadows of the two near cascades stay.

## Beams of lamps

`r_lamp_beams` picks the spot lamps with a visible beam, `r2_volumetric_lights` turns all beams on or off.

| Value | Lamps |
|---|---|
| `0` | only those with the volumetric flag of the level designer. The original levels have none |
| `1` | and strong reflectors: brightness above 0.75, range from 12 m. 7 of the 80 spot lamps of the original levels |
| `2` | all, the default |

## Reflections on wet surfaces

`r_ssr_far` (`0`, 0 or 1): the rays go 400 m in 64 steps instead of 150 m in 24. With either value a step is at least 1.5 pixels long: shorter ones hit the surface the ray starts from, and distant puddles reflected themselves instead of the sky.
