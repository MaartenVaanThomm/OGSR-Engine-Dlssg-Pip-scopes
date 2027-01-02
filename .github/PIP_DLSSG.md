# OGSR fork: PiP scopes and DLSS-G

Engine changes on top of OGSR main `034e05a` (Shadow of Chernobyl). They have been tested on one setup only: SoC 1.0006, an NVIDIA RTX GPU, and a 120 Hz display.

For modders: a step-by-step guide to adding PiP to a weapon is in [docs/MODDING.md](../docs/MODDING.md); the engine internals are in [docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md); build/test instructions in [docs/BUILDING_AND_TESTING.md](../docs/BUILDING_AND_TESTING.md).

## Files

| Part | Where |
| :--- | :--- |
| Engine | `ogsr_engine/` (47 files: renderer, DX11 device, game code) |
| PiP shaders | `Game/Resources_SoC_1.0006/gamedata/shaders/r3/` (`3dss*`, `pip_*.h`, `deffer_model_hud_bump.vs`, `deffer_model_hud_flat.vs`, `base_lplanes.ps`) |
| Scope parameters script | `Game/Resources_SoC_1.0006/gamedata/scripts/s3dss.script` |
| Per-weapon PiP settings (optional) | `Game/Resources_SoC_1.0006/gamedata/config/pip_scopes.ltx` |
| DLSS-G runtime | `nvngx_dlssg.dll` from the DLSS SDK (`3rd_party/Src/NVIDIA_DLSS`, fetched by `Update_Components.cmd`), placed next to the exe |

After updating shaders, clear `_appdata_\shaders_cache`.

## DLSS Frame Generation

The DX11 renderer presents through a D3D12 swap chain. DLSS-G (NGX) runs there, with a frame pacer that starts each engine frame just in time and samples mouse input late. ReShade (addon API) is optional; when present, its effects run once per presented frame. If the bridge cannot start, the engine falls back to the normal DX11 swap chain. The `-nodlssg` launch switch turns it off completely.

| Command | Default | Meaning |
| :--- | :--- | :--- |
| `r_dlssg` | `2x` | `off` / `2x` (`3x`, `4x` exist, but the pacer is built and tested for 2x) |
| `r_dlssg_fps` | 0 | Output frame rate target (the base frame rate is half of it); 0 = auto, about 97% of the monitor refresh rate (30 to 360) |
| `r_dlssg_latency_margin` | 2.0 | Pacer safety margin, ms |
| `r_dlssg_limit` | 0 | 1 = hard limit to `r_dlssg_fps` |
| `r_dlssg_log` | 0 | 1 = timing log in `$logs$\dlssg_pacing.csv`; needs `xr_log 2` or `-xr_log` |

## PiP scopes

When a weapon with a 3D scope is raised to the eye, the scene is rendered a second time through the lens at the scope's magnification. The main view keeps the normal FOV and the scope body stays real geometry.

A weapon gets PiP only when:
1. its HUD model has a 3D scope lens (shader `models_lense_scope`, as in Shader 3D Scopes);
2. its config has `3dss_enabled = true` and the `3d_*` lens parameters (read by `s3dss.script`);
3. `s3dss.script` is called every frame, for example in `actor_binder:update` of `bind_stalker.script`:
   `if s3dss then s3dss.update() end`;
4. `g_3d_scopes 1` and `r_3dss_pip 1` are set.

Scopes with script-driven dynamic zoom (`scope_dynamic_zoom = true`, as in OGSR GA, where the script keeps the current zoom in `s3ds_param_2.w` and the engine zoom factor stays 1.0) get a true optical zoom: the scope view is rendered at the base FOV divided by that zoom, and the lens shader skips its digital zoom and parallax. Other scopes use the engine zoom factor as before.

