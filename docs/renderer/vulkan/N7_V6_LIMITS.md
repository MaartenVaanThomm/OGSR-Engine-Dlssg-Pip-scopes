# N7 V6 acceptance criteria

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D. Revised for review by Claude Sonnet 5.6, Claude Code, Vulkan N7 worker C, 27 December 2026. Run list: [N7_V6_RUNS.md](N7_V6_RUNS.md). Notes, not part of the criteria: [N7_V6_NOTES.md](N7_V6_NOTES.md).

**Status: revised after the outside review; not signed.** V6 is vanilla standalone OGSR against ordinary R4 there. The claim is parity on the signed dry frames at the signed settings, plus a separate interactive result with its omissions named. The limits are in `tools/vulkan_research/v6_r4_limits.json`, scored with `score_v5.py --limits`. The gates are those of [V5](N7_V5_LIMITS.md), including the scope lens rule of revision 8, plus the V6 rules below.

## Order of signing

| # | Step |
|---|---|
| 1 | Scout at least 4 candidate frames per view with `census_r4.py` (R4 only: `r4-a`, plus `r4-sunless`, `r4-nograss` and `r4-noemissive` where the census needs them). It needs no signed limits and reads no Vulkan file |
| 2 | Record the candidates' class sizes and the chosen four (the selection rule is in `census_r4.py`: every class minimum over F1+F2, twice the fault floor over F3+F4, the largest smallest ratio, ties to the earliest plays). `shots` must include one frame during recoil (`--must`). If scouting shows an NPC in `day`, that frame must be included |
| 3 | The lead signs the four frames, the F1/F2 to F3/F4 split (`fault_from`), and the class sizes |
| 4 | Trim the replays, then hash: fill the pins |
| 5 | Final R4 references |
| 6 | `vk` run of each view; its colour is not opened |
| 7 | `score_v5.py --r4-only` for every view, the PM comparison included |
| 8 | Everything else |

A class that turns out too small after signing is a failure, or a new signed cycle. A frame is never swapped. `trees` and `local_lit` are not measurable from R4: they are first checked at step 7.

**Embargo:** no V6 comparison colour of a scored view is looked at before its step 7 passed. That includes preview pictures and preview video of those views.

## Pins and run identity

The scorer refuses a V6 run set unless every one of these holds. `v6_freeze.py pins` prints the binary hashes and the scorer digest.

| Limits key | Pins |
|---|---|
| `release_exe_sha256` | the exe of every run |
| `release_module_sha256` | the module of `vk`, `vk-b`, `no_grass` |
| `test_module_sha256` | the module of control and fault runs |
| `scorer_sha256` | the scorer's own files (`score_v5.SCORER`); the report also records the limits file's SHA-256 |
| per view `script_sha256`, `ltx_sha256`, `imr_sha256` | placement script, input ltx, replay, after trimming |
| day `val_script_sha256` | the AS Val placement script of the PM comparison |

| Also refused |
|---|
| one run folder given in two roles (the shared control and fault run is the one exception) |
| a run folder with `failed.txt` |
| `r4-sunless` whose `run.ltx` differs from `r4-a`'s in anything but `r2_sun_lumscale` |
| `r4-nograss` without `-r4_no_grass` on its command line, or another run with it |
| `r4-noemissive` without `-r4_no_emissive` on its command line, or another run with it |

**Freeze condition:** the build merges the fault-from switch of `vulkan-n7-v6-shared-fault` (`51e367722`). The release DLL holds no `OGSR_VK_V5_FAULT` string; the test DLL holds `OGSR_VK_V5_FAULT_FROM`. `v6_freeze.py pins` refuses otherwise.

## Weather is fixed, and is not the average look

Vanilla's `level_weathers.script` draws these values at random each time it selects the weather, so two runs would differ. The V6 view script fixes them in every view.

| Value | V6 | Vanilla |
|---|---|---|
| sun shaft intensity | 0.15 | random, 0.0001 to 0.15: 0.15 is the top of the range |
| wind velocity | 400 | random |
| wind direction | 1.0 rad | random |

The weather is `default`. V6 pictures, `sun` above all, show shafts at vanilla's strongest; a V6 result says nothing about how often shafts are that strong.

## Preconditions of a run

A run that breaks one is refused and repeated.

| Precondition | Checked by |
|---|---|
| `g_actor_shadow` is off | the launcher refuses such an ltx; `check_run.py` refuses a run whose log or `run.ltx` has it on |
| at least 40 GB free on D: | the launchers, before every launch |
| exactly one `CommandLine` line, naming the renderer of the run's role | `check_run.py`, the scorer |
| exactly one record per scored frame and key (capture, `R4DUMP display`, wind, draw counts, lens, `hudparts`, fault state) | `check_run.py`, the scorer |

## Validation layer

Every Vulkan run, `vk`, `vk-b`, control and fault alike, is refused unless:

