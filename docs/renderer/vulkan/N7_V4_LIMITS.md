# N7 V4: lit-colour limits and captures

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

**Status: limits and the "local lit" mask fixed by the lead before any Vulkan score. The compared-plane correction and the tone-map gate were approved by the lead, 24 December, before the second score; the approval holds only if the gate passes 99.9 % on every frame of real R4 data.** Machine-readable copy: `tools/vulkan_research/v4_r4_limits.json`. Nothing is loosened after a Vulkan frame is scored.

## Compared plane

**Correction (24 December 2026, approved by the lead).** The first version of this section said that R4 `pre_aa/scene_color` is "before post-processing". It is not: it is dumped after `combine_tonemap`. The module's scene plane is before the tone map, so the first V4 score compared two different stages. The error is the lead's. No limit or threshold changes.

R4 `pre_aa/scene_color` (no temporal AA, **after** the tone map) against the module's `f<play>/main.scene.raw` under `OGSR_VK_WORLD_CAPTURE` (RGBA16F, view size, linear, unclamped, before the tone map and UI). The scorer encodes the module's RGB with `pow(max(x, 0), 1/2.2)` and applies R4's tone map (`v4_tonemap.py`) with the 1x1 exposure value R4 read on that frame (`pre_tonemap/exposure`) and R4's logged `ssfx_exposure`, `ssfx_saturation` and `ssfx_color_grading`. The exposure is never fitted. `ssfx_use_aces` off is refused. Alpha is not compared.

### Tone-map gate (R4 only, before any Vulkan colour is read)

| Check, on R4's `pre_tonemap/scene_color` | Rule |
|---|---|
| Our tone map against R4's `pre_aa/scene_color` | largest channel difference within 1/255 on at least 99.9 % of pixels, every frame |
| Planted exposure times 1.1 | must miss that rule on at least one frame |
| Planted skipped tone map | must miss that rule on at least one frame |

R4 encodes with `pow(x, 1/2.2)` (`srgb.h`, `LinearTosRGB`) and then applies height fog (`screenspace_fog.h`). The `submitFrame` route does the same (pinned `PSResolve`, `heightFog` 1), so compared runs need `ssfx_height_fog on`; the launcher refuses anything else and the engine rejects the frame with `height_fog_off`.

## Limits

| Item | Value |
|---|---|
| Bad pixel | any of encoded R, G, B differs by more than 6/255, or there is geometry on one side only |
| Max bad ratio per frame: opaque lit / unlit / trees | 0.02 / 0.02 / 0.05 |
| Bias: mean signed difference per class and channel | within 2/255 |
| R4 repeat with live wind, per class | bad ratio at most 0.001 and bias within 2/255, else no Vulkan score for that viewpoint |
| Vulkan repeat (`vk` against `vk-b`) | byte-identical |
| Class size over the viewpoint's frames | at least 20000 pixels |
| Removed caster (`vk-offview`, `vk-cutout`) | at least 200 pixels go from good to bad against R4, and at least 20 times more than go from bad to good |
| Lamp and torch viewpoints | extra class "local lit": at least 20000 pixels, bad ratio at most 0.02, same bias limit |

- Sky is reported, not gated. There is no fogged class.
- Pixels of sections that are not drawn yet count as bad.
- The V3 G-buffer limits must also pass on the same frames.
- Each class reports the p50, p95, p99 and maximum error.
- A frame is refused when the view-projection matrix or the wind values differ.

## Class definitions use the plane before the tone map

