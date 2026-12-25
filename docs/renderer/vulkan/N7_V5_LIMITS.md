# N7 V5 acceptance criteria

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D.

**Status: proposed, revision 4** (lead's review of `097897184` and the additions after it). `tools/vulkan_research/v5_r4_limits.json` has no approver, so `score_v5.py` refuses to score. Nothing was scored or run on the GPU for this document. After the first scored Vulkan frame nothing is loosened.

V5 covers M3 effects and the M4 first-person weapon. The reference is ordinary R4 with the same executable, ltx, replay, save and wind.

## Runs, per viewpoint

| Run | What differs | Used for |
|---|---|---|
| `r4-a`, `r4-b` | nothing | reference and R4 repeat. **The repeat is gated first**; if it fails, or with `--r4-only`, no Vulkan colour is read |
| `r4-sunless` | ltx: `r2_sun_lumscale 0` | unlit class |
| `r4-nograss` | `-r4_no_grass` | grass class. All other runs have grass on |
| `r4-nomarks` | ltx: `r__wallmark_ttl 1`; marks viewpoint only | marks class |
| `vk`, `vk-b` | Vulkan with `OGSR_VK_WORLD_CAPTURE`, release DLL | score and byte-identical repeat |
| `control` | test DLL, no fault set; stock, pond, fire, marks | every capture file byte-identical to `vk` |
| one per planted fault | `OGSR_VK_V5_FAULT=<name>`, or `OGSR_VK_NO_GRASS=1` | fault detection |

## Viewpoints and frames

A full picture is compared only from play frame 800, where the exposure has settled.

| Viewpoint | Replay, save | Frames | Required classes (pixels over all frames) |
|---|---|---|---|
| `stock` | `route/fixtures/cordon.imr`, `test.sav` | 800, 1769 | opaque, unlit, trees, grass, sky, weapon, ui: 20000 each |
| `torch` | `v5/torch-hold.imr`, `test.sav` (M4 and torch stay on) | 800, 1200 | opaque, unlit, sky, weapon, local_lit, ui: 20000 each |
| `pond` | `v5/pond-v5.imr`, pond save | 900, 1100 | sky, water: 20000 each |
| `fire` | `level_action/cordon-hands.imr` | 490, encoded stage only, all classes | local_lit 300; fire_effects 500 |
| `marks` | `v5/marks-v5.imr`, `test.sav` | 850 (after the burst at the side of the street), 1001 (during the burst at the character, tracer), 1200 (after it) | marks 200, new_overlay 200 |

`torch-hold.imr`, `pond-v5.imr` and `marks-v5.imr` have not been played. Frames are fixed from the R4 scouting runs, before the first Vulkan score.

## Scouting (R4 only)

`tools/vulkan_research/Run-V5Scout.ps1 -Exe <R4 build>` plays the five viewpoints, then `scout_v5.py` prints class sizes, the R4 repeat, the draw counts and the pond water mask (`pond-water-f<n>.png`). It reports R4's `R4DUMP volumetric play=<n> lights=<n>` count for every candidate frame and lists the non-zero ones. It also reports rain and R4's `R4DUMP extra play=<n> faded_portals= hud_sorted= fluid_volumes=` per candidate frame, with totals over the dumped frames of each replay. Any rain, faded portal or volumetric light is listed in `flags`; the lead decides before a replay or rule changes. HUD emissive is reported apart from world emissive, next to HUD sorted. `drawcounts` holds their sum, so the split needs `hud_emissive=<n>` on the `extra` line (exe sha256 `6d49533bef7e…`, built, not run); without it it is known only where the sum is zero. `-CountsOnly` with another `-OutRoot` replays `r4-a` alone for such a later pass. If no scored frame draws HUD emissive, one that does is proposed so that it is compared with R4. On marks it dumps 992 to 1007 during the second burst, writes `marks-overlay-f<n>.png` to pick the tracer frame (1001 is provisional), and adds an `r__wallmark_ttl 1` run. On stock it adds `r_sunshafts_mode st_opt_off` and `r_lens_flare off` runs. A frame used for `no_shafts` must show at least 1000 pixels changed by more than 6/255 at `combined`, and one used for `no_sprite` at `output`; otherwise another frame or view from these runs is proposed. `trees` and `local_lit` sizes need a Vulkan run and are not scouted.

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
| Bad share | frame, opaque, unlit, sky, water, weapon, local_lit, effects, fire_effects, marks, ui: 0.02. Trees, grass: 0.05. Per stage, per class, per frame with at least 1000 pixels in the class (local_lit, effects, fire_effects, marks, ui: any). ui is gated at `presented` only |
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
| Draw counts | per scored frame, equal in `r4-a`, `r4-b`, `vk` and `vk-b` for every kind (below) |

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
| marks | R4 `pre_tonemap` of the normal run differs from the `r4-nomarks` run by more than 6/255. Limit 0.02, any pixel count, every compared stage |
| ui | R4 `pre_present` differs from R4 `post_pp` by more than 6/255 |
| new_overlay | marks only: ui pixels that are not ui at frame 850. R4 draws tracers after `phase_pp` (with a 3D scope lens active, into `post_combine2` instead), so this holds them, with any HUD change. Limit 0.02, any pixel count, `presented` only |

## Effect coverage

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
| `no_shafts` | sun shafts skipped | combined | stock |
| `no_bloom` | SSFX bloom skipped | combined | stock |
| `no_sprite` | sun sprite and flares skipped | output | stock |
| `no_water` | water draws skipped | encoded | pond |
| `no_runtime_marks` | the wallmark engine's runtime marks skipped | encoded | marks |
| `no_tracers` | bullet tracers skipped | presented | marks |
| `no_particles` | particles skipped | encoded | fire |

A fault is detected when at its stage at least 200 pixels turn from good to bad, at least 20 times as many as turn the other way. All earlier stages must stay byte-identical to `vk`. `no_shafts` and `no_sprite` need a frame where R4 draws shafts and the sprite; whether the stock frames do is unverified, and a fault that cannot show is reported as not detected.

A viewpoint without all its fault runs, or without its control run, is `incomplete`.

## Captures

`tools/vulkan_research/Run-V5.ps1` makes the scored runs, with the frames, faults and control run of `v5_r4_limits.json`. `-Stage r4` makes the references, `-Stage vk` the Vulkan runs; folders are `<OutRoot>\<viewpoint>-<run>` (default `D:\VKN7\v5`). Everything that touches a play folder happens inside the shared test lock; `hashes.json` is taken just before the launch; DELA252, timeout 1800 s. The pond view runs in `D:\V5Q`, where the `bind_stalker` override exists only while its run holds the lock.

## Scorer

```
python score_v5.py --viewpoint stock --r4-a <o>\r4-a --r4-b <o>\r4-b --sunless <o>\r4-sunless --nograss <o>\r4-nograss \
    --vk <o>\vk --vk-b <o>\vk-b --control <o>\control --fault blend_linear=<o>\vk-blend_linear ... --out v5-stock.json
```

Exit: 0 passed, 1 gate failed, 2 refused, 3 incomplete. The marks viewpoint also takes `--nomarks <o>\r4-nomarks`. V5 needs exit 0 on all five viewpoints. Tests: `python -m unittest test_score_v5` (synthetic runs, including the pond water raster, local_lit and the scouting tool).

## HUD emissive and HUD sorted: not compared with R4

On the stock and torch replays both appear on one loading frame only (precache 57; device frame 28 in Vulkan, 30 in R4). No scored frame draws them, so V5 does not cover them.

| Draws | State |
|---|---|
| HUD emissive | drawn, tested offscreen (`offscreen/passes/emissive.cpp`, pass `emissive_hud`), not compared with R4 |
| HUD sorted | drawn since `674c10d23` (no longer refused), tested offscreen (`offscreen/passes/glass.cpp`), not compared with R4. HUD particles and lightmapped HUD sorted draws are still refused by name (`level_transparent_bridge.h`, at `f39871e81`) |

Comparing the loading frame was considered once and not done. R4 dumps and module captures are both selected by replay play number, which a loading frame does not have: it would take a second selection key in the R4 dump, the engine's capture view and the scorer, plus sunless and grass-off references for a frame whose view and exposure are not the replay's.

## Not covered here

| Item | State |
|---|---|
| `pre_forward` dump, R4 draw counts, `R4DUMP volumetric` and `R4DUMP extra` | built (`a5fb8f3e4`, exe sha256 `157c6bb1b579…`), no completed scouting run yet |
| Module dumps, module draw counts, `OGSR_VK_V5_FAULT` | do not exist yet (worker C) |
| `Run-V5.ps1` | dry-run only |
| Owner's play session (N7_PLAN V5 row) | separate, not scored |
| Temporal AA, live exposure before frame 800 | not judged |
