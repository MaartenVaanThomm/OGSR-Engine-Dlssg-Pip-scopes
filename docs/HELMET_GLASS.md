# Glass of the helmet

*Written by Claude Opus 5.6.*

Branch `cop-ee-look`. The glass of the helmet the actor wears is seen at the edges of the screen, in first person. The picture has to stay clear in the middle: no frames, no holes for the eyes.

| Command | Default | Values |
|---|---|---|
| `r_helmet_glass` | `1` | 0 = off, at once |
| `r_helmet_glass_power` | `1` | strength, 0 to 1.5 |
| `r_helmet_tint` | `40` | how far down the tint of kinds 2, 3 and 4 reaches, in % of the screen, 0 to 100. It fades softly from the top to nothing there; 0 = no tint |
| `r2_rain_drops` | `0` | drops of rain on the outside of every helmet, of the original OGSR |

## Which helmet has which glass

`configs\helmet_glass.ltx` names the sections of helmets and of suits with a helmet of their own. Without this file or without a line in it nothing is drawn. The engine looks at the helmet slot first, then at the suit.

```
[helmet_glass]
helm_respirator = 1
```

| Kind | For | What is seen |
|---|---|---|
| 1 | gas mask | thick edges of two round glasses in the corners, a small flat bridge between them at the top |
| 2 | steel helmet | only shade from the top, deeper at the sides (its tint), no glass, no cracks |
| 3 | tactical helmet, M12 Sphere | edge along the top with a dip over the nose, bent down at the corners, and a bump for the nose at the bottom; amber tint, deeper in the top corners, it darkens nothing |
| 4 | exoskeleton | two low arcs at the bottom and the same two at the top, violet grey tint |
| 5 | helmet with a full visor, SEVA | the dome of OGSR (`ogsr_gasmask.ps`): haze and reflections at the edge |

## Cracks and water

- Kinds 1, 3, 4 and 5 get the cracks of `ogsr_gasmask.ps` when the condition of the helmet or suit falls: a new texture for every 10 %, from 90 % down. The last three textures (below 30 %) have shattered holes and are not used, the glass stays at the seventh.
- Small drops of water gather in the corners on the inside in rain and mist (`rain_density`, `near_fog`) within 1.5 minutes and dry up within 3 minutes under a roof or in dry weather. They are the drops of the same textures. There is no breath, no steam after a sprint and no blood on the glass.
- Cracks, water and the dome are not drawn through a 3D scope, as before in OGSR, and cracks and reflections not with night vision.

## Shaders

`helmet_glass.ps` draws kinds 1 to 4 in linear light, so highlights above white stay with HDR10. The shapes are in `textures\shaders\helmet_glass.dds`, three tiles of 480 x 540 in 16-bit floats for the right half of a 16:9 screen, the left half is a mirror: x - distance to the edge in heights of the screen, above 0 in the glass, yz - direction out of the glass, w - strength along the edge. On wider or narrower screens the shapes keep their distance to the sides.

`CRenderTarget::phase_helmet_glass` runs before night vision and before the interface. With the night vision of the helmet on, the tint is left only around its picture (`docs/NIGHT_VISION.md`). `ogsr_gasmask.ps` gets the condition and the water in `mask_control.xy`, the old commands `r2_mask_control` and `r2_visor_refl_control` work as before.
