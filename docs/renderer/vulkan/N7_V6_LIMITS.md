# N7 V6 acceptance criteria

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D.

**Status: draft.** V6 is vanilla standalone OGSR against ordinary R4 there. The limits are in `tools/vulkan_research/v6_r4_limits.json`, scored with `score_v5.py --limits`. Frames are not set; there is no approver. The gates are those of [V5](N7_V5_LIMITS.md). That includes the scope lens rule of revision 8: every run of a scored frame needs its `lens` line.

## Weather is fixed, and is not the average look

Vanilla's `level_weathers.script` (the loose file of the vanilla play folder) draws these values at random each time it selects the weather, so two runs would differ. The V6 view script (worker A, `D:\VKN7\V6\tools\make_view_script.py`, outside this repo) replaces the weather manager with a stub and fixes them, in **every** view, not only `sun`:

| Value | V6 | Vanilla |
|---|---|---|
| sun shaft intensity | 0.15 | random, 0.0001 to 0.15: **0.15 is the top of the range** |
| wind velocity | 400 | random |
| wind direction | 1.0 rad | random |

The weather is `default`. So V6 pictures, `sun` above all, show shafts at vanilla's strongest. They are not what a player sees on average, and a V6 result says nothing about how often shafts are that strong.

## Preconditions of a run

Run conditions, not tolerances. A run that breaks one is refused and repeated.

| Precondition | Checked by |
|---|---|
| `g_actor_shadow` is off (the engine's default, and set off in the run ltx) | `Run-V6.ps1` refuses such an ltx before the launch; `check_run.py` (also called by the scorer) refuses a run whose log or `run.ltx` has it on |

`run.ltx` is the ltx the engine rewrote on exit. Run folders made before it was saved are checked by their log only.

## Control and planted fault in one run

Approved by the lead; binding when these criteria are signed. The test DLL runs once per viewpoint with `OGSR_VK_V5_FAULT=<name>` and `OGSR_VK_V5_FAULT_FROM=<play>`: four scored frames F1 to F4, F1 and F2 before that play, F3 and F4 from it on. `vk`, `vk-b`, `r4-a`, `r4-b` and the other R4 runs capture all four.

| Rule | |
|---|---|
| Frames | chosen from the R4 scouting only; they, the gap between F2 and F3 and the class sizes are fixed before any Vulkan colour is read |
| Class sizes | F1 and F2 together meet the viewpoint's class minimums; F3 and F4 together meet the fault's `class` and `min_pixels` |
| Log | each captured frame logs `R5VK collect fault play=<n> state=off\|on`; refused unless `off` on F1, F2 and `on` on F3, F4 |
| Control | F1 and F2: every capture file byte-identical to `vk`. If it fails, the fault part does not count |
| Fault | F3 and F4: earlier stages identical to `vk`; the fault counts are summed over these two |

Class sizes are summed over each pair, and each pair must meet its own.

| Viewpoint | Fault size (set after R4 scouting; the scorer refuses until filled in) |
|---|---|
| `night`, `shots` | half of the pooled R4 `effects` size, at least 20000 |
| `pond` | 20000 `water` |
| `day` (`blend_linear`), `sun` (`no_shafts`) | no class, no size, no separate control run: the fault gate alone (at least 200 good to bad, 20 to 1); an undetected fault fails the view. `"class": null` is accepted for these two names only |

## Replay end

At frame signing, before the R4 references: `python -B tools/vulkan_research/trim_v6_replays.py --views D:\VKN7\V6\views --write`. It shortens the last wait of each view's replay so that it ends at the last scored play frame + 30 (never lengthens), keeps `quit`, and rewrites `PLAY_FRAMES["v6"]` in `check_run.py`. R4 and Vulkan use the same file. Then run the tests and commit.

## Known log line

`LEVELUI error incomplete_selection 0 of 3` is logged by the old N6 flat route at shutdown. It is not a UI capture failure (the UI is scored from `m\f<play>\main.display.presented.raw`). `check_run.py` accepts exactly this line and refuses any other `LEVELUI error`.

## View times

| View | Game clock |
|---|---|
| `day`, `pond`, `shots` | 13:05 |
| `sun` | 08:00 |
| `night` | 23:00 |
| preview video | 10:00 |

12:00 in the default weather is `default_weather_12`: `rain_density` 0.85 with thunderbolts, both of which Vulkan refuses by name. 13:05 lies between the dry entries 13:00 and 14:00, so no frame blends with 12:00. The times are in `v6_r4_limits.json` (`time`); `Run-V6.ps1` passes them to the view script.

## Dry weather on scored frames

The R4 line `R4DUMP display` of every scored frame must read `rain=0`, `wetness=0` and `thunderbolt=0`, else the run is refused (`dry_weather` in the limits; `check_run.py --dry-weather`, and `score_v5.py`). The `thunderbolt` value is new in this branch's R4: an engine without it is refused too.

Class minimums and the first-frame rule are unchanged. If a class is too small at the new hour, it is reported before anything is changed.

## Owner session: known to look incomplete

The artefacts `electra1`, `electra3`, `ameba2` and `cristall` have distortion surfaces that Vulkan does not draw (N8). In the interactive preview they look incomplete. The session notes (`D:\VKN7\V6\v6session.md`, outside this repo) say so.

## Proposal: no validation layer on `vk-b`

Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026, on the lead's request. **A proposal, not part of the criteria until the lead decides**, before any V6 run.

**Option.** `-vk_validation` on every primary `vk`, control and fault run; off on `vk-b` only. Today `Run-V6.ps1` (outside this repo) adds it to every Vulkan run; it is not changed here.

**Time saved: not measured.** No comparable pair exists in the 99 Vulkan game logs found under `D:\VKN7`: none has two runs whose arguments differ only in `-vk_validation`. The runs without it are the `D:\VKN7\o\framediag*` diagnostics and two `o\day*` runs, with other switches, so their times are not comparable. The archive on `V:` was not searched.

With validation on, `vk` and `vk-b` of one view, from the first to the last `game.log` timestamp (V5, build C4, `D:\VKN7\v5c4`; `fire` in `v5c4-fire`):

| View | `vk` | `vk-b` |
|---|---|---|
| `stock` | 657 s | 612 s |
| `torch` | 451 s | 468 s |
| `shots` | 351 s | 320 s |
| `pond` | 322 s | 344 s |
| `fire` | 251 s | 267 s |
| `sun` | 178 s | 212 s |

The same configuration differs by up to 45 s between two runs, so one pair would not show a small saving.

**What `vk-b` would no longer do:**

| Lost | Detail |
|---|---|
| A second validated run per view | Only `vk` would report messages for the normal picture (the control and fault runs use the test DLL). A message that depends on timing, such as some synchronization hazards, has one chance less to appear |
| A repeat of the same configuration | `vk-b` must be byte-identical to `vk` on every scored frame. It would compare validation on against off. That also shows the layer changes no pixel, but a difference would not say whether the cause is the layer or nondeterminism |

With the layer off, the teardown line still prints `validationErrors=0 validationWarnings=0`. On `vk-b` that would mean "not checked"; the adapter line says `validation off`.

**A gap found while checking, with or without this option.** Neither `check_run.py` nor `score_v5.py` reads `validationErrors`. The renderer reports a teardown failure when it is not zero, but whether that changes the exit code is unverified. So zero validation messages is not an enforced condition of a scored run. Suggested: refuse a `vk`, control or fault run unless its teardown line has both counts 0 (not implemented here).
