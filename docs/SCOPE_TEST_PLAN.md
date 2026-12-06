# Scope test plan (human, in game)

For a person testing PiP scopes and the DLSS-G bridge by hand. Automated unit tests are separate (`tests\run_tests.cmd`, [BUILDING_AND_TESTING.md](BUILDING_AND_TESTING.md) section 5); this plan covers what they cannot: the rendered image, input feel and the bridge under real use. It is built from the "Not tested" list of the PR that introduced the review fixes.

## 1. Prepare

```powershell
pwsh tools\prepare_scope_test.ps1 -Launch -Save <savename>     # -Save optional; omit for the main menu
```

What it does: copies the built `bin_x64\xrEngine.exe/.pdb` and the repo shaders into the test install (pass `-Install <game folder>` or set `$env:OGSR_TEST_INSTALL`), clears the shader cache when shaders changed, forces `g_3d_scopes on` / `r_3dss_pip 1` / `r_3dss_pip_3d_body 1` / `r_3dss_pip_cfg 1` in `_appdata_\user_ogsr.ltx`, and writes `_appdata_\pip_test.ltx`. It stops if the game is running and warns if the exe is older than the engine sources. Build first: [BUILDING_AND_TESTING.md](BUILDING_AND_TESTING.md) section 1.

In game, open the console and run `cfg_load pip_test`. It sets the same options again and puts `wpn_ak74`, `wpn_addon_scope_pso` and `ammo_5.45x39_fmj` in the inventory (`g_god`, `g_unlimitedammo` on). Attach the PSO to the AK-74 by dragging it onto the weapon. Sections `wpn_ak74` and `wpn_addon_scope_pso` appear in the GA logs; the ammo section is the vanilla SoC name and is **unverified** in GA (a missing section is logged as `! Can't find section` and flagged by the log checker). More items: `-ExtraSpawn wpn_vintorez,...`.

Second install (SWR 1.5 + the 3D-scope pack, other weapon models on vanilla data): `pwsh tools\setup_swr_test.ps1`, see [BUILDING_AND_TESTING.md](BUILDING_AND_TESTING.md) section 6. Its scopes are fixed-zoom `s3dss.script` scopes, so it covers row 3; its PSO (`wpn_addon_scope`) and SUSAT (`wpn_addon_scope_susat`) lenses use `wpn_3dss_pso1` / `wpn_3dss_susat` textures, which may cover row 12 (unverified). `cfg_load pip_test` spawns every base weapon with a 3D lens, its scope and ammo. `-NoLensPack` gives plain SWR for checking the 2D fallback.

Why the settings are forced: with `g_3d_scopes` off the game shows the old 2D overlay and `r_3dss_pip` changes nothing, which cost a full test round once.

GA's configs are packed (`gamedata.sq_configs`, squashfs) and could not be listed, so other scope weapons are not catalogued here.

## 2. Scenarios

Tick each row; note the weapon, zoom step and what you saw. `A/B` = compare `r_3dss_pip 0` with `1`, or the old exe `bin_x64\xrEngine.orig.exe` with the new one, at the same spot.

| # | Scenario | Steps | Expected | Covers |
| :-- | :--- | :--- | :--- | :--- |
| 1 | PiP basic | Aim with the PSO at a distant, bright object. `r_3dss_pip 0` then `1`. | With 1: real second render in the glass, 3D scope body around it, glass grows as the weapon comes up. | PiP path |
| 2 | Optical zoom, GA | Scroll the wheel from lowest to highest zoom. | Image stays upright at every step; magnification really changes; reticle upright. | dynamic-zoom fix |
| 3 | Fixed-zoom scope | Needs a scope driven by `s3dss.script` (`scope_dynamic_zoom` unset). **Not available in GA**; needs another install/mod. | Behaves as before the change: engine zoom factor sets the FOV. | regression of #2's change |
| 4 | LOD and culling | Scoped and unscoped at the same spot: look at distant trees/buildings in the *main* view. | No wrong LOD or pop-in while scoped. | fix 5 (`calculate_static` removal) |
| 5 | Decals | Shoot a wall, then NPC/mutant, scoped and unscoped; wait 30 s. | Bullet holes and blood stay for the normal time while scoped; they do not fade about 11x faster. | fix 6 (wallmark aging) |
| 6 | Sky ghosting | With TAA/DLSS upscaling on, aim then sweep across clouds and sky. | No smearing/ghosting of the sky in the main view. | fix 7 (per-pass sky history) |
| 7 | Light planes | Look at lamp glow planes, laser dots, collimators, digital clocks, cobwebs. | They render normally: no missing, black or half-discarded planes. Only scope lenses use `3dss_lplanes.ps`. | fix 10 (`base_lplanes.ps` restored) |
| 8 | Reticle routing | Aim with the PSO; read the compile lines in the log. | Generic `3dss_reticle` is used (GA's PSO lens is not named `3dss_pso`), picture correct. | fix 12 |
| 9 | Per-weapon config | `r_3dss_pip_cfg_info`; `r_3dss_pip_cfg 0`, change `r_3dss_pip_lens_scale`, `r_3dss_pip_cfg_save`, `r_3dss_pip_cfg 1`, `r_3dss_pip_cfg_reload`. | Values stored under `[wpn_ak74]` in `pip_scopes.ltx`, within ranges, and applied after reload. | `pip_scopes.ltx` |
| 10 | Bridge stability | With the bridge active (default launch has `-forcedlssgbridge`): alt-tab out and back x3; switch resolution and window/fullscreen in Options; `r_dlssg off` then `r_dlssg 2x`. | No crash, hang or corrupt frame. A 5 s hang ends in a FATAL naming the cause (that is a bug, report the log). | fixes 1-3 |
| 11 | Pacing | `r_dlssg_log 1`, play 2 min, `r_dlssg_log 0`. | `dlssg_pacing.csv` in `_appdata_\logs`; `real_target` advances by about `period_ms`. | pacer |
| 12 | Eyecup and exit pupil | Needs a lens texture containing `susat` or `3dss_pso`. **Not available in GA.** `r_3dss_pip_pupil_info` prints coverage. | Eyecup grows with the glass; dark crescent when turning fast. | eyecup/pupil |
| 13 | Frame generation | RTX 40/50 only. Launch **without** `-forcedlssgbridge`, `r_dlssg 2x`. | Generated frames, no log errors; run the checker with `-ExpectFrameGen`. | the FG path itself |

Rows 3, 12 and 13 cannot be done on the current GA + RTX 3090 setup. Do rows 3 and 12 on the SWR install; row 13 stays open until an RTX 40/50 GPU is available.

## 3. After the run

```powershell
pwsh tools\check_scope_test_log.ps1                 # newest log of the default install
pwsh tools\check_scope_test_log.ps1 -ExpectFrameGen # on a GPU that should generate frames
```

It lists known problem lines (`FATAL`, `!![DLSS-G`, fence failures, ReShade wait timeouts, drain stuck, eyecup calibration failures, missing spawn sections) and shows which features were exercised. "No known problem lines" means only that those lines are absent; the image checks above are still yours. Exit code = number of failed checks.

Report back: scenario numbers with pass/fail, the weapon and zoom step for failures, a screenshot for anything visual, and the checker output.
