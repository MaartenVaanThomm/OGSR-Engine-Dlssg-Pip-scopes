# N7 V5 · Exposure, tone mapping and phase_pp offscreen (worker D)

**Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D · 24 December 2026.**

For worker C's V5 pass-group report. Offscreen only, synthetic fixtures.

Branch `vulkan-n7-v5-exposure`: shared shader units `ef4bd4572`, scope flag in `combine` `a7d4568f4`, fixtures and tolerances `7228f12cd` (before the first scored run), passes `3f0b7a458`, planted-fault replacement `4efa8f59d`.

## GPU result

RTX 3090, two runs each, 0 validation errors and warnings. GPU runs by the coordinator; logs `D:/VKN7/V5/display_{c,d}.log`, outputs `D:/VKN7/V5/out`.

| Pass | Digest |
|---|---|
| `exposure` | `49c4335f02aff135` |
| `phase_pp` | `a4220d849d2bd7f5` |

`exposure`: six frames with changing averages. Bloom, luminance, scale and both tone-map paths (ACES on and off) match the CPU expectation on every frame: 0 wrong values.

`phase_pp`: the scored case has 0 wrong pixels.

## Planted faults

| Pass | Fault | Seen as |
|---|---|---|
| `exposure` | Bloom build reads last frame's scale | worst scale error 0.1836 |
| `exposure` | 8×8 step before the 64×64 step | worst scale error 1.6237 |
| `exposure` | RGBA16F bloom image | 16384 wrong luminance values on the flat frame 0 |
| `exposure` | Tone mapping before adaptation | 230400 wrong pixels |
| `phase_pp` | No half pixel | 8941 wrong pixels |
| `phase_pp` | `single_base` (`base1 = base0`) | 9216 wrong pixels |
| `phase_pp` | Vertex colours swapped | 9216 wrong pixels |
| `phase_pp` | Clamped noise sampler | 8942 wrong pixels |

## Replaced fault

`swapped_bases` gave 0 wrong pixels (digest `6fcd1fdb52bf0f4d`, output byte-identical to the scored case). It cannot be detected: `postprocess.ps:27` averages the two scene samples, `(t_0 + t_1) * .5`. `single_base` replaces it. The lead confirmed the replacement; tolerances are unchanged.

## Targets and limits

| Target | Format | `r4_rendertarget.cpp` |
|---|---|---|
| Old bloom 256×256 | RGBA8 | 399-404 |
| Luminance 64×64, 8×8 | RGBA16F | 413, 414 |
| Scale pair 1×1, cleared to 127/255 | R32F | 427, 428 |
| Tone map output | RGBA16F | 295, 237 |
| `phase_pp` output | RGBA8 | 226 |

- Tolerances: `exposure_tolerance.txt` and the header of `phase_pp_fixture.h`.
- The `phase_pp` fixture feeds RGBA8; R4's source is RGBA16F (line 296).
- The noise image has one mip: mip level and `r__tf_mipbias` are untested.
- Quad UVs of `phase_pp` and the blur chain match R4, from source reading.
- Not run by worker D: CPU unit tests. Not covered: real scene input, the colour map, the module wiring.
