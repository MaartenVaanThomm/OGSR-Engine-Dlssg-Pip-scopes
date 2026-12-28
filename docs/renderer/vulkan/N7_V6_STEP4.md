# N7 V6 step 4 package (for the lead)

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 28 December 2026. Runs made by the Vulkan coordinator. Replaces the first package of the same day (commit `f76ca9a54`, two `sun` blockers, both resolved below).

**Signed on 28 December 2026 by the Vulkan lead, Claude Opus 5.6 (Claude Code): frames, `fault_from`, class minimums and pins of all five views and Val.** The limits file is `approved`. Accepted with it: the three pruned `sun` search folders, named by exact seal digest, count for the census only. R4 only; no Vulkan run was made.

| Item | SHA-256 |
|---|---|
| `v6_r4_limits.json` | `101c4acface82a6c0181cea54fa398a0b9ad45ee945393c3922316cb7acc9a91` |
| scorer digest (`scorer_sha256`, trimmed tree) | `8ff67e3d2ebc8c1cf2f2221ca792ef4b29f3928f9f9bb2a92b22fd68804ba47c` |

## Proposed frames

| View | `must_plays` | F1 to F4 | `fault_from` | Smallest size/need | Replay ends at |
|---|---|---|---|---|---|
| `day` | 900 | 900, 1050, 1100, 1150 | 1100 | 12.18 | 1180 |
| `night` | — | 800, 850, 900, 1100 | 900 | 2.46 | 1130 |
| `sun` | — | 950, 1000, 1050, 1100 | 1050 | 21.39 | 1130 |
| `shots` | 995 | 800, 900, 995, 1005 | 995 | 5.07 | 1035 |
| `lamp` | — | 800, 850, 900, 950 | 900 (inert) | 2.89 | 980 |

Val uses `day`'s frames. `lamp` has no control or fault run; its `fault_from` is written because the scorer requires the third census frame, and nothing reads it otherwise.

## Class sizes (pixels) and minimums

| View | Class | F1+F2 | F3+F4 | Minimum |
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
| `sun` | `unlit` | 1,036,227 | 1,038,290 | 20,000 |
| `sun` | `opaque` | 2,404,213 | 2,405,919 | 20,000 |
| `sun` | `grass` | 718,603 | 729,285 | 20,000 |
| `sun` | `sky` | 2,293,077 | 2,292,785 | 20,000 |
| `sun` | `weapon` | 920,680 | 906,521 | 20,000 |
| `sun` | `ui` | 427,895 | 427,821 | 20,000 |
| `sun` | `effects` | 2,088 | 2,110 | — |
| `shots` | `unlit` | 3,989,286 | 4,328,193 | 20,000 |
| `shots` | `grass` | 183,450 | 226,320 | — |
| `shots` | `sky` | 2,275,787 | 1,812,549 | 20,000 |
| `shots` | `weapon` | 924,277 | 1,005,738 | 20,000 |
| `shots` | `ui` | 385,897 | 367,916 | 20,000 |
| `shots` | `effects` | 897,148 | 202,990 | 20,000 |
| `lamp` | `unlit` | 6,462,896 | 6,453,621 | 20,000 |
| `lamp` | `weapon` | 909,904 | 919,179 | 20,000 |
| `lamp` | `ui` | 389,604 | 389,647 | 20,000 |
| `lamp` | `self_lit` | 57,826 | 57,826 | 20,000 |

Every measurable minimum is met. Changed since the first draft: `lamp` gains `unlit` 20,000 (accepted). `self_lit` is listed only in `lamp` (20,000; 28,913 on every candidate play). `trees` (`day`) and `local_lit` (`night`) are first checked by the blind check.

### AS Val (`D:\VKN7\V6\scout4val\day-r4-a`)

`check_run.py` accepted; same exe, replay, ltx and save as `day`; script equals `val_script_sha256`; `N7PLACE item=wpn_val`; `pm` entry `wpn\wpn_vss` (the texture is shared with the VSS; the weapon is the AS Val). That run was made before the replays were trimmed.

