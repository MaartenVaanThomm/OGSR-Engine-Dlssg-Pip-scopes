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
| `r_dlssg_log` | 0 | 1 = timing log in `$logs$\dlssg_pacing.csv` |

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
| `r_3dss_pip_res_scale` | 0.80 | Resolution scale of the scope view (0.35 to 1) |
| `r_3dss_pip_lens_scale` | 1.85 | Glass diameter scale (1 to 2.5) |
| `r_3dss_pip_scope_size` | 0.55 | Scope size on screen, used when `r_3dss_pip_hud_fov` is 0 |
| `r_3dss_pip_hud_fov` | 55 | Fixed HUD FOV while aiming through PiP (0 = size from `r_3dss_pip_scope_size`) |
| `r_3dss_pip_z_offset` | 0 | Weapon distance from the eye, m (-0.15 to 0.20) |
| `r_3dss_pip_zoom_sens` | 1 | Mouse slowdown while zoomed (1 = classic) |
| `r_3dss_pip_details` | 1 | Grass inside the scope |
| `r_3dss_pip_opt_details_cull` | 1 | Optimization; 0 = old behavior. Culls grass slots against the PiP scope frustum (0 to 1) |
| `r_3dss_pip_smaa` | 0 | SMAA on the scope view |
| `r_3dss_pip_scissor` | 1 | GPU scissor outside the lens |
| `r_3dss_pip_share_sun` / `_share_rain` | 0 | 1 = reuse the main view's sun shadows / rain map (faster, less exact) |
| `r_3dss_pip_opt_lens_bounds` | 1 | Optimization; 1 = PiP scissor and culling frustum from the projected scope-lens glass of any 3DSS scope, with or without the 3D eyecup (padded, wider in X for Specter reticles and around the glass for the exact chromatic-aberration spread when the scope uses it; the tight rect is clipped in screen space and expanded in render-target UV, so edge glass stays covered at small `r_3dss_pip_res_scale`; the CPU disc also covers the lens geometry-shader expansion, and lenses it cannot bound fall back; every lens-shader PiP sample is additionally clamped to the rendered rect in-shader on tight frames only, so thermal snap and thick-glass/tube taps outside the CPU footprint read edge pixels instead of stale ones, while formula frames, legacy lenses and cvar 0 sample exactly as before; upscaled render paths and `r_3dss_pip_scissor 0` stay on the formula path; non-planar or skinned-apart lenses, an unmatched eyecup calibration and changed lens sets fall back to the fixed formula unless fully aimed with optical zoom and the weapon, actor and HUD are still); 0 = old behavior |
| `r_3dss_pip_opt_combine_direct` | 1 | Optimization; 0 = old behavior. Renders the tonemapped scope image and PiP bullet tracers straight into the scope texture instead of copying them; used only on frames where `r_3dss_pip_opt_lens_bounds` took its tight path (0 to 1) |
| `r_3dss_pip_opt_skip_dead` | 1 | Optimization; 0 = old behavior. Skips the PiP bloom pass and the PiP depth copy when nothing reads them (0 to 1) |
| `r_3dss_pip_opt_mrt_trim` | 1 | Optimization; 0 = old behavior. Skips unused G-buffer targets (motion vectors, heat mask outside thermal modes) and their clears in the PiP pass (0 to 1) |
| `r_3dss_pip_opt_sun_frustum` | 1 | Optimization; 0 = old behavior. PiP sun cascades cull shadow casters from the tight lens view instead of the full PiP projection (only with `r_3dss_pip_share_sun 0`, 0 to 1) |
| `r_3dss_pip_opt_light_faces` | 1 | Optimization; 0 = old behavior. Skips shadowed point-light cube faces fully outside the PiP scope frustum before shadow-map packing (0 to 1) |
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
| `r_3dss_pip_pupil_info` | | Prints current and peak coverage, and the exit-pupil model state |

#### Exit-pupil model (branch `scope-axis-redone-2`)

*Written by Claude Opus 5.5.*

