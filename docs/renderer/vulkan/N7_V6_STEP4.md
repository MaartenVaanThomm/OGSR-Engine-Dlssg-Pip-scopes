# N7 V6 step 4 package (for the lead)

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 28 December 2026.

**Not signable as it stands: two `sun` blockers (below).** Everything here is from R4 alone: `D:\VKN7\V6\scout4` (25 runs on `928e23e9e`, all accepted) and `D:\VKN7\V6\noshafts\r4-noshafts`. No Vulkan run. Nothing below is applied to the limits file except `must_plays`; no replay is trimmed; no threshold or rule is changed.

## After the lead's review (28 December 2026)

| Item | State |
|---|---|
| `day`, `night`, `shots`, `lamp` | frames and `fault_from` accepted as proposals |
| `lamp` `unlit` 20,000 | accepted |
| `night` F1 to F3 tutorial hint over the fire | accepted |
| `sun` | new R4 search: [N7_V6_SUNSEARCH.md](N7_V6_SUNSEARCH.md) |
| Trim, scorer digest, pins | wait until `sun` is settled |

### AS Val run (`D:\VKN7\V6\scout4val\day-r4-a`, run by the coordinator)

This replaces deviation 2 and the "not verified" state of the Val texture below.

| Check | Result |
|---|---|
| Exe, replay, ltx, save | those of `day`'s `r4-a`; the script equals the `val_script_sha256` pin |
| `check_run.py` | accepted (`r4`) |
| `hudparts` | `pm:wpn\wpn_vss` (also `pm:act\act_arm_perchatka`, `pm:wpn\wpn_bullet1_545`); `N7PLACE item=wpn_val` |
| `val_weapon_texture` `wpn\wpn_val` | **does not match**: the drawn texture is `wpn\wpn_vss` |
| World | depth equals `day`'s outside the two weapons on all eight plays |

| Class | F1+F2 (900, 1050) | F3+F4 (1100, 1150) | `day` minimum |
|---|---|---|---|
| `sky` | 946,434 | 947,046 | 20,000 |
| `weapon` | 738,918 | 713,838 | 20,000 |
| `ui` | 359,780 | 352,577 | 20,000 |
| `grass` (derived) | 242,952 | 240,691 | 20,000 |
| `unlit` (derived) | 5,444,496 | 5,471,225 | 20,000 |

**Applied after the lead's approval:** `val_weapon_texture` is `wpn\wpn_vss` (criteria, "The AS Val's texture"). The weapon is the AS Val; it shares the VSS texture. The lead also approved the two extra runs of the `sun` search.

All met. `grass` is derived with `day`'s `r4-nograss` run, outside both weapons; `unlit` is the rest of the geometry, since `day` has no sunlit pixel. Script and numbers: `D:\VKN7\V6\census\val.py`, `val.txt`.

## Blockers, both on `sun`

| Finding | Measured | Needed | Cause |
|---|---|---|---|
| The `no_shafts` fault cannot be detected | R4 with shaft intensity 0 differs from R4 in **0** pixels under the bad-pixel rule, on all 9 candidate plays | 200 good to bad over F3+F4 | the shafts are there but faint: on plays 800, 1000 and 1200, the three compared raw, at most 4/255 in the presented picture (20,409 to 40,876 pixels of `combined` differ by any amount); the rule counts above 6/255. The log of the run shows `shafts=0.00000` |
| The highlight check would be invalid | R4 `encoded` above 1.02: 3,220 pixels on the four chosen plays; the best four of all nine give 4,932 | 20,000 | this spot and hour have little bright area (largest play: 2,417) |

Consequence of the first: a V6 pass says nothing about sun shafts at these settings, whichever fault `sun` uses.

### Proposals (the lead decides; none applied)

| # | For | Proposal | Cost |
|---|---|---|---|
| A (recommended) | both | a new `sun` spot or hour, chosen by a rule fixed beforehand (R4 only): H at least 20,000 over four plays and, with shafts 0, at least 200 pixels over the bad-pixel rule on two | R4 scouting and a new census of `sun`; no rule changes |
| B | fault only | replace `no_shafts` on `sun` by another planted fault with an R4-measurable effect; state that shafts have no gate | a rule change; does not solve the highlight area |
| C | highlight only | lower the 20,000 minimum | loosens a rule; not recommended |

