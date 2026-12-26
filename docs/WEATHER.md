# Weather: sky that follows the sun, moonlight

*Written by Claude Opus 5.6.*

Branch `cop-ee-look`. Two optional keys in the sections of `configs\environment\weathers\*.ltx`. Without them nothing changes.

| Key | Value |
|---|---|
| `sky_sun` | azimuth of the sun in the sky texture, in degrees: 0 is the middle of the +Z side, 90 of the +X side |
| `moon_color` | light of the night, three numbers like `sun_color` |

## Sky that follows the sun

`sky_rotation` turns both skies that are being mixed, and it is interpolated with the rest of the weather: two weathers with different values make the sky spin during the change. Instead the engine keeps one angle per sky (`CEnvironment::sky_turn`) and gives them to the shaders as `sky_turn.xy`. A sky with `sky_sun` is turned so that its sun stays under the light source, the others turn by 0.1 degree per second. The shaders of the repository do not use it, a shader pack has to turn the texture coordinates itself.

## Moonlight

While the sun is below the horizon, `sun_dir` points to the opposite side of the sky at the same height, where a full moon stands, and `moon_color` takes the place of `sun_color`. Both fade out between 3 and 1 degree above the horizon, so they never overlap. The disc comes from the `sun` key of the weather, with `sun_ignore_color = true` in `suns.ltx`: the colour of moonlight is too dark for it.

## Haze at the horizon

The sky box shows the lower half of the sky as the last row of the texture, stretched down. Hills that are hidden in the fog are blended into it, so any detail in that row turns into vertical stripes. The shader of the sky therefore also gets the small copies of both skies (`#small`, registers `t2` and `t3`), where a shader pack can keep a smooth colour for the horizon.
