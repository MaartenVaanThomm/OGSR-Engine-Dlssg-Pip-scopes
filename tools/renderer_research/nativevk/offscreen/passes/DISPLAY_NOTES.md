# V5 display passes: fixtures and CPU expectation

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

| File | Content |
|---|---|
| `display_input.h` | Plain input structs, field names of the ABI 14 draft |
| `display_expect.h` | CPU port of the R4 shaders |
| `display_fixture.h` | 320x180 inputs and the chain in R4 order |
| `display_tolerance.txt` | Tolerances, committed before any GPU run |
| `tests/test_vk_display_expect.cpp` | `tests\run_tests.cmd VkDisplay`: every planted fault changes the expectation |

No GPU pass exists yet: the shader units come first.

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
| Shafts | RGBA16F mask and blur targets; no 3.3 factor |
| Blur | RGBA16F targets; blur before shafts; one step only |
| Bloom | no emissive; unclipped emissive; no sky scale; reads `blur_h_2` |
| Combine | combine before bloom; RGBA8 target; no sun flare; no ACES |
| Sprite | sprite before combine; no HUD clip |

A wider format than R4's RGBA16F is not planted: the difference is below the tolerance.

## R4 behaviour the shaders must keep

- Bloom `blur_setup` is the fractional `W/n`, the target is the integer size.
- The sun sprite draws into `generic_combine` after the copy, so R4's `post_combine2/display_color` dump does not contain it and `phase_pp` does.
- The screen-space sun flare only shows with the sun close to the screen centre.
- The sprite's vertex colour is floored to 8 bits (`Fcolor::get`).
- Blur noise and offsets use the display size; `shafts` uses the constant FARPLANE 180.

## Gaps in the draft

- `Display` has no `timeSeconds` (`timers.x`, shaft dust) and no sun direction in view space (`L_sun_dir_e`, dust scroll). Both only matter with `jitterHq` bound; if it is always unused, `jitter0`, `jitter1` and `jitterHq` can go.
- None of these five passes reads `farPlane`.
- R4 skips bloom and both flares when `m_hud_params.x >= 1` and `fakescope.y > 0`; the draft has neither. Refuse it by name or add a flag.
- `FlareQuad::color` should be stated as floored to 8 bits, by the engine or by the module.

## DX12 at `d1c6ee9f0` against R4

| Pass | Difference |
|---|---|
| Shafts | Adds shafts to pre-grade linear HDR; R4 adds them to the tonemapped `postprocess0`. No dust (equal while `jitterHq` is unused) |
| Blur, bloom | Input is linear: an ACES mapping is inserted (in blur or in bloom build) that R4 does not have |
| Bloom combine | Mask-off `blend_soft` with precomputed graded black and `max(0, ...)` clamps; no lens dirt |
| Sun sprite | Same shader as R4; vertex colour quantisation is left to the caller (`level_flare.h` floors it) |
| Final combine | Not compared: DX12 splits it differently |