| Condition | In `game.log` |
|---|---|
| The layer was asked for | `-vk_validation` on the command line |
| It ran | `validation layer VK_LAYER_KHRONOS_validation` and `device ready ... validation=1` |
| It reported nothing | exactly one `R5VK game teardown` line, `validationErrors=0 validationWarnings=0`, and no other validation warning or error line, even with 0/0 counts |

The three GalaxyOverlay layer-name warnings before the device is ready are loader noise. A planted refusal run (`--expect-token`) is exempt from the teardown rule only.

## Lines every run must log

| Line, per scored frame | Who | Rule |
|---|---|---|
| `<tag> lens play=<n> hud_lens=<n> distort_lens=<n>` | every run, R4 variants and faults included | exactly one |
| `<tag> hudparts play=<n> st=<n> pm=<n> textures=<t1,t2,...>` | every run | exactly one; `textures` holds the view's weapon (`weapon_texture`); `st` and `pm` equal `r4-a`'s |
| `R5VK collect fault pass play=<n> name=<fault> switched=0\|1` | the shared run of `blend_linear` and `no_shafts` | exactly one; 1 on the fault frames only |

`<tag>` is `R4DUMP` or `R5VK`. **The engine does not log `hudparts` or `fault pass` yet.** Both are freeze conditions; until then the scorer refuses. The texture names `wpn\wpn_ak74` and `wpn\wpn_val` are unverified until scouting.

## Classes and sizes

Every size is a whole number above 0.

**`self_lit`:** pixels with geometry, less the weapon, where R4's `encoded` stage differs by more than 1/256 between `r4-a` and `r4-noemissive`. 2% limit as the other classes, gated at any size. At least one view must list a minimum for it, or the scorer refuses; the view and the minimum are set after R4 scouting. If no planned frame shows a lit surface, the nearest Cordon camera spot that does is proposed to the lead before scouting ends.

`r4-noemissive` is one extra R4 run, only for a view that gates `self_lit` (`--noemissive`), with `-r4_no_emissive`: the switch skips both R4 emissive passes (accumulator and forward), under the guards of `-r4_no_grass`, and leaves normal R4 unchanged. The scorer requires it on that run's command line and on no other. **The switch does not exist yet; it is a freeze condition.** The number of pixels whose Vulkan accumulator alpha is not 0 is reported beside the class (`vk_accum_alpha_pixels`); it is not the class.

**Foliage:** the limit of `trees` and `grass` stays 5%. The report lists every frame and stage above 2% (`foliage_above_2pct`).

**Tiles:** the 64 px grid, plus tiles at half-tile offsets and against the right and bottom edges. In V6 both gate; for V5 limits the added tiles are reported only.

**Draw kinds:** `v6_freeze.py not-covered` lists the kinds that are zero in all five views.

## Control and planted fault in one run

The test DLL runs once per viewpoint with `OGSR_VK_V5_FAULT=<name>` and `OGSR_VK_V5_FAULT_FROM=<play>`: four scored frames F1 to F4, F1 and F2 before that play, F3 and F4 from it on. `vk`, `vk-b` and the R4 runs capture all four.

| Rule | |
|---|---|
| Class sizes | F1 and F2 together meet the viewpoint's class minimums |
| Log | each captured frame logs `R5VK collect fault play=<n> state=off\|on` once: `off` on F1, F2, `on` on F3, F4 |
| Control | F1 and F2: every capture file byte-identical to `vk`. If it fails, the fault part does not count |
| Fault | F3 and F4: earlier stages identical to `vk`; counts summed over these two |

| Viewpoint | Fault | Passes when |
|---|---|---|
| `night`, `shots` | `no_particles` (`effects`) | pixels turned bad **inside the class** are at least the fault size |
| `pond` | `no_water` (`water`) | same |
| `day`, `sun` | `blend_linear`, `no_shafts` (no class) | at least 200 good to bad in the picture, and the log shows the pass switched |

Fault size, computed by the scorer (`fault_sizes` in the report; `min_pixels` stays null in the limits):

| Class | Fault size |
|---|---|
| `effects` | max(20000, half the R4 class on F3+F4, rounded up) |
| `water` | max(20000, 5% of the R4 class on F3+F4, rounded up) |

Why the two differ (V5 numbers): `no_particles` turned 414,379 pixels bad against 414,195 class pixels in `shots`, 693 against 718 in `fire`, so half holds. `no_water` turned 258,699 bad against 1,680,622 water pixels, 15% (the count is not limited to the class), so half would fail a genuine fault. These shares are set before any V6 colour exists and do not move afterwards. Every fault also needs 20 good to bad per bad to good. Changes outside the class are reported (`outside_class`), not counted.

## PM weapon comparison

The views give an AK-74, whose HUD parts are `ST` meshes. The comparison repeats `day` with an AS Val, a `PM` mesh, in its place: R4 references and `vk`, `vk-b`, `score_v5.py --val`, the gates of `day`. **Blocking.**