**Changed (24 December 2026, lead's decision).** Two class definitions read R4's post-tonemap plane, the same stage error as above. Both now read `pre_tonemap/scene_color`; their thresholds are unchanged.

| Class | Reason | Unchanged |
|---|---|---|
| Unlit against opaque | the `r4-sunless` run has its own exposure, which moved pixels into opaque after the tone map | 1/256 |
| Local lit | decoding by `pow(x, 2.2)` is only valid before the tone map | 6/255, 20000 pixels |

The G-buffer classes follow the same split. The colour comparison still uses the post-tonemap plane. `score_v3_r4.py` keeps its own post-tonemap split.

**V3** splits unlit from opaque on the post-tonemap plane. Its revision 1 final score failed and stays recorded as failed; the criteria were revised after that result ([N7_V3_LIMITS.md](N7_V3_LIMITS.md)), and revision 2 keeps this split.

Class sizes, all frames of a viewpoint together, from the scorer's `class_pixels` on the new R4 runs (the minimum sizes must still be met):

| Viewpoint | Class | Post-tonemap (old) | Pre-tonemap (new) |
|---|---|---|---|
| Stock | pending | | |
| Torch | pending | | |

## "Local lit" mask

Approved by the lead. Code: `tools/vulkan_research/v4_local_lit.py`. Inputs: the R4 G-buffer, R4 `pre_tonemap/scene_color` and the submitted light rows (`main.lights`: `R5LT`, count, view, projection, 64-byte rows; written by each captured Vulkan frame). No Vulkan colour or depth is used.

A pixel counts when, for at least one light, `enc(c) - enc(max(c - contribution, 0)) >= 6/255` in any channel, with `c` the R4 pre-tonemap colour decoded by `pow(x, 2.2)` and `enc(x) = pow(x, 1/2.2)`. `contribution` is the light's unshadowed diffuse term as `PSAccum` computes it, with its range, facing, spot cone and omni face. The spot cookie is not in the rows and is ignored.

| Rule | Value |
|---|---|
| Pixels in the light's shadow | stay in the class; a missing shadow counts as bad |
| Shadowed part | reported separately, not gated: counting pixels whose R4 colour is below the contribution. This is a lower bound, not a shadow test |
| Planted check | the class without the light row that alone holds the most pixels must be smaller |

The class overlaps the opaque and unlit classes.

## Scorer

`tools/vulkan_research/score_v4.py` (limits from `v4_r4_limits.json` and, for the G-buffer, `v3_r4_limits.json`). It needs NumPy.

| Choice | How the scorer does it |
|---|---|
| Order | the R4 repeat is gated first; if it fails, or with `--r4-only`, no Vulkan colour is read. The Vulkan run is still needed for tree object IDs and light rows |
| Unlit class | R4 colour before the tone map does not change in the `r4-sunless` run. Height fog takes the sun colour, so fogged pixels facing the sun can leave this class for opaque |
| Small classes | the per-frame bad ratio, bias and G-buffer limits are gated only where the class has at least 1000 pixels in that frame (Vulkan score and R4 repeat). Both are always also gated over all the viewpoint's frames together, small frames included |
| Bias | per class and per channel, over all pixels of the class; 2/255 in the Vulkan score and in the R4 repeat |
| G-buffer | the V3 limits, per frame where the class has at least 1000 pixels and always over all frames together. The limits and the `score_v3_r4.py` functions used here are the same after V3 revision 2 |
| Lights | each frame reports the point, spot, omni face and shadowed rows of `main.lights` |
| Class sizes, removed caster | counted over the viewpoint's frames |
| Vulkan repeat | every capture file of the frame, `main.vp` and `main.lights` |
| Removed caster | `--offview`, `--cutout`. Without both, a full score is `incomplete` (exit 3). V4 approval needs both on the stock and torch routes |

```
python score_v4.py --r4-a <o>\v-r4-a --r4-b <o>\v-r4-b --sunless <o>\v-r4-sunless --vk <o>\v-vk --vk-b <o>\v-vk-b \
    --offview <o>\v-vk-offview --cutout <o>\v-vk-cutout --frames 250,800 --out v.json
```

Add `--local-lit` for lamp and torch viewpoints.

## Captures

`tools/vulkan_research/Run-V4.ps1`, one `-Prefix` per viewpoint. Default runs are `r4-a`, `r4-b` and `r4-sunless`; `vk` follows, then `--r4-only` scoring, then the rest.

| Viewpoint | Replay and save | Frames |
|---|---|---|
| `b.imr` (V3 replay; tree and shadow coverage unchecked) | `b.imr` in the V3 play folder, save `all.sav`, vanilla | 80, 250 |
| Stock route (`-Route stock`) | `tools/renderer_research/route/fixtures/cordon.imr`, save `test.sav`, OGSR+GA | 250, 800, 1769 |
| Torch route (`-Route torch`) | `tools/renderer_research/level_action/cordon-hands.imr`, save `test.sav`, OGSR+GA | 250, 490, 710, 759 (torch on 490 to 759) |
| Lamps at night, indoors | none exists | |

The stock and torch routes are M1's ([N7.md](N7.md)). They need a disposable copy of an OGSR+GA install whose `test.sav` has the recorded digest, passed as `-Play`. Not yet run: whether that install takes the frozen V0 ltx, and whether the route frames reach the class sizes.

The launcher refuses an ltx with `ssfx_shadows_enable` or `ssfx_sss_enable` on or `ssfx_height_fog` off, and fails a run whose logged wind differs from `r4-a` on any captured frame. `-r4_still_wind` is not used.

V4 needs the stock and torch routes; a `b.imr` viewpoint alone does not close it.

## Recorded for V5

Listed with F4 and F5; not part of V4.

| Item | Detail |
|---|---|
| `view_extent` | In interactive play a changed window size must drop the frame and recreate the targets, as R4 survives it. Seen in `o/torch-vk-offview-failed1`, play 399 |
| Tree hemisphere with tree wind off | The collector sends wind kind 0, which names no shader, so nothing is clamped, but R4 still clamps. The engine sends the shader class even without wind, or submit refuses that setting by name |
