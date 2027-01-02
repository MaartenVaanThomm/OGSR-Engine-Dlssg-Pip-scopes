# Sun, lamps and reflections

*Written by Claude Opus 5.6.*

Branch `soc-ee-look`, ported from `cop-ee-look`. All of it is off or as in OGSR by default.

| Command | Default | Values |
|---|---|---|
| `ssfx_shadow_cascades` | `25,60,160` | width in metres of the near, middle and far sun shadow map; the far one goes up to 600 (300 before) |
| `r__smap_cascade2_size` | `1024x1024` | texels of the far map, now up to `8192x8192` (256 MB); needs a restart. `r__smap_cascade0_size` sets the other two |
| `r_sun_lift` | `0` | how much steeper the sunlight falls than the sun in the sky stands, 0 to 1. 1 is the original game |
| `r_cloud_shadows` | `0` | strength of the cloud shadows, 0 to 1 |

## Distance

- 600 m with 8192 texels has the same texel size (7 cm) as 300 m with 4096. The cost is mostly the trees drawn into the map.
- The light of the far map stands `max(500, 1.7 * width)` metres behind the camera, so that with a low sun distant hills still cast shadows.
- The depth bias of the middle and the far map is constant in metres (0.09 and 0.29 m, the values of the defaults) unless the texels are larger than the default ones.
- Grass is drawn only into the first maps, `ssfx_grass_shadows` says how many. The maps follow the view: with a 60 m middle map grass at 40 to 80 m has shadows or not depending on where the camera looks, with 120 m that starts at about 90 m. `25,120,400` with `r__smap_cascade0_size 8192x8192` keeps the texels of `25,60,400` with 4096.

## Clouds

The original game multiplies the sun by the alpha of the texture `sunmask`, one tile is 500 m, and `accum_direct_cascade` moves it with the wind of the weather. OGSR kept the code but switched it off in `shadow.h`. `sunmask()` works again with the strength of `r_cloud_shadows`: 1 is the original game. The mask lets through 71 % of the sun on average and has nothing to do with the clouds seen in the sky.

## Position of the sun

`r_sun_original` (`0`, 0 or 1). The original game has the sun on the wrong side of the sky: in the west in the morning, in the east in the evening. `calculate_dynamic_sun_dir` corrects this with half a turn, 1 takes the correction away. The height of the sun is the same.

`r_sun_lift` turns only the light and its shadows. The renderers of the original games and of the Enhanced Edition of Shadow of Chernobyl add `(0, -0.75, 0)` to the direction of the sun before they light the scene with it (`sun_adapted`), OGSR takes the direction as it is. With the sun 15 degrees high the original light falls at 46 degrees: flat ground gets 0.72 of the sun instead of 0.26, and shadows are as long as their objects are high instead of 3.7 times. The command multiplies the 0.75. Colours of weathers from these games were chosen with 1. `L_sun_dir_w` stays the visible sun, `Ldynamic_dir` is the light.

## Light through leaves

`r_leaf_light` (`0`, 0 to 2) is only passed to the shaders of the sun as `leaf_light.x`, for shader packs. OGSR's own light model has a term of its own for leaves. `L_material.z` is never 0 on moving objects, so a shader can tell them from plants with the same material number.

## Screen space shadows of far plants

`r_far_leaf_shadows` (`1`, 0 or 1). In the far cascade Screen Space Shaders adds two samples along 2.5 m towards the sun, for plants only, each fully lit or fully dark. In a model of bushes with a low sun it took 14 to 22 % of the sunlight that really reaches the leaves. 0 leaves only the shadow map. The finer shadows of the two near cascades stay.

## Beams of lamps

`r_lamp_beams` picks the spot lamps with a visible beam, `r2_volumetric_lights` turns all beams on or off.

| Value | Lamps |
|---|---|
| `0` | only those with the volumetric flag of the level designer. The original levels of Call of Pripyat have none |
| `1` | and strong reflectors: brightness above 0.75, range from 12 m. 7 of the 80 spot lamps of Call of Pripyat |
| `2` | all, the default |

## Soft shadows of lamps

`r_lamp_softness` (`0`, 0 to 3) gives lamps a size: the shadow is sharp where it touches what casts it and widens with the distance, up to three times the size seen from the surface. 1 is a radius of 2 % of the range, 8 to 30 cm, and 3 cm for torches and other lights that move. 0 is the old filter, 4 texels at most.

`accum_spot` passes the width as `lamp_shadow` and the place of the lamp in the shadow map as `lamp_tile`, `shadow_lamp` in `shadow.h` does the rest with 16 + 32 samples (the old filter takes 25 + 32 with `SUN_QUALITY` 4). The samples turn with the pixel and the frame, so it needs a temporal anti-aliasing. In the view through a PiP scope, which has none, all pixels share one turn. The sun does not use it.

## Light on smoke

`r_smoke_light` (`0`, 0 to 1). Particles are drawn with the colour of their texture at any time of the day. With 1 those with ordinary blending (smoke, dust, steam: shaders `particle_blend`) take the light of their place: the sky, the sun and the four strongest lamps around. Additive ones (sparks, flashes) are not changed, and bright ones with a strong colour (fire, anomalies) keep their own light.

`CParticleEffect::SetLight` sends one ray per frame and effect through the static geometry: to a lamp, to the sky or to the sun, all ten of them when the effect appears. The renderer has no light tracking for particles (`pROS_Allowed` is off in `CPS_Instance`).

## Reflections without rain

`r_ssr_dry` (`0`, 0 to 1): screen space reflections on smooth surfaces in dry weather, with a blur that grows with the distance. The gloss texture decides: nothing on concrete and rust (up to 0.05), all of it on tiles and bare edges of metal (0.2 and more). Floors get more than walls and characters; the ground, plants and the weapon get none. Only what the ray really meets is reflected, never the sky, so a room has no sky in its floor. When it starts to rain, the reflections below take over. The pass runs in dry weather only if this is above 0.

## Reflections on wet surfaces

`r_ssr_far` (`0`, 0 or 1): the rays go 400 m in 64 steps instead of 150 m in 24. With either value a step is at least 1.5 pixels long: shorter ones hit the surface the ray starts from, and distant puddles reflected themselves instead of the sky.

## Waves

`r_water_waves` (`1`, 0 to 1): the height of the waves, how far the wave texture sways and how strongly it bends reflections, for all kinds of water. 0 is a mirror. Rain ripples stay. Shaders get it as `water_waves.x`.
