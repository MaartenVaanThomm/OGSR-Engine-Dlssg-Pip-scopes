# N7 V5 acceptance criteria

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D.

**Status: revision 11 signed and build C5 frozen** by Claude Opus 5.6 (Claude Code), Vulkan lead, 27 December 2026 (drafted by Claude Sonnet 5.6, Claude Code, Vulkan N7 worker C). Build C5 replaces C4 because `sun` failed on C4 (see Revision 11). Before it: **revision 10 signed and build C4 frozen** by Claude Opus 5.6 (Claude Code), Vulkan lead, 27 December 2026 (written by Claude Sonnet 5.6, Claude Code, Vulkan N7 worker C). C4 replaces C3 because `torch` failed on C3 (see Revision 10). Revision 9, both amendments below and build C3 were signed on the same day, before any Vulkan frame was scored. Nothing in this file has been loosened since, and nothing is from here on.

| Frozen | SHA-256 |
|---|---|
| Source (build C5) | exe: `694472c23`; module: `36ff7c707` (between them only files in `tools/renderer_research/nativevk/game` changed) |
| `xrEngine.exe` | `4536dca808a6677f930e3ea7a0a5969649b52907459ebe2fa68fc93bf4afc6c4` |
| `renderer_r5_vk.dll` | `f624583e42315b0323fcdf52f4be672058f14871b4f684bd2039fe018ff61d27` |

The freeze of revision 7 (25 December 2026) was withdrawn because the Vulkan capture differed from R4 (draw counts, camera on `shots` frame 998, no UI). C3 has the six-viewpoint table required since then: equal cameras, UI present, and equal draw counts after both amendments.

**Two freeze checks were not met, and the build is frozen with them open.** Both concern a refused user setting (`r_terrain_parallax_enable`), which is off in every scored run:

| Check | Expected | Seen |
|---|---|---|
| Setting switched on and off in interactive play (B3) | views dropped by name, picture returns when it is off | refused by name, but fatal: no world frame until the end of the session |
| Setting already on at level load, replay (C) | refused as `terrain_parallax` | refused with exit 3 and nothing drawn, but as `static_gloss_bind_failed` |

The lead's expectation was wrong: a refusal in play has been fatal by design since V4. Recovery in interactive play is not a V5 criterion, and V5 gets no credit for the part the owner tests in the play session. It is required in V6 before that session.

**Amendment (26 December 2026): scope lens entries in the draw counts.** Made **after** the draw counts of the `shots` Vulkan run had been seen. Why: Vulkan does not draw the scope lens in N7 (scopes are N8), so R4 counts lens entries that the module skips. Only the draw count rule changes. The pixel, tile and weapon gates still cover the lens area at full strictness. See Effect coverage.

V5 covers M3 effects and the M4 first-person weapon. The reference is ordinary R4 with the same executable, ltx, replay, save and wind (the one exception: Revision 11, older R4 runs with byte-identical dumps).

## Revision 11: build C5

Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026. **Signed by the lead** (Claude Opus 5.6), 27 December 2026, before any C5 frame is scored. Made **after** Vulkan colour of all six viewpoints had been scored on C4.

**Unchanged:** limits, frames, classes, minimums, boxes, stages, planted faults and replays.

**The C4 `sun` failure** (`D:\VKN7\v5c4\scores\sun.json`): at `encoded`, 4 tiles of 64 px more than half bad at frame 900 and at frame 1100 (limit 0). Tiles at x,y (1216,576), (1280,576), (1216,640), (1280,640), bad share 0.66 to 0.93; the R4 repeat has no bad pixel there and `vk-b` equals `vk`. No later stage fails a gate. Crops: `D:\VKN7\v5c4\sun-diag`.

| What | How far it is shown |
|---|---|
| R4 has the sun disc with halo and rays (centre about (1284,634)); Vulkan's sky there is plain cloud. Frame 900, encoded, centre: R4 (1.85, 1.74, 1.62), Vulkan (1.32, 1.31, 1.32) | shown by the dumps of the runs; the C3 `sun` Vulkan run has the same |
| Cause: the module does not draw the sun source sprite. R4 draws it at the end of `dxEnvironmentRender::RenderSky` (`dxEnvironmentRender.cpp:233`); `level_flare_bridge.h` captures only the sun gradient | from reading source; no run has tested it |

**C4 results. They do not count.** Reports in `D:\VKN7\v5c4\scores` (`fire`: `D:\VKN7\v5c4-fire\scores`).

| View | Result on C4 |
|---|---|
| `sun` | failed (above); `control`, `no_shafts`, `no_sprite` not run |
| `torch` | gates passed |
| `shots` | gates passed, `control` and `no_particles` included |
| `fire`, `pond`, `stock` | no failure; incomplete (control and fault runs not run) |

**What C5 changes.** It draws R4's sun disc (game ABI 16). Its first offscreen run failed: `sun_disc` had 528 wrong pixels, because the disc's pipeline was a triangle list instead of a strip, so one of its two triangles was missing. The lead fixed it in `36ff7c707`; the next run passed (`D:\VKN7\C5\off\c5b.log`, first run `c5.log`).

