# Weather: sky that follows the sun, moonlight, mist

*Written by Claude Opus 5.6.*

Branch `soc-ee-look`, ported from `cop-ee-look`. Four optional keys in the sections of `config\environment\weathers\*.ltx`. Without them nothing changes.

| Key | Value |
|---|---|
| `sky_sun` | azimuth of the sun in the sky texture, in degrees: 0 is the middle of the +Z side, 90 of the +X side |
| `moon_color` | light of the night, three numbers like `sun_color` |
| `near_fog` | mist around the player, 0 to 1 |
| `soc_light` | 1: a weather of Shadow of Chernobyl written in this format. The light of the sky comes from `sky_color` instead of `hemisphere_color`, and the light modifiers of the maps (`level.env_mod`) count as in the original format. 0 (default): as in Call of Pripyat. Shaders get it as `soc_light.x` (always 1 with weathers in the original format), for example to leave out a tone curve made for Call of Pripyat; the repository's shaders do not use it |

## Sky that follows the sun

`sky_rotation` turns both skies that are being mixed, and it is interpolated with the rest of the weather: two weathers with different values make the sky spin during the change. Instead the engine keeps one angle per sky (`CEnvironment::sky_turn`) and gives them to the shaders as `sky_turn.xy`. A sky with `sky_sun` is turned so that its sun stays under the light source, the others turn by 0.1 degree per second. The shaders of the repository do not use it, a shader pack has to turn the texture coordinates itself.

## Moonlight

While the sun is below the horizon, `sun_dir` points to the opposite side of the sky at the same height, where a full moon stands, and `moon_color` takes the place of `sun_color`. Both fade out between 3 and 1 degree above the horizon, so they never overlap. The disc comes from the `sun` key of the weather, with `sun_ignore_color = true` in `suns.ltx`: the colour of moonlight is too dark for it.

## Haze at the horizon

The sky box shows the lower half of the sky as the last row of the texture, stretched down. Hills that are hidden in the fog are blended into it, so any detail in that row turns into vertical stripes. The shader of the sky therefore also gets the small copies of both skies (`#small`, registers `t2` and `t3`), where a shader pack can keep a smooth colour for the horizon.

## Mist around the player

The fog of the original renderer depends only on the distance and starts from almost nothing at the camera. In a dense fog the player stands in a clear bubble: grass 12 m away has 5 % of fog, the slope behind the edge of the same hill 40 %. A denser fog makes this step larger, only fog that starts at the feet makes it smaller. `near_fog` is the amount of such fog for a shader pack, interpolated with the rest of the weather. The constant `near_fog` holds the key multiplied by the console variable `r_fog_near` in `x`, and in `y` how open the sky above the player is (0 in a closed room, 0.8 in the open), so that the mist can stay out of interiors. The sky light of a pixel (`N.w`) can not decide that: lamps raise it on characters and on the walls next to them. The visibility for the AI does not change. The shaders of the repository do not use it.

## Saved games

The blend of two weathers is exported to scripts, so that a saved game can bring back the sky as it was, also in the middle of a change:

| Function | Result |
|---|---|
| `level.get_weather_env_cycle(i)` | cycle of the descriptor `i` (0 or 1) that is being blended, `""` during an effect |
| `level.get_weather_env_id(i)` | its key, for example `13:00:00` |
| `level.restore_weather_envs(target, cycle0, id0, cycle1, id1)` | sets both descriptors and the cycle that follows; `false` if one of them does not exist |

## Where the weathers are

The engine reads this format when the path `$game_weathers$` exists. `fsgame.ltx` of Shadow of Chernobyl does not have it, so a folder `config\environment\weathers` was ignored without a message. Now the engine adds `$game_weathers$` and `$game_weather_effects$` by itself when `config\environment\environment.ltx` exists, and writes that to the log.
