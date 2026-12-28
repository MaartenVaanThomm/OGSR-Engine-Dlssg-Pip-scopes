# N7 V6 `sun` search (R4 only)

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 28 December 2026. Decision and fallbacks: the Vulkan lead. **Committed before the first run of the search.**

## Why the first `sun` view failed

Its camera looked at heading 85.2 with 22 degrees of pitch; the 08:00 sun of vanilla's `default` weather is at heading -111, 196 degrees away, so the sun was behind the camera. The shafts are screen-space.

## Data the list comes from

| Fact | Source |
|---|---|
| Vanilla has `dynamic_sun_movement = false` and no `sun_positions.ltx`, so the sun is the weather section's `sun_dir` | `D:\V6P\gamedata\config\external.ltx`, `Environment.cpp:101`, `Environment_misc.cpp:443` |
| Heading of the sun is -111 at every hour; altitude is the hour's `sun_dir` value | `weather_default.ltx` |
| Low hours with a lit sun: 05 (10 degrees), 06 (14), 07 (18), 21 (18), 20 (24); 05 (dim red, 10) and 20 are left out | same |
| Spots: a 6 m grid around the village, from `level.cform`: floor and level footing; sun clear from eye height at altitudes 14 and 18; 10 to 60 % of rays round the sun blocked within 40 m (an edge in front); 8 m clear along the view; ranked by the share of ground ahead the sun reaches; 25 m apart. 16 points passed, 4 are that far apart | `D:\VKN7\V6\sunsearch\tools\find_spots.py` |

The collision mesh knows nothing of tree crowns, objects, creatures or anomalies; the runs decide. No spot has been seen in game. The day spot is left out: its walking NPC would break the lamp's creature rule.

Every config: yaw -99 (the sun 12 degrees left of centre, off the weapon), pitch 0 (the sun is in the upper half of the screen), replay `sunsearch.imr` (no input, 1271 plays), candidate plays 800 to 1200 step 50.

## Config list (12, in tie order)

| # | Spot | Position | Time | Reason |
|---|---|---|---|---|
| 1 | A | -146, -16.66, -180 | 06:00 | orange sun (0.818, 0.476, 0.108), the brightest sun colour of the low hours, altitude 14; open ground the low sun reaches on 92 % of samples; edge share 0.43 |
| 2 | B | -188, -17.79, -180 | 06:00 | orange sun (0.818, 0.476, 0.108), the brightest sun colour of the low hours, altitude 14; lit ground 50 %; edge share 0.48 |
| 3 | C | -188, -20.12, -144 | 06:00 | orange sun (0.818, 0.476, 0.108), the brightest sun colour of the low hours, altitude 14; in the village, 24 m from the day spot; lit ground 33 %; edge share 0.33 |
| 4 | D | -194, -18.52, -210 | 06:00 | orange sun (0.818, 0.476, 0.108), the brightest sun colour of the low hours, altitude 14; lit ground 17 %; edge share 0.19 (the freest view of the sun) |
| 5 | A | -146, -16.66, -180 | 07:00 | sun (0.435, 0.393, 0.289), altitude 18; open ground the low sun reaches on 92 % of samples; edge share 0.43 |
| 6 | B | -188, -17.79, -180 | 07:00 | sun (0.435, 0.393, 0.289), altitude 18; lit ground 50 %; edge share 0.48 |
| 7 | C | -188, -20.12, -144 | 07:00 | sun (0.435, 0.393, 0.289), altitude 18; in the village, 24 m from the day spot; lit ground 33 %; edge share 0.33 |
| 8 | D | -194, -18.52, -210 | 07:00 | sun (0.435, 0.393, 0.289), altitude 18; lit ground 17 %; edge share 0.19 (the freest view of the sun) |
| 9 | A | -146, -16.66, -180 | 21:00 | red evening sun (0.729, 0.308, 0.206), altitude 18, another sky (sky_17); open ground the low sun reaches on 92 % of samples; edge share 0.43 |
| 10 | B | -188, -17.79, -180 | 21:00 | red evening sun (0.729, 0.308, 0.206), altitude 18, another sky (sky_17); lit ground 50 %; edge share 0.48 |
| 11 | C | -188, -20.12, -144 | 21:00 | red evening sun (0.729, 0.308, 0.206), altitude 18, another sky (sky_17); in the village, 24 m from the day spot; lit ground 33 %; edge share 0.33 |
| 12 | D | -194, -18.52, -210 | 21:00 | red evening sun (0.729, 0.308, 0.206), altitude 18, another sky (sky_17); lit ground 17 %; edge share 0.19 (the freest view of the sun) |

Correction, 28 December 2026 (lead, Claude Opus 5.6): the search runs had shafts about 0.155 and wind about 385, not 0.15 and 400, because only the first of the two current weather descriptors was fixed ([criteria](N7_V6_LIMITS.md)).

## Rule

