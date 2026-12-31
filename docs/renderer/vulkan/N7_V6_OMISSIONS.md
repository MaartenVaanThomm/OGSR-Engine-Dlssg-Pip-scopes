# N7 V6: notes on the outside omission review

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D.

IDs are those of the review (`OMISSIONS_ASTRA.md`, outside this repository). Companion to `N7_V6_LIMITS.md` and the V6 pass table. Nothing here changes a signed criterion.

## Water: no vanilla evidence (28 December 2026)

Vanilla Cordon has no water, so V6 has no vanilla water evidence. Water is backed by V5's pond on OGSR with GA and by the GA water check on the final V6 build. The other vanilla levels with water (Garbage, Agroprom, Dark Valley, Army Warehouses, Yantar) are untested.

## Named differences

| ID | Difference |
|---|---|
| S01 | Fixed in the deferred resolve. The frozen M1 resolve has no `N7_SELF_LIT` term (it draws no emissive) |
| S04 | Installs with mipmapped sky cubes get different ambient and reflections: native samples mip 0. Fix is N8, shared with DX12's M4. Log: `N7LIMIT env_cube_mips`, once per cube. The plain vanilla `#small` cubes have one mip |
| S10-S15, S17, S19, L01 | No work in N7. They are differences from R4, not matches |

## Lines added for silent omissions

Each makes `score_v5.py` refuse the run (any `NOT DRAWN` line). Logged once per distinct text.

| ID | Line (`R5VK collect NOT DRAWN ...`) | When |
|---|---|---|
| S05 | `spot_cookie_unshadowed` | A lit spot without shadows. Whiteness of its texture is not detected |
| S08 | `priority0_pass_static`, `priority0_pass_dynamic` | A priority-0 group in a pass above 0 |
| S09 | `forward_trees` | A priority-1 group with instanced trees |
| S22 | `local_soft_shadow` | Sun quality above low and a shadowed local light |
| L02 | `nonskeletal_leaf type=<visual type> <name>` | A dynamic opaque leaf that is no skeleton part |

## Filtering changed in play (S21)

R4 applies `r__tf_aniso` and `r__tf_mipbias` every frame. Vulkan keeps the sampler the level's textures were begun with, and logs `R5VK collect NOT DRAWN texture_filter_change aniso=<n> bias=<v>, level has <n> <v>; reload the level`. The frame is not refused.

Option test: in a Vulkan run, change `r__tf_aniso` (16 to 4) and then `r__tf_mipbias` (-0.5 to -1) during play; each change must log one such line. Not run.

## Refused or logged rows of the review that the V6 pass table does not list

| ID | What Vulkan leaves out or refuses |
|---|---|
| L02 | Non-skeletal dynamic leaves (line above) |
| L03 | HUD equipment parts outside the accepted set (`N7OMIT equipment`) |
| L04 | Unlisted model shader variants (`N7OMIT model`, `hands`) |
| L05 | Emissive pairs outside the accepted VS/PS and influence set |
| L06 | Sorted and distortion pairs outside the accepted families and weights |
| L07 | Particle effects with another stage, blend or depth layout |
| L08 | Interactive preview only: local lights past 80 volumes lose their shadows (`N7LIGHTBUDGET`) |
| L14 / S03 | Non-particle dynamic forward items and their later passes |
| L15 | Unsupported static wallmark entries |
| L16 | Unsupported forward visuals or shader families |
| L17 | Unknown UI shader (`VKUI NOT DRAWN`) |
| R03 | Local shadow maps with detail objects (`light_details_enabled`) |
| R04 | A third distinct shadowed light texture (`cookie_mismatch`) |
| R06 | A single-bone part under a hand mesh (`hands_single_bone_part`) |
| R07 | Priority-1 static group above pass 0 (`forward_later_pass_nonempty`) |
| R08 | Shadow caster above pass 0 (`shadow_later_pass_nonempty`) |
| R09 | Runtime wallmark with another slot shader or no image |
| R10 | Another tracer shader (`display_tracer_shader`) |
| R11 | Changed local shadow depth scale or bias (`depth_scale_unpinned`, `depth_bias_unpinned`) |