With `r_3dss_pip_pupil_model 1` the shadow in True PiP comes from where the eye sits relative to the scope's optical axis, after the mechanism of xray-monolith-bodycam: the offset is measured on the eye-relief plane, the eye re-centres slowly within a limit, and the exit pupil and the eye pupil are compared as two discs for every lens point. It replaces the parallax shadow and the turn-speed pupil shadow above. Engine: `PipExitPupil_GetConstant` in `ogsr_engine/Layers/xrRender/SkeletonX.cpp`; shader: `pip_exit_pupil.h`; data: `gamedata/config/pip_optics.ltx` (per lens texture, described in its header). The eye offset comes from this frame's lens disc, so it needs `r_3dss_pip_opt_lens_bounds 1` and `r_3dss_pip_3d_body 1` (both default).

| Command | Default | Meaning |
| :--- | :--- | :--- |
| `r_3dss_pip_pupil_model` | 1 | 1 = exit-pupil model, 0 = the turn-speed pupil shadow above |
| `r_3dss_pip_eye_pupil` | 0 | Eye pupil diameter in mm (0 = from the adapted scene brightness, 2..8 mm) |
| `r_3dss_pip_aim_log` | 0 | 1 = while aiming through a PiP scope, write the eye offset and the follow below to the log, 5 lines per second, and a summary line when the aim ends (`[PiP aim]`) |

#### Aiming (branch `scope-axis-redone-2`)

*Written by Claude Opus 5.5.*

While aiming, the weapon moves as in the Classic rig of the Bodycam mods (xray-monolith-bodycam, stalker-dlss-fg-bodycam-pip), in own code with the mods' default values. It replaces the ImmersionMotion weapon sway while aiming; from the hip ImmersionMotion stays. Everything below is weighted by the weapon's aim factor.

- **View trail** (`g_ads_follow`, `ads_motion_apply` in `ogsr_engine/xrGame/ActorCameras.cpp`). The weapon hangs on the aim; the view trails it. Mode 1 (deadzone): the weapon moves freely within 0.8° × 0.55°, beyond that the view catches up at 14/s (smoothstep over 1.8° × 1.2°) and never trails by more than 3° × 2°. Mode 2 (continuous follow): the view lags the aim at 4/s, rising to 16/s as the look speed goes from 125 to 250 deg/s, without a limit. Pure logic: `PipDeadzoneStep`, `PipFollowStep` in `ogsr_engine/Include/pip_dlssg_math.h`.
- **Eye shift.** The eye moves up to 6 mm towards the trail (3.3 mm vertically) and with walking: 20 mm × 0.35 sideways, × 0.65 × 0.35 forwards, as a spring at 11.2/s.
- **Hands** (`g_ads_arms`, `player_hud::ads_arms_apply` in `ogsr_engine/xrGame/player_hud.cpp`). Horizontal mouse speed rolls the weapon about its anchor bone (28° per full throw at 420 deg/s × 1.5, × 1.5 strength × 0.2 while aiming, at most 15.5°). Vertical mouse speed swings the elbows (18° at 320 deg/s). Both are critically damped springs, stiffer while aiming (× 1.5), looser when sprinting or tired, slower for guns heavier than 3.5 kg. Both arms reach the moved hands by two-bone IK (`PipSolveTwoBoneJoint`); the shoulders stay where the animation put them. Only in the idle and fire states, without a script animation, with separate hands models.
- **Kick** (`g_ads_kick`, `AdsMotion_OnShot`). Each shot drops the weapon 1.5 mm and pushes it back 4 mm, pitches it 0.32° and rolls it 0.1° away from the mouse's way (× 1.35 per shot, × 0.18 at full aim). The impulse decays at 8/s and the weapon follows it at 7/s.

The shot keeps the aim (`Cameras().Direction()`). A PiP scope looks along the drawn weapon, and its image and reticle are registered on the weapon's axis point on the screen (they sit at infinity); the glass edge and the pupil shadow stay on the lens (`PipScopeAxis_World` / `PipScopeAxis_GetConstant` in `SkeletonX.cpp`, `pip_axis` in `pip_exit_pupil.h`). Weapons that show a 2D scope texture keep the plain view.

