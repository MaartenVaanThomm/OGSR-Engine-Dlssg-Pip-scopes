# V5 display passes: fixtures and CPU expectation

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

| File | Content |
|---|---|
| `display_input.h` | Plain input structs, field names of the ABI 14 draft |
| `display_expect.h` | CPU port of the R4 shaders |
| `display_fixture.h` | 320x180 inputs and the chain in R4 order |
| `display_tolerance.txt` | Tolerances, committed before any GPU run |
| `tests/test_vk_display_expect.cpp` | `tests\run_tests.cmd VkDisplay`: every planted fault changes the expectation |

GPU: drawing code in `game/display.{h,cpp}`, passes `display_blur`, `display_bloom`,
`display_combine`, `display_shafts`, `display_sprite` in `passes/display.cpp`.
Each step reads the CPU expectation of the step before it.

## Order and targets

Paths are under `ogsr_engine/Layers/`; `rt` is `xrRenderPC_R4/r4_rendertarget.cpp`. W, H is the display size.

| Step | Target | Size | Format | R4 line |
|---|---|---|---|---|
| Shafts mask, pass 2 | `sunshafts_0` | W x H | RGBA8_UNORM | rt:472 |
| Shafts passes 1, 3 | `sunshafts_1` | W x H | RGBA8_UNORM | rt:473 |
| Shafts combine | `generic_combine`, copied to `postprocess0` | W x H | RGBA16F | rt:296-297 |
| Blur | `blur_h_2`, `blur_2` | W/2 x H/2 | RGBA8_UNORM | rt:246-247 |
| Emissive input | `ssfx_bloom_emissive` | render size | RGBA8_UNORM | rt:258 |
| Bloom build and result | `ssfx_bloom1` | W/2 x H/2 | RGBA16F | rt:257 |
| Bloom down | `tmp2` to `tmp64` | W/n x H/n | RGBA16F | rt:260-265 |
| Bloom up | `tmp32_2`, `16_2`, `8_2`, `4_2`, then `tmp2` | W/n x H/n | RGBA16F | rt:266-269, 260 |
| Final combine | `generic_combine`, copied to `postprocess0` | W x H | RGBA16F | rt:296-297 |
| Sun sprite | `generic_combine` (still bound, after the copy) | W x H | RGBA16F | rt:296 |

Order: shafts (`r4_rendertarget_phase_combine.cpp:373-378`), reticle, blur (`:417`), bloom (`:421`), combine (`:475`), sprite (`:483`).

## Planted faults

| Group | Fault |
|---|---|
| Shafts | RGBA8 combined target; no 3.3 factor |
| Blur | RGBA16F targets; blur before shafts; one step only |
| Bloom | RGBA16F emissive target (R4 clips at 1); no emissive; no sky scale; reads `blur_h_2`; RGBA8 build and result |
| Combine | combine before bloom; RGBA8 target; no sun flare; no ACES; bloom and flare gate off |
| Sprite | sprite before combine; no HUD clip; RGBA8 target |

Targets that are RGBA8 in R4 get a wider fault, RGBA16F ones a narrower one.
The shafts mask and blur targets have none: `level_post_shafts_shader.h`
`PSMain` and `PSBlur` round to UNORM8 themselves and `loadShafts` rounds again,
so the mask and blur textures are identical in value with a wider target. Only
`PSFinal`, which filters the last one without rounding, can differ, by less than
0.0003: below the tolerance.

In the game the final combine is compared at `post_combine2/display_color`,
which has no sun sprite, and the sprite at `post_pp/base_color`.

## R4 behaviour the shaders must keep

- Bloom build reads the depth with a point sampler at the corner of four full-size
  texels (R4 does the same). On the RTX 3090 the pre-fix run matches texel
  (2x, 2y) on every pixel. Where the four disagree on sky, the pass accepts the
  value with the sky factor or without it, nothing else, and counts each.
  **Open, for the in-game V5 comparison at bloom build:** which texel R4 reads.
- Bloom `blur_setup` is the fractional `W/n`, the target is the integer size.
- The sun sprite draws into `generic_combine` after the copy, so R4's `post_combine2/display_color` dump does not contain it and `phase_pp` does.
- The screen-space sun flare only shows with the sun close to the screen centre.
- The sprite's vertex colour is floored to 8 bits (`Fcolor::get`) before it reaches the module.
- Blur noise and offsets use the display size; `shafts` uses the constant FARPLANE 180.

## DX12 at `d1c6ee9f0` against R4

| Pass | Difference |
|---|---|
| Shafts | Adds shafts to pre-grade linear HDR; R4 adds them to the tonemapped `postprocess0`. No dust (R4 has none either: `jitter_hq` does not exist) |
| Blur, bloom | Input is linear: an ACES mapping is inserted (in blur or in bloom build) that R4 does not have |
| Bloom combine | Mask-off `blend_soft` with precomputed graded black and `max(0, ...)` clamps; no lens dirt |
| Sun sprite | Same shader as R4; vertex colour quantisation is left to the caller (`level_flare.h` floors it) |
| Final combine | Not compared: DX12 splits it differently |