Strict comparison refuses near-terrain parallax. Interactive play uses ordinary terrain as described under R02.

## Not covered by the task

S18 (sky and cloud textures keep one level) and S20 (flat overlay sampler) are not addressed here. S16 (sun source) is absent from this branch's base and present in the C5 branch.

## C5 delta review (`C5_DELTA_REVIEW.md`, outside this repository)

| ID | State |
|---|---|
| C5-01, C5-02, C5-06, C5-08, C5-09 | Changed on this branch; offscreen cases not run |
| C5-04 | The S21 line covers the particle, transparent and water samplers too: they take the bias at texture begin |
| C5-03 | Named deviation: the disc is not clipped against the previous position image, so it can add over sky where R4 discards |
| C5-05 | N8 cleanup: `level_flare_bridge::detail::Access` downcasts a `CLensFlare` (undefined behaviour) |
| C5-07 | N8 cleanup: the flare image cache lives as long as the process |
| S-01 | Upstream bug for the owner: `CLensFlare::bRender` is not initialised (`xr_efflensflare.h:91`) |

C5-01, moon blend: tested offscreen only, not in the game; vanilla defines a moon but no weather uses it; mods may.

C5-02: with neither the sun texture nor R4's placeholder the disc or gradient is left out with `NOT DRAWN sun_disc_texture` / `sun_gradient_texture`; the session goes on.

S06, S07: the Vulkan route packs model normals, tangents and binormals to bytes as R4 does (`level_r4_pack.h`); a degenerate tangent pair is packed the same way, each vector by itself (a zero component reads -1/255). Whether this shrinks the torch scope highlight is not measured: the torch 1200 rerun decides, and the commit is dropped if it does not.

## Settings that could stop collection (pre-freeze review R01)

Sites that call `level_live_bridge::fail` or a `rejectRow` and can be reached from the console or the menu. In a replay all of them still refuse. In interactive play the Vulkan route draws with its own value and logs `R5VK collect NOT DRAWN <name>` once per change (`level_pin_setting.h`). The other sites depend on level assets, the command line or internal state, not on a setting.

| Setting | Site (token) | Interactive play | Log name |
|---|---|---|---|
| `r_3dss_pip_share_sun 1` | `level_shadow_bridge.h` (`shadow_share_sun_enabled`) | own cascades per view, as at 0 | `r_3dss_pip_share_sun` |
| `r2_sun_depth_near_scale`, `r2_sun_depth_far_scale` | `level_shadow_bridge.h` (`shadow_stock_unpinned`) | scale 1 | the setting |
| `r2_ls_depth_scale`, `r2_ls_depth_bias` | `level_local_bridge.h` (`depth_scale_unpinned`, `depth_bias_unpinned`) | pinned words | the setting |
| `r2_light_details on` | `level_local_bridge.h` (`light_details_enabled`) | no grass in lamp shadows | `r2_light_details` |
| `r_smap_2side off`, `r_smap_lights_2side on` | `level_local_bridge.h` (`culling_unpinned`); frame packer (`sun_two_sided_unset`) | sun maps two-sided, lamp maps one-sided | the setting |
| `ssfx_pom_refine on` | `level_collect_dsgraph.cpp` (`static_gloss_bind_failed`) | parallax without the refine pass | `ssfx_pom_refine` |
| `ssfx_pom` sample count below 1 or range 0 | same | 1 | `ssfx_pom_samples`, `ssfx_pom_range` |
| `ssfx_grass_interactive` with a fractional count | `level_meadow_bridge.h` (`meadow_grass_rejected`, `setup_count`) | rounded up, as R4's loop counts | `ssfx_grass_interactive` |
| `rs_detail off` | same (`details_disabled`) | no grass, as R4 | none: nothing is left out |
| shadow map sizes | `shadow_smapsize_unpinned`, `smapsize_unpinned` | every menu size is accepted already | none |
| `r2_sun_quality`, `ssfx_shadows`, `ssfx_sss` | `shadow_stock_unpinned` | accepted already (`N7SUN` line) | none |
| `r_alphatest_threshold`, `ssfx_florafixes_1`, `ssfx_florafixes_2`, `ssfx_lightsetup_1`, `r2_parallax_h`, wallmark shifts | range checks | the console range is within the check | none |