| Class | F1+F2 | F3+F4 | `day` minimum |
|---|---|---|---|
| `sky` | 946,434 | 947,046 | 20,000 |
| `weapon` | 738,918 | 713,838 | 20,000 |
| `ui` | 359,780 | 352,577 | 20,000 |
| `grass` (derived with `day`'s `r4-nograss`) | 242,952 | 240,691 | 20,000 |
| `unlit` (derived: the rest of the geometry) | 5,444,496 | 5,471,225 | 20,000 |

## Fault sizes

| View | Fault | R4 figure on F3+F4 | Needed |
|---|---|---|---|
| `night` | `no_particles` (a whole-scene particle check, not a campfire check) | 98,418 `effects` pixels | at least 40,000: met; Vulkan must turn at least 49,209 |
| `shots` | `no_particles` | 202,990 `effects` pixels | at least 40,000: met; Vulkan must turn at least 101,495 |
| `day` | `blend_linear` | no class | 200 good to bad, not measurable from R4 |
| `sun` | `no_shafts` | 7,348,754 pixels bad with shafts 0 | 200 good to bad (search asked 400): met |

## Highlight check and `sun`

| Item | |
|---|---|
| Highlight check | moved to `lamp`, rules unchanged; R4 area on the four chosen plays 115,850 pixels (the decision text says 115,870), needed 20,000 |
| H on `sun`, information only | 1,422 |
| `sun` view | search config 12 (spot D, 21:00); smallest ratio 10.70 (`ui`), configs 9 and 10 at 10.69 and 10.60; `r4-b` passed the repeat gate |

## Repeat and `lamp` control

| Check | Result |
|---|---|
| `r4-a` against `r4-b`, `day`, `night`, `shots`, `lamp`, chosen plays, every stage | 0 bad pixels, exposure identical |
| `sun` (config 12), chosen plays | repeat gate passed |
| `lamp` `self_lit` control, plays 800 to 950 | `r4-noemissive` fails and `r4-b` passes on each |

## Weapon textures

`weapon_texture` `wpn\wpn_ak74` (verified in the `r4-a` logs); `val_weapon_texture` `wpn\wpn_vss` (verified, above).

## Step 3 as done

| Done | |
|---|---|
| Limits | `frames`, `fault_from`, `census_file`, `census_sha256`, `imr_sha256`, `scorer_sha256`; `sun` time and script pin; `lamp` `unlit` |
| Census reports | committed in `tools\vulkan_research\v6_census\` |
| Replays | trimmed in `D:\VKN7\V6\views` (backups `*.bak-pretrim`); `check_run.py` `PLAY_FRAMES` rewritten |
| Pins | `v6_freeze.py pins` on `cand-928e23e9e`: binary and launcher pins unchanged |
| Tests | after the review changes: 82 rule tests and 117 others of the V6 tool set, all OK |
| Scorer's own checks | `check_census`, `check_sizes`, fault frames: pass for all five views |

| View | Script pin | Replay pin | Census pin (first 16 hex) |
|---|---|---|---|
| `day` | `71d680096abbd8c0` | `8714b451eb46813b` | `22850f2c080b3d43` |
| `night` | `9402cd7050c4b36d` | `3355cda5992164f5` | `4ec261e3f05eee6b` |
| `sun` | `e3801b13b77c45a2` | `a57b337c59013d47` | `714f19ecdee0cebb` |
| `shots` | `71d680096abbd8c0` | `027656f5a3dd5b3a` | `659c54501a07461a` |
| `lamp` | `93222d7f85415015` | `84518195994ea35b` | `771c6bea3021927c` |

## Still open before or at signing

| # | Item |
|---|---|
| 1 | Closed: the `sun` pin check below. The trimmed replays of the other four views are first run in step 5 |
| 2 | `o\dispatch\expected.sha256` needs the new limits file, `check_run.py`, `make_view_script.py` (`6fbdc8be…`), the five replays |
| 3 | A new review of this change set, then the lead's signature |

## Changes after the Astra review (lead's ruling; the lead did not sign the first package)

| Ruling | Done |
|---|---|
| A, blind record | one validator, `score_v5.check_record`, used by the scorer, `blind`, `summary` and `Make-V6Preview.ps1` |
| B, highlight and summary | the highlight result stores the report's SHA-256, frames and log hashes; its parts are checked; full reports store the record's SHA-256; `summary` takes `--blind` |
| C, seal | `v6_seal.py`; both launchers write it and check it on reuse; scorer, census and highlight verify it first; planes only from the run's own folders |
| D, census | script hash required; `day` and `shots` need a must play; the scorer recomputes the choice |
| E, stricter sizes | `self_lit` on each half; 200 good-to-bad pixels on each fault frame |
| F, small | duplicate `--control`/`--fault`; fault-state rows counted by tag; forbidden keys by presence; sunless ltx by ordered lines; old `--out` removed first; sentences corrected |
| G, text | corrected in the criteria; the half-tile hole and the lead's picture review added |
| Review pictures (lead, after the change set) | `v6_pictures.py`, outside the scorer digest; tested with R4 `a` against `b` on the 20 signed frames (0 bad pixels) and on synthetic record runs. Not yet run on Vulkan |

17 scouting runs (the census sources) are sealed after the fact. `census_r4.py` was rerun on them: all five reports are byte-identical to the committed ones, so the census pins stand. No frame, minimum or tolerance changed. No game run was made for this change set. **Not exercised in a game run yet:** the launchers' seal step (tried on a copy of a small run folder).

Correction, 28 December 2026 (lead, Claude Opus 5.6): the `sun` search and census runs had shafts about 0.155 and wind about 385; the view script is corrected and re-pinned ([criteria](N7_V6_LIMITS.md)).

## `sun` pin check

`D:\VKN7\V6\pincheck\sun-r4-a` (pinned view script `e3801b13…`, trimmed replay `a57b337c…`) against `sunsearch\cfg12-r4-a`; accepted, exit 0. The two runs' `hashes.json` differ only in the replay and the script.

| Plays | Stages | Result |
|---|---|---|
| 950, 1000, 1050, 1100 | `encoded`, `toned`, `combined`, `output`, `presented` | every pixel identical; geometry identical; exposure identical; repeat gate passes; H 357, 357, 356, 352 in both |

Script: `D:\VKN7\V6\census\pincheck.py`.

## Deviations

| # | Deviation |
|---|---|
| 1 | The highlight check was moved and the `sun` winner rule revised after R4 counts were seen, before any Vulkan run (lead's decision) |
| 2 | The `sun` search used two more runs per candidate than first decided (`r4-sunless`, `r4-nograss`; approved) |
| 3 | `sun` search, during the runs: `$Run` in `Run-V6Sun.ps1` fixed to `$RunName`; a dry run of `cfg01-r4-a` ran for real and was kept; the coordinator fixed the role name `nograss` in `score_sunsearch.py` line 85 (before-copy `score_sunsearch.before-role.py`) |
| 4 | Screening configs 3, 7 and 11 (spot C) were refused: a stalker in the picture |
| 5 | The `day`, `night` and `shots` census was rerun without `--noemissive`: with it the report lists `self_lit` among the needs and the scorer refuses it. Frames and sizes are the same |
| 6 | `lamp` `fault_from` 900 (inert) |
| 7 | `night` F1 to F3 have a tutorial hint over the fire (accepted) |
| 8 | Val `grass` and `unlit` are derived, not measured with Val's own control runs |

## Files

| File | |
|---|---|
| `D:\VKN7\V6\scout4`, `scout4val`, `sunsearch` | the runs |
| `D:\VKN7\V6\sunsearch\verdict.json`, `verdict-classes.json` | screening and winner |
| `D:\VKN7\V6\census\` | repeat and control checks (`extra.txt`), Val (`val.txt`), contact sheets |