No other spot has been searched, so A is not known to be possible.

## Observed events (`must_plays`, committed in `90bac6820` before the census)

| View | Play | Event |
|---|---|---|
| `shots` | 995 | firing: muzzle flash, ammo 24 to 22 |
| `day` (and Val) | 900 | the walking NPC, whole and largest |
| `night`, `sun`, `lamp` | — | none required |

## Proposed frames

| View | `must_plays` | F1 to F4 | `fault_from` | Smallest size/need | Replay would end at |
|---|---|---|---|---|---|
| `day` | 900 | 900, 1050, 1100, 1150 | 1100 | 12.18 | 1180 |
| `night` | — | 800, 850, 900, 1100 | 900 | 2.46 | 1130 |
| `sun` | — | 850, 1100, 1150, 1200 | 1150 | 9.62 | 1230 |
| `shots` | 995 | 800, 900, 995, 1005 | 995 | 5.07 | 1035 |
| `lamp` | — | 800, 850, 900, 950 | — | 2.89 | 980 |

`lamp` has no control or fault run, so no `fault_from` (the census prints 900).

## Class sizes (pixels) and minimums

Proposed minimums are the listed ones, unchanged, plus one addition for `lamp`.

| View | Class | F1+F2 | F3+F4 | Listed minimum |
|---|---|---|---|---|
| `day` | `unlit` | 5,283,005 | 5,260,382 | 20,000 |
| `day` | `grass` | 243,576 | 240,764 | 20,000 |
| `day` | `sky` | 946,434 | 947,046 | 20,000 |
| `day` | `weapon` | 899,785 | 924,608 | 20,000 |
| `day` | `ui` | 359,234 | 352,336 | 20,000 |
| `day` | `effects` | 454,051 | 3,361 | — |
| `night` | `unlit` | 5,540,867 | 5,522,825 | — |
| `night` | `grass` | 327,670 | 323,593 | — |
| `night` | `sky` | 602,977 | 602,369 | — |
| `night` | `weapon` | 901,286 | 924,013 | — |
| `night` | `ui` | 401,131 | 386,686 | — |
| `night` | `effects` | 48,179 | 98,418 | — |
| `night` | `self_lit` | 0 | 5 | — |
| `sun` | `unlit` | 1,649,910 | 1,637,846 | 20,000 |
| `sun` | `opaque` | 2,359,088 | 2,338,719 | 20,000 |
| `sun` | `grass` | 192,435 | 193,969 | 20,000 |
| `sun` | `sky` | 2,253,631 | 2,277,271 | 20,000 |
| `sun` | `weapon` | 917,736 | 924,995 | 20,000 |
| `sun` | `ui` | 408,445 | 407,768 | 20,000 |
| `sun` | `effects` | 503,844 | 65,400 | — |
| `shots` | `unlit` | 3,989,286 | 4,328,193 | 20,000 |
| `shots` | `grass` | 183,450 | 226,320 | — |
| `shots` | `sky` | 2,275,787 | 1,812,549 | 20,000 |
| `shots` | `weapon` | 924,277 | 1,005,738 | 20,000 |
| `shots` | `ui` | 385,897 | 367,916 | 20,000 |
| `shots` | `effects` | 897,148 | 202,990 | 20,000 |
| `lamp` | `unlit` | 6,462,896 | 6,453,621 | — |
| `lamp` | `weapon` | 909,904 | 919,179 | 20,000 |
| `lamp` | `ui` | 389,604 | 389,647 | 20,000 |
| `lamp` | `self_lit` | 57,826 | 57,826 | 20,000 |

| Point | |
|---|---|
| Every listed measurable minimum | met in all five views |
| `lamp` addition (the criteria require `unlit` or `opaque` from this census) | propose `unlit` 20,000; `opaque` is 0 |
| `self_lit` | listed only in `lamp`: 20,000 (floor 2,000); 28,913 on every candidate play. Elsewhere at most 4 |
| `trees` (`day`), `local_lit` (`night`) | not measurable from R4; first checked by the blind check |

