# N7 V5 · Wiring plan for the display chain

**Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C · 24 December 2026.** Plan only, no code. The exposure parts include worker D's review (Claude Sonnet 5.6).

Against the provisional [N7_DISPLAY_FORMAT.md](N7_DISPLAY_FORMAT.md). One module object, `DisplayChain`, holds the passes and targets. The submit route calls it for the main view, after the lit scene and before the UI.

## Lead decisions, 24 December 2026

These replace what the sections below say where they differ. `game/display_chain.{h,cpp}` implements them offscreen; it is not wired into the module.

| Topic | Decision |
|---|---|
| Scene image | `LightTargets` exist per slot, so `Exposure` and `Tonemap` sets that read `scene` are one per slot and history side. The chain's own images stay single |
| First clear | Committed in `Exposure::swap()`, not in `record()`: a frame never queued changes nothing |
| Inputs | On top of the V4 branch; the submit route passes scene, position, depth and output view |
| Output | BGRA8_UNORM, never sRGB. Captures are written as RGBA |
| History | Survives a new `sceneGeneration`; reset on resize or a new device or module. The ABI 13 correction goes on the ABI 14 list |
| Emissive | The chain owns and clears the target; the existing emissive pass records into it |
| Captures | Owned by the submit route; the chain exposes its images and the scale by name |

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

`Exposure` and `Tonemap` sets are indexed by history side, not by slot. They name module images, including `scene`, which stays one image for both slots, so they are written once per size. Constants go through `vkCmdUpdateBuffer`. `prepare()` needs both slots idle.

## Exposure history

| Event | Action |
|---|---|
| Frame reaches the queue (including `present_out_of_date`) | `Exposure::swap()` once |
| Frame skipped or rejected before that | No record, no swap |
| First frame | Both scale images hold 127/255, as R4. `record()` marks the clear done when it records, so that frame must be submitted |
| New `sceneGeneration` | No reset: R4's level load and unload (`r4_loader.cpp:681`, `:977`) don't recreate the targets. Not checked at runtime. See question 3 |
| Resize | Reset: R4 recreates its targets (`r4.cpp:230`, `:236`) and clears the scale (`r4_rendertarget.cpp:427-428`) |

## Resize

1. The extent comes from the acquired swapchain image. A view of another size is skipped (`extent_changed`), as on the V4 branch.
2. On the first frame of a new size: wait for both slots, recreate every view-sized image, call `Exposure::reset()` (`prepare()` does not reset), then `Exposure::prepare` and `Tonemap::prepare`, and drop cached views.
3. The engine resets its own `f_luminance_adapt` to 0.5 (`r4_rendertarget.cpp:417`), which reaches the module in `middleGray[3]`.
4. Render size equals display size: TAA and upscaling are off in N7.

## Work this needs

- `DisplayPasses` builds its pipelines per instance: split shared state from slot state.
- `PhasePp`: a `VkFormat` constructor argument for the output (BGRA8 is fine), and for the per-slot set a set count and a set index in `record()`. It has one set today.
- `Exposure::reset()`: `cleared = false`, `current_ = 1`; the next `record()` clears again.
- `DisplayChain` tests offscreen: two frames in flight, resize, generation change, a skipped frame, then the CPU expectation for the whole chain.

## Open questions

| # | Question | Who |
|---|---|---|
| 1 | V4's submit route is not in `vulkan-native` yet. Is this wired on top of it, and who names the final `scene`, position and depth images? | Lead, A |
| 2 | The swapchain is BGRA8, R4's base target and the offscreen `phase_pp` pass are RGBA8. `PhasePp` can write BGRA8 directly: captures of `post_pp` must then compare the same channels. Agreed? | Lead |
| 3 | [ABI 13](N7_FRAME_FORMAT.md) says a new scene generation discards exposure history. R4, by source reading, keeps it. Which one holds? Also unchecked: whether loading a game triggers a device reset | Lead |
| 4 | Who records step 1: the chain, or A's emissive pass into a target the chain gives it? | Lead, A |
| 5 | Do captures of each stage (`pre_aa`, `post_combine2`, `post_pp`) and the scale belong to the chain or to the submit route? | Lead |