## Dropped views in interactive play (pre-freeze review R02)

| Case | Interactive play |
|---|---|
| `ssfx_height_fog off` | drawn with height fog, `NOT DRAWN height_fog_off` |
| `r_terrain_parallax_enable on` | Interactive Vulkan keeps the world visible using ordinary terrain, including on load. The setting is retained and logged as `NOT DRAWN terrain_parallax`. Drawing the effect remains VF-4 for N8. R4 and strict comparison keep the original shader selection. |
| high terrain unexpectedly present | The safety check still refuses an unsupported pass before the shadow walk. In candidate `0c7ba03a9`, switching off and reloading restored the world. |
| any dropped view | the game UI is presented over black, so the setting can be undone; one failure row per change |

R04: interactive play draws a third distinct shadowed spot texture with the first and logs `NOT DRAWN local_light_cookie` once; a replay refuses (`cookie_mismatch`). N8 list: more than two cookie textures per view.

## Named, not fixed (pre-freeze review section B)

All on the N8 list.

| ID | Difference |
|---|---|
| R06, R07 | Sky samples level 0 of its cubes, and ambient and rough reflections use the sharpest environment level. R4 picks mips. Shared with DX12. By the DDS headers vanilla 512 px sky cubes have one level, so no effect on vanilla |
| R09 | Hands and equipment are recorded as two groups, so at exactly equal depth the later group wins, not the later item of R4's one HUD map |
| R12 | Weather image identity hashes level 0 only: two images with the same name, shape, level 0 and level count but different lower levels share one upload |

N8 list also: the module's own 256 MiB weather image budget (`deferred_weather.cpp:62`) with very large mod skies.

## Limits of the pre-freeze test cases

| Case | Not covered |
|---|---|
| T02 (`weather_mips`) | Sky cube levels below 0 are not observable: the sky samples level 0 only (R06) |
| T05 (`test_vk_hud_weapons.cpp`) | `slideWindow`, `windowValid` and the packer core are tested; reading `CSkeletonX_PM`'s table and the `vertBoned2W` fields is engine-typed code that no test compiles |
| Release of a view's CPU stream | The test clears a local stream; no test reaches the backend's release sites |
| Shadow edge clamp | The write-back of the clamped edge is covered by reading only |
| Scope-list routing | Covered by reading only |

Accepted as they are (final V6 review): item D (cookie logging) and the menu part of item F.

## `seqRender` clients the Vulkan UI path does not draw (28 December 2026)