**M2 guard and omission audit.** Priority-1 dynamic meshes are still not drawn, but now log `NOT DRAWN dynamic_forward` (or `dynamic_forward_pass`), which `score_v5.py` refuses (`694472c23`). The audit is `D:\VKN7\C5\OMISSION_AUDIT.md`, a source reading of C4: it found the missing sun disc (M1, fixed here) and M2 (guarded only), and left open M3 (sky and cloud mips), M4 (UI sampler bias and anisotropy), M5 (ReShade not run) and M6 (a HUD item declined by both bridges is dropped without a message).

**Runs on C5.** Every Vulkan, control and fault run is made again.

| R4 run | Rule |
|---|---|
| `r4-a` | one new run per viewpoint with the C5 exe |
| `r4-b`, `r4-sunless`, `r4-nograss` | the runs of exe `05045cd951a4` count **only if** every file in the new `r4-a`'s `dump` folder is byte-identical to the old `r4-b`'s. `score_v5.py` checks this itself and refuses otherwise |
| If they differ | that viewpoint gets all four R4 runs with the C5 exe |

The lead compared the old `r4-a` and `r4-b`: all 28 dump images are identical on `stock`, `torch`, `pond` and `sun`; `shots` differs in 5 files of frame 1004, so `shots` gets four new R4 runs. `fire` is compared first, under the same rule.

## Revision 10: build C4

Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026, on the lead's request. **Signed by the lead** (Claude Opus 5.6), 27 December 2026, before any C4 frame is scored. Made **after** Vulkan colour of `torch` and `shots` had been scored on C3.

**Unchanged:** limits, frames, classes, minimums, boxes, stages, planted faults and replays. The only change to `v5_r4_limits.json` is `release_module_sha256`.

| Frozen build | C3 (revision 9) | C4 (revision 10) |
|---|---|---|
| Source | `910d1acb9` | `01e25fb13` |
| `xrEngine.exe` | `05045cd951a4...` | the same file |
| `renderer_r5_vk.dll` | `9f62c29d3e2fef6a488cf60448da1740d95e083a883993a2fecd136b907f92fd` | `16f432785df6b0057dc7f31c0ba97df8f7e8afcc637aa22d3cbdd9fd9dc6364e` |

**The C3 `torch` failure** (`D:\VKN7\v5final\scores\torch.json`; `torch-r4.json`, the R4 gate, passed). Ten gates failed, all in the `effects` class (limit 0.02 bad); every other class passed, and so did the Vulkan repeat.

| Stage | Frame 800, bad of 325 px | Frame 1200, bad of 133 px | Both frames, bad of 458 px |
|---|---|---|---|
| encoded | 23 (0.07077) | 0 | 23 (0.05022) |
| toned | 36 (0.11077) | 0 | 36 (0.07860) |
| combined | 33 (0.10154) | 0 | 33 (0.07205) |
| output | 33 (0.10154) | 0 | 33 (0.07205) |
| presented | 33 (0.10154) | 0 | 33 (0.07205) |

**Likely cause, not proven when this was signed.** All 23 bad pixels of the encoded stage are at the distant campfire (x 1381-1396, y 619-638) and look like neighbouring pixels swapped by one, which is what a small difference in the heat distortion mask does. R4 gives every main sampler the `r__tf_mipbias` value (-0.5 in these runs). The C3 module did not give it to the distortion sampler of the particle pass, two samplers of the transparent pass and the blue noise sampler of the water pass. The omission is a defect whether or not it explains `torch`; the C4 `torch` run decides that. If `effects` fails again, the cause is still open and the limit stays. Fixed in `01e25fb13` (diff `D:\VKN7\C4\C4.diff`, accepted by the lead).

**`shots` on C3, for information. It does not count.** Scored before C4 with 0 failures and without the `control` and `no_particles` runs, so the report says `incomplete` (`D:\VKN7\v5final\info-superseded\shots-SUPERSEDED-C3-info.json`; its R4 gate is `shots-r4.json` beside it). `shots` is scored again on C4.

**R4 runs.** The exe, replays, ltx and save are those of revision 9, and R4 runs load no module, so the R4 runs made for C3 stay valid. Vulkan runs made with the C3 module do not count: the scorer refuses their module hash.

## Third amendment: a second fire frame

Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026, on the lead's ruling. **Signed by the lead** (Claude Opus 5.6), 27 December 2026, before `fire` is scored. Made **after** the R4 result on the signed frame had been seen. No Vulkan colour of `fire` has been read.

**What was seen.** `score_v5.py --r4-only` on `fire` (frame 490, exe `05045cd951a4`, `D:\VKN7\v5final`) failed with 250 `fire_effects` pixels against the signed minimum of 400 (`D:\VKN7\v5final\scores\fire-r4.json`). `local_lit` met its minimum (400 of 300). The scouting run on an earlier exe had 474.

**Ruling.** One R4 scouting run (C3 exe, `fire-r9.imr`), dumps at play 400 to 510 in steps of 10; 510 is the last frame the 30-frame margin allows. Selection fixed beforehand: add the frame with the most `fire_effects` pixels in the signed box; if 490 plus that frame is still under 400, the second as well; if three frames are not enough, stop. A chosen frame whose R4 picture does not show the fire inside the box is out, and the next largest is taken.

**Scouting table** (`D:\VKN7\o\fire-scout\fire-r4-a`, exit 0, `fire_effects` pixels in the box):

