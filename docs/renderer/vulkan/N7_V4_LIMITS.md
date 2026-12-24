# N7 V4: lit-colour limits and captures

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

**Status: limits fixed by the lead before any Vulkan score; the "local lit" mask is a proposal.** Machine-readable copy: `tools/vulkan_research/v4_r4_limits.json`. Nothing is loosened after a Vulkan frame is scored.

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

## "Local lit" mask (proposed, needs approval before the first such score)

A pixel is local lit when at least one local light of the frame satisfies all of:

1. `d * d * invRange2 < 1`, with `d` the distance from the R4 G-buffer position to the light;
2. `N . L > 0` with the R4 G-buffer normal;
3. for a spot, the position is inside its cone;
4. `(1 - d * d * invRange2) * (N . L) * max(r, g, b) >= 6/255` (linear light colour, before albedo).

No Vulkan colour or depth is used. Shadows are ignored, so shadowed pixels stay in the class and shadow errors are scored. The class overlaps the opaque and unlit classes.

The light rows are those the engine submits. The run captures do not write them yet; the capture needs to add them (`main.lights`) before this mask can be computed.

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
