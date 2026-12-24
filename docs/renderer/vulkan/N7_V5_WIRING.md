# N7 V5 · Wiring plan for the display chain

**Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C · 24 December 2026.** Plan only, no code. Worker D has not yet reviewed the exposure parts.

Against the provisional [N7_DISPLAY_FORMAT.md](N7_DISPLAY_FORMAT.md). One module object, `DisplayChain`, holds the passes and targets. The submit route calls it for the main view, after the lit scene and before the UI.

## Order

| # | Step (class) | Reads | Writes |
|---|---|---|---|
| 0 | Before the chain: lit scene, forward, blended, distortion combine | | `scene` |
| 1 | Emissive draws, with scene depth, cleared to black first | `Emissive` section | `emissive` |
| 2 | Old bloom, luminance, scale (`Exposure`) | `scene`, scale history | bloom 256, lum 64, lum 8, scale |
| 3 | Tone map (`Tonemap`) | `scene`, this frame's scale | `toned` |
| 4 | Sun shafts, only with `shafts` | position, `toned` | `sunshafts_0/1`, `shafted` |
| 5 | Blur | `shafted`, or `toned` without shafts | `blur_h_2`, `blur_2` |
| 6 | Bloom build, down, up, result | `blur_2`, `emissive`, position | `ssfx_bloom1`, `tmp*` |
| 7 | Final combine | as step 5, bloom, blue noise | `combined` |
| 8 | Sun sprite, only with `flare` | position, gradient | blends into `combined` |
| 9 | `phase_pp`, always | `combined`, noise | swapchain image |
| 10 | UI | | swapchain image |

## Target ownership

| Owner | Images | Format, size |
|---|---|---|
| Scene renderer; the chain only reads | `scene`, position, depth | As today; `scene` RGBA16F |
| `Exposure` | bloom 256; lum 64 and 8; scale pair | RGBA8; RGBA16F; R32F 1x1 |
| `DisplayChain` | `emissive`; `toned`, `shafted`, `combined` | RGBA8; RGBA16F, view size |
| `DisplayChain` | `sunshafts_0/1`; `blur_h_2`, `blur_2`; bloom levels | RGBA8, full; RGBA8, half; RGBA16F, as listed in `offscreen/passes/DISPLAY_NOTES.md` |

- There is one set of GPU-written images, not one per slot. One queue runs the frames in order, and `Target::transition` waits for all earlier commands.
- R4 reuses `generic_combine` for steps 4 and 7 and copies it. `shafted` and `combined` are separate images instead, with no copy.

## Frame slots (two, `Ui::slotCount`)

A slot is reused only after its fence. Anything the CPU writes, or that names a per-frame image, belongs to the slot.

| Per slot | Shared |
|---|---|
| `DisplayPasses` descriptors and constants (`reset()` at slot start) | Pipelines, samplers, render targets |
| `PhasePp` set (the noise image comes from `Frame::images`) | Exposure history |
| Views of `Frame::images` used by the chain: blue noise, noise, gradient | |

`Exposure` and `Tonemap` sets name only module images. They are indexed by history side, not by slot, and written once per size.

## Exposure history

| Event | Action |
|---|---|
| Frame reaches the queue (including `present_out_of_date`) | `Exposure::swap()` once |
| Frame skipped or rejected before that | No record, no swap |
| First frame | Both scale images hold 127/255, as R4 |
| New `sceneGeneration` | Both back to 127/255. `Exposure` needs a reset call for this |
| Resize | See question 3 |

## Resize

1. The extent comes from the acquired swapchain image. A view of another size is skipped (`extent_changed`), as on the V4 branch.
2. On the first frame of a new size: wait for both slots, recreate every view-sized image, then call `Exposure::prepare` and `Tonemap::prepare` again and drop cached views.
3. Render size equals display size: TAA and upscaling are off in N7.

## Work this needs

- `DisplayPasses` builds its pipelines per instance: split shared state from slot state.
- `PhasePp` output format must follow the swapchain (question 2).
- `Exposure` reset.
- `DisplayChain` tests offscreen: two frames in flight, resize, generation change, a skipped frame, then the CPU expectation for the whole chain.

## Open questions

| # | Question | Who |
|---|---|---|
| 1 | V4's submit route is not in `vulkan-native` yet. Is this wired on top of it, and who names the final `scene`, position and depth images? | Lead, A |
| 2 | The swapchain is BGRA8, R4's base target and the offscreen pass are RGBA8. Write the swapchain format directly, or draw RGBA8 and copy? Captures of `post_pp` must compare the same channels | Lead |
| 3 | On resize R4 recreates its render targets, so the scale restarts at 127/255 (from code reading, not run). Do the same? | D, lead |
| 4 | Is 127/255 on a new scene generation right, or does R4 keep its scale across a level load without a device reset? | D |
| 5 | May `Exposure` and `Tonemap` take `scene` once per size, or can the scene image differ per slot? | D, A |
| 6 | Who records step 1: the chain, or A's emissive pass into a target the chain gives it? | Lead, A |
| 7 | Do captures of each stage (`pre_aa`, `post_combine2`, `post_pp`) and the scale belong to the chain or to the submit route? | Lead |