Shader routing in `3dss.s` goes by lens texture name: `susat` → `3dss_reticle_susat`; `3dss_pso` (PSO-1 family) → `3dss_reticle_pso`; any other lens (`g36`, `fn2000`, `ft2000`, `f2000`, `rpg`, `pgo`, `bino` and the rest) → `3dss_reticle`. The 3D eyecup (the scope's own eyecup growing with the glass) and the exit pupil shadow work only on lenses whose texture name contains `susat` or `3dss_pso`.

### Main commands

| Command | Default | Meaning |
| :--- | :--- | :--- |
| `r_3dss_pip` | 0 | 1 = true PiP |
| `r_3dss_pip_3d_body` | 1 | Real 3D scope body and weapon around the lens |
| `r_3dss_pip_res_scale` | 1.0 | Resolution scale of the scope view (0.35 to 1) |
| `r_3dss_pip_lens_scale` | 1.85 | Glass diameter scale (1 to 2.5) |
| `r_3dss_pip_scope_size` | 0.55 | Scope size on screen, used when `r_3dss_pip_hud_fov` is 0 |
| `r_3dss_pip_hud_fov` | 55 | Fixed HUD FOV while aiming through PiP (0 = size from `r_3dss_pip_scope_size`) |
| `r_3dss_pip_z_offset` | 0 | Weapon distance from the eye, m (-0.15 to 0.20) |
| `r_3dss_pip_zoom_sens` | 1 | Mouse slowdown while zoomed (1 = classic) |
| `r_3dss_pip_details` | 1 | Grass inside the scope |
| `r_3dss_pip_opt_details_cull` | 1 | Optimization; 0 = old behavior. Culls grass slots against the PiP scope frustum (0 to 1) |
| `r_3dss_pip_smaa` | 0 | SMAA on the scope view, used only with `r_3dss_pip_aa legacy` (see [Lens](#lens)) |
| `r_3dss_pip_scissor` | 1 | GPU scissor outside the lens |
| `r_3dss_pip_share_sun` / `_share_rain` | 0 | 1 = reuse the main view's sun shadows / rain map (faster, less exact) |
| `r_3dss_pip_opt_lens_bounds` | 1 | Optimization; 1 = PiP scissor and culling frustum from the projected scope-lens glass of any 3DSS scope, with or without the 3D eyecup (padded, wider in X for Specter reticles and around the glass for the exact chromatic-aberration spread when the scope uses it; the tight rect is clipped in screen space and expanded in render-target UV, so edge glass stays covered at small `r_3dss_pip_res_scale`; the CPU disc also covers the lens geometry-shader expansion, and lenses it cannot bound fall back; every lens-shader PiP sample is additionally clamped to the rendered rect in-shader on tight frames only, so thermal snap and thick-glass/tube taps outside the CPU footprint read edge pixels instead of stale ones, while formula frames, legacy lenses and cvar 0 sample exactly as before; upscaled render paths and `r_3dss_pip_scissor 0` stay on the formula path; non-planar or skinned-apart lenses, an unmatched eyecup calibration and changed lens sets fall back to the fixed formula unless fully aimed with optical zoom and the weapon, actor and HUD are still); 0 = old behavior |
| `r_3dss_pip_opt_combine_direct` | 1 | Optimization; 0 = old behavior. Renders the tonemapped scope image and PiP bullet tracers straight into the scope texture instead of copying them; used only on frames where `r_3dss_pip_opt_lens_bounds` took its tight path (0 to 1) |
| `r_3dss_pip_opt_skip_dead` | 1 | Optimization; 0 = old behavior. Skips the PiP bloom pass and the PiP depth copy when nothing reads them (0 to 1) |
| `r_3dss_pip_opt_mrt_trim` | 1 | Optimization; 0 = old behavior. Skips unused G-buffer targets (motion vectors, heat mask outside thermal modes) and their clears in the PiP pass (0 to 1) |
| `r_3dss_pip_opt_sun_frustum` | 1 | Optimization; 0 = old behavior. PiP sun cascades cull shadow casters from the tight lens view instead of the full PiP projection (only with `r_3dss_pip_share_sun 0`, 0 to 1) |
| `r_3dss_pip_opt_light_faces` | 1 | Optimization; 0 = old behavior. Skips shadowed point-light cube faces fully outside the PiP scope frustum before shadow-map packing (0 to 1) |
| `r_3dss_pip_opt_ads_crop` | 1 | Optimization for the Slop-Ray optics; 0 = a square of full screen height. Draws the glass and a reserve around it (0 to 1) |
| `r_3dss_pip_ads_margin` | 0.3 | That reserve, in glass radii on each side (0.1 to 1.5). Below 0.3 the edge can show while walking and turning |
| `r_3dss_pip_opt_ads_cull` | 1 | Optimization for the Slop-Ray optics; 0 = the whole view. Collects objects and sun shadow casters for the drawn area only (0 to 1) |
| `r_3dss_pip_lens_ramp` | 0.5 | Part of the raise-to-eye motion from which PiP starts and the glass grows |

### 3D eyecup

| Command | Default | Meaning |
| :--- | :--- | :--- |
| `r_3dss_pip_eyecup` | 1 | Real eyecup grows with the glass |
| `r_3dss_pip_eyecup_body` | 1 | How much of the glass scale the whole scope body gets |
| `r_3dss_pip_eyecup_flare` | 0.5 | Part of the eyecup height that flares out with the glass (0 to 1) |
| `r_3dss_pip_eyecup_fit`, `_radius`, `_depth` | 0 | Manual overrides of the automatic eyecup fit (0 = automatic) |

### Exit pupil shadow

| Command | Default | Meaning |
| :--- | :--- | :--- |
| `r_3dss_pip_pupil` | 1 | Strength (0 = off, the static PSO/SUSAT funnel returns) |
| `r_3dss_pip_pupil_deadzone` | 15 | Turn speed (deg/s) at which the shadow starts |
| `r_3dss_pip_pupil_full` | 250 | Turn speed (deg/s) giving 100% coverage |
| `r_3dss_pip_pupil_turn` | 1 | Turn sensitivity; negative = shadow on the opposite side |
| `r_3dss_pip_pupil_move` | 1 | Body movement sensitivity |
| `r_3dss_pip_pupil_move_deadzone` / `_move_full` | 0.6 / 6 | Head speed (m/s) where the shadow starts / reaches 100% |
| `r_3dss_pip_pupil_curve` | 1 | Coverage = intensity^curve |
| `r_3dss_pip_pupil_attack` | 0.03 | Rise time, s |
| `r_3dss_pip_pupil_time` | 0.45 | Recentering time, s |
| `r_3dss_pip_pupil_spring` | 0 | 1 = spring (overshoot to the other side) |
| `r_3dss_pip_pupil_soft` | 0.35 | Penumbra width |
| `r_3dss_pip_pupil_cap` | 1 | Maximum coverage |
| `r_3dss_pip_pupil_info` | | Prints current and peak coverage |

### Per-weapon settings

`pip_scopes.ltx`: section = weapon section, keys `lens_scale`, `body`, `z_offset`. The related commands are `r_3dss_pip_cfg 0/1`, `r_3dss_pip_cfg_info`, `r_3dss_pip_cfg_save` and `r_3dss_pip_cfg_reload`. The file header describes them.

### Shader options

`shaders/r3/pip_optics_config.h` holds the glass, dispersion, rim and funnel parameters, and can override `PIP_PUPIL_RINGS`, `PIP_PUPIL_RING_LIGHT` and `PIP_SCOPE_TRANSMISSION` (light transmission, 0.90 = 90%).

Custom reticle shaders that sample the PiP target (s_prev_frame) must route every such sample through pip_prev_sample() / pip_prev_sample0() from shaders/r3/pip_lens_clamp.h (declare smp_rtlinear with shader:dx10sampler in the .s file): on tight frames the pixels outside the rendered rect are stale, and only the helpers keep them clamped to the nearest rendered pixel with a clamp-addressed sampler. Without the helpers a custom shader relies on the wider CPU bounds alone.

## ImmersionMotion

ImmersionMotion applies damped spring motion to the camera and HUD weapon. With the Classic switches on (the default), [Aiming, stances and lens](#aiming-stances-and-lens) takes over much of the weapon motion; the values below are those of ImmersionMotion on its own. Hip-fire shots stay on the unswayed weapon ray. While aiming, the camera motion fades to `g_immersion_ads_keep` (always 0 with a 3D PiP scope), and the weapon keeps a reduced sway and roll: with a PiP scope roll ×0.34, rotation ×0.16, X/Y ×0.15 and Z ×0.22, limited to 1.4° yaw, 1.3° pitch, 5.2° roll and 4.5 mm (`ogsr_engine/xrGame/ImmersionMotion.cpp:1239-1242`, `:1381-1388`).

| Command | Type | Range | Default | Description | Source |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `g_immersion_motion` | Integer | 0 to 1 | 1 | Enables ImmersionMotion; 0 disables it. | `ogsr_engine/xrGame/console_commands.cpp:1899`; `ogsr_engine/xrGame/ImmersionMotion.cpp:30` |
| `g_immersion_weight_scale` | Integer | 0 to 1 | 1 | Enables weapon-mass scaling for weapon motion. | `ogsr_engine/xrGame/console_commands.cpp:1900`; `ogsr_engine/xrGame/ImmersionMotion.cpp:31` |
| `g_immersion_cam_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for camera movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1901`; `ogsr_engine/xrGame/ImmersionMotion.cpp:32` |
| `g_immersion_wpn_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for HUD weapon movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1902`; `ogsr_engine/xrGame/ImmersionMotion.cpp:33` |
| `g_immersion_wpn_roll` | Float | 0.0 to 2.5 | 1.0 | Scale for weapon roll motion and roll impulses. | `ogsr_engine/xrGame/console_commands.cpp:1903`; `ogsr_engine/xrGame/ImmersionMotion.cpp:34` |
| `g_immersion_wpn_stiffness` | Float | 0.4 to 2.5 | 1.0 | Stiffness multiplier for weapon springs. | `ogsr_engine/xrGame/console_commands.cpp:1904`; `ogsr_engine/xrGame/ImmersionMotion.cpp:35` |
| `g_immersion_wpn_damping` | Float | 0.5 to 1.8 | 1.0 | Damping multiplier for weapon springs. | `ogsr_engine/xrGame/console_commands.cpp:1905`; `ogsr_engine/xrGame/ImmersionMotion.cpp:36` |
| `g_immersion_cam_stiffness` | Float | 0.4 to 2.5 | 1.0 | Stiffness multiplier for camera springs. | `ogsr_engine/xrGame/console_commands.cpp:1906`; `ogsr_engine/xrGame/ImmersionMotion.cpp:37` |
| `g_immersion_ads_keep` | Float | 0.0 to 0.35 | 0.0 | Amount of camera motion retained in ADS; PiP ADS forces it to zero. | `ogsr_engine/xrGame/console_commands.cpp:1907`; `ogsr_engine/xrGame/ImmersionMotion.cpp:38` |
| `g_immersion_ads_wpn` | Integer | 0 to 1 | 1 | Enables weapon motion while aiming; 0 fades it to zero (rigid ADS). | `ogsr_engine/xrGame/console_commands.cpp:1955`; `ogsr_engine/xrGame/ImmersionMotion.cpp:39` |
| `g_immersion_ads_wpn_scale` | Float | 0.0 to 2.0 | 1.0 | Scale for weapon motion while aiming. | `ogsr_engine/xrGame/console_commands.cpp:1956`; `ogsr_engine/xrGame/ImmersionMotion.cpp:40` |

### Replay autotest commands

These drive the in-game replay tests in `tools/immersion_test/` (see its [README](../tools/immersion_test/README.md) and [CONTRACT.md](../tools/immersion_test/CONTRACT.md)).

| Command | Description | Source |
| :--- | :--- | :--- |
| `immersion_replay <file> [csv_out]` | Runs a `.imr` replay script and writes one CSV row per frame. Relative paths resolve against `_appdata_`. | `ogsr_engine/xrGame/ImmersionReplay.cpp:431` |
| `immersion_replay_stop` | Aborts a running replay and releases held actions. | `ogsr_engine/xrGame/ImmersionReplay.cpp:432` |
| `-immersion_replay <file>` (command line) | Arms a replay that starts once a level is loaded and the actor exists. Put `-start server(<save>/single/alife/load) client(localhost)` last. | `ogsr_engine/xrGame/ImmersionReplay.cpp:417` |
## Aiming, stances and lens

Section by Claude Opus 5.6

Hands, view and lens modelled on Slop-Ray's Classic follow: scoped, iron-sight and canted aim, hip, empty hands and a lowered (safe) stance. How it works and which values are intended: [docs/SLOP_RAY_ADS.md](../docs/SLOP_RAY_ADS.md). Registered in `ogsr_engine/xrGame/console_commands.cpp:1908` and the following lines, defaults in `ogsr_engine/xrGame/ImmersionMotion.cpp:95` and the following lines unless a row says otherwise. Save with `cfg_save`.

Sliders: press **Shift+F10** twice, then open **PiP**. Right-click a slider for its default.

### Keys

| Action | Key when unbound | What it does |
| :--- | :--- | :--- |
| `safemode` | `U`, then `K` | Lowers or raises the weapon. The first fire press raises it, the next one fires. |
| `canted_aim` | `V` | While aiming: switches between the sights and canted aim. Otherwise: selects what the next aim uses. |
| (none) | `G` with empty hands | Draws the slot 3 weapon straight into safe. Needs `G` unbound. |

A fallback key is used only while nothing else is bound to it (`ogsr_engine/xrGame/xr_level_controller.cpp:351`). Removing a binding in the controls menu turns its fallback off. Earlier test builds used `B` for `safemode`; `B` opens the [attachment menu](#weapon-attachment-menu).

### Switches

| Command | Default | Meaning |
| :--- | :--- | :--- |
| `g_pip_ads_mode` | 2 | Scoped rig: 0 = off (base behaviour), 1 = earlier, more damped, 2 = current |
| `g_pip_ads_classic` | 1 | 1 = Classic follow with `g_pip_ads_mode 2`; 0 = the earlier shoulder-supported model |
| `g_pip_ads_optics` | 1 | 1 = new pupil, warp and focus; 0 = the earlier lens |
| `g_iron_ads_classic` / `g_hip_classic` / `g_unarmed_classic` | 1 | Classic for iron sights, for the hip, and for empty hands, knife, bolt, grenade and binoculars |
| `camera_slopray_direct_implementation` / `camera_adjusted_to_dx11dlssg` | 1 / 0 | Two camera modes; setting one clears the other. The second polls input before the camera and adds turn impulses and bank in loose views. It does not touch frame generation. |

The rig needs `g_immersion_motion 1`, `g_immersion_ads_wpn 1` and weapon scales above 0.

### Motion

| Command | Range | Default | Meaning |
| :--- | :--- | :--- | :--- |
| `g_pip_ads_aim_smoothing` | 1 to 60 | 25 | Follow rate of the view; lower is smoother and later |
| `g_pip_ads_raise_scale` / `g_pip_ads_lower_scale` | 0.5 to 3 | 1.35 / 1.1 | Duration of raising and lowering a sight |
| `g_pip_tunnel_time` | 0.5 to 2.7 | 1.4 | How long the glass takes to open |
| `g_iron_center_speed` | 0.5 to 4 | 1.5 | Return of the front sight; 1 = reference speed |
| `g_hip_damping` / `g_hip_stiffness` | 0.35 to 2 / 0.25 to 2.5 | 1 | Hip turn spring: less rebound / faster response |
| `g_hip_sensitivity` / `g_hip_strength` | 0.25 to 3 / 0 to 2 | 1 | Turn speed needed to start it / its size (0 = off) |
| `g_unarmed_sens` | 0.25 to 3 | 1 | Mouse gain for empty hands, tools and safe; needs `g_unarmed_classic 1` |
| `g_head_shake` | 0 to 2 | 1 | Turn impulses of the adjusted camera mode |
| `g_pip_ads_walk_image` | 0 to 2 | 1 | Image and reticle travel in the glass while walking |
| `g_pip_ads_body`, `_ik`, `_stock` | 0 to 1 | 1 | Isolation switches: body motion, arm correction, shoulder support |
| `g_pip_ads_eye`, `_inertia` / `_weight` | 0 to 1.5 / 0 to 2 | 1 | Isolation scales: eye travel, arm momentum / grip travel and mount gesture |
| `g_pip_ads_log` | 0 to 1 | 0 | Motion trace; needs `xr_log 1` or `2` |

### Safe stance and canted aim

| Command | Range | Default | Meaning |
| :--- | :--- | :--- | :--- |
| `g_safe_remember` | 0 to 1 | 1 | A holstered weapon comes back in the same stance |
| `g_safe_on_draw` | 0 to 1 | 0 | 1 = draw firearms into safe |
| `g_safe_height` | -15 to 10 cm | 0 | Height of the lowered weapon; negative = lower |
| `g_safe_turn_cushion` | 0 to 100 | 60 | Softens the outer travel of the lowered weapon in fast turns; 0 = off |
| `g_canted_dot` | 0 to 1 | 1 | Shows the canted dot with the crosshair off |

### Lens

| Command | Range | Default | Meaning |
| :--- | :--- | :--- | :--- |
| `g_pip_ads_blackout` | 1 to 4 | 2 | Eye tolerance; 1 is the most forgiving |
| `r_3dss_pip_fov` | 0 to 110 | 75 | Vertical full-frame angle at 1×; 0 = earlier conversion (`ogsr_engine/Layers/xrRender/xrRender_console.cpp:1050`) |
| `r_3dss_pip_aa` | token | `dlaa` | Scope view AA: `legacy`, `off`, `smaa`, `dlaa`, `dlss_q`, `dlss_b`, `dlss_p` (`ogsr_engine/Layers/xrRender/xrRender_console.cpp:1028`); `legacy` follows `r_3dss_pip_smaa` |
| `r__scope_transmission` | 0 to 100 | 100 | Light through the glass, %; 90 = earlier look |
| `r__scope_distortion` | 0 to 1 | 1 | Warp amount |
| `r__scope_fisheye` / `r__scope_edge_warp` | -0.2 to 0.2 | 0.2 | Extra warp over the field / near the edge |
| `r__scope_edge_radius` / `r__scope_edge_falloff` | 0 to 0.95 / 1 to 8 | 0 / 8 | Where the edge zone starts / how tight it is |
| `g_pip_focus_strength` / `g_pip_focus_shot_strength` | 0 to 8 | 3 / 5 | Blur radius from movement / from a shot, px at 1080 lines; 0 = off |
| `g_pip_focus_speed` / `g_pip_focus_shot_speed` | 2 to 40 | 10 / 12 | Recovery speed |
| `g_pip_focus_sensitivity` / `g_pip_focus_deadzone` | 0 to 4 / 0 to 40 °/s | 1 / 3 | Reaction to movement / its threshold |

With the rig active, `r_3dss_pip_opt_lens_bounds` and `r_3dss_pip_opt_combine_direct` have no effect (`r_3dss_pip_opt_ads_crop` takes over), and the `r_3dss_pip_pupil_*` commands control only the earlier shadow.

### Per weapon

Both write at once to the section of the weapon in hand in `gamedata/config/pip_scopes.ltx` and leave its other keys alone. Without an argument they print the current value and its source.

| Command | Key | Clear with |
| :--- | :--- | :--- |
| `g_pip_ads_blackout_weapon 1..4` | `ads_blackout` | `0` |
| `g_safe_height_weapon -15..10` | `safe_height_cm` | `reset` |

For modders: `weapon_lower_speed` in the weapon section, `lowered_hud_offset_pos` / `lowered_hud_offset_rot` (also `_16x9`) in the HUD section.

## Logging

Section by Claude Opus 5.6

| Command or option | Meaning |
| :--- | :--- |
| `xr_log 0` (default) | Quiet: no background messages and no file. Typed commands still answer. |
| `xr_log 1` | Messages in the console only |
| `xr_log 2` | Messages in the console and in the log file, from that moment on |
| `-xr_log` (command line) | Log file from the first line. `xr_log` in a configuration file cannot end it, the console can. `-immersion_replay` includes it. |
| `-nolog` (command line) | No log file, also after a crash |

In modes 0 and 1 the first 400 and the last 1600 lines stay in memory. A fatal error writes them to the log file, followed by the error and the stack trace (`ogsr_engine/xrCore/log.cpp:116`). `r_dlssg_log`, `pip_bench` and replays need mode 2.

## Weapon attachment menu

Weapon attachment menu section by Kimi K3.2 Flash

The weapon attachment menu is a quick in-game UI for changing weapon add-ons. While open it draws up to three Crysis-style 3D-tracked cards anchored near the HUD weapon for silencer (`SILENCER` / `TŁUMIK`), grenade launcher (`LAUNCHER` / `GRANATNIK`) and scope (`SCOPE` / `CELOWNIK`), plus a settings gear icon in the bottom-right corner. Click a card or press its number hotkey (`1`, `2`, `3`) to detach the attached add-on, attach the selected bag item or start a scope swap; `<`/`>` arrows or `LEFT`/`RIGHT` cycle scope candidates. Movement keys stay usable while the menu is open and the weapon uses the inspect pose (the dialog calls `SetAllowMovement(true)` and `SetWeaponInspectPose(true)` via `pcall`).

- **Startup:** the engine starts the menu once per level load for the local player actor on its first update after the script binder object and `db.actor` exist (`CActor::TryStartWpnAttachMenu` in `ogsr_engine/xrGame/Actor.cpp:794`, `script_engine().functor` at `ogsr_engine/xrGame/Actor.cpp:823`). It checks `FS.exist` for `$game_scripts$wpn_attach_menu.script` first, so when the script file is absent nothing happens (no error and no log spam). Mod-pack hooks that also call `wpn_attach_menu.start()` keep working: the `started` guard (`Game/Resources_SoC_1.0006/gamedata/scripts/wpn_attach_menu.script:2089`, `Game/Resources_SoC_1.0006/gamedata/scripts/wpn_attach_menu.script:2094`) keeps exactly one `level.add_call` poll callback and `load_cfg` reloads settings.
- **Default key and settings:** script default key is `DIK_B` (`B`) with `hold_mode = true`, `play_sounds = true`, `show_empty = false`, `show_integrated = true` (`Game/Resources_SoC_1.0006/gamedata/scripts/wpn_attach_menu.script:25`). The gear icon opens the settings panel: rebind key (press new key, `ESC` cancels), toggle hold/toggle mode, show/hide empty slots, show/hide integrated add-ons. Values changed in the menu are stored in the save (`pstor` via `xr_logic.pstor_store`) and take priority over `wpn_attach_menu.ltx` on load because `load_cfg` reads the ltx first and then applies `pstor` overrides (`Game/Resources_SoC_1.0006/gamedata/scripts/wpn_attach_menu.script:317`). `play_sounds` is read from the ltx only. If the chosen key is also bound to a game action (primary or secondary binding via `dik_to_bind`), the settings hint line shows an amber warning (`WARN: key already in use`, or Polish equivalent); the warning never blocks or changes the key. Console-command binds (`bindConsoleCmds`) are not exposed to Lua script, so they are not checked.
- **Safe stance and canted aim:** opening the menu raises a lowered weapon and closing it goes back to safe, also when a scope change replaces the weapon object. The menu does not open during canted aim.
- **Language:** all labels come from the `TEXT` table inside `wpn_attach_menu.script` (not XML string tables, which packs may override). Polish is used when `g_language` (read via `get_console():get_string("g_language")`) is `pol` or `pl` (case-insensitive); English is used for all other values or if it cannot be read.
- **Files:**
  - Script: `Game/Resources_SoC_1.0006/gamedata/scripts/wpn_attach_menu.script` (`$game_scripts$wpn_attach_menu.script`).
  - Default config: `Game/Resources_SoC_1.0006/gamedata/config/misc/wpn_attach_menu.ltx` (`$game_config$misc\wpn_attach_menu.ltx`, section `[wpn_attach_menu]` with `key`, `hold_mode`, `play_sounds`, `show_empty`, `show_integrated`). Pose speed is not an ltx key.

### Inspect pose console commands

Registered in `ogsr_engine/xrGame/console_commands.cpp:1753-1762` with defaults in `ogsr_engine/xrGame/player_hud.cpp:21-32` and applied in `player_hud.cpp` (`ogsr_engine/xrGame/player_hud.cpp:1533`).

| Command | Type | Range | Default | Description | Source |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `g_attach_pose_enable` | Integer | 0 to 1 | 1 | Enables the attachment inspect pose; 0 disables it. | `ogsr_engine/xrGame/console_commands.cpp:1753`; `ogsr_engine/xrGame/player_hud.cpp:21` |
| `g_attach_pose_onehand` | Integer | 0 to 1 | 1 | Uses the one-hand pose without the left hand on the grip when enabled. | `ogsr_engine/xrGame/console_commands.cpp:1754`; `ogsr_engine/xrGame/player_hud.cpp:22` |
| `g_attach_pose_yaw` | Float | -90 to 90 | -44 | Inspect pose rotation yaw in degrees. | `ogsr_engine/xrGame/console_commands.cpp:1755`; `ogsr_engine/xrGame/player_hud.cpp:25` |
| `g_attach_pose_pitch` | Float | -90 to 90 | -34 | Inspect pose rotation pitch in degrees. | `ogsr_engine/xrGame/console_commands.cpp:1756`; `ogsr_engine/xrGame/player_hud.cpp:26` |
| `g_attach_pose_roll` | Float | -90 to 90 | -24 | Inspect pose rotation roll in degrees. | `ogsr_engine/xrGame/console_commands.cpp:1757`; `ogsr_engine/xrGame/player_hud.cpp:27` |
| `g_attach_pose_x` | Float | -0.5 to 0.5 | 0.0 | Inspect pose position offset X in metres. | `ogsr_engine/xrGame/console_commands.cpp:1758`; `ogsr_engine/xrGame/player_hud.cpp:28` |
| `g_attach_pose_y` | Float | -0.5 to 0.5 | 0.09 | Inspect pose position offset Y in metres. | `ogsr_engine/xrGame/console_commands.cpp:1759`; `ogsr_engine/xrGame/player_hud.cpp:29` |
| `g_attach_pose_z` | Float | -0.5 to 0.5 | 0.26 | Inspect pose position offset Z in metres. | `ogsr_engine/xrGame/console_commands.cpp:1760`; `ogsr_engine/xrGame/player_hud.cpp:30` |
| `g_attach_pose_pivot_z` | Float | 0.0 to 1 | 0.38 | Inspect pose pivot Z offset used for pivot compensation. | `ogsr_engine/xrGame/console_commands.cpp:1761`; `ogsr_engine/xrGame/player_hud.cpp:31` |
| `g_attach_pose_speed` | Float | 1 to 25 | 4 | Inspect pose animation speed; console command only, not an ltx key. | `ogsr_engine/xrGame/console_commands.cpp:1762`; `ogsr_engine/xrGame/player_hud.cpp:32`, `ogsr_engine/xrGame/player_hud.cpp:1533` |

## Credits

* OGSR team: engine.
* LVutner, party_50: [Shader 3D Scopes](https://www.moddb.com/mods/stalker-anomaly/addons/shader-3d-scopes). The PiP shaders are based on their shaders shipped with OGSR.
* xrSimpodin: `ogsr_3dss.script`, the base of `s3dss.script`.
* This software contains source code provided by NVIDIA Corporation. DLSS is used under the NVIDIA RTX SDKs license.