| Step | |
|---|---|
| Runs | per config `r4-a` and `r4-noshafts` (weather shaft intensity 0) |
| Four plays | the census rule (`census_r4.select`) on the `sun` class minimums |
| Qualifies | H (R4 `encoded` above 1.02) at least 20,000 over the four; at least 400 pixels bad by the pixel rule at `combined` between `r4-a` and `r4-noshafts` on F3+F4; `opaque` (sunlit), `unlit`, `grass`, `sky`, `weapon`, `ui` at least twice their minimums on F1+F2 |
| Placement, creatures, repeat | as for the lamp: within 0.3 m, same health, no stalker or monster in the picture at any logged update; `r4-b` for the winner passes the repeat gate, else the next |
| Winner | the largest smallest ratio over these needs; tie = earlier in the list. All run; no entry is added |
| F1 | configs that meet everything but the shafts: the best by the same rule gets `r_sunshafts_intensity` in the `sun` ltx, the first of 0.3, 0.5, 1.0 with 400 pixels in R4, the same on both sides; the criteria then say the shafts were tested stronger than vanilla's weather gives |
| F2 | no config reaches H 20,000: stop, go to the lead. No lower minimum |

F1 and Vulkan: the setting replaces the weather's value in the environment (`Environment_misc.cpp:629`), and Vulkan reads that environment (`vk_display_collect.h:57`). `r4-noshafts` keeps no ltx key, so it stays at 0.

## How it is run

`sunlit opaque` and `grass` cannot be measured from `r4-a` and `r4-noshafts`. So a second stage adds `r4-sunless` and `r4-nograss`, only for configs whose best four plays reach H 20,000 (below that no four plays can qualify).

| Stage (`D:\VKN7\V6\sunsearch`) | Command |
|---|---|
| jobs, screening | `pwsh make_jobs.ps1 -Exe <xrEngine.exe> -Stage screen` (24 jobs; each takes the test lock) |
| verdict at any point | `python -B score_sunsearch.py` (names the next stage) |
| jobs, classes | `... -Stage classes -Configs <list>` |
| jobs, repeat | `... -Stage repeat -Configs <winner>` |
| jobs, F1 | `... -Stage boost -Configs <n> -Run r4-a-i03` (then `i05`, `i10`) |

| Run | Kept after pruning | On disk while it runs |
|---|---|---|
| `r4-a` (and `r4-a-i..`) | 1.7 GB | 2.4 GB |
| `r4-noshafts` | 0.5 GB | 2.4 GB |
| `r4-b` | 1.5 GB | 2.4 GB |
| `r4-sunless` | 0.3 GB | 2.4 GB |
| `r4-nograss` | 0.1 GB | 2.4 GB |

Screening keeps about 27 GB; stage 2 adds 0.4 GB per config and 1.5 GB for the repeat. The dump has no plane filter, so a run writes all planes and the job deletes what the verdict never reads (`tools\prune.py`).

## Deviations while running (reported by the coordinator, 28 December 2026)

| # | Deviation |
|---|---|
| 1 | `Run-V6Sun.ps1` used `$Run` inside the lock block, where that name is the lock script's own `-Run` block, so `prune.py` and the `.old` rename got the wrong value. The coordinator changed both to `$RunName` during the search (new SHA-256 `e561f42d6c52b8cbccb3c900d6d20d75d1396b903434596d50bedd9e00e17b9d`; before-copy `Run-V6Sun.before-runname.ps1`). `tools\make_launcher.py` now generates that exact file |
| 2 | The job files did not forward `-DryRun`, so a dry run of `cfg01-r4-a` ran for real, under the lock, and was accepted. The coordinator pruned it by hand; it stays as config 1's `r4-a`. `make_jobs.ps1` now writes jobs that forward `-DryRun`; jobs already written are unchanged |

## Revised winner rule (lead's decision after screening, 28 December 2026; committed before any class run is scored)

Screening ended in F2: no config reaches H 20,000 (the most was 1,461, config 12). **The highlight check moves from `sun` to `lamp`** (criteria). H on `sun` is reported for information and is no gate. **This was decided after the R4 counts were seen, before any Vulkan run.**

| Step | |
|---|---|
| Candidates | the three configs with the most H over their best four plays: 12, 10, 9. `r4-sunless` and `r4-nograss` for those only |
| Four plays | the census rule on the `sun` class minimums, as before |
| Qualifies | at least 400 pixels bad by the pixel rule at `combined` between `r4-a` and `r4-noshafts` on F3+F4; `opaque`, `unlit`, `grass`, `sky`, `weapon`, `ui` at least twice their minimums on F1+F2; placement, creature and repeat rules as before |
| Winner | the largest smallest ratio over those needs; tie = more H (best four plays, the screening figure). `r4-b` for the winner; if its repeat fails, the next |
| None of the three | the same rule on configs 4, 2, 1 (the next by H) |
| Still none | to the lead |

Shafts stay at vanilla's 0.15, so F1 is not used. `no_shafts` stays the fault of `sun`.