| Rule | |
|---|---|
| Weapon | on both sides, at every scored frame, `hudparts` names `val_weapon_texture` and `pm` is above 0 |
| Missing, exactly | the control run and the `blend_linear` fault; `--val` refuses any control or fault |
| Verdict | empty gate list = pass, reported as `comparison passed, no control or fault run`, not `gate_passed` |
| No report, or a refusal | fail |

In the normal views every run must show `weapon_texture` (the AK-74) in the same way.

## Option tests

| Test | Pass |
|---|---|
| Options in play, parts R (first; if it fails, stop), A, B1, B2 (`D:\VKN7\V6opt`, owned by worker B), all on the frozen build and the vanilla install `D:\V6P`; preview-build results do not count | every expected entry with every command and restore, each shown to have done what it is for (values read back, else NOT EXERCISED); no validation message; no refused frame except `terrain_parallax` and `terrain_parallax_reload` in `parallax_at_load`, with the picture coming back, and `view_extent` only across `vid_mode` or `vid_restart`; no gap between presented world frames over 3 s (30 s across a load or `vid_restart`); no error line; `N7OPT done`; exit 0 (`check_v6_options.py`, branch `vulkan-n7-v6-options`) |
| `r__tf_aniso` 16 to 4, then `r__tf_mipbias` -0.5 to -1, during play | one `NOT DRAWN texture_filter_change` line per change; the frame is not refused |
| `rs_detail off` at start; off and on in play | no `LEVELIVE error`, no lost frame, grass gone and back |
| A fractional `ssfx_grass_interactive.y`; `r__detail_density` changed in play | same |

The night-vision key is not tested: `r_pnv_mode` is set from the console.

The grass cases need DX12's grass-off fix. Without it they are reported as not tested. Levels without `level.details` are not claimed.

## Highlight range on `sun`

`highlight_check.py --r4 <sun r4-a> --vk <sun vk>`, on the signed `sun` frames; it refuses unapproved limits.

| | |
|---|---|
| H | pixels whose largest channel in R4 `encoded` is above 1.0, pooled over the signed frames |
| Minimum bright area | 20000 pixels; less is invalid, not a pass |
| Stages and limits | at most 2% of H is 1.0 or below in Vulkan; at most 2% of the H count is above 1.0 in Vulkan only; on H at most 2% bad pixels (the V5 pixel rule) and bias within 2/255 at `encoded`, `toned`, `combined`, `output` |
| Clamped control | Vulkan's `encoded` clamped to 1.0 must fail, else the check is invalid |

An R4 repeat (`--r4-b`) must pass it.

## Moon and night sun disc

moon blend: tested offscreen only, not in the game; vanilla defines a moon but no weather uses it; mods may.

No moon view and no weather override in N7. If the 23:00 `night` view shows the ordinary sun source's disc, that counts as sun disc coverage, not moon coverage.

## Replay end

At step 4: `python -B tools/vulkan_research/trim_v6_replays.py --views D:\VKN7\V6\views --write`. It shortens the last wait of each view's replay so that it ends at the last scored play + 30 (never lengthens), keeps `quit`, and rewrites `PLAY_FRAMES["v6"]` in `check_run.py`. R4 and Vulkan use the same file.

## Known log line

`LEVELUI error incomplete_selection 0 of 3` is logged by the old N6 flat route at shutdown. `check_run.py` accepts exactly this line and refuses any other `LEVELUI error`.

## View times

| View | Game clock |
|---|---|
| `day`, `pond`, `shots` | 13:05 |
| `sun` | 08:00 |
| `night` | 23:00 |
| preview video | 10:00 |

## Dry weather on scored frames

The R4 line `R4DUMP display` of every scored frame must read `rain=0`, `wetness=0` and `thunderbolt=0`, else the run is refused.

## Owner session

The route, its actions and their verdicts are in the owner session notes (worker B). The artefacts `electra1`, `electra3`, `ameba2` and `cristall` have distortion surfaces that Vulkan does not draw (N8).

## Not tested

V6 makes no claim about any of these unless the owner session records it.

| Area | Not covered by the scored views |
|---|---|
| Equipment and combat | sidearm, knife, bolt, grenade, iron-sight transition, reload, sprint and holster; a moving NPC unless scouting finds one in `day` |
| Lights and interiors | flashlight, doorway transition, near-wall shadows, lamp flares |
| Menus and overlays | inventory drag, trade, dialogue, loot, map text, damage feedback, interaction prompts, focus loss |
| Weather and time | dusk, low sun shafts, dry haze, changing wind, rain and thunder (refused by name) |
| Effects | moon, scope lens, near-terrain parallax, temporal AA, distortion surfaces, levels other than Cordon |
| Settings | restart-only options (texture LOD, AO, fullscreen, inactive window) and menu persistence, beyond what the option tests list |
| Foliage | distant LOD under changing wind |
