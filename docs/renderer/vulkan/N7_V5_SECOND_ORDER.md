# N7 V5 · Forward and blended over the resolved scene

**Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D · 24 December 2026.**

Code: `game/second_order.{h,cpp}` (order, layouts and R4 lines are in the header). Offscreen passes: `second_order`, `forward`, `particle_state`.

## GPU runs

Run by the coordinator, two identical runs each.

| Head | Result |
|---|---|
| `74ec90596` | 18 passes; `second_order` failed (digest `32165d3e292e104c`), 0 validation errors and warnings |
| `6373f642e` | 19 passes including `particle_state` `9e5a1bb85b3eb179`; `second_order` failed (digest `3450c848c93bf7f2`) |
| Later heads | Not run when this was written |

## The missed control: `wrong_forward_field`

One wrong field in the forward section must change at least 500 of the composite's 49,152 pixels. The other controls were detected in both runs, and `wrong=0 off_changed=0`.

| Version | Wrong field | Result | Why | Change |
|---|---|---|---|---|
| `74ec90596` | `skyRotation` + 1 rad | 0 pixels | The fixture used the glass scene's atmosphere, whose `sky_color` is black. Water's sky reflection is `saturate(skyColor.bgr * 3) * cubes` (`forward.hlsl:254-263`), so it was zero at any rotation | `11191e9b7`: the forward fixture's lit atmosphere |
| `6373f642e` | `skyRotation` + 1 rad | 307 pixels | The reflection is weighted by at most half the Fresnel term, and the composite kept about 0.3 of the 1,008 pixels the CPU predicted for forward alone | `6d6fdf6dd`: `heightFog` = 0 (accepted by the lead) |

The 500 limit did not change.

## Sky rotation

Only water reads it: `skyReflection` (`forward.hlsl:254-263`), called from `PSWater` (`:322`). It is checked in the `forward` pass, on the fixture's water, lit atmosphere and two sky cubes with six distinct face colours:

- the correct rotation against the CPU expectation (the `rain` score);
- the rotation turned by 180 degrees: at least 500 pixels must differ from that expectation;
- the turned picture against the CPU's turned expectation, with no wrong pixel.

The CPU predicts 1,806 differing pixels. The GPU has not run this check. It does not change the `forward` digest. Whether the comparison routes show water is not checked here.

## Not covered

- Not drawn: rain and bolts, puddles, faded portals, HUD-projected sorted draws, HUD UI, volumetrics, `rt_heat`.
- Additive transparents and multiply or opaque wallmarks: ABI 13 has no field for them.
- Clamped particle sprites reach the route only with ABI 14's `ParticleDraw::state`.