| Play | 400 | 410 | 420 | 430 | 440 | 450 | 460 | 470 | 480 | 490 | 500 | 510 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Pixels | 356 | 443 | 349 | 321 | 199 | 292 | 347 | 218 | 162 | 250 | 228 | 78 |

**Result: frame 410 is added** (443; with 490 that is 693). Its R4 picture shows the campfire and its flames inside the box. The lead checked the picture, and the diagnostic runs (`D:\VKN7\o\framediag-w\fire-*`): on 410 and 490, R4 and Vulkan have the same 21 particle entries, none empty, with equal live counts and data hashes. So `fire` needs no `r4_empty_entries` table.

| Item | Rule |
|---|---|
| Changed | `viewpoints.fire.frames`: `[410, 490]`. Nothing else: classes, minimums, box, stages, limits, faults and the replay are as signed |
| Runs | a new fire set with both frames: `r4-a`, `r4-b`, `r4-sunless`, `r4-nograss`, `vk`, `vk-b`, then `control` and `no_particles` |
| Old runs | the one-frame fire runs in `D:\VKN7\v5final` stay as evidence, superseded, their colour unread |

## Second amendment: R4 entries that draw nothing

Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026, on the lead's decision. **Signed by the lead** (Claude Opus 5.6), 27 December 2026. Made **after** the draw counts had been seen, like the lens amendment. No Vulkan colour has been scored.

| Item | Rule |
|---|---|
| What is taken out | R4 entries that draw nothing (no live particles, or not a sprite effect), before the comparison. What remains must be equal for every kind |
| How many | a fixed table per viewpoint, scored frame and kind, measured on R4 only by the diagnostic run and committed before scoring |
| Guard | R4's raw counts in `r4-a` and `r4-b` must equal the raw counts of that measurement, so the table cannot hide a change |
| Where | `v5_r4_limits.json`, `viewpoints.<view>.r4_empty_entries`: `{"<frame>": {"raw": {<nine kinds>}, "empty": {<nine kinds>}}}` |
| Views | `pond` and `shots`. `score_v5.py` refuses either while it is `null`. The other views have no table and their counts are compared as before |

The module's counts are not changed. The lens rule applies as before, on top of this one. Only the draw count rule changes; the pixel, tile and weapon gates are as signed.

**"Draws nothing"** is the same test on both sides (lines at the diagnostic commit below): a particle effect with no live particle, or one that is not a sprite effect.

| Side | Source |
|---|---|
| R4 | `CParticleEffect::Render`, `ogsr_engine/Layers/xrRender/ParticleEffect.cpp:539-541`: draws only if `p_cnt > 0` and the definition has `dfSprite` |
| Vulkan | `considerParticle`, `ogsr_engine/Layers/xrRenderPC_R4/level_particle_bridge.h:214` and `:221`: returns on `count == 0` and on a definition without `dfSprite` |

**The counts that had been seen before this rule was written** (C3 table runs, `D:\VKN7\v5c3\{pond,shots}-{r4-a,vk}`, exe `05045cd951a4`; R4 with the lens entries **not** removed):

| Viewpoint, frame | forward R4 / Vulkan | particles R4 / Vulkan | distortion R4 / Vulkan | `distort_lens` |
|---|---|---|---|---|
| pond 900 | 6 / 6 | 12 / 9 | 2 / 1 | 1 |
| pond 1100 | 6 / 6 | 12 / 9 | 2 / 1 | 1 |
| shots 998 | 26 / 21 | 15 / 14 | 5 / 4 | 1 |
| shots 1004 | 31 / 26 | 20 / 18 | 7 / 6 | 1 |

**Not the same entry twice.** A lens entry is recognised by its pixel shader name (`pipdlssg::scopeLens`), and a particle's shader comes from its definition, so the source does not rule out a particle that is also a lens entry. `score_v5.py` therefore refuses a frame where `hud` or `distortion` has both lens entries and empty entries (`test_score_v5_empty.py`).

**Diagnostic measurement.** Exe `D:\VKN7\V5r\framediag-out\bin-w\xrEngine.exe` (SHA-256 `95b589f549fc7b9662ae0395e784d9bfba11664d8466bc115075f9635d17f3d2`), framediag commit `8a5e9fe98`, run folders `D:\VKN7\o\particles\{pond,shots}-{r4-a,vk}`.

**Table filled** from that measurement, from the output of `python -B D:\VKN7\diagw\compare_particles.py D:\VKN7\o\particles` (PASS for `pond` and `shots`; exe and run folders above). `raw` keeps the scope lens entries, `empty` does not count them.

## Revision 9: shorter replays for fire, torch and shots

Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026, on the lead's decision. **Signed by the lead** (Claude Opus 5.6) with the freeze, 27 December 2026. Committed before any V5 scoring run and before any Vulkan colour is scored.

Each short replay is the signed file cut after the last scored play frame + 30. Every line before the cut is byte-identical to the signed file. Frames, classes, limits, faults and stages do not change; only the replay name, its hash and the expected play frame count do. `stock`, `pond` and `sun` are unchanged.

