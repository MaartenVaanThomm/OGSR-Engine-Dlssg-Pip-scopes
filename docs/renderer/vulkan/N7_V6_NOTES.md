# N7 V6 notes (not part of the criteria)

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026. The last two rows: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.

| Date | Note |
|---|---|
| 27 December 2026 | Proposal to run `vk-b` without the validation layer: declined by the lead. The layer stays on every Vulkan run |
| 27 December 2026 | Merged revision 11 scorer on the C5 set: the same status, failures, missing runs and frame numbers as `v5c5\scores` for all six views. The added offset and edge tiles count 0 on C5 in every view (information only; V5 verdicts do not change) |
| 27 December 2026 | Not taken from the review: O01 (the V3 set stays; the video stays outside the pass rules). The long lock wait stays. No new offscreen weather case |
| 27 December 2026 | `noemissive` check (`-r4_no_emissive`): the switch reached the game, effect unproven. The check is unchanged |
| 27 December 2026 | First scouting run after the freeze: the R4 pair with and without emissive on the `self_lit` view |
| 28 December 2026 | The pinned 403 textures in `check_reload_cycles.py` predate the `.seq` frames and are probably too low on levels with a static sequence. Whoever uses that check next must re-measure it; it is not V6 evidence (worker D, Claude Sonnet 5.6) |

## Listed classes and faults against the R4 scouting pictures (28 December 2026)

Claude Sonnet 5.6 (Claude Code), Vulkan N7 worker C. Added after `pond` turned out to have no water. R4 dumps of `scout2` and `lamp\spot1` (CPU only, `D:\VKN7\V6\nowater\sizes.py`); not a census and not signed. Pixels are two frames together, as the class rule counts them; margin is pixels / needed.

| Class or fault | View | Needed | Measured | Margin |
|---|---|---|---|---|
| `opaque` | `day` | 20000 | **0** | removed from `day` and Val after this measurement (criteria) |
| `unlit` / `grass` / `sky` / `weapon` / `ui` | `day` | 20000 | 5,257,282 / 230,007 / 939,221 / 895,252 / 351,628 | 263 / 11 / 47 / 45 / 18 |
| `opaque` / `unlit` / `grass` / `sky` / `weapon` / `ui` | `sun` | 20000 | 2,359,088 / 1,649,910 / 192,435 / 2,253,631 / 917,736 / 408,445 | 118 / 82 / 9.6 / 113 / 46 / 20 |
| `effects` / `sky` / `unlit` / `weapon` / `ui` | `shots` | 20000 | 897,148 / 2,275,787 / 3,989,286 / 924,277 / 385,897 | 45 / 114 / 199 / 46 / 19 |
| `self_lit` / `weapon` / `ui` | `lamp` | 20000 | 57,826 / 909,904 / 389,604 | 2.9 / 45 / 19 |
| `no_particles` (`effects`) | `night` | 40000 | 98,418 | 2.5 |
| `no_particles` (`effects`) | `shots` | 40000 | 202,990 | 5.1 |

`effects` varies by frame (`night` 16,779 to 75,838; `shots` 1,369 to 571,769), so these two margins depend on the frames chosen; the census chooses them.

`day` `opaque`: at 13:05 the sky is overcast and `r4-a` and `r4-sunless` differ in no pixel above 1/256 (largest difference 0.0026), so every lit surface counts as `unlit`. `shots` has the same position and also no `opaque` (it does not list it).

| Not measurable from R4 | View | How we know it is there |
|---|---|---|
| `trees` (20000) | `day` | **seen** in `scout2\day-r4-a`, frame 1000: bare and leafy trees behind the houses fill much of the upper picture; the pixel count is first known at the blind check |
| `local_lit` (20000) | `night` | **seen** in `scout2\night-r4-a`, frame 1000: the campfire burns, and the barrel, the stones round it and the two stalkers facing it are brighter than their surroundings. One stalker also wears a headlamp, so the picture does not separate the two lights; the lit area is not measured |
| `blend_linear` | `day` | R4 logs 6 transparent and 6 particle entries at play 1000, and the UI is blended; the pixels it turns bad are not measured |
| `no_shafts` | `sun` | the shaft intensity is held at 0.15 and the sun lights this view; whether shafts change 200 pixels is not measured |

## GA water on the V6 candidate (28 December 2026)

Claude Sonnet 5.6 (Claude Code), Vulkan N7 worker B. Run on `928e23e9e`, GA Cordon pond, plays 800/809/820/833: Vulkan matches R4 at the same play (worst bad share 0.01%); the water moves by shader time. No `.seq` animation is involved: `effects_water.s` declares `water\water_dudv` but binds no such stage and has no distortion pass, and the four bound water images have no sequence.

## For N8: model caster images uploaded again

Claude Sonnet 5.6 (Claude Code), Vulkan N7 worker B. Seen in the run above, not fixed. A 16,777,216-byte image was uploaded again during play (`R5VK light images slot=0 count=187 uploaded=1`, 67 ms wall), repeatedly through the run. The log does not name the image.

| What | Where (at `928e23e9e`) |
|---|---|
| The images the sun, local-light and emissive passes sample are kept in one set per frame slot | `tools/renderer_research/nativevk/game/game.cpp:106`, `:214` |
| A changed frame image list builds a new set and uploads every image that neither slot's current set holds; an image absent from both is therefore uploaded again when it returns | `tools/renderer_research/nativevk/game/game.cpp:217-257` |
| Sharing between sets | `tools/renderer_research/nativevk/game/textures.cpp:808` (`Textures::share`) |

The rule is in the Vulkan module (`game.cpp`), not in a header shared with DX12. The DX12 checkout has no use of it.
