# OGSR-only Cordon bunker regression, 16 December 2026

By GPT-6.3 Astra (Codex). DeepSeek V4.1 Flash (OpenCode Go) traced the skipped shader variants.

Original engine revision `b9fd9943e` on `dx12-n7-interactive`. This is a main-view regression covering parts of [N0 through N7](../../DX12_NATIVE_PLAN.md#n0). See [both installation paths and renderer differences](N7_INSTALLATIONS.md). The [earlier GA evidence](N7_EFFECTS.md) remains separate. Use OGSR alone for ordinary tests and OGSR + GA for scope and PiP tests.

## Graphics settings and restart

The previous Recovery executable reproduced two independent black screens. Changing sun quality in gameplay triggered `shadow_stock_unpinned`. Starting with Extreme settings loaded only 662 textures and rejected `deffer_terrain_high_flat_d` at frame 29. Revision `ec14c2163` finishes the interactive terrain pass after binding all four detail maps and uses mesh depth for both receivers and casters. It restores the 666-texture inventory. Terrain parallax depth remains outside the preview.

The interactive path samples sun quality per view. The `N7SUN` log reports the filter size and flags for unsupported SSFX Shadows and SSS. Strict replay retains its pinned settings. If Windows reports no registered mouse at startup, the engine logs the condition and continues with the keyboard. All four settings runs exercised this input path.

Optimized x64 Release on OGSR alone, Cordon, RTX 3090, 3840 × 2160 with TAA selected and frame generation off. The D3D12 debug layer reported zero errors in each run.

| Test | Retired / presented | Warnings |
|---|---:|---:|
| Start on Extreme | 579 / 579 | 1,323 |
| Default to Extreme in gameplay with a video restart | 492 / 492 | 1,646 |
| Relaunch with the exact profile saved above | 570 / 570 | 1,683 |
| Sun filter sweep through 1, 8, 12, 20, 32 and 1 taps | 581 / 581 | 1,446 |

All 931 CPU tests passed. All 144 files from the equipped strict replay matched the Recovery build byte for byte. The tested executable SHA-256 is `14ba97b670f0bda761e7b2add76e1fca866e168072b95f2a1e844afc435a59c7`. The owner separately confirmed default settings. A report involving DLSS and DLAA alongside other changes remains unisolated.

## Findings and fixes

* The old native path rejected `deffer_base_bump_d-hq` before playback. The interactive path could omit that group. The new world mode binds base, bump, height and detail colour, applies classic parallax and modulates albedo and gloss without sampling detail normals. The measured non-tessellated `deffer_base_flat_d` and `deffer_base_aref_bump-hq` world variants also work in strict replay. The route exercised 32 mode-12 draws and four mode-10 draws.
* The priority-one pass now emits `base_lplanes` with source-alpha additive blending and `dumb/dumb` with the measured destination-preserving blend and depth writes off. The seven captures contain 14 vertex-lit, two light-plane and four destination-preserving draws. All 20 binary records agree with the live draw rows in order.
* On the original R4 repeats, 1,769 depth pixels differed at the stair sample. The nearest surfaces carried the grass material. Reference replay now waits for detail visibility to finish reading the previous camera and occlusion map before the next camera update. Interactive scheduling stays asynchronous. The new R4 pair matched all 28 G-buffer planes byte for byte.
* The OGSR-only catalog has 41 buffers and 70,026,386 geometry bytes. The original counts of 307 and 661 textures missed the terrain mask and four detail maps. The [lifetime checker](../../../tools/renderer_research/level_life/README.md) now requires 312 and 666 respectively. GA profiles keep separate limits.

## What passed on the original route

All hardware launches used separate shared T3 test leases through child exit and cleanup. Release x64, RTX 3090 (10de/2204), Windows driver 32.0.16.1742, 2560 × 1440 windowed, TAA, low sun quality, dry Cordon, frame generation off. The paired runs reused a warmed shader cache and restored the same prefetch seed. All four primary runs and the debug repeat produced identical route CSVs, including camera matrices, actor positions and timing.

| Comparison | Evidence | Scope |
|---|---|---|
| R4 against R4 | Seven matched pass inventories, 693 events and 18,588 backend draws per run. All 98 attachment checks passed the existing main-view tolerances at matching jitter phases. | Reference repeatability |
| R4 live control against N4 native | 516 view rows including startup. The seven sets of colour, D32, ID, issued and tree files match byte for byte. Material rows cover 395 entries. | Diagnostic static geometry, materials and foliage |
| R4 live control against N7 native | Across 22,094,303 surviving static pixels the ID and D32 words match exactly. At play 176 both select 205 draws in sector 23 with digest `238256865b635434`. | Only native IDs in the interval `0 < id < 0x40000000` |
| N7 Release against debug-layer repeat | All 255 live files at plays 5, 100, 176 and 250 match byte for byte. Both retired 544/544 presents. The complete seven-play run has 21 populated D24 sun maps with clear stencil bytes. | Reproducibility and map structure |
| N5 lifetime | Three loads each in normal and debug-layer runs, 3,046/3,046 and 2,612/2,612 retired. | OGSR atmosphere profile |
| N7 lifetime | Single-load check passed. A separate debug resize from 1440p to 720p and back retired 987/987. Interactive resize plus reload retired 730/730. | The interactive run had no sampled local-light evidence and is a smoke test only. |
| Interactive exterior | 601/601 presents retired, zero debug errors, no omission or rejection markers. | Free-running test with scripted placement and movement |

At plays 5 and 20 the natural green highlight at (1464, 0) rises from 1.0166015625 at Lit to 1.78515625 at Transparent. Bloom input and Scene preserve that FP16 value while the SDR byte is 255. The debug repeat confirmed play 5. Individually capping each later plane at 1 on private copies failed the offline check. The separate paired-view highlight validator still requires PiP.

The cold new-game smoke used a private intro-skip hook that delivered Escape to the active movie sequencer at device frame 125. At frame 150 the UI output already contained 3,589,409 nonblack pixels. Frames 200 and 277 remained visible and all 796 presents retired. The preview keeps the normal movie and the original weather script. The short transition following the movie is excluded from exterior checks.

## Ground detail follow-up

The original reduced R4 control and native N4 shared the same material loader. Both classified four OGSR terrain families as diagnostic and reused the base for every slot. The N7 deferred path then sampled the base colour alone. The upload hashes proved that the listed images arrived intact. They could not detect five omitted images. R4 repeatability compared the game to itself, and the original N7 static comparison checked IDs and depth. The actual R4 colour differences were collected only as diagnostics.

The loader now identifies the B_BmmD blender by class. The four Cordon materials use base 42, mask 307 and scale 144. The no-blend asphalt family repeats image 308. Sand, grass and asphalt use the four slots 309, 308, 310 and 311. The high-quality pass requires the terrain mask and matching detail scale. The distant flat pass keeps only the base colour.

The [bunker checker](../../../tools/renderer_research/n7_interactive/ogsr-pip/parity/check_bunker.py) now checks the actual R4 game G-buffer against N7 albedo. It gets terrain visual IDs from the R4 issue list and pinned OGSR material slots, verifies the N7 issue list and exact visible counts, and ignores alpha, which contains gloss. For each pair of horizontally adjacent ground pixels it measures whether any RGB channel changes by at least four 8-bit codes. To catch missing detail while allowing jitter, require R4 contrast above 50%, native contrast within five percentage points and at least 60% of ground pixels within five codes of R4 on all three channels. These regression thresholds are specific to this route. They do not certify full shading parity.

| Play | Ground pixels | R4 contrast | Repaired DX12 contrast | RGB within five codes |
|---|---:|---:|---:|---:|
| 100 | 1,302,809 | 64.90% | 63.94% | 65.47% |
| 125 | 1,730,549 | 68.57% | 67.73% | 78.02% |
| 176 | 2,086,270 | 68.60% | 67.67% | 80.22% |
| 250 | 1,461,981 | 65.22% | 64.18% | 81.97% |

The old run fails at play 100 with only 0.01% contrast. The repaired R4, N4 and N7 runs share the pinned route digest. All seven samples passed, and both native runs retired all 544 presents. The Extreme interactive check on the separate equipped save retired 317 presents with zero D3D12 errors and 1,411 warnings. Release executable SHA-256 was 732afcf6f5952fb88b9b76757741937c7c66e5484be6526f432721320e313b17. GA was not rerun for this ordinary gameplay test.

## Limits and further tests

* The inventory and exterior UI composites matched their reference bytes. The UI checker passed 14/15. The unarmed save uses the animated cursor and produced no `simple_color` reticle. Keep the reticle requirement for a suitable equipped save. Test a real click, pickup, equip, switch, moving NPC interaction and despawn before closing that gap. Profile NPC-facing frame time separately.
* This route places the player between landmarks, turns and walks with collision. It does not reproduce a continuous door interaction. Also repeat minimize and restore, sustained free traversal, first-person animation, and GA scope transitions on their respective profiles.
* The actual shaded R4 G-buffer uses TAA jitter. Native N7 uses an unjittered camera. On the original run at play 176, 3,465,729 pixels have geometry in both, 3,197,706 have depth within 0.001 and 454,776 have all four albedo bytes within five codes. These are diagnostics. Matching static IDs does not establish final colour, lighting, foliage or post-processing parity.
* The debug N7 replay logged zero errors and 1,224 warnings (913 ID 1328, 307 ID 820, four ID 680). The interactive exterior run logged 1,547 warnings. No message was suppressed. Recheck resource creation and depth bindings. Historical exhaustion tests, caster fault injection, full receiver and pass reconciliation, bloom filtering, HDR display and removal of remaining 11On12 services are outside this run.

## Reproduction

Use a disposable OGSR-only install with the original 14 archives, a compatible private starting-room `all.sav` and a fresh output directory per run. The [fixture directory](../../../tools/renderer_research/n7_interactive/ogsr-pip/parity) contains only the replay, the test script fragment and the offline checker with its tests. The preview needs none of these. Do not copy test inputs to a regular player profile.

1. Write `bunker.imr` with CRLF as `_appdata_/b.imr`. Insert one LF and the LF-normalized `bunker.lua` fragment without its trailing newline immediately after `function WeatherManager:update()` in the disposable `gamedata/scripts/level_weathers.script`. Preserve all original bytes. Restore the original after testing.
2. Run each renderer separately under `Invoke-AgentMutex.ps1 -WaitSeconds 600` from PowerShell 7. Check for running tests and conflicting processes inside the lock. Wait for exit and restore session settings before releasing it. Run builds and offline checks outside the lock. Use short absolute output paths. Save the xray log as `game.log` and the generated `*.route.csv` alongside the run's `l` dump folder.
3. Common arguments are `-ltx p.ltx -nodlssg -level_materials -level_surface -level_foliage -level_atmosphere -level_live_dir RUN/l -level_live_frames 5,20,65,100,125,176,250 -immersion_sim -immersion_reference -immersion_replay b.imr`. Add the renderer flags below and put `-start server(all/single/alife/load) client(localhost)` last. Use separate absolute paths in place of `RUN`.
4. For both R4 runs add `-r4 -level_catalog -level_live_control -r4_attach_dump_dir RUN/r -r4_attach_dump_frames 5,20,65,100,125,176,250 -r4_pass_inventory -r4_attach_dump_max_mb 3072`. For N4 add `-r5_native -level_live -level_live_no_import -dxdbg`. For N7 use `-r5_native -level_live -level_live_no_import -level_rigid -level_skin -level_light_inputs -level_hands -level_deferred -level_sun -level_fx -level_ui -level_ui_dir RUN/u -level_ui_frames 277,433`. The reference route has ten warm-up rows and 288 plays with device frame equal to play plus 257.
5. Run `py -3.11 -B check_bunker.py --r4 R4 --static N4 --native N7` in the fixture directory with NumPy and the three full run directories. The checker rejects a different route, swapped renderers and interactive fallback. It checks the static files, visible static pixels, issued forward records, vegetation lengths, sun depth structure, two main-view highlights and ground colour and contrast at four outdoor samples. Keep the actual R4 colour dumps under `RUN/r`. Run `py -3.11 -B -m unittest discover` in the same directory for the synthetic ground tests. Its sample counts and colours are pinned to this machine and save.
6. Independently run `level_live.py` with `--last 287 --require-lod --surface --foliage --atmosphere` and the seven samples. For R4 repeatability filter `attachments/cordon.json` to main and set the seven frames. Use only `main/` entries of [the original tolerances](../evidence/2026-12-13-n0-images.json) with `attachment_compare.py --require-full-gate --require-same-phase`. Check both R4 logs with `pass_inventory.py`. Keep the separate `level_ui.py` result, including the missing reticle.

### Private input fingerprints

SHA-256 in lowercase. For each file set, sort paths relative to the install root in Windows path order, use forward slashes and concatenate one UTF-8 line per file with its lowercase digest, two spaces, relative path and LF. Hash the resulting bytes.

| Input | SHA-256 |
|---|---|
| Original Release engine | `6fff80d58d7d312faf5c223eba9e3eed451fdd44ccfd4131a8a4dc101885d73b` |
| Original archives | `135f73f7ffb60ffe10820f014942d9ab4df57362ff8851d0d392130ca49bf65c` |
| 561 files under `gamedata/shaders` | `b604560fa5529166b0ea57cf3e4b2160de2f1dfbcc9a4f46166a91f9b7a732de` |
| Save | `0efb22eb6d401180b503e19435d2a99e568544844c112e9b8fb5b3df9fcf96dd` |
| Profile | `101dd50dbb0ec7f8dee1cb6121a136cb94b72ceffeec0a9686be893f927fc3ba` |
| Prefetch seed | `265a5108f212aee98c98f4cd9b0276a4b04cf3054d3589a1e0c2bd8120a6a00f` |
| Test weather script | `a43b541296e2cf72c41b2f90eb0d59b19d70584fac6e7e5b63cf37054ec8182e` |
| Replay | `d621cada816dab2117c671cd6dab0883222812a52f8140b685864afe31c00265` |
| Recorded route | `674fe2ebdf5113b35372358daaa754da9c043e57e3a60640d6929d7128e457a1` |

## OGSR first-person visibility follow-up

By GPT-6.3 Astra (Codex). This separate run uses a private equipped Cordon save. The original bunker save has no active item. The old interactive build omitted all four primary draws because it required a dedicated HUD pixel shader. This OGSR model uses ordinary flat and high-quality bump shaders, including a two-weight mesh. The renderer now validates the vertex shader suffix against the real layout and uses the ordinary material stages with first-person projection, near depth and zero camera translation.

On Extreme the original build reproduced all three omitted pairs. The repaired Release build completed 309 presents, with no omission reports, zero D3D12 errors and 1,144 debug warnings. The Default reference profile allowed a separate matched R4 and native depth comparison at 2560 × 1440. Both 281-frame runs produced identical route CSVs. The comparison uses R4 low 24-bit normalized depth below 0.02 and the native equipment ID range beginning at 0xf0000000. Every native near pixel belonged to that range.

| Play | Native draws | Native pixels | R4 near pixels | Intersection | Intersection over union |
|---|---:|---:|---:|---:|---:|
| 5, before selection | 0 | 0 | 0 | 0 | n/a |
| 120 | 4 | 443,515 | 443,325 | 443,114 | 99.86% |
| 225 | 4 | 456,867 | 457,259 | 456,681 | 99.83% |

This checks first-person coverage for one inventory item. Shaded colour, other assets, reticle coverage and GA scopes remain separate checks. The executable SHA-256 was `d3e13a5b7eb84e799ca8ff73448fcd179c8b4d083aface31987b3a6c1d5883e2`.

## Optional distortion on OGSR particles

The reported black screen started with `particle_stages_invalid` at frame 16936. The duplicate equipment report followed on the next frame. Switching alone on a copy of the Extreme quicksave completed 675 presents. Placing the stock anomaly effect three metres ahead of the camera after loading reproduced the same failure on the old build without changing the active slot. The original log did not record the effect name.

The loaded particle library contained four single-texture `particles\xadd` effects with a null distortion binding. They were `anomaly2\group_items\pe02`, `damage_fx\body_burn_01`, `damage_fx\body_burn_02` and `explosions\group_items\expl_mushroom_flash`. The [shader script](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/particles_xadd.s) uses the first texture for the sprite and the second for distortion. The interactive preview keeps the sprite, consumes the ordinal and logs `particle_distortion_unbound` for the omitted single null slot. Strict replay still rejects the missing binding.

For the regression, play each effect in the order above at 2.2 second intervals in a disposable OGSR-only session. Check that world presents continue after the fourth effect. The original stopped at frame 87. The repaired Release retired 506 of 506 presents. A separate Extreme run switching first-person items during the effects retired 450 of 450 with zero debug errors and 1,532 warnings. All 924 CPU tests passed. This checks rendering continuity and leaves the appearance of the omitted distortion unverified.

## Interactive recovery from rejected draws

With `-n7_interactive`, a bad material or unsupported draw can be omitted before the view reaches D3D12. Particles, wallmarks, forward surfaces including water, emissive meshes, sorted transparency and glass can reject individual draws. Rigid models, skinned models, hands and equipment can discard the last geometry entry if material binding fails. The geometry count, binding count and selection counters must prove that exactly one new entry is unpaired. The next view tries the content again.

If an optional list fails validation, the preview can drop that family for the current view and retry the same validator once. This covers the six groups of wallmarks, particles, forward surfaces, transparency including distortion meshes, vegetation and emissive meshes. Other families keep their data. The original header and generation must pass. Corrupt traversal state, mismatched counters, core scene failures and D3D12 errors can still stop rendering. Strict replay never uses this recovery.

When part of the image disappears, save the latest `Play/_appdata_/logs/xray_*.log` before restarting. Include the preset, location and action. `N7OMIT` records the frame, family, reason, shaders when available and a particle source when known. `invalid_effect_payload` means a whole optional list was cleared. Repeats log at powers of two with a bounded table, so counting log lines does not measure lost draws.

In a private Release build, force material binding failures every fourth frame from 112 through 168, append an invalid particle draw on frames 190 and 210, and reject particle image bindings every seventh frame after 190. The Extreme run logged rigid, skinned, equipment and particle omissions and both invalid lists. It retired 460 of 460 presents with zero D3D12 errors and 1,296 warnings. On the strict replay the same binary reported `LEVELIVE error test_model_unbound` at frame 112, with the last world present at 111 and no `N7OMIT`. The fault injection is private and excluded from the playable build.

The clean x64 Release (`47cbfec927270a692d14f8d20f663fba0a3cf7b3086f94a72e30cf56f6fb9c72`) retired 441 of 441 presents on Extreme at 2560 × 1440. Switching slots during the four effects produced only the expected `particle_distortion_unbound` omissions. The debug layer reported zero errors and 1,173 warnings. All 929 CPU tests passed.

The clean 281-frame strict replay matched the earlier equipped route CSV exactly. At plays 5, 120 and 225, 141 of 144 capture files were byte-identical, including every image. Only the three particle receipts differed. Each run's 94 draws matched its own log exactly. The [permitted additive group permutations](../../../tools/renderer_research/level_lighting/SPRITES.md) preserved order within groups, texture and vertex hashes, and quad counts. Sorted and distortion rows matched exactly.