Written by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C. Not needed for N7 (lead's ruling). The `intro_logo` row is a named M4 gap; this tree has no M4 gap list file.

| Client | What R4 shows and Vulkan does not |
|---|---|
| `CStats::OnRender` | sound-debug shapes only; no player-facing FPS option (`rs_stats` only drives `CStats::Show`, which nothing calls in this tree) |
| `demo_record` help | the key help text of the free camera |
| `pip_bench` text | the scope bench's on-screen text (developer) |
| `intro_logo` videos | **M4 gap.** Opt-in via `-intro` (`GamePersistent.cpp:468`): Vulkan presents nothing before a menu or level, so the videos are not shown and nothing is logged, and the screen waits for Esc (the logo video never starts). From source, not run. Predates fix 2 |
| Start at the main menu, so New Game from the main menu | **M4 gap, not covered.** The interactive Vulkan build cannot start at the main menu: `-vk_world` without `-start` or `-load` is refused (`ogsr_engine/Include/vk_startup_options.h:638`, `world diagnostic requires a Vulkan game save`), seen in the video smoke of 28 December 2026. The video smoke starts a new game with `-start .../new` instead. New Game from the menu of a running Vulkan game is unverified. No code change (lead's ruling) |

`CUIButtonHint` in the main menu is not drawn either: in R4 it runs before the menu, under the menu's full-screen background, and no vanilla menu button has a hint text.

## Freezes in play (28 December 2026)

Added by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, from the options run `D:\VKN7\o\v6-options\B1`. Named, not fixed here. The pool state was updated by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker E.

| What a player sees | Evidence | State |
|---|---|---|
| Images loaded again after leaving the view: a frame of up to 1.64 s when FOV goes 5 -> 140 | `B1` serial 354: 1.64 s frame, 198 light images uploaded, 16 ms of it copying | Cause confirmed (lead): light images already on the GPU in the model cache are uploaded again, one at a time, because `lightImages` keeps only the last rebuild's list per frame slot. A retained pool for this case is approved and built. Measured on the speed route (`cand-0d2bf18e2`): light images upload at setup (184) and on the first turn (12), 0 at later turns and zooms; longest 180-degree turn frame 47-71 ms |
| First use of light images | Earlier serial 83 in `A` and `B1` (1.60 s and 1.53 s, 178 images), serials 171 and 186 on the V5 install | The serial 83 burst did not recur on the vanilla Cordon start after the pool change. Both validation runs on `51a6b2fac` logged zero new light images at serial 83. See the 30 December measurements below. |

On 28 December, the archived `82766f120` A and B1 validation logs show 70 ms and 58 ms between world presents 82 and 83. Both had zero new light images at 83. B1 without validation had a peak HUD callback interval of 225.9 ms. These are measurements from older runs with incomplete checks, not acceptance results.

On 30 December, four short diagnostics without validation also had zero new light images at serial 83. The intervals at 83 were 24, 29 and 27 ms on `fa5f33bec` (short A, overwrite and quicksave) and 23 ms on `0c7ba03a9` (short A). Their largest observed in-play intervals were 61 ms after saving, 104 ms selecting the old preview, 47 ms on quicksave and 44 ms on save respectively. None of those intervals uploaded a light image. The pool had 77 images at the first level exit. Backblaze logged upload activity throughout. These are log timestamps after preplay, excluding menu pauses and loading transitions. They cannot establish display timing, cover the whole route or rule out stalls on first seeing other images. The failed reload on the older build is recorded separately.

### Cordon timing on 30 December 2026

GPT-6.3 Astra (Codex), unscored candidate `51a6b2fac`. The table gives the longest interval between HUD updates during play. It excludes loading and option restarts. A and B1 used the same commands and setting readbacks with and without validation. All four bunker runs recorded desktop input. The background game did not acquire the keyboard or mouse.

| Route | Plain | With validation |
|---|---:|---:|
| A, including play after both reloads | 164.581 ms | 303.512 ms |
| B1 | 229.016 ms | 249.868 ms |
| Trader to rookie village and road, 210 seconds with three quick turns | 369.786 ms | 535.097 ms with input, 593.421 ms without input |

The Tech Lead revised the disturbance rule after five A validation attempts. A complete run within 500 ms counts even with desktop activity. The first complete A result stands. The other four measured 246.942, 238.284, 206.376 and 228.446 ms. A disturbed overrun gets one repeat. An undisturbed overrun fails a capped run.

Only the plain walk had a 500 ms limit. Both validation walks exceeded it. They met their separate checks with zero validation errors or warnings, 2,575 of 2,575 and 2,666 of 2,666 frames presented, and clean exits. **Performance follow-up** — leaving the bunker took 370 ms in plain play. At the same spot the second validation run created 68 light images, 63 model images and 23 geometries together on frame 362.

## Lights on the held weapon (28 December 2026)

Added by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker E.

R4 can look up the held weapon's shadow through the wrong face of a six-face light, at a mirrored position (no w check), and falsely darkens some pixels; Vulkan uses the surface's own face and does not.

| | |
|---|---|
| Measured | `shots` 995 and 1005: 2.8 / 3.0% of the weapon. `lamp`: 0.7 to 0.8%. The share of weapon pixels that differ by more than 6/255 at `presented` between shipped R4 and R4 with one corrected line |
| Not shown | which tile or caster causes each pixel |
| The one-line correction | a measuring tool, not a general repair of R4 |
| Decision | the owner decided on 28 December 2026 to judge the weapon pixels of `shots` 995 and 1005 against R4 with that line |

## Screenshots and UI diagnostics (29 December 2026)

GPT-6.3 Astra (Codex). The Tech Lead accepted the F12 and debug command gaps. Save and reload were checked on 30 December. F12 and the two debug commands still need checks in play.

| Action | Interactive Vulkan behavior |
|---|---|
| Normal screenshot (F12 by default) | F12 writes one `NOT DRAWN screenshot` line and creates no image. Play continues. This gap is accepted for N7 only. |
| UI debug outlines (`show_wnd_rect`, `show_wnd_rect_all`) | The game writes one `NOT DRAWN window_rectangles` line and draws no outlines. These debug commands may remain unsupported after N7. |
| Save preview | Interactive Vulkan writes no picture for a save. It logs `NOT DRAWN save_thumbnail`. Saving, overwriting and loading must work with no picture. A successful overwrite must clear the old picture from disk and the menu. A failed save must keep it. |

**Required for N8** — Implement both F12 screenshots and save preview pictures in Vulkan. Check that F12 writes a readable picture while play continues and that the menu shows the correct picture for each saved game.

### Save path at `35538a708`

In `xrGame/console_commands.cpp:568–602`, both quicksave and named save send `M_SAVE_GAME` before requesting a picture. The server dispatches the packet through `xrGame/xrServer.cpp:436` and `xrGame/game_sv_single.cpp:215`. In `xrGame/alife_storage_manager.cpp`, lines 35–85 write and close the save and lines 129–180 open and validate it on load. Neither uses the picture.

The menu schedules the picture separately in `xrGame/MainMenu.cpp:468–487` and requests it on a later frame at lines 441–445. With the interactive V6 launch flags, `Layers/xrRenderPC_R4/vk_loading_renderer.h:212` calls `vk_flat::queueSave`. The branch at `Layers/xrRenderPC_R4/vk_flat_bridge.inl:1053–1059` logs the omission and returns success without reading back an image. A missing picture cannot block the save through this path. This revision can still leave an older picture on disk. The restart check must establish that an overwritten slot loads the new state and never shows the old picture.

### Save and reload on 30 December 2026

On `51a6b2fac` a failed write kept the old preview. A successful overwrite removed it from disk and the open menu. The new save loaded without a picture. After quickload, later captures showed the trader, then the world after a turn.

## Distant openings and held artefacts (30 December 2026)

GPT-6.3 Astra (Codex). When you stand inside and look out, distant openings can lack their flat cover. Outdoors no room is missing because of this effect. The `faded_portals` count can carry over from the last indoor view. In both validation walks only 12 counted frames were inside at the bunker exit. The other 2,198 and 2,292 were in the outdoor sector. The largest sector bypasses traversal and submits every sector (`r4_R_render.cpp:128–173`). R4 clears the fade list after drawing it. Vulkan reads its length without consuming it.

**Vulkan N8** — clear stale counts and draw the covers. Budget estimate of 6–11 engineer hours plus rebuilds and several hours of tests for both. Collect current triangles, validate the frame layout and draw with depth testing, fog and alpha between forward and sorted geometry. Repeat the walk and compare the exit and village pictures.

**Held artefact** — not tested, cannot occur in vanilla. Vanilla has no active artefact slot. The discarded test added one and crashed in `CArtefact::GetBriefInfo`. Investigate that game-code case separately if a mod enables a slot.

## Level unload during a tutorial video (28 December 2026)

Added by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D, after GPT-6.3 Astra's review. A level unload while a tutorial video plays leaves a frozen picture until the video's sound ends.

## Scope: Cordon only (28 December 2026)

Added by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C. All V6 and N7 results are for Cordon (`l01_escape`). Other levels are not tested and not claimed. Story videos other than Cordon's intro (`intro_game`) are untested.