## Fault sizes

| View | Fault | R4 `effects` on F3+F4 | Required | Vulkan would have to turn |
|---|---|---|---|---|
| `night` | `no_particles` | 98,418 (the campfire view; not separated by source) | at least 40,000: **met** | at least 49,209 pixels |
| `shots` | `no_particles` | 202,990 | at least 40,000: met | at least 101,495 pixels |
| `day` | `blend_linear` | (no class) | 200 good to bad | not measurable from R4 |
| `sun` | `no_shafts` | 0 pixels in R4 | 200 good to bad | **blocker** |

`night` `effects` varies with the flame (16,779 to 75,838 per play); play 900 carries most of F3+F4.

## Repeat and `lamp` negative control (chosen frames)

| Check | Result |
|---|---|
| `r4-a` against `r4-b`, every view, every stage | 0 bad pixels, exposure identical |
| `lamp` `self_lit` control, `encoded`, plays 800, 850, 900, 950 | `r4-noemissive` fails and `r4-b` passes on every play |
| Dry weather lines | `rain=0 wetness=0 thunderbolt=0` |
| `N7PLACE applied` | exactly once in each of the 25 logs |

## Weapon textures

| Key | Value | State |
|---|---|---|
| `weapon_texture` | `wpn\wpn_ak74` | verified: `st` entry in the `hudparts` lines of the five `r4-a` runs (45 lines, one part list) |
| `val_weapon_texture` | `wpn\wpn_val` | **not verified on these binaries** |

## Deviations

| # | Deviation |
|---|---|
| 1 | the two `sun` blockers above |
| 2 | no AS Val run is in `scout4`: the Val texture, its `pm` entry and its class sizes are unchecked (the frames are `day`'s) |
| 3 | `night` F1 to F3 (800, 850, 900) have a tutorial hint in the middle of the screen, over the campfire |
| 4 | `must_plays` changed the limits file (now `55247d11fe20f7008b216da5ac5ef176091a8181cfc45557d7b21e150c958289`); the freeze list shows it, `o\dispatch\expected.sha256` is the coordinator's |
| 5 | step 3 is not done (below) |

## What signing needs first (step 3 of the criteria)

The order in [N7_V6_LIMITS.md](N7_V6_LIMITS.md) puts trimming and hashing **before** the lead signs: `frames`, `fault_from`, `census_file` and `census_sha256` go into the limits file as a proposal, `trim_v6_replays.py --write` shortens the replays (it rewrites `check_run.py`, so the scorer digest changes) and `v6_freeze.py pins` hashes. None of this is done, because of the `sun` blockers and on instruction. It can be done for `day`, `night`, `shots` and `lamp` only together with `sun`: the trim refuses while any view has no frames.

## Files (`D:\VKN7\V6\`)

| File | SHA-256 |
|---|---|
| `census\census-day.json` | `8c211a4ab12c3584af68993ed71629fcbab006f3310e024313fb2fc095310ec0` |
| `census\census-night.json` | `f45252d37a3cf0f2358c39efbb1d0e81a7eb7244f80e2730ce3573ea244e987f` |
| `census\census-sun.json` | `012451c0156baa951862ff1f44e4b5ea0fb15e68dea6ec29b9a02c921be516a9` |
| `census\census-shots.json` | `5be6f2d71dfca604b67283af029542bac6aafb7322cef486cf20abc7c046b2cd` |
| `census\census-lamp.json` | `4c5a16c790925fa83b14de3df19b3b429815169989744f12686533b48692e1ce` |
| `census\shafts.txt` | `b8f44a6a529326d1b33efecd2bdb68101ac39dc2b1c53a95bfacb053ce9612b9` |
| `census\extra.txt` | `cea9cd6663e59f132d3fc7b801129e1224f4584fba19dba89140bbe9c95b3e99` |

Also `census\highlight.txt`, the scripts `census\extra.py`, `highlight.py`, `sheet.py` and the contact sheets `census\sheet-<view>.png`.