Not taken over from the mods: their Reference layers built on recorded data from the Bodycam game (look sway, regrip clips, recoil curves, head motion), the shoulders following the trailing view (`body_follow`), and the walk motion they measure from the weapon's own animation.

| Command | Default | Meaning |
| :--- | :--- | :--- |
| `g_ads_follow` | 1 | 0 = plain view, 1 = deadzone trail, 2 = continuous follow |
| `g_ads_follow_shift` | 1 | Scale of the eye shift (0..3) |
| `g_ads_arms` | 1 | 1 = hands roll the weapon, arms follow by IK |
| `g_ads_kick` | 1 | 1 = fire impulse while aiming |
| `g_hip_fire_barrel` | 1 | 1 = from the hip the shot goes along the visible barrel (from branch `scope-axis`) |

### Per-weapon settings

`pip_scopes.ltx`: section = weapon section, keys `lens_scale`, `body`, `z_offset`. The related commands are `r_3dss_pip_cfg 0/1`, `r_3dss_pip_cfg_info`, `r_3dss_pip_cfg_save` and `r_3dss_pip_cfg_reload`. The file header describes them.

### Scope glass (branch `scope-axis-redone-2`)

*Written by Claude Opus 5.5.*

The glass of a True PiP scope follows the lens effects of the Slop-Ray and Bodycam mods. The code is new and uses none of their code or recorded data (`shaders/r3/pip_glass.h`). It replaces the earlier glass: thick-glass meniscus and fold-over, spectral rim dispersion, tube-wall arcs, liquid-glass rim, PSO and SUSAT funnels, the ringed pupil wall and `pip_optics_config.h`. Glass reflections and specular are unchanged. With `r_3dss_pip_pupil_model 0` the lens shows the stock 3DSS parallax shadow, because the ringed pupil wall is gone.

After the PiP pass the engine filters the scope image into a blurred half-size copy: a 4-tap downsample, then a 9-texel Gaussian across and down (`CRenderTarget::phase_pip_glass_filter`, `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:795`, `shaders/r3/pip_glass_filter.s`). The glow and its dispersion, the ghosts, the glass seen from the hip, the lit dirt and the tube light read that copy.

| Command | Range | Default | Effect |
| :--- | :--- | :--- | :--- |
| `r_3dss_pip_glass` | 0 or 1 | 1 | 1 = glass on; 0 = the bare PiP image |
| `r_3dss_pip_glass_transmission` | 0 to 1 | 0.9 | Share of the light the scope lets through |
| `r_3dss_pip_glass_saturation` | 0 to 3 | 1 | Colour saturation of the image |
| `r_3dss_pip_glass_hue` | -0.5 to 0.5 | 0 | Hue shift [turns] |
| `r_3dss_pip_glass_twilight` | 0 to 1 | 1 | Twilight dimming: when the eye pupil outgrows the exit pupil the image gets (exit / eye)² of the light, down to 60%. Needs `r_3dss_pip_pupil_model 1` |
| `r_3dss_pip_glass_vignette` | 0 to 1 | 0.6 | Zoom vignette opacity |
| `r_3dss_pip_glass_vignette_low`, `_high` | 0 to 0.9 | 0.12, 0.35 | Vignette width (glass radius) at the lowest and highest zoom of the scope's own range |
| `r_3dss_pip_glass_field_stop` | 0 to 1 | 0.97 | Field stop radius (glass radius); its edge softens with the viewing aperture (exit pupil, at most the eye pupil). 0 = none |
| `r_3dss_pip_glass_edge` | 0 to 0.2 | 0.035 | Width of the blackened lens edge, drawn over the reticle |
| `r_3dss_pip_glass_distortion` | -0.2 to 0.2 | 0.04 | Image distortion towards the rim; the centre and the rim stay, the image never folds |
| `r_3dss_pip_glass_distortion_start` | 0 to 0.95 | 0.5 | Radius where the distortion starts |
| `r_3dss_pip_glass_chroma` | 0 to 3 | 1 | Lateral chromatic aberration, grows with the zoom |
| `r_3dss_pip_glass_glow` | 0 to 4 | 1 | Glow of the bright parts of the image |
| `r_3dss_pip_glass_glow_threshold` | 0 to 4 | 0.75 | Brightness where the glow and the ghosts start |
| `r_3dss_pip_glass_dispersion` | 0 to 3 | 1 | Colour fringes of the glow, running out from the lens centre |
| `r_3dss_pip_glass_ghosts` | 0 to 4 | 1 | Three ghosts of the bright parts, mirrored through the lens centre and tinted by the coating |
| `r_3dss_pip_glass_dirt` | 0 to 4 | 1 | Dirt coverage, times the scope's 3DSS dirt; bright light near the dirt lights it up |
| `r_3dss_pip_glass_hip_blur` | 0 to 1 | 1 | Blur of the image while the eye is not at the scope (hip, aim-in) |
| `r_3dss_pip_glass_tube` | 0 to 4 | 1 | Light on the inside of the tube where the exit pupil darkens the glass: light from the objective, an illuminated reticle |
| `r_3dss_pip_glass_rain` | 0 to 3 | 1 | Rain drops on the objective, times the rain density |

