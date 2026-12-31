# N7 V6 acceptance criteria

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D. Revised for review by Claude Sonnet 5.6, Claude Code, Vulkan N7 worker C, 27 December 2026. Sections "Cycle 1" and "Held-weapon material" added by Claude Sonnet 5.6, Claude Code, Vulkan N7 worker D, 28 December 2026; the cycle 2 status and the tile and night rows of "Cycle 1" added by the same model. Section "Cycle 2" added by Claude Sonnet 5.6, Claude Code, Vulkan N7 worker E, 28 December 2026. Run list: [N7_V6_RUNS.md](N7_V6_RUNS.md). Notes, not part of the criteria: [N7_V6_NOTES.md](N7_V6_NOTES.md).

**Scope: Cordon only (owner rule, 28 December 2026).** All V6 and N7 results are for Cordon (`l01_escape`). Other levels are not tested and not claimed. Added by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C.

**Status of cycle 1: rules signed on 27 December 2026 by the Vulkan lead, Claude Opus 5.6 (Claude Code), after three outside reviews by GPT-6.3 Astra. Steps 1 to 4 (candidate plays, frames, `fault_from`, class minimums and pins) signed on 28 December 2026 by the same lead; the package is [N7_V6_STEP4.md](N7_V6_STEP4.md). The R4 empty entries (step 5) were added on 28 December 2026, before any blind check ([note](#where-the-r4-empty-entries-come-from-28-december-2026)). No V6 comparison picture exists at this date. From here a rule may be made stricter or corrected before step 6 only in a new commit that gives the reason; nothing is loosened after a Vulkan frame is scored.** V6 is vanilla standalone OGSR against ordinary R4 there. The claim is parity on the signed dry frames at the signed settings, plus a separate interactive result with its omissions named. The limits are in `tools/vulkan_research/v6_r4_limits.json`, scored with `score_v5.py --limits`. The gates are those of [V5](N7_V5_LIMITS.md), including the scope lens rule of revision 8, plus the V6 rules below.

**Status of cycle 2 (28 December 2026):** [cycle 1](#cycle-1-28-december-2026) failed and its colour has been opened. The frames, `fault_from`, minimums, limits and view scripts carry over unchanged. One criterion changed after a failed score: see [Cycle 2](#cycle-2-28-december-2026). The pins and the step 4 signature are void until the lead signs the new freeze. Steps 4 to 9 are repeated in full, including the R4 references.

## Cycle 3 (31 December 2026)

**Cycle 2 failed. Its colour was opened after the six blind reports, R4 highlight repeat and blind record passed.** The byte repeats and fault controls failed for day and night. Shots failed the tile limit even with the signed weapon correction. Keep all 42 runs and the failures. No replacement or waiver applies. The owner has yet to play the interactive route.

The Tech Lead (Claude Opus 5.6) authorised a third cycle because the shared reference replay gave different NPC poses across a power-of-two change in PC uptime. The first fixed sound update could inherit uptime from a timer read before the timer was started. There were already 115 emitters, all with zero timestamps. Starting the accumulator at 32,000 or 33,000 seconds reproduced the two R4 outcomes byte for byte. The first setting also reproduced the original Vulkan day capture. See [the replay investigation](N7_V6_CLOCK.md).

* Only the reference sound clock changes in the engine. The first reference activation starts at 10 seconds. A later activation preserves the running timeline with live emitters after a completed reference update. Address-ordered vision samples remain an open issue. Reversing the order affected one sighting in the probe but changed none of its 56 R4 planes. No vision change is included.
* Repeat all 42 official captures and six empty-entry measurements from the new engine source. Keep every view script, selected play, fault start, class minimum, comparison rule, threshold, scorer and both Vulkan DLLs. Recheck the minimums on the new frames. Only the executable changes among the scored binaries. Use the four unscored launcher trials for the changed capture launchers. No trial substitutes for an official row.
* The cycle 3 Vulkan colour stays closed until all six new blind checks and the R4 highlight repeat pass and the new blind record verifies. Compare every scored frame after that, including both shots references. Report the depth residuals separately even if all gates pass.
* The new capture and measurement launchers use separate output roots. The Tech Lead approved a 40 GiB free-space floor on D for the new proof and cycle 3 tickets. Check free space inside each lease and stop the queue between rows below that floor. Use NTFS compression on new capture folders. This changes launcher storage only. No timing claims come from compressed captures.
* The [cycle 2 player checks](N7_V6_CYCLE2_INPUTS.md) and their timing results stand on the original pair. The 28 non-reference commands never took the changed branch. V3 used reference mode and passed separately on the original pair. Its result applies to that pair only. The owner kit keeps the original executable and release DLL. A passed rehearsal does not replace the owner's session.

Recorded by GPT-6.3 Astra (Codex), Vulkan lead, before the cycle 3 signature.

### Storage and proof record for cycle 3

The [night control](N7_V6_CYCLE3_NIGHT.md) records the initial failed extra proof and the Tech Lead's subsequent change to its scope before signing. The signed V6 checks did not change.

**Storage update after order 16.** The Tech Lead withdrew the compression instruction above. On this NTFS volume, compression reserved additional space. The 40 GiB guard stopped the queue before order 17. With the queue stopped, the lead decompressed the 16 captures and verified all file hashes and seals. Collection resumed at order 17 with uncompressed output after 90.84 GiB was available. The [collection record](N7_V6_CYCLE3_RESULTS.md#storage-change-during-collection) gives the measured costs. No signed tool, threshold or capture content changed. No timing result comes from these folders.

## Order of signing

| # | Step |
|---|---|
| 1 | Commit, per view, the candidate plays (`candidates`, at least 4) in the limits, before scouting |
| 2 | Scout those plays with R4. Note the observed events (the recoil of `shots`, an NPC in `day`) with their play numbers as `must_plays`, commit, **then** select with `census_r4.py` (`r4-a`, `r4-sunless`, `r4-nograss`; `r4-noemissive` for the `self_lit` view). It refuses without them and refuses runs that are not that set (one folder twice, `failed.txt`, a wrong control switch, another exe, replay or save, a wrong sunless ltx, other matrices), records each log's hash, needs no approval and reads no Vulkan file. The rule: every measurable class minimum over F1+F2, twice the fault floor over F3+F4, the largest smallest ratio, ties to the earliest plays. Run it again if a minimum changes |
| 3 | Trim the replays. **Then** hash: `v6_freeze.py pins` (binaries, scorer digest, launchers), the inputs and the census reports |
| 4 | The lead signs frames, `fault_from`, class minimums (`self_lit` at least 2000) and pins |
| 5 | Final R4 references; measure R4's empty entries on them (`r4_empty_entries`, `val_r4_empty_entries`, null until then; no V5 numbers) |
| 6 | `vk` run of each view and of Val; its colour is not opened |
| 7 | `score_v5.py --r4-only --out` for the five views and Val: the blind check. It checks every pin the full check does, the `vk` DLL included. Then `highlight_check.py --side repeat` on the blind `lamp` report |
| 8 | `v6_freeze.py blind` on the six reports and the highlight repeat: it writes `D:\VKN7\V6\blind.json` |
| 9 | Everything else |
| 10 | **Required before the result is signed:** the lead looks at every scored frame of all five views and Val, R4 beside Vulkan beside the difference picture, and signs that |

**A known hole of the numbers.** A tile fails only when more than half of it is bad, and the pooled shares are small over a whole class: a wrong block smaller than half a tile (64 x 32 pixels, for example) can pass every gate. Step 10 is there because of it; `v6_freeze.py summary` names it as `still_to_sign`. `v6_pictures.py --blind blind.json --out <new folder>` makes its pictures: one PNG per view and scored frame at `presented`, R4, Vulkan and difference (x8, bad pixels magenta), full size; it refuses without the valid record and intact seals.

**Embargo, one rule:** all six blind checks pass before any V6 Vulkan colour is opened, any full score is run or any preview picture or video of a scored view is made. The full score (`--blind`) and `Make-V6Preview.ps1` refuse without the record. Both use one validator (`score_v5.check_record`) on the whole record: `day`, `night`, `sun`, `shots`, `lamp` and Val (viewpoint `day`); the four signed frames of each; exactly the runs `r4-a`, `r4-b`, `r4-sunless`, `r4-nograss`, `vk` (`lamp` also `r4-noemissive`), each folder once; the current limits file and scorer digest; each run's `game.log` and `seal.json` as recorded. Each full report stores the record's SHA-256.

The scorer refuses frames that are not the recorded census choice (`census_file`, `census_sha256`). A class that turns out too small after signing is a failure, or a new signed cycle; a frame is never swapped. `trees` and `local_lit` are not measurable from R4: they are first checked at step 7.

**Result:** `v6_freeze.py summary` with the five view reports, the Val report, `--blind` (all six must have been scored with that record, under the current limits and scorer) and `--highlight`, the `--side vulkan` check of the full `lamp` report. It wants five full `gate_passed` reports, `comparison passed, no control or fault run` and that check passed, all under one limits file hash and one scorer digest.

## Run seals

After `check_run.py` accepts a run, the launcher writes `seal.json` (`v6_seal.py`): path, size and SHA-256 of every file in the run folder, the launcher and helper scripts' hashes, the arguments, exe and module, and the start time. The run folder does not exist before its run (an older one is renamed away). The scorer, `census_r4.py` and `highlight_check.py` verify the seal of every run before they read it, and read planes only from that run's own `dump`, `m` and `l`; a manifest path or capture folder elsewhere is refused. The scorer also requires the seal's launcher to be the pinned one, and a launcher reuses a run only if its seal holds and names that launcher as it is now.

The scouting runs the census uses were made before seals existed. They are sealed **after the fact** (28 December 2026): such a seal shows only that the files have not changed since then, and it is accepted for the census only, never for a final reference.

The seals guard against our own stale, partial or mixed evidence, not against forgery.

## Where the R4 empty entries come from (28 December 2026)

Note by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, on the lead's conditions. Found after step 4 was signed and before any Vulkan run.

The tables `r4_empty_entries` and `val_r4_empty_entries` come from a **measurement build**, not from the frozen exe. The frozen exe logs only the raw draw counts (`R4DUMP drawcounts`) and has no frame diagnostic, so which entries draw nothing (a particle effect with no live particle, or one that is not a sprite effect: V5's rule) cannot be told from its logs or dumps.

| | |
|---|---|
| Build | `928e23e9e` plus one patch (`r4_draw_counts.h` only: it adds the line `R4DUMP emptycounts`), in its own worktree |
| Patch SHA-256 | `8dcaa908810ff6d175d56aa2a3bcc9d83a427b3a343f6730310b286a92ddef88` |
| Exe SHA-256 | `f4d3eab0a816b8100e9cd9d17d614e5d74becc9e70532ba97bc47d9451db1977` |
| Runs | six `r4-a` (five views and Val) by the pinned launchers on a `draft` copy of the limits; used for this table only, never references |
| Evidence | `D:\VKN7\V6\emptymeasure` (patch, build log, runs, `make_table.py` and its output) |

Guards, all met at every scored frame (`make_table.py` refuses otherwise): all nine raw counts and both lens counts equal those of the final `r4-a` and `r4-b`; the pictures and exposure of the measurement run pass the signed R4 repeat rule against the final `r4-a` (the scorer's own comparison and gates); same replay, ltx, save and script; every seal holds; the exe is the measurement exe; no particle group listed; empty not above raw; no kind with both lens and empty entries. The scorer still checks on every run it scores that R4's raw counts equal the table's.

## Pins and run identity

The scorer refuses a V6 run set unless every one of these holds; the launchers `Run-V6.ps1` and `Run-V6Val.ps1` compare exe, module, inputs and their own hash with the pins before a launch and before they reuse a run.

| Limits key | Pins |
|---|---|
| `release_exe_sha256` | the exe of every run |
| `release_module_sha256` | the module of `vk`, `vk-b`, `no_grass` |
| `test_module_sha256` | the module of control and fault runs |
| `scorer_sha256` | the scorer's files (`score_v5.SCORER`, census and freeze tools included) |
| `sav_sha256` | the save |
| `launcher_sha256` | by file name, checked by the launcher itself; `V6R4Fixed.ps1` is one of the names |
| `r4_fixed` | `accum_base.ps` and the three shadow blobs, shipped and corrected ([Cycle 2](#cycle-2-28-december-2026)) |
| `shots` `corrected_weapon_frames` | 995 and 1005; the scorer accepts no other value and no other view |
| per view `script_sha256`, `ltx_sha256`, `sunless_ltx_sha256`, `imr_sha256` | placement script, input ltx, the exact sunless ltx, replay, after trimming |
| per view `census_file`, `census_sha256` | the frame choice: the scorer recomputes it from the committed counts and compares the frames and `fault_from`; `day` and `shots` must name a must play |
| day `val_script_sha256` | the AS Val placement script |

| Also refused |
|---|
| the key `reused_r4_exe_sha256` or `validation_off` in V6 limits, whatever its value |
| `--control` given twice, or one `--fault` name twice |
| one run folder given in two roles (the shared control and fault run is the one exception) |
| two runs with a byte-identical `game.log` |
| a run folder with `failed.txt` |
| `r4-sunless` whose `run.ltx`, line by line in order, differs from `r4-a`'s in anything but `r2_sun_lumscale`, whose ltx pin or hash is the baseline's, or whose value is not exactly 0; `r4-a` with a value not above 0 |
| a capture or dump folder outside its own run folder; two `hashes.json` entries for one input |
| `r4-nograss` without `-r4_no_grass` on its command line, or another run with it |
| `r4-noemissive` without `-r4_no_emissive` on its command line, or another run with it |
| an R4 run without `-r4_reference_pose`, `-r4_attach_dump_frames` and `-r4_attach_dump_dir`; a command line switch counts only as a whole word |
| a Vulkan presented line without generation and serial, or one counted twice; a capture that did not write every section it has (`written` equal to `sun`, `lights=1`) |

The scorer, `census_r4.py`, `highlight_check.py` and `v6_freeze.py blind` delete an earlier file at `--out` before any check can return. These guard against honest mistakes, not against forged evidence.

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
| exactly one record per scored frame and key (capture, `R4DUMP display`, wind, draw counts, lens, `hudparts`, fault state and fault pass). Fault state, fault pass, draw counts, lens and `hudparts` rows are counted by tag and play before they are parsed; capture, display and wind rows are counted by their expected form, so a second, malformed row of those is not seen. No draw kind and no weather value named twice | `check_run.py`, the scorer |
| wind and presented lines only under the run's own tag | the scorer |
| the `N7PLACE at update=100` line shows weather `default`, the view's game clock (up to 2 minutes later) and the held weapon (`wpn_ak74`, Val `wpn_val`); the `N7ENV update=100` lines with a readable shaft value are one per descriptor and show 0.15 | the scorer |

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
| `<tag> lens play=<n> hud_lens=<n> distort_lens=<n>` | every run | equal to `r4-a`'s |
| `<tag> hudparts play=<n> parts=<st\|pm>:<texture>,...` | every run | one entry per drawn HUD part; the AK views need an `st` entry with `weapon_texture`, Val a `pm` entry with `val_weapon_texture`; the same parts as `r4-a` |
| `<tag> drawcounts play=<n> ...` | every run | equal to `r4-a`'s, except as below |
| `R5VK collect fault pass play=<n> name=<fault> switched=<count>` | the shared run, every fault | the number of draws or passes removed or switched: above 0 on fault frames, 0 before |

Added 2026-12-27, after two night runs failed because the placement hook never ran: every V6 view run (R4, Vulkan, Val) logs exactly one `N7PLACE applied` line, once per run and not per frame; `check_run.py` refuses otherwise.

| Run | May have fewer than `r4-a` |
|---|---|
| `nograss` | nothing (grass is not a counted kind) |
| `noemissive` | `emissive` |
| `no_particles`, on its fault frames | `particles` |

`<tag>` is `R4DUMP` or `R5VK`. Both lines are implemented; R4's `hudparts` is in the R4 logs, the Vulkan lines have not yet been seen in a game run. The texture names `wpn\wpn_ak74` and, for the Val, `wpn\wpn_vss` (see "The AS Val's texture") were verified at scouting.

## Classes and sizes

Every size is a whole number above 0.

**`self_lit`:** pixels with geometry, less the weapon, where the `r4-noemissive` picture fails the scorer's own bad-pixel rule against `r4-a` at the `encoded` stage. A renderer that leaves the emissive term out therefore fails the class. 2% limit as the other classes, gated at any size. At least one view must list a minimum for it, signed after scouting and never below 2000; if no planned frame shows a lit surface, the nearest Cordon camera spot that does is proposed to the lead before scouting ends.

`r4-noemissive` is one extra R4 run, only for a view that gates `self_lit` (`--noemissive`), with `-r4_no_emissive`: the switch skips both R4 emissive passes (accumulator and forward), under the guards of `-r4_no_grass`, and leaves normal R4 unchanged. The switch exists and was used in the `lamp` scouting runs. The number of pixels whose Vulkan accumulator alpha is not 0 is reported beside the class (`vk_accum_alpha_pixels`); it is not the class.

**Foliage:** the limit of `trees` and `grass` stays 5%. The report lists every frame and stage above 2% (`foliage_above_2pct`).

**Tiles:** the 64 px grid, plus tiles at half-tile offsets and against the right and bottom edges. In V6 both gate; for V5 limits the added tiles are reported only. Limits of the rule: a tile fails only when more than half is bad, so a defect of exactly 32x64 pixels, or any that stays at half of every tile, passes; the R4 repeat is not tiled.

**Draw kinds:** `v6_freeze.py summary` lists the kinds that are zero in all five views.

## No water on vanilla Cordon (revision of 28 December 2026)

Reason: **vanilla Cordon has no water; the `pond` spot is a dry hollow** (confirmed by the Vulkan lead). The `pond` view is removed with its `level.geom` pin, its water class, its `no_water` fault and its water mask. V6 is `day`, `night`, `sun`, `shots`, `lamp` and Val: six blind reports. V5's rules are unchanged.

**V6 has no vanilla water evidence.** Water is backed by V5's pond on OGSR with GA and by the GA water check on the final V6 build. The other vanilla levels with water (Garbage, Agroprom, Dark Valley, Army Warehouses, Yantar) are untested. The result page says the same; neither it nor any summary may say that water passes on vanilla.

## No sunlit class in `day` and Val (revision of 28 December 2026)

`opaque` (sunlit opaque surfaces) is removed from the minimums of `day`, and so from Val. Reason: under the fixed overcast 13:05 weather **R4 itself has no sunlit pixel there** (`r4-a` and `r4-sunless` differ in no pixel above 1/256), so the census could never meet it. The correction is made before any Vulkan run. `opaque` is listed and measured in `sun`. **Val therefore has no sunlit evidence of its own:** the AS Val is compared under unsunned light only.

## The `lamp` view (revision of 28 December 2026)

Reason: **no visible self-lit surface in the views of that day (`day`, `night`, `sun`, `pond`, `shots`), measured in R4 before any Vulkan run.** `r4-a` and `r4-noemissive` differed in 0 pre-tonemap pixels in `day`, `sun` and `shots` and in at most 4 in `night`. The rules are unchanged; `lamp` is added so that the `self_lit` rule has something to gate (with `pond` removed it is the fifth view).

| | |
|---|---|
| Spot | -210.27, -22.80, -126.56, yaw -95, 13:05, day replay; the red lamp in the cellar under the village (`light_alarm_glass_0000`) |
| Chosen by | a rule fixed before the runs (R4 only, three spots): placed within 0.3 m, no NPC or monster in the picture, R4 repeat within its gate, at least 4000 `self_lit` pixels on every frame; largest smallest count. This spot 28,913; the others 14,575 and 9,007 |
| Listed minimums | `self_lit` 20000 (listed only here), `weapon` 20000, `ui` 20000. `unlit` or `opaque` is added from this view's census before signing. No `effects` gate: R4 shows none |
| Control and fault | none: no planted fault targets the emissive term. The view runs `r4-a`, `r4-b`, `r4-sunless`, `r4-nograss`, `r4-noemissive`, `vk`, `vk-b` |

**Negative control of the class (no extra run).** In the blind check of `lamp`, the scorer puts R4's own pictures in the Vulkan picture's place, `self_lit` only, `encoded` stage, against `r4-a`, with the Vulkan limits: `r4-noemissive` must **fail** on every scored frame and `r4-b` must **pass**. The results are `self_lit_control` in the `lamp` report (`blind\lamp.json`); any other result fails the score, and `v6_freeze.py blind` refuses without them. Limit: it proves that a renderer without the glow is caught, not one whose brightness is slightly wrong within the normal pixel tolerance. Because the class is itself the pixels where `r4-noemissive` differs, its failing shows that the gate is connected and the class not empty, not how sensitive it is.

This close-up shows **one lamp type** with a still texture. It is not proof for TVs or for other animated self-lit textures; the trader's TV is on the owner session route as a thing to look at.

## Observed events, noted before the census (28 December 2026)

From the R4 pictures of the scouting run on `928e23e9e` (`D:\VKN7\V6\scout4\<view>-r4-a`), committed before `census_r4.py` ran.

| View | `must_plays` | Event |
|---|---|---|
| `shots` | 995 | firing: muzzle flash, the ammo counter has gone from 24 to 22 (1005 also shows a flash) |
| `day` | 900 | the walking NPC, whole and at its largest of the candidates (800 and 850 also show it; 950 only part of it) |
| `night`, `sun`, `lamp` | none | no event is required |

## The AS Val's texture (revision of 28 December 2026)

`val_weapon_texture` is `wpn\wpn_vss` (before: `wpn\wpn_val`). **The weapon is the AS Val, not a VSS: vanilla's AS Val shares the VSS texture.** Approved by the Vulkan lead; corrected before any Vulkan run.

| Evidence | |
|---|---|
| The AS Val is in hand | `N7PLACE at update=100` and `600` of `scout4val\day-r4-a\game.log` show `item=wpn_val` |
| The Val HUD model names that texture | vanilla `w_val.ltx`: `[wpn_val]` has `hud = wpn_val_hud`, whose `visual` is `weapons\val\wpn_val_hud.ogf` (SHA-256 `a3c85bc1bb21b4dc5711c55465471f60cb14d43156fa8bcd13feccc56d264f19`); it names `wpn\wpn_vss`, `wpn\wpn_bullet1_545`, `wpn\wpn_upgrade` and `act\act_arm_perchatka`, and no `wpn\wpn_val` |

## The `sun` view moved (revision of 28 December 2026)

Reason: the first `sun` camera (08:00, `day` spot) faced away from the sun, so `no_shafts` changed no pixel above the rule and no bright area existed. The view is now config 12 of [the sun search](N7_V6_SUNSEARCH.md). The search rule was committed before its screening runs; the winner rule was revised after screening, with the H counts seen, and committed before any class run was scored.

| | |
|---|---|
| Spot | -194, -18.52, -210, yaw -99, pitch 0, **21:00**, replay without input; the sun is in the picture |
| Shafts | vanilla's 0.15, unchanged. `no_shafts` stays the fault. In R4 the shafts are a veil over the whole frame, strongest round the sun, not narrow beams: the fault shows that the pass was switched, not the shape of a shaft |
| Candidates, minimums | unchanged (800 to 1200; `opaque`, `unlit`, `grass`, `sky`, `weapon`, `ui` 20000) |
| Seen in game | no: spot from collision data, judged from R4 captures |

## The `sun` script corrected (28 December 2026)

Decided by the lead, Claude Opus 5.6. Written by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C.

| | |
|---|---|
| What was wrong | At 21:00 the engine is between the 21:00 and 22:00 weather entries. The view script fixed only the 21:00 one: the second descriptor kept shafts 0.30 and wind 0, against the rule above (0.15, 400, 1.0 on both) |
| Found | by the blind check, after the first `vk` runs existed and before any Vulkan colour was opened |
| Change | `sun` only: besides the update-5 step, the same three values are written to both current descriptors on every update from 6 to 60. The other views' and Val's scripts are byte-identical to their pins. `sun` `script_sha256` is re-pinned; **no rule or threshold changed** |
| Runs | the earlier `sun` runs, `vk` included, are superseded and kept; their Vulkan colour is never opened |
| Kept | the sun search and the census were made with shafts about 0.155 and wind about 385. Frames and minimums stay; the minimums are checked again on the final runs |

## Control and planted fault in one run

The test DLL runs once per viewpoint with `OGSR_VK_V5_FAULT=<name>` and `OGSR_VK_V5_FAULT_FROM=<play>`: four scored frames F1 to F4, F1 and F2 before that play, F3 and F4 from it on. `vk`, `vk-b` and the R4 runs capture all four.

| Rule | |
|---|---|
| Class sizes | F1 and F2 together meet the viewpoint's class minimums. `lamp`'s `self_lit` 20000 holds on F1+F2 and on F3+F4 each |
| Log | `R5VK collect fault play=<n> state=off\|on` and the `fault pass` line, once per captured frame |
| Control | F1 and F2: every file of `m\f<play>` and `l\f<play>\main.vp`, `main.lights` byte-identical to `vk`. If it fails, the fault part does not count |
| Fault | F3 and F4: the files of earlier stages byte-identical to `vk`; counts summed over these two |

| Viewpoint | Fault | Passes when |
|---|---|---|
| `night`, `shots` | `no_particles` (`effects`) | pixels turned bad inside the class are at least the fault size over F3+F4, and at least 200 on each of the two |
| `day`, `sun` | `blend_linear`, `no_shafts` (no class) | at least 200 good to bad in the picture, on each of F3 and F4 |

**Every planted fault must turn at least 200 pixels from good to bad on each of its two frames**, on top of the pooled rule. `night`'s `no_particles` is a **whole-scene particle check**, not a campfire check: its class is every forward effect in the picture, and nothing certifies the fire itself.

`blend_linear` and `no_shafts` are a check that the scorer sees a switched pass. No claim of sensitivity is made from them.

Fault size, computed by the scorer (`fault_sizes` in the report; `min_pixels` stays null in the limits):

| Class | Fault size | The fault frames must hold |
|---|---|---|
| `effects` | max(20000, half the R4 class on F3+F4, rounded up) | at least 40,000 pixels |

If the night view cannot reach 40,000 `effects` pixels, the lead is told at scouting, before anything is signed.

The share is from V5 numbers: `no_particles` turned 414,379 pixels bad against 414,195 class pixels in `shots`, 693 against 718 in `fire`, so half holds. The share was set before any V6 colour existed and does not move. Every fault also needs 20 good to bad per bad to good. Changes outside the class are reported (`outside_class`), not counted.

## PM weapon comparison

The views give an AK-74, whose HUD parts are `ST` meshes. The comparison repeats `day` with an AS Val, a `PM` mesh, in its place (also when the save already has a weapon in that slot): `Run-V6Val.ps1 -Viewpoints day` for the R4 references, then `-Viewpoints day -Only vk` and, after the blind check, `-Viewpoints day -Only vk-b`; `score_v5.py --val`, the gates of `day`. **Blocking.** The `day` class minimums hold on F1+F2 and on F3+F4 alike.

| Rule | |
|---|---|
| Weapon | on both sides, at every scored frame, `hudparts` has a `pm` entry with `val_weapon_texture` |
| Missing, exactly | the control run and the `blend_linear` fault; `--val` refuses any control or fault |
| Verdict | empty gate list = pass, reported as `comparison passed, no control or fault run`, not `gate_passed` |
| No report, or a refusal | fail |

In the normal views every run must show an `st` entry with `weapon_texture` (the AK-74).

### Cycle 2 execution rulings, 31 December 2026

The Tech Lead (Claude Opus 5.6) made these decisions before the cycle 2 freeze and before any cycle 2 scored run. Recorded by GPT-6.3 Astra (Codex). They supersede the earlier run counts and the requirement to repeat identical option runs after signing.

- Carry over the passed intro and scripted Vulkan checks. Finish scripted R4, video teardown and both frame-log settings. Compare the bunker exit and the village separately. The player cannot hold an artefact in vanilla Cordon, so that artificial check is excluded.
- Run four unscored launcher checks. Use day Vulkan, AS Val Vulkan, shots with corrected R4 and the planted linear-blend fault. An earlier check covered the disabled upload verifier. No trial substitutes for an official capture. Keep all V6 Vulkan comparison colour closed through the six blind checks and the highlight repeat.
- For the owner R4 check and its rehearsal only, `check_v6_options.py --owner R4` accepts a single exact `! Unknown command: renderer` immediately after `Starting INPUT device...` on the same thread, before the first config and a single native D3D11 swapchain proof. Any Vulkan line, a duplicate, a different command or the wrong position still fails. This is original engine startup behaviour in `EngineAPI.cpp`, line 49 in upstream `034e05a`, line 61 here. The same check was used for unscored R4 smoke and portal probes. Both official capture launchers check the sun and AA commands by name and need no exception. The Vulkan and picture rules are unchanged.
- Keep the 42 official comparison rows, including all 26 R4 references. Repeat only a row lost to a launcher failure. Preserve failed attempts and investigate real gate failures.
- Credit the passed R, A, B1, B2, G, grass-off start, save, quickload and timing results only where the executable, release module, game data and run-specific test hooks match by SHA-256. Document the hashes beside the results. Repeat any affected row if an input changed. Documentation and unrelated tooling changes alone do not invalidate results. Apply the same unchanged-input rule to CPU tests, offscreen digests and audits.
- On 31 December the Tech Lead confirmed credit for the [retained hooks and their label audit](N7_V6_CYCLE2_INPUTS.md). The corrected generator is pinned separately. Recheck labels and results offline, and repeat only a part whose result differs.
- The seven V3 rows may follow playtest readiness. They remain required to close N7. The owner's playtest, independent review and publication remain separate steps.
- The 500 ms play limit applies to the plain outdoor walk. The validation walk requires full presentation, clean exit and no validation errors. The December 30 measurements and disturbance rule are recorded in [the omissions and timing notes](N7_V6_OMISSIONS.md).


## Option tests

| Test | Pass |
|---|---|
| Options in play, parts R (first; if it fails, stop), A, B1, B2, G (`D:\VKN7\V6opt`, owned by worker B), on the frozen binaries and vanilla install `D:\V6P`, subject to the 31 December hash checks | every expected entry with every command and restore, each shown to have done what it is for (values read back, else NOT EXERCISED); no validation message; no unknown command, no refused frame except `view_extent` across `vid_mode` or `vid_restart`. The world must keep drawing across both parallax loads and the log must name the missing effect when enabled; no gap between presented world frames over 3 s (30 s across a load or `vid_restart`); no error line; `N7OPT done`; exit 0 (`check_v6_options.py`, branch `vulkan-n7-v6-options`) |
| `r__tf_aniso` 16 to 4, then `r__tf_mipbias` -0.5 to -1, during play | one `NOT DRAWN texture_filter_change` line per change; the frame is not refused |
| Separate Vulkan startup with `OGSR_VK_NO_GRASS=1` | `R4 no_grass on: rsDetails cleared` after the config, world presented with zero grass batches in every recorded frame, no collector errors, zero validation errors and warnings |
| G changes and restores `ssfx_grass_interactive.y` and `r__detail_density` | Read back both settings. Log the fractional setting as omitted. Every frame in the second half of each window must have grass. The median grass batch counts at density 0.2 and 0.6 must differ. |

The night-vision key is not tested: `r_pnv_mode` is set from the console.

The Tech Lead, Claude Opus 5.6, changed the grass criteria after G failed on 30 December 2026. Release builds of both Vulkan and R4 lack the `rs_detail` command, which is registered under `DEBUG` in `xr_ioc_cmd.cpp` lines 500–522. The failed run logged four unknown commands and provides no evidence of grass being off. The in-play off/on requirement is removed for Release. Startup still has to prove grass is off using the existing switch in `x_ray.cpp` lines 325–332. B1 already exercises `r__detail_radius` at 70, 300 and the restored 100. Levels without `level.details` are outside this check.

The restart allowance runs from the load command to the first frame of the new level (checker corrected on 28 December 2026 after a false FAIL on part R; the 3 s and 30 s limits did not change).

## Highlight range on `lamp` (moved from `sun`, revision of 28 December 2026)

It tests the encoded range (values above 1.0) and the agreement of the two sides at four stages at those pixels. It does not test the presented picture, and its clamped control changes only `encoded`: no later stage is rendered again. `highlight_check.py --side repeat|vulkan --report lamp.json`: it takes the runs from a `lamp` score report that is `gate_passed` under the same limits file, with unchanged logs and distinct folders, and records the limits hash. `--side repeat` takes the blind (`--r4-only`) report and checks `r4-a` against `r4-b`, which must pass before Vulkan; `--side vulkan` takes the full report and checks both.

| | |
|---|---|
| H | pixels whose largest channel in R4 `encoded` is above 1.02, pooled over the signed frames |
| Minimum bright area | 20000 pixels; less is invalid, not a pass |
| Stages and limits | at most 2% of H is 1.0 or below in the other side (lost); at most 2% of the H count is above 1.02 where R4 is 1.0 or below (extra); on H at most 2% bad pixels (the V5 pixel rule) and bias within 2/255 at `encoded`, `toned`, `combined`, `output` |
| Clamped control | the other side's `encoded` clamped to 1.0 must fail, else the check is invalid |

**Why it moved.** No `sun` picture reaches the minimum: the most seen in R4 was about 5,000 pixels (12 configs of the `sun` search: at most 1,461), against 115,850 on the four chosen `lamp` plays. All rules are unchanged, the 20,000 minimum included. H on `sun` is a scouting figure only: it has no gate and no final tool computes it.

**Limits of the check on `lamp`.** It covers one lamp and a self-lit surface, not the sun's disc. In H the red and green channels are above 1.02 (115,850 and 115,655 samples on the four chosen plays); **no blue sample is**. **The move was made after the R4 counts were seen, before any Vulkan run.**

## Moon and night sun disc

moon blend: tested offscreen only, not in the game; vanilla defines a moon but no weather uses it; mods may.

No moon view and no weather override in N7. If the 23:00 `night` view shows the ordinary sun source's disc, that counts as sun disc coverage, not moon coverage.

## Replay end

At step 3, before anything is hashed: `python -B tools/vulkan_research/trim_v6_replays.py --views D:\VKN7\V6\views --write`. It shortens the last wait of each view's replay so that it ends at the last scored play + 30 (never lengthens), keeps `quit`, and rewrites `PLAY_FRAMES["v6"]` in `check_run.py`. R4 and Vulkan use the same file.

## Known log line

`LEVELUI error incomplete_selection 0 of 3` is logged by the old N6 flat route at shutdown. `check_run.py` accepts exactly this line and refuses any other `LEVELUI error`.

## View times

| View | Game clock |
|---|---|
| `day`, `shots`, `lamp` | 13:05 |
| `sun` | 21:00 |
| `night` | 23:00 |
| preview video | 10:00 |

## Dry weather on scored frames

The R4 line `R4DUMP display` of every scored frame must read `rain=0`, `wetness=0` and `thunderbolt=0`, else the run is refused.

## Owner session

The route, its actions and their verdicts are in the owner session notes (worker B). The artefacts `electra1`, `electra3`, `ameba2` and `cristall` have distortion surfaces that Vulkan does not draw (N8).

## Cycle 1 (28 December 2026)

Cycle 1, on the build of `928e23e9e`, **failed** and is closed. Its runs, reports, pictures and `blind.json` are kept. It was found by the lead's look at the pictures and by the scorer's functions on the blind `vk` runs, before the full scores. The colour of cycle 1 has been opened; the limits were not changed because of it.

| Finding | Detail |
|---|---|
| Held weapon | over the 2% limit: AK-74 5.9% to 11.2%, AS Val 2.3% |
| Tutorial message | its text is missing in Vulkan |
| Tiles more than half bad | gate failures in all five viewpoints. Failing tiles per frame and stage: `day` 1 to 3, `night` 1, `sun` 1 to 4, `shots` 1 to 5, `lamp` 1 (frames 850 and 900 only); none in `day val` |
| `night`, updates 800 to 900 | `presented` bad pixels: UI 7.0% to 7.6%, effects 2.2% to 7.2%; caused by the missing tutorial message |
| Fault run | refused: the frozen exe does not load the test DLL, which exported `r5vkPlanted`. V5's fault runs used a scoring build with the export renamed; the scoring DLL restores that |

From cycle 2 on, one smoke fault run is part of the freeze list.

## Held-weapon material (rule of `a098f9f20`, 28 December 2026)

R4 creates the models of `[prefetch_visuals_<game type>]` at game start without the HUD loading flag, so it draws a listed `*_hud` model with the ordinary material. On the Vulkan route, with `g_prefetch` on, a model on the base list of the current game type now loads without the HUD flag too.

| Point | State |
|---|---|
| Hands | part of each `_hud` model (`act\act_arm_perchatka`), so the same rule covers them. A separate hand model outside the list keeps the HUD flag; GA was not checked |
| Material table | `D:\VKN7\V6c2\fix1\hud_materials.tsv` is derived from the assets, not captured from R4 |
| GA and mods | a listed weapon may now resolve to an ordinary material the equipment path does not support; it would be refused by name |
| `g_prefetch 0` | covered by a unit test only, not tested in the game |

## Cycle 2 (28 December 2026)

Written by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker E.

**This criterion was changed after a failed score, by the owner's decision of 28 December 2026.** The weapon pixels of `shots` frames 995 and 1005 are judged against R4 with one corrected line instead of R4 as shipped. The corrected line, in `accum_base.ps`: `s = PS.w > 0 ? shadow(PS) : 1.h;`.

### The failed result

Weapon bad ratio (share of weapon pixels more than 6/255 apart) at `presented`, `shots`. Limit 2%.

| What was compared | Build | Frame 995 | Frame 1005 | |
|---|---|---|---|---|
| Vulkan against R4 as shipped: the score the owner decided on. Scratch run, no blind record | `9d2a54b79` | 2.76% | 3.02% | **FAIL** (also 2 tiles more than half bad per frame) |
| Vulkan with the held-weapon light rule, since withdrawn (`d141c4b44`), against R4 as shipped | `0d2bf18e2` | 21.07% | 22.97% | **FAIL** |
| R4 with the corrected line against R4 as shipped. **Not a Vulkan score** | R4 of `cand-0d2bf18e2` | 2.756% | 3.007% | |
| Final build: Vulkan against R4 with the corrected line | _to be filled_ | _to be filled_ | _to be filled_ | |
| Final build: Vulkan against R4 as shipped (printed, not gating) | _to be filled_ | _to be filled_ | _to be filled_ | |

Against R4 as shipped `shots` fails on tiles too, not only on the weapon ratio: 2 tiles more than half bad at `presented` on each of frames 995 and 1005 (`9d2a54b79`), where the signed limit is 0.

### Reason

R4 can look up the held weapon's shadow through the wrong face of a six-face light, at a mirrored position (the line has no w check), and falsely darkens some weapon pixels. Vulkan uses the surface's own face.

### Limits of the change

- The line is not a general repair of R4. It is a measuring tool.
- It is not weapon-only by itself: it is in a light shader, and it moves R4's auto-exposure, so later stages differ away from the weapon too. The scorer takes only weapon pixels from the corrected run.
- Which tile or caster causes each dark pixel is not shown.
- No threshold, class, minimum or frame list changed.

### Rules

| Rule | |
|---|---|
| Role `r4-fixed` | `shots` only: R4 with `r4-a`'s arguments and exe. Made with the other R4 references |
| Where the corrected shader exists | a test file, `accum_base.R4_ONE_LINE_CORRECTED_TEST_ONLY.ps`, made from the installed shader, and `D:\V6P` during the locked run. In no package, install or Git |
| Swap | `V6R4Fixed.ps1`: the shader cache is set aside; shader and cache are restored in a `finally` block; gamedata and cache are compared with their state before; an install that was not restored is refused for every run |
| Evidence | every run's `hashes.json` records `accum_base.ps` and the three shadow blobs. `r4-fixed` must hold the corrected ones, every other role the shipped ones (`check_run.py`, `v6_seal.py`) |
| Scope | hard-wired: `shots`, frames 995 and 1005, weapon pixels by the depth mask, which must be equal in `r4-a` and `r4-fixed`. At those frames such a pixel takes its reference from `r4-fixed` in every class it is counted in; every other pixel, frame and view stays against `r4-a`. No command line adds frames, views or classes |
| Against R4 as shipped | always computed, printed and stored (`r4_as_shipped`), with `AS-SHIPPED PASS` or `FAIL` per frame and stage against the signed gates. It does not gate and is not a result of the run. `v6_freeze.py summary` refuses a report without it |
| Planted fault | detected on the signed minimums against both references |
| Lead's look | at 995 and 1005 `v6_pictures.py` shows R4 as shipped, R4 with the corrected line, Vulkan, both differences and the judged difference (weapon against corrected R4, rest against shipped R4), each labelled |

### Guard: what the corrected run may change

`r4-fixed` must be the same frame as `r4-a` everywhere the change does not reach: outside the weapon at 995 and 1005, and on all pixels of 800 and 900. One pixel over a bound refuses the run.

| Checked | Bound |
|---|---|
| weapon mask, gbuffer depth, gbuffer position | identical |
| `encoded` | 800, 900: byte for byte equal. 995, 1005: at most 0.5/255 |
| `toned`, `combined`, `output`, `presented` | at most 1/255, with a float tolerance of 0.001/255 |
| exposure, `abs(r4-fixed / r4-a - 1)` | at most the signed `exposure.r4_repeat_max_relative` (0.002) |

"n/255" is the scorer's own pixel error: the largest colour channel difference, relative to the R4 (`r4-a`) value where that is above 1. `encoded`, `toned` and `combined` are half-float and can exceed 1, so for those bright pixels the bound is relative, not absolute (in these R4 runs only `encoded` pixels at 995 and 1005 do). At 995/1005, and at the later stages of all four frames, a difference only in alpha is not refused: the scorer reads RGB. `encoded` at 800/900 is byte for byte, alpha included.

The numbers were set after measuring R4 against R4, with no Vulkan picture involved. They are constants in `score_v5.py`, not limits keys or arguments. Limits and scorer digest are signed and committed before any scored Vulkan run; a refusal is never widened.

The first rule was that the two runs are exactly equal outside the weapon. It cannot hold: the corrected line moves R4's auto-exposure.

### Measured: R4 as shipped against R4 with the corrected line

Shipped `shots-r4-a` against the corrected run of the same replay. Weapon mask, gbuffer depth, position and color are identical on all four frames. "Differing" is any non-zero difference. Weapon pixels of `encoded` at 995 are what the line changes (31356 differing, 24499 over 1/255, 7231 over 6/255, largest 214.9/255).

Exposure, corrected / shipped - 1: frame 800 -1.087e-05, 900 -2.123e-06, 995 -2.095e-05, 1005 -4.007e-05.

Outside the weapon, per stage: differing pixels and the largest difference in 1/255. No such pixel is more than 1/255 apart beyond the float tolerance.

| Stage | 800 | 900 | 995 | 1005 |
|---|---|---|---|---|
| `encoded` | 0 | 0 | 8404, 0.249 | 7690, 0.125 |
| `toned` | 71511, 0.125 | 13978, 0.125 | 140115, 0.249 | 257522, 0.249 |
| `combined` | 76168, 0.125 | 13967, 0.125 | 165427, 0.249 | 288833, 0.249 |
| `output` | 3611, 1.000 | 647, 1.000 | 8081, 1.000 | 14061, 1.000 |
| `presented` | 3457, 1.000 | 628, 1.000 | 7891, 1.000 | 13690, 1.000 |

Cause of the small encoded differences at 995/1005 not determined; their size is one to two half-float steps. The surfaces there are 7.2-25.4 m from the flash light, beyond the 4.4-4.5 m its faces reach, so the pixels are not lit by it; positions taken from the stored Vulkan run of the same replay.

## Not tested

V6 makes no claim about any of these unless the owner session records it. The exception is other levels: all V6 and N7 results are for Cordon, and other levels are not tested and not claimed.

| Area | Not covered by the scored views |
|---|---|
| Water | all of it on vanilla (see "No water on vanilla Cordon") |
| Equipment and combat | sidearm, knife, bolt, grenade, iron-sight transition, reload, sprint and holster; a moving NPC unless scouting finds one in `day` |
| Lights and interiors | flashlight, doorway transition, near-wall shadows, lamp flares |
| Menus and overlays | inventory drag, trade, dialogue, loot, map text, damage feedback, interaction prompts, focus loss |
| Weather and time | dusk other than the one `sun` spot at 21:00, dry haze, changing wind, rain and thunder (refused by name) |
| Effects | moon, scope lens, near-terrain parallax, temporal AA, distortion surfaces, levels other than Cordon |
| Settings | restart-only options (texture LOD, AO, fullscreen, inactive window) and menu persistence, beyond what the option tests list |
| Foliage | distant LOD under changing wind |
