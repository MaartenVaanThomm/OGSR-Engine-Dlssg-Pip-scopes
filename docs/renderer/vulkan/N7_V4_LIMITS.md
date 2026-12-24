# N7 V4: lit-colour limits and captures

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

**Status: limits and the "local lit" mask fixed by the lead before any Vulkan score.** Machine-readable copy: `tools/vulkan_research/v4_r4_limits.json`. Nothing is loosened after a Vulkan frame is scored.

## Compared plane

R4 `pre_aa/scene_color` (no temporal AA) against the module's `f<play>/main.scene.raw` under `OGSR_VK_WORLD_CAPTURE` (RGBA16F, view size, linear, unclamped, before post-processing and UI). The scorer encodes the module's RGB with `pow(max(x, 0), 1/2.2)`. Alpha is not compared.

R4 encodes with `pow(x, 1/2.2)` (`srgb.h`, `LinearTosRGB`) and then applies height fog (`screenspace_fog.h`). The `submitFrame` route does the same (pinned `PSResolve`, `heightFog` 1), so compared runs need `ssfx_height_fog on`; the launcher refuses anything else and the engine rejects the frame with `height_fog_off`.

## Limits

| Item | Value |
|---|---|
| Bad pixel | any of encoded R, G, B differs by more than 6/255, or there is geometry on one side only |
| Max bad ratio per frame: opaque lit / unlit / trees | 0.02 / 0.02 / 0.05 |
| Bias: mean signed difference per class and channel | within 2/255 |
| R4 repeat with live wind, per class | bad ratio at most 0.001, else no Vulkan score for that viewpoint |
| Vulkan repeat (`vk` against `vk-b`) | byte-identical |
| Class size over the viewpoint's frames | at least 20000 pixels |
| Removed caster (`vk-offview`, `vk-cutout`) | at least 200 pixels go from good to bad against R4, and at least 20 times more than go from bad to good |
| Lamp and torch viewpoints | extra class "local lit": at least 20000 pixels, bad ratio at most 0.02, same bias limit |

- Sky is reported, not gated. There is no fogged class.
- Pixels of sections that are not drawn yet count as bad.
- The V3 G-buffer limits must also pass on the same frames.
- Each class reports the p50, p95, p99 and maximum error.
- A frame is refused when the view-projection matrix or the wind values differ.

## "Local lit" mask

Approved by the lead. Code: `tools/vulkan_research/v4_local_lit.py`. Inputs: the R4 G-buffer, R4 `pre_aa/scene_color` and the submitted light rows (`main.lights`: `R5LT`, count, view, projection, 64-byte rows; written by each captured Vulkan frame). No Vulkan colour or depth is used.

A pixel counts when, for at least one light, `enc(c) - enc(max(c - contribution, 0)) >= 6/255` in any channel, with `c` the R4 colour decoded by `pow(x, 2.2)` and `enc(x) = pow(x, 1/2.2)`. `contribution` is the light's unshadowed diffuse term as `PSAccum` computes it, with its range, facing, spot cone and omni face. The spot cookie is not in the rows and is ignored.

| Rule | Value |
|---|---|
| Pixels in the light's shadow | stay in the class; a missing shadow counts as bad |
| Shadowed part | reported separately, not gated: counting pixels whose R4 colour is below the contribution. This is a lower bound, not a shadow test |
| Planted check | the class without the light row that alone holds the most pixels must be smaller |

The class overlaps the opaque and unlit classes.

## Captures

`tools/vulkan_research/Run-V4.ps1`, one `-Prefix` per viewpoint. Default runs are `r4-a` and `r4-b`; score them before `vk`, `vk-b`, `vk-offview`, `vk-cutout`.

| Viewpoint | Replay and save |
|---|---|
| Near trees and their shadows | not chosen; `b.imr` is the V3 replay, its tree and shadow coverage is unchecked |
| Lamps at night | none exists yet |
| Indoors | none exists yet |
| Stock and torch routes | not prepared for this launcher |

The launcher refuses an ltx with `ssfx_shadows_enable` or `ssfx_sss_enable` on or `ssfx_height_fog` off, and fails a run whose logged wind differs from `r4-a` on any captured frame. `-r4_still_wind` is not used.

V4 needs the stock and torch routes; a `b.imr` viewpoint alone does not close it.
