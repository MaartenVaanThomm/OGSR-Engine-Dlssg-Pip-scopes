# N7 V5 acceptance criteria

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D.

**Status: proposed.** `tools/vulkan_research/v5_r4_limits.json` has no approver, so `score_v5.py` refuses to score. Nothing was scored or run on the GPU for this document. After the first scored Vulkan frame nothing is loosened.

V5 covers M3 effects and the M4 first-person weapon. The reference is ordinary R4 with the same executable, ltx, replay, save and wind.

## Runs, per viewpoint

| Run | What differs | Used for |
|---|---|---|
| `r4-a`, `r4-b` | nothing | reference and R4 repeat. **The repeat is gated first**; if it fails, or with `--r4-only`, no Vulkan colour is read |
| `r4-sunless` | ltx: `r2_sun_lumscale 0` | unlit class |
| `r4-nograss` | `-r4_no_grass` | grass class. All other runs have grass on |
| `vk`, `vk-b` | Vulkan with `OGSR_VK_WORLD_CAPTURE` | score and byte-identical repeat |
| one per planted fault | `OGSR_VK_V5_FAULT=<name>`, or `OGSR_VK_NO_GRASS=1` | fault detection |

## Viewpoints and frames

A full picture is compared only from play frame 800, where the exposure has settled.

| Viewpoint | Replay, save | Frames | Required classes (pixels over all frames) |
|---|---|---|---|
| `stock` | `route/fixtures/cordon.imr`, `test.sav` | 800, 1769 | opaque, unlit, trees, grass, sky, weapon: 20000 each |
| `torch` | `v5/torch-hold.imr`, `test.sav` (M4 and torch stay on) | 800, 1200 | opaque, unlit, sky, weapon, local_lit: 20000 each |
| `pond` | `v5/pond-v5.imr`, pond save | 900, 1100 | sky, water: 20000 each |
| `fire` | `level_action/cordon-hands.imr` | 490, encoded stage only | local_lit 300; box [1330,1730) x [360,560) |

`torch-hold.imr` and `pond-v5.imr` have not been played. Whether their frames reach these class sizes is unverified.

## Stages

| Stage | R4 dump | Module dump, `m/f<play>/` | Format |
|---|---|---|---|
| encoded | `pre_tonemap/scene_color` | `main.scene.encoded.raw` | rgba16f |
| toned | `pre_aa/scene_color` | `main.display.toned.raw` (after tone map, before sun shafts) | rgba16f |
| combined | `post_combine2/display_color` | `main.display.combined.raw` (after the final combine, before sun sprite and flares) | rgba16f |
| output | `post_pp/base_color` (rgba8) | `main.display.output.raw` (after sprite and `phase_pp`, before UI) | bgra8 |
| exposure | `pre_tonemap/exposure` | `main.exposure.raw`: the scale written this frame | one r32f |

All module dumps are full size, tightly packed, no header. Every captured frame must log `R5VK collect capture play=<n> ... dropped_sections=0x0`, else the run is refused.

## Gates

| Gate | Limit |
|---|---|
| Bad pixel | a channel differs by more than 6/255, relative to the R4 value where that is above 1, or geometry on one side only |
| Bad share | frame, opaque, unlit, sky, water, weapon, local_lit, fire box: 0.02. Trees, grass: 0.05. Per stage, per class, per frame with at least 1000 pixels in the class (local_lit: any) |
| Bias | 2/255 per channel |
| R4 repeat | bad share 0.001 for every class and stage |
| Block | no 64x64 tile with more than half its pixels bad, at any stage |
| Exposure | within 1% of R4; R4 repeat within 0.2% |
| Weapon coverage | pixels with depth <= 0.02 on one side only: at most 0.1% of R4's weapon pixels |
| Vulkan repeat | every capture file of the frame identical |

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

## Fire patch (frame 490)

V4 found 104 of 337 local_lit pixels bad at this frame. The cause is read as R4 smoke, flame and glow around the fire about 56 m away, from images; it is not proven. V5 draws particles, so local_lit and the box must pass the gates above on the encoded stage. If they do not, it is treated as a light defect. The exposure has not settled at 490, so no later stage is compared.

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
| `no_particles` | particles skipped | encoded | fire |

A fault is detected when at its stage at least 200 pixels turn from good to bad, at least 20 times as many as turn the other way. All earlier stages must stay byte-identical to `vk`. `no_shafts` and `no_sprite` need a frame where R4 draws shafts and the sprite; whether the stock frames do is unverified, and a fault that cannot show is reported as not detected.

A viewpoint without all its fault runs is `incomplete`.

## Scorer

```
python score_v5.py --viewpoint stock --r4-a <o>\r4-a --r4-b <o>\r4-b --sunless <o>\r4-sunless --nograss <o>\r4-nograss \
    --vk <o>\vk --vk-b <o>\vk-b --fault blend_linear=<o>\vk-blend_linear ... --out v5-stock.json
```

Exit: 0 passed, 1 gate failed, 2 refused, 3 incomplete. V5 needs exit 0 on all four viewpoints. Tests: `python -m unittest test_score_v5` (synthetic runs; the pond water raster and local_lit are not covered by them).

## Not covered here

| Item | State |
|---|---|
| Module dumps and `OGSR_VK_V5_FAULT` | do not exist yet (engine side) |
| Capture launcher for these runs | not written |
| Owner's play session (N7_PLAN V5 row) | separate, not scored |
| Temporal AA, live exposure before frame 800 | not judged |