| Viewpoint | Signed replay (SHA-256) | Revision 9 replay (SHA-256) |
|---|---|---|
| `fire` | `renderer_research/level_action/cordon-hands.imr`, 2551 frames, `90a97de7300e906f45ee9556bdc6a660dd312432887e0eb91af8b062fc2d8466` | `v5/fire-r9.imr`, 541 frames, `a7bd06c19cdab0c4d40951b2e315555b966321fa5d2cecfe54f14827b1fc8c59` |
| `torch` | `vulkan_research/v5/torch-hold.imr`, 2551 frames, `4d0073d351d5aa9b7858f0eb303f07681b4e943fec8642cd643d3ee33daf7116` | `v5/torch-r9.imr`, 1231 frames, `ca0c3f7be725dd926d3a244d60e5376a84dbbb56581a4e65f892b91872f66773` |
| `shots` | `vulkan_research/v5/shots-v5.imr`, 1301 frames, `a00741794c91a43e34dbdcdc1633bcd44510fdfa1218c19ff0c9676a39106fdd` | `v5/shots-r9.imr`, 1035 frames, `027656f5a3dd5b3a0f98fa14a14e51054b624b15fa76182c71d71a149b10d341` |

| Viewpoint | Ending after the identical lines |
|---|---|
| `fire` | `quit`. The cut falls inside a 600 ms mouse move, which is kept whole with its `marker seg_end`: last scored + 50, not + 30 |
| `torch` | the 7200 ms walk wait shortened to 6700, `action forward up`, `marker seg_end`, `quit` |
| `shots` | the last 2900 ms wait shortened to 240, `quit` |

**Exact cut points of `fire` and `torch`, approved by the lead** (27 December 2026). Times are replay time, the sum of the `wait` and `mouse_smooth` durations; play frame = time / 10 ms.

| Viewpoint | Cut point | Reason |
|---|---|---|
| `fire` | 5400 ms, play 540 (last scored 490 + 50): after `mouse_smooth 99 -100 600` and the `marker seg_end` that follows it, then `quit` | scored + 30 is 5200 ms, inside that mouse move (4800 to 5400 ms). Shortening the move would change the camera motion of its frames, the scored frame 490 (4900 ms) among them, so it is kept whole |
| `torch` | 12300 ms, play 1230 (last scored 1200 + 30): 6700 ms into the 7200 ms walk wait, then `action forward up`, `marker seg_end`, `quit` | only a wait is shortened, so nothing before the cut changes. The key release and the segment end are the lines that follow the walk wait in the signed file, so the short replay releases the key and closes its segment as the signed one does |

**Proof, one R4 run per shortened viewpoint**, against the full-length run of the same exe (`D:\VKN7\v5c3\<view>-r4-a`): `compare_cut.py --viewpoint <view> --full <dir> --short <dir>` applies the R4 repeat limits to every stage and scored frame, and requires equal wind, camera and draw counts. Classes that need other runs (unlit, grass, trees, local_lit) are not gated by name, so exit 0 needs no bad pixel at all; exit 3 (some bad pixels, the computable classes pass) goes to the lead. If it passes, the short run is `r4-a` of the scored set. If it fails, that viewpoint keeps the full replay (its `$replays` entry in `Run-V5.ps1` and `PLAY_FRAMES` in `check_run.py` go back).

The full-length runs stay in the evidence: they show that nothing is refused after the scored frames.

`Run-V5.ps1` reuses a finished folder only if the exe, the module, the replay, the ltx and the save are those this run would use. The placement script of `pond` and `sun` is not compared there; the scorer compares it between runs.

## Preconditions of a run

Run conditions, not tolerances. A run that breaks one is refused and repeated.

