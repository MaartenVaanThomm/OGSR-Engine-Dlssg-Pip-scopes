# N7 V4: proposed lit-colour limits and captures

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

**Status: proposal, not approved.** No Vulkan lit colour has been scored. The lead approves these before the first score.

## Compared plane

R4 `pre_aa/scene_color` (no temporal AA) against the module's `f<play>/main.scene.raw` under `OGSR_VK_WORLD_CAPTURE` (RGBA16F, view size, linear, unclamped, before post-processing and UI; fixed by worker A). Alpha is not compared.

The R4 plane is **not linear**: `combine_1.ps` encodes the lit colour with `pow(x, 1/2.2)` (`srgb.h`, `LinearTosRGB`) and then applies fog to the encoded value. The scorer must therefore encode the module's RGB with `pow(max(x, 0), 1/2.2)` before comparing, and only if the module's capture holds the same fog in the same order. That order is unchecked (worker A).

Classes are V3's: opaque, unlit (no direct sun), trees; sky is not gated. A frame is refused when the view-projection matrix or the wind values differ.

## Limits

| Item | Proposed |
|---|---|
| Bad pixel | any of encoded R, G, B differs by more than 6/255 |
| R4 repeat (live wind), per class | bad ratio at most 0.001 |
| Vulkan against R4, opaque and unlit | bad ratio at most 0.02 |
| Vulkan against R4, trees | bad ratio at most 0.05 |
| Vulkan repeat (`vk` against `vk-b`) | byte-identical |
| Removed caster (`vk-offview`, `vk-cutout`) | at least 200 pixels, bad against `vk`, that the matching R4 frame does not explain |

- The values are not calibrated. If the R4 repeat fails its limit, the comparison stops there; limits are not widened from Vulkan results.
- A removed caster covers too few pixels to move a class ratio, so it is counted against the normal Vulkan run.

## Captures

`tools/vulkan_research/Run-V4.ps1`, one `-Prefix` per viewpoint. Default runs are `r4-a` and `r4-b`; score them before `vk`, `vk-b`, `vk-offview`, `vk-cutout`.

| Viewpoint | Replay and save |
|---|---|
| Near trees and their shadows | not chosen; `b.imr` is the V3 replay, its tree and shadow coverage is unchecked |
| Lamps at night | none exists yet |
| Indoors | none exists yet |
| Stock and torch routes | not prepared for this launcher |

The launcher refuses an ltx with `ssfx_shadows_enable` or `ssfx_sss_enable` on, and fails a run whose logged wind differs from `r4-a` on any captured frame. `-r4_still_wind` is not used.