Sources: `ogsr_engine/Layers/xrRender/xrRender_console.cpp:138-158` (values), `:1090-1110` (commands), `Blender_Recorder_StandartBinding.cpp:444` (shader constants `pip_glass_a`..`f`).

### Shader options

Custom reticle shaders that sample the PiP target (s_prev_frame) must route every such sample through pip_prev_sample() / pip_prev_sample0() from shaders/r3/pip_lens_clamp.h (declare smp_rtlinear with shader:dx10sampler in the .s file): on tight frames the pixels outside the rendered rect are stale, and only the helpers keep them clamped to the nearest rendered pixel with a clamp-addressed sampler. Without the helpers a custom shader relies on the wider CPU bounds alone.

## ImmersionMotion

ImmersionMotion applies damped spring motion to the camera and HUD weapon. Hip-fire shots go along the visible barrel with `g_hip_fire_barrel 1` (default on branch `scope-axis-redone-2`), and stay on the unswayed weapon ray with 0. While aiming, the camera motion fades to `g_immersion_ads_keep` (always 0 with a 3D PiP scope), and the weapon keeps a reduced sway and roll: with a PiP scope roll ×0.34, rotation ×0.16, X/Y ×0.15 and Z ×0.22, limited to 1.4° yaw, 1.3° pitch, 5.2° roll and 4.5 mm (`ogsr_engine/xrGame/ImmersionMotion.cpp:546-549`, `:699-706`). With `g_ads_follow` 1 or 2 (default 1 on branch `scope-axis-redone-2`) the aiming sway fades to zero instead and the aiming motion above takes over. From the hip the weapon follows branch `scope-axis`: the front leads a turn, softly on slow turns and fully on fast flicks, and the springs are heavier. *Hip and `g_ads_follow` notes written by Claude Opus 5.5.*

