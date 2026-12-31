# Night vision of helmets (Call of Pripyat)

*Written by Claude Opus 5.6.*

The original game colours the picture with a table and adds noise, the same for each generation. Here shaders make the picture of an image intensifier: it amplifies the light of the scene, so it needs some, burns out in bright places and has halos around lamps.

## Generations

`configs\night_vision.ltx` gives the generation of each night vision effect of the game:

```
[night_vision]
effector_nightvision_1 = 1
effector_nightvision_2 = 2
effector_nightvision_3 = 3
```

An effect that is not listed, or a missing file, keeps the original picture. Scopes with night vision use effects of their own and keep it too.

| | 1 | 2 | 3 |
|---|---|---|---|
| Colour | saturated green | pale green | blue-green |
| Noise | strong, coarse, with sparks, lines and rare glitches | fine | hardly any |
| Sharpness | lost in the outer third | lost at the edge | up to the edge |
| Halos around lamps | large | medium | small |
| Gain in bright surroundings | hardly lowered | lowered | lowered the most |
| Range of the infrared lamp | 9 m | 14 m | 22 m |

The numbers are in `DEVICES` and `COLORS` of `helmet_nv.ps` and in `helmet_nv_light.ps`.

## The picture and the glass

The night vision is a part of the helmet, so it has the shape of its glass (`docs/HELMET_GLASS.md`): with the tactical helmet, the Sphere and the exoskeleton it fills the visor, with other helmets and in third person it is a circle. Beyond it there is the ordinary view, much darker, with a faint shine of the picture on the edge, but not on the nose of the tactical helmet and the Sphere.

The lens has a thick edge inside of the picture, `RIM` wide. It bends the view like the edge of the glass without night vision, with the numbers of `helmet_glass.ps`; the circle has those of the gas mask.

Order of the passes:

1. `phase_helmet_nv_light` (`helmet_nv_light.ps`), after the tone mapping and before temporal upscaling: the infrared lamp of the device. It adds a light that is invisible without amplification. Rooms without any light would otherwise be black.
2. `phase_helmet_glass` and the passes for cracks, drops in the corners and rain. With night vision on, `helmet_glass.w` is 1 and the tint of the glass stays only around the picture.
3. `phase_helmet_nv` (`helmet_nv.ps`), after bloom, motion blur and flares, just before `phase_pp`. The device amplifies everything drawn so far, the glass effects included.

## Close things

The device is focused on the distance. What is closer than `r_nv_blur` loses sharpness, the more the closer it is; the weapon is no exception. The lens of a 3D scope has the depth of the world behind it, so its picture stays sharp.

## Console

| Command | Default | |
|---|---|---|
| `r_nv` | 1 | 0: the effect of the original game. Works at once, also while the night vision is on |
| `r_nv_blur` | 2 | what is closer is blurred, 0 to 15 m, 0: nothing |