| Precondition | Checked by |
|---|---|
| `g_actor_shadow` is off (the engine's default, and set off in the run ltx) | `Run-V5.ps1` refuses such an ltx before the launch; `check_run.py` (also called by the scorer) refuses a run whose log or `run.ltx` has it on |

`run.ltx` is the ltx the engine rewrote on exit. Run folders made before it was saved are checked by their log only.

## Known log line

`LEVELUI error incomplete_selection 0 of 3` is logged by the old N6 flat route at shutdown. It is not a UI capture failure: the UI is scored from `m\f<play>\main.display.presented.raw`. `check_run.py` accepts exactly this line and refuses any other `LEVELUI error`.

## Preconditions of a run

Run conditions, not tolerances. A run that breaks one is refused and repeated.

| Precondition | Checked by |
|---|---|
| `g_actor_shadow` is off (the engine's default, and set off in the run ltx) | `Run-V5.ps1` refuses such an ltx before the launch; `check_run.py` (also called by the scorer) refuses a run whose log or `run.ltx` has it on |

`run.ltx` is the ltx the engine rewrote on exit. Run folders made before it was saved are checked by their log only.

## Known log line

`LEVELUI error incomplete_selection 0 of 3` is logged by the old N6 flat route at shutdown. It is not a UI capture failure: the UI is scored from `m\f<play>\main.display.presented.raw`. `check_run.py` accepts exactly this line and refuses any other `LEVELUI error`.

## Runs, per viewpoint

| Run | What differs | Used for |
|---|---|---|
| `r4-a`, `r4-b` | nothing | reference and R4 repeat. **The repeat is gated first**; if it fails, or with `--r4-only`, no Vulkan colour is read |
| `r4-sunless` | ltx: `r2_sun_lumscale 0` | unlit class |
| `r4-nograss` | `-r4_no_grass` | grass class. All other runs have grass on |
| `vk`, `vk-b` | Vulkan with `OGSR_VK_WORLD_CAPTURE`, release DLL | score and byte-identical repeat |
| `control` | test DLL, no fault set; stock, pond, fire, shots, sun | every capture file byte-identical to `vk` |
| one per planted fault | `OGSR_VK_V5_FAULT=<name>`, or `OGSR_VK_NO_GRASS=1` | fault detection |

## Viewpoints and frames

A full picture is compared only from play frame 800, where the exposure has settled.

| Viewpoint | Replay, save | Frames | Required classes (pixels over all frames) |
|---|---|---|---|
| `stock` | `route/fixtures/cordon.imr`, `test.sav` | 800, 1769 | opaque, unlit, trees, grass, sky, weapon, ui: 20000 each |
| `torch` | `v5/torch-r9.imr` (revision 9), `test.sav` (M4 and torch stay on) | 800, 1200 | opaque, unlit, sky, weapon, local_lit, ui: 20000 each |
| `pond` | `v5/pond-v5.imr`, pond save | 900, 1100 | sky, water: 20000 each |
| `fire` | `v5/fire-r9.imr` (revision 9) | 410 (third amendment) and 490, encoded stage only, all classes | local_lit 300; fire_effects 400 |
| `shots` | `v5/shots-r9.imr` (revision 9; the first marks replay up to the cut), `test.sav` | 998, 1004 | effects 100000; weapon, sky, unlit, ui: 20000 each |
| `sun` | `v5/sun.imr`, `test.sav`, placement script | 900, 1100 | opaque, unlit, grass, sky, weapon, ui: 20000 each |

`sun` looks at the sun. The `bind_stalker.script` made by `place/make_place_script.py --yaw 85.2 --time 08:00 --weather default_np_clear3` advances the game clock to 08:00, sets that weather with the dynamic weather script stopped, and turns the actor. The scorer refuses runs whose script hashes differ (also on `pond`).

`shots` covers the frames after the player's own shooting. Its `effects` class is everything `render_forward` changes, not only the smoke (the draw counts include water and other transparent draws). Its R4 results are under Later scouting.

### Sizes that need a Vulkan run

`trees` and `local_lit` sizes need a Vulkan run. The order is:

1. `score_v5.py --r4-only` on the R4 runs first.
2. If a class is below its minimum, a frame **may be added**, chosen by class size only, before any Vulkan colour of the viewpoint is read.
3. A frame is never removed and a minimum is never lowered.

## Scouting results (R4 only)

`D:\VKN7\s`, exe `exe-extra` (`157c6bb1b579…`). The R4 repeat had no bad pixel on any stage, class or frame, except the one `marks` pixel of marks frame 992. No rain, volumetric light, fluid volume, faded portal or HUD sorted draw on any dumped frame; no `NOT DRAWN` line.

| Measure | Result |
|---|---|
| pond water | 846513 and 834109 px (900, 1100) |
| fire, frame 490 | effects in the box 474 px: the minimum is 400, not 500 |
| stock 800 / 1769 | sky 333615 / 0 px; effects 327 / 0 px |
| sun shafts off, lens flare off (stock, 800 to 1769, six frames) | 0 px changed at every stage |
| marks, first replay | 0 marks px on every frame but one (1 px, which also differs in the R4 repeat) |
| tracers, first replay | HUD pixels that are new against frame 850: about 4500, the same without shooting (4422 at 1200). Outside the HUD boxes about 50, the crosshair. No tracer was found |

**The marks viewpoint is dropped; runtime wallmarks are not covered.** The first replay shot into trees and a distant slope, then far down the road (read from the pictures): 0 marks px. A second replay shot into the road about 3 m ahead (`D:\VKN7\s3`): 11 px at frame 850 and 85 at 1200, 96 in all, below the 200 set beforehand. The R4 repeat differs on those pixels too (0.455 of them at 850, 0.106 to 0.247 at 1200, against a limit of 0.001). So the class, `no_runtime_marks` and the viewpoint are removed. The `wallmarks` draw count is not evidence of bullet marks: it counts the level's own decals (`mapWmark`). Archived dumps: `V:\BzExcluded\R5-Archive\Vulkan\N7-V5-scout-20261225`.

`trees` and `local_lit` sizes are unmeasured (see above). For torch frames 800 and 1200, whether `local_lit` reaches 20000 is unverified.

## Later scouting (R4 only)

`Run-V5Scout.ps1`, output in `D:\VKN7\s4` and `s5`, launched by the coordinator.

**`sun`: accepted on the first attempt** (`D:\VKN7\s4`), now in the limits file. R4 results, frames 900 and 1100:

| Measure | Result |
|---|---|
| sun shafts off, at `combined` | 2746270 and 2735408 px (31 and 27 at `encoded`) |
| lens flare off | 55298 and 55202 px at `combined`, 49688 and 49835 at `output` |
| weak bloom, at `combined` | 621371 and 624622 px |
| sun sprite: `post_combine2` against `post_pp` | a disc around the sun, about 128000 px |
| R4 repeat | at most 6e-5 bad |
| class sizes (900) | sky 898360, weapon 865985, unlit 1105277, grass 119417, rest of the geometry 697361, ui 170249 |

`r_lens_flare` switches the screen-space sun flare inside the final combine, not the gradient sprite, which is drawn after it. `no_sprite` therefore acts at `output`; the screen-space flare needs no `no_flare` fault: the gates catch it missing.

Measured by Claude Opus 5.6 (Vulkan lead), each R4 run without the effect against `r4-a`, frames 900 and 1100:

| Missing | Bad share (limit 2%) | Tiles over half bad (limit 0) |
|---|---|---|
| screen-space flare, `combined` | sky 4.01% and 3.96%; whole frame 1.5%, which alone would pass | 11 per frame |
| screen-space flare, `output` | 3.5% | 9 |
| sun shafts, `combined` | 74.5% and 74.2% of the frame | more than 660 |
| sun sprite | 3.5% of the frame, 10.5% of the sky | 32 |

The R4 repeat is clean.

**Bloom: `no_bloom` stays on `stock`.** The rule was set beforehand: below 1000 px of change at `combined` on stock, the fault moves to `sun`. R4 with weak bloom (`ssfx_bloom_1 (10, 1, 0, 0)`, `ssfx_bloom_2 (1, 0, 0, 0)`; SSFX bloom is on by default and `ssfx_bloom_use_presets` is 0 in the run ltx) against `r4-a`, on stock (`D:\VKN7\s4`):

| Frame | 800 | 1000 | 1200 | 1400 | 1600 | 1769 |
|---|---|---|---|---|---|---|
| px changed at `combined` | 501349 | 427841 | 385671 | 210132 | 66184 | 0 |

Nothing changes before `combined`. Sun shafts off and lens flare off change 0 px on all six frames, and the R4 repeat has no bad pixel.

**`shots`: every required size is met** (`D:\VKN7\s4`), frames 998 and 1004:

| Measure | Result |
|---|---|
| effects (minimum 100000) | 176807 and 227708 px |
| sky, weapon, unlit, ui (minimum 20000) | at least 455876, 828988, 1916488, 178336 px |
| grass, rest of the geometry | 51846 and 43896; 365421 and 364222 px |
| weak bloom, at `combined` (nothing earlier) | 777733 and 904336 px |
| R4 repeat | no bad pixel |
| particle draws | 15 and 20 |

No rain, volumetric light, fluid volume, faded portal, HUD sorted or HUD emissive draw, and no `NOT DRAWN` line.

**Runtime marks: closed, drawn, tested offscreen, not compared with R4.** The last attempt (`D:\VKN7\s5`, the build that seeds mark rotation in reference replay) put the actor 2 m from a wooden fence; a two-round burst fired and left visible bullet holes. The R4 repeat had no bad pixel, but the class was 0 px at frame 850 and 7 px at 1200, below the 200 set beforehand. The fence is very dark at that hour, so the holes (about 40 x 40 px) mostly change the picture by 6/255 or less: against `r__wallmark_ttl 1`, at `post_pp`, 590 px near the holes differ by more than 2/255 and 24 px by more than 6/255 at frame 1200. No further marks round (lead's rule); `no_runtime_marks` is not used.

## Stages

| Stage | R4 dump | Module dump, `m/f<play>/` | Format |
|---|---|---|---|
| encoded | `pre_tonemap/scene_color` | `main.scene.encoded.raw` | rgba16f |
| toned | `pre_aa/scene_color` | `main.display.toned.raw` (after tone map, before sun shafts) | rgba16f |
| combined | `post_combine2/display_color` | `main.display.combined.raw` (after the final combine, before sun sprite and flares) | rgba16f |
| output | `post_pp/base_color` (rgba8) | `main.display.output.raw` (after sprite and `phase_pp`, before UI) | bgra8 |
| presented | `pre_present/base_color` (rgba8) | `main.display.presented.raw` (after HUD and UI, before present) | bgra8 |
| exposure | `pre_tonemap/exposure` | `main.exposure.raw`: the scale written this frame | one r32f |

R4 also needs `pre_forward/scene_color` (rgba16f, just before `render_forward()`, only with r4dump). It is not compared as a stage; it defines the `effects` class.

`pre_present` holds the UI: in the V4 `final-stock-r4-a` run it differs from `post_pp` by more than 6/255 on 192151 pixels at play 800 (minimap, reticle, bars, ammo).

No N7 run has compared the module's UI with R4: V3a was captured without `-level_ui` ([N7_BATCHES](N7_BATCHES.md)). N6 compared it pixel for pixel on the earlier flat route ([N6, verified gameplay UI](N6.md#verified-gameplay-ui)). Hence the `presented` stage.

All module dumps are full size, tightly packed, no header. Every captured frame must log `R5VK collect capture play=<n> ... dropped_sections=0x0`, else the run is refused.

## Gates

| Gate | Limit |
|---|---|
| Bad pixel | a channel differs by more than 6/255, relative to the R4 value where that is above 1, or geometry on one side only |
| Bad share | frame, opaque, unlit, sky, water, weapon, local_lit, effects, fire_effects, ui: 0.02. Trees, grass: 0.05. Per stage, per class, per frame with at least 1000 pixels in the class (local_lit, effects, fire_effects, ui: any). ui is gated at `presented` only |
| Pooled | the same ratio and bias per stage and class over all frames together, small frames included (Vulkan and R4 repeat) |
| Bias | 2/255 per channel |
| R4 repeat | bad share 0.001 for every class and stage |
| Block | no 64x64 tile with more than half its pixels bad, at any stage |
| Exposure | within 1% of R4; R4 repeat within 0.2% |
| Weapon coverage | pixels with depth <= 0.02 on one side only: at most 0.1% of R4's weapon pixels |
| Vulkan repeat | every capture file of the frame identical |
| Exit code | every run, R4 and Vulkan, has `exit.txt` holding `0`; else refused |
| Nothing left out | a run whose `game.log` has a line containing `NOT DRAWN` is refused. One exception: `NOT DRAWN scope play=<n>` counts only if `n` is a scored frame |
| Module | `hashes.json` records `renderer_r5_vk.dll`. `vk`, `vk-b` and the `no_grass` run have `release_module_sha256` of the limits file (set at approval; empty refuses). Control and the other fault runs share one other hash |
| Draw counts | per scored frame, equal in `r4-a`, `r4-b`, `vk` and `vk-b` for every kind, after the logged scope lens entries (below) and the measured entries that draw nothing (second amendment) are taken out of the R4 counts |

| Class | Source |
|---|---|
| sky | R4 position z = 0 |
| weapon | R4 depth <= 0.02 |
| grass | depth differs between `r4-a` and `r4-nograss` |
| trees | tree object IDs of the Vulkan run |
| unlit | `r4-sunless` leaves the encoded colour unchanged (1/256) |
| opaque | the other geometry |
| water | logged water draws of `level.geom` that pass R4 depth (`--level`, `--draw-logs`) |
| local_lit | `v4_local_lit.py` |
| effects | R4 `pre_tonemap` differs from R4 `pre_forward` by more than 6/255 (same relative rule). Overlaps other classes |
| fire_effects | effects inside the box [1330,1730) x [360,560) |
| ui | R4 `pre_present` differs from R4 `post_pp` by more than 6/255 |

## Effect coverage

**Scope lens entries (amendment above).** Both sides log them on a line of their own, once per dumped or captured play frame, main view only, always written, zeros included:

```
R4DUMP lens play=<n> hud_lens=<n> distort_lens=<n>
R5VK lens play=<n> hud_lens=<n> distort_lens=<n>
```

R4 gives the lens entries among its `hud` and `distortion` counts, the module the ones it skips. Unless there is exactly one such line per scored frame and run, the run is refused (made stricter after signing, 26 December 2026).

| Check, per scored frame and run | Rule |
|---|---|
| lens entries | `hud_lens` and `distort_lens` equal `r4-a`'s on every run, Vulkan included |
| the nine kinds | equal to `r4-a` after `hud_lens` is taken from `hud` and `distort_lens` from `distortion` on the R4 side; the module's counts already leave the lens out |

The counts seen before the amendment (`shots`, frames 998 and 1004):

| Kind | R4 | Vulkan |
|---|---|---|
| hud | 10, 10 | 9, 9 |
| distortion | 5, 7 | 4, 6 |
| forward | 26, 31 | 21, 26 |
| particles | 15, 20 | 14, 18 |
| emissive | 7, 8 | 6, 8 |
| transparent | 14, 14 | 14, 15 |

One lens entry each in `hud` and `distortion` would explain those two rows only. **The amendment does not excuse the other four**: they must still be equal.

Each side logs one line per scored frame, R4 from its own render lists, the module from what it received and drew:

```
R4DUMP drawcounts play=<n> forward=<n> wallmarks=<n> emissive=<n> particles=<n> transparent=<n> glass=<n> distortion=<n> water=<n> hud=<n>
R5VK drawcounts play=<n> (same nine keys)
```

A count is a main-view render-list entry, not a draw call (`r4_draw_counts.h`, `deb0348b6`). The module must count the same way:

| Kind | R4 entries |
|---|---|
| forward, water | the priority-1 graph `render_forward` draws; water by a pixel shader name starting `water` |
| transparent, glass, water, particles | `mapSorted` and `mapHUDSorted`, each entry in the first that fits: particle, glass (`model_distort4glass` vertex shader), water, else transparent |
| distortion | `mapDistort`; a particle or glass entry there also counts as that kind |
| emissive | `mapEmissive` and `mapHUDEmissive`; a particle also counts in particles |
| wallmarks | `mapWmark` only. The wallmark engine's static and skeleton marks (bullet marks) are not counted, so V5 does not cover their count |
| hud | `mapHUD`, `mapScopeHUD` and `mapHUDSorted` (the last also counts in its kind) |

A missing line refuses the run. A kind that is zero on all scored frames of a viewpoint is listed in `not_covered`; kinds in every viewpoint's list are reported to the lead as not covered by V5.

## Frame 490

The exposure has not settled, so only the encoded stage is compared, with every class gated.

V4 found 104 of 337 local_lit pixels bad here. The cause is read as R4 smoke, flame and glow around the fire about 56 m away, from images; it is not proven. V5 draws particles, so local_lit and fire_effects must pass. If they do not, it is treated as a light defect. A gate over the whole box could not fail for this: without particles 1.08% of its 80000 pixels were bad.

## Planted faults

In a test-only DLL. The release DLL must contain neither the switch name nor the fault names. The test build must log the switch as `Test switch OGSR_VK_V5_FAULT=<name>` and count it.

| Fault | Planted change | Stage | Viewpoint |
|---|---|---|---|
| `blend_linear` | forward and blended sections blend into the linear scene before the encode | encoded | stock |
| `encode_twice` | scene encoded twice | encoded | stock |
| `no_grass` | existing `OGSR_VK_NO_GRASS=1` | encoded | stock |
| `weapon_full_depth` | weapon drawn with depth range 0 to 1 | encoded | stock |
| `exposure_110` | exposure scale x 1.1 | toned | stock |
| `no_bloom` | SSFX bloom skipped | combined | stock |
| `no_shafts` | sun shafts skipped | combined | sun |
| `no_sprite` | sun sprite skipped | output | sun |
| `no_water` | water draws skipped | encoded | pond |
| `no_particles` | particles skipped | encoded | fire, shots |

A fault is detected when at its stage at least 200 pixels turn from good to bad, at least 20 times as many as turn the other way. All earlier stages must stay byte-identical to `vk`. A fault that cannot show is reported as not detected. The counts are summed over a viewpoint's frames: `no_bloom` on `stock` is carried by frame 800, where R4 with weak bloom changes 501349 px at `combined`; on frame 1769 it changes nothing.

A viewpoint without all its fault runs, or without its control run, is `incomplete`.

## Captures

`tools/vulkan_research/Run-V5.ps1` makes the scored runs, with the frames, faults and control run of `v5_r4_limits.json`. `-Stage r4` makes the references, `-Stage vk` the Vulkan runs; folders are `<OutRoot>\<viewpoint>-<run>` (default `D:\VKN7\v5`). Vulkan runs have `-level_ui` and `OGSR_VK_OUTPUT=<run>\ui`; the scorer allows that variable among the logged switches on Vulkan runs only. Everything that touches a play folder happens inside the shared test lock; `hashes.json` is taken just before the launch; DELA252, timeout 1800 s. The pond view runs in `D:\V5Q`, where the `bind_stalker` override exists only while its run holds the lock.

## Scorer

```
python score_v5.py --viewpoint stock --r4-a <o>\r4-a --r4-b <o>\r4-b --sunless <o>\r4-sunless --nograss <o>\r4-nograss \
    --vk <o>\vk --vk-b <o>\vk-b --control <o>\control --fault blend_linear=<o>\vk-blend_linear ... --out v5-stock.json
```

Exit: 0 passed, 1 gate failed, 2 refused, 3 incomplete. V5 needs exit 0 on every viewpoint in the limits file. Tests: `python -m unittest test_score_v5` (synthetic runs, including the pond water raster, local_lit and the scouting tool).

## Effects V5 does not cover

No draw-count kind is zero on all scored frames, so the scorer's `not_covered` list is expected to be empty. A non-zero count does not show that the draw is visible. These are not compared with R4:

| Effect | Why |
|---|---|
| sun shafts, sun flare and sprite on `stock` | switching them off changes nothing in R4 on the stock frames; covered by the `sun` viewpoint |
| bullet tracers | **not compared; checked in the owner's play session.** None was found in the marks scouting frames; the `new_overlay` class held HUD readouts and could not fail for a missing tracer, so it and `no_tracers` are removed |
| runtime wallmarks | drawn, tested offscreen, not compared: the R4 class stayed below the 200 px minimum in every attempt, see Scouting results and Later scouting |
| wallmark engine draw count | not in R4's `wallmarks` count |
| rain, volumetric lights, fluid volumes, faded portals | zero on every dumped frame |
| HUD emissive, HUD sorted | loading frame only (below) |

## HUD emissive and HUD sorted: not compared with R4

On the stock and torch replays both appear on one loading frame only (precache 57; device frame 28 in Vulkan, 30 in R4). No scored frame draws them, so V5 does not cover them.

| Draws | State |
|---|---|
| HUD emissive | drawn, tested offscreen (`offscreen/passes/emissive.cpp`, pass `emissive_hud`), not compared with R4 |
| HUD sorted | drawn since `674c10d23` (no longer refused), tested offscreen (`offscreen/passes/glass.cpp`), not compared with R4. HUD particles and lightmapped HUD sorted draws are still refused by name (`level_transparent_bridge.h`, at `f39871e81`) |

Comparing the loading frame was considered once and not done. R4 dumps and module captures are both selected by replay play number, which a loading frame does not have: it would take a second selection key in the R4 dump, the engine's capture view and the scorer, plus sunless and grass-off references for a frame whose view and exposure are not the replay's.

## State of the tools

| Item | State |
|---|---|
| R4 dumps and log lines (`pre_forward`, draw counts, volumetric, extra) | built; used by the scouting |
| Module dumps, module draw counts, `OGSR_VK_V5_FAULT` | built by worker C (not checked in this branch); `no_shafts` and `no_sprite` are used on `sun` |
| `Run-V5.ps1` | dry-run only by the author |
| `Run-V5Scout.ps1` additions (`shots`, `sun`, `marks` wall, weak bloom, placement script) | run by the coordinator |
| Owner's play session (N7_PLAN V5 row) | separate, not scored; includes bullet tracers |
| Temporal AA, live exposure before frame 800 | not judged |