| Command | Type | Range | Default | Description | Source |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `g_immersion_motion` | Integer | 0 to 1 | 1 | Enables ImmersionMotion; 0 disables it. | `ogsr_engine/xrGame/console_commands.cpp:1825`; `ogsr_engine/xrGame/ImmersionMotion.cpp:22` |
| `g_immersion_weight_scale` | Integer | 0 to 1 | 1 | Enables weapon-mass scaling for weapon motion. | `ogsr_engine/xrGame/console_commands.cpp:1826`; `ogsr_engine/xrGame/ImmersionMotion.cpp:23` |
| `g_immersion_cam_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for camera movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1827`; `ogsr_engine/xrGame/ImmersionMotion.cpp:24` |
| `g_immersion_wpn_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for HUD weapon movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1828`; `ogsr_engine/xrGame/ImmersionMotion.cpp:25` |
| `g_immersion_wpn_roll` | Float | 0.0 to 2.5 | 1.0 | Scale for weapon roll motion and roll impulses. | `ogsr_engine/xrGame/console_commands.cpp:1829`; `ogsr_engine/xrGame/ImmersionMotion.cpp:26` |
| `g_immersion_wpn_stiffness` | Float | 0.4 to 2.5 | 0.6 | Stiffness multiplier for weapon springs (`scope-axis`: 0.65, before that 1.0). | `ogsr_engine/xrGame/console_commands.cpp:1830`; `ogsr_engine/xrGame/ImmersionMotion.cpp:28` |
| `g_immersion_wpn_damping` | Float | 0.5 to 1.8 | 1.35 | Damping multiplier for weapon springs (`scope-axis`: 1.3, before that 1.0). | `ogsr_engine/xrGame/console_commands.cpp:1831`; `ogsr_engine/xrGame/ImmersionMotion.cpp:29` |
| `g_immersion_cam_stiffness` | Float | 0.4 to 2.5 | 1.0 | Stiffness multiplier for camera springs. | `ogsr_engine/xrGame/console_commands.cpp:1832`; `ogsr_engine/xrGame/ImmersionMotion.cpp:30` |
| `g_immersion_ads_keep` | Float | 0.0 to 0.35 | 0.0 | Amount of camera motion retained in ADS; PiP ADS forces it to zero. | `ogsr_engine/xrGame/console_commands.cpp:1833`; `ogsr_engine/xrGame/ImmersionMotion.cpp:31` |
| `g_immersion_ads_wpn` | Integer | 0 to 1 | 1 | Enables weapon motion while aiming; 0 fades it to zero (rigid ADS). | `ogsr_engine/xrGame/console_commands.cpp:1834`; `ogsr_engine/xrGame/ImmersionMotion.cpp:32` |
| `g_immersion_ads_wpn_scale` | Float | 0.0 to 2.0 | 1.0 | Scale for weapon motion while aiming (no effect with `g_ads_follow` 1 or 2). | `ogsr_engine/xrGame/console_commands.cpp:1835`; `ogsr_engine/xrGame/ImmersionMotion.cpp:33` |
| `g_immersion_ads_lead` | Integer | 0 to 1 | 1 | 1 = the front of the weapon leads a turn, 0 = it lags (before `scope-axis`). | `ogsr_engine/xrGame/console_commands.cpp:1836`; `ogsr_engine/xrGame/ImmersionMotion.cpp:34` |
| `g_immersion_hip_turn` | Float | 0.0 to 4.0 | 1.0 | Scale of the turn motion from the hip; above 1 the hip limits grow too. | `ogsr_engine/xrGame/console_commands.cpp:1837`; `ogsr_engine/xrGame/ImmersionMotion.cpp:35` |
| `g_immersion_hip_turn_soft` | Float | 0.0 to 1.0 | 0.35 | Share of the hip turn motion on slow turns (full from 6 rad/s). | `ogsr_engine/xrGame/console_commands.cpp:1838`; `ogsr_engine/xrGame/ImmersionMotion.cpp:36` |

### Replay autotest commands

These drive the in-game replay tests in `tools/immersion_test/` (see its [README](../tools/immersion_test/README.md) and [CONTRACT.md](../tools/immersion_test/CONTRACT.md)).

| Command | Description | Source |
| :--- | :--- | :--- |
| `immersion_replay <file> [csv_out]` | Runs a `.imr` replay script and writes one CSV row per frame. Relative paths resolve against `_appdata_`. | `ogsr_engine/xrGame/ImmersionReplay.cpp:431` |
| `immersion_replay_stop` | Aborts a running replay and releases held actions. | `ogsr_engine/xrGame/ImmersionReplay.cpp:432` |
| `-immersion_replay <file>` (command line) | Arms a replay that starts once a level is loaded and the actor exists. Put `-start server(<save>/single/alife/load) client(localhost)` last. | `ogsr_engine/xrGame/ImmersionReplay.cpp:417` |

## Credits

* OGSR team: engine.
* LVutner, party_50: [Shader 3D Scopes](https://www.moddb.com/mods/stalker-anomaly/addons/shader-3d-scopes). The PiP shaders are based on their shaders shipped with OGSR.
* xrSimpodin: `ogsr_3dss.script`, the base of `s3dss.script`.
* This software contains source code provided by NVIDIA Corporation. DLSS is used under the NVIDIA RTX SDKs license.
