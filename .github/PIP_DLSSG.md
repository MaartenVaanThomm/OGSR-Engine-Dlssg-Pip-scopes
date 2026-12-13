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
| `r_3dss_pip_pupil_info` | | Prints current and peak coverage |

### Per-weapon settings

`pip_scopes.ltx`: section = weapon section, keys `lens_scale`, `body`, `z_offset`. The related commands are `r_3dss_pip_cfg 0/1`, `r_3dss_pip_cfg_info`, `r_3dss_pip_cfg_save` and `r_3dss_pip_cfg_reload`. The file header describes them.

### Shader options

`shaders/r3/pip_optics_config.h` holds the glass, dispersion, rim and funnel parameters, and can override `PIP_PUPIL_RINGS`, `PIP_PUPIL_RING_LIGHT` and `PIP_SCOPE_TRANSMISSION` (light transmission, 0.90 = 90%).

Custom reticle shaders that sample the PiP target (s_prev_frame) must route every such sample through pip_prev_sample() / pip_prev_sample0() from shaders/r3/pip_lens_clamp.h (declare smp_rtlinear with shader:dx10sampler in the .s file): on tight frames the pixels outside the rendered rect are stale, and only the helpers keep them clamped to the nearest rendered pixel with a clamp-addressed sampler. Without the helpers a custom shader relies on the wider CPU bounds alone.

## ImmersionMotion

ImmersionMotion applies damped spring motion to the camera and HUD weapon. Hip-fire shots stay on the unswayed weapon ray. While aiming, the camera motion fades to `g_immersion_ads_keep` (always 0 with a 3D PiP scope), and the weapon keeps a reduced sway and roll: with a PiP scope roll ×0.34, rotation ×0.16, X/Y ×0.15 and Z ×0.22, limited to 1.4° yaw, 1.3° pitch, 5.2° roll and 4.5 mm (`ogsr_engine/xrGame/ImmersionMotion.cpp:530-533`, `:670-677`).

| Command | Type | Range | Default | Description | Source |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `g_immersion_motion` | Integer | 0 to 1 | 1 | Enables ImmersionMotion; 0 disables it. | `ogsr_engine/xrGame/console_commands.cpp:1825`; `ogsr_engine/xrGame/ImmersionMotion.cpp:22` |
| `g_immersion_weight_scale` | Integer | 0 to 1 | 1 | Enables weapon-mass scaling for weapon motion. | `ogsr_engine/xrGame/console_commands.cpp:1826`; `ogsr_engine/xrGame/ImmersionMotion.cpp:23` |
| `g_immersion_cam_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for camera movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1827`; `ogsr_engine/xrGame/ImmersionMotion.cpp:24` |
| `g_immersion_wpn_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for HUD weapon movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1828`; `ogsr_engine/xrGame/ImmersionMotion.cpp:25` |
| `g_immersion_wpn_roll` | Float | 0.0 to 2.5 | 1.0 | Scale for weapon roll motion and roll impulses. | `ogsr_engine/xrGame/console_commands.cpp:1829`; `ogsr_engine/xrGame/ImmersionMotion.cpp:26` |
| `g_immersion_wpn_stiffness` | Float | 0.4 to 2.5 | 1.0 | Stiffness multiplier for weapon springs. | `ogsr_engine/xrGame/console_commands.cpp:1830`; `ogsr_engine/xrGame/ImmersionMotion.cpp:27` |
| `g_immersion_wpn_damping` | Float | 0.5 to 1.8 | 1.0 | Damping multiplier for weapon springs. | `ogsr_engine/xrGame/console_commands.cpp:1831`; `ogsr_engine/xrGame/ImmersionMotion.cpp:28` |
| `g_immersion_cam_stiffness` | Float | 0.4 to 2.5 | 1.0 | Stiffness multiplier for camera springs. | `ogsr_engine/xrGame/console_commands.cpp:1832`; `ogsr_engine/xrGame/ImmersionMotion.cpp:29` |
| `g_immersion_ads_keep` | Float | 0.0 to 0.35 | 0.0 | Amount of camera motion retained in ADS; PiP ADS forces it to zero. | `ogsr_engine/xrGame/console_commands.cpp:1833`; `ogsr_engine/xrGame/ImmersionMotion.cpp:30` |
| `g_immersion_ads_wpn` | Integer | 0 to 1 | 1 | Enables weapon motion while aiming; 0 fades it to zero (rigid ADS). | `ogsr_engine/xrGame/console_commands.cpp:1834`; `ogsr_engine/xrGame/ImmersionMotion.cpp:31` |
| `g_immersion_ads_wpn_scale` | Float | 0.0 to 2.0 | 1.0 | Scale for weapon motion while aiming. | `ogsr_engine/xrGame/console_commands.cpp:1835`; `ogsr_engine/xrGame/ImmersionMotion.cpp:32` |

### Replay autotest commands

These drive the in-game replay tests in `tools/immersion_test/` (see its [README](../tools/immersion_test/README.md) and [CONTRACT.md](../tools/immersion_test/CONTRACT.md)).

| Command | Description | Source |
| :--- | :--- | :--- |
| `immersion_replay <file> [csv_out]` | Runs a `.imr` replay script and writes one CSV row per frame. Relative paths resolve against `_appdata_`. | `ogsr_engine/xrGame/ImmersionReplay.cpp:431` |
| `immersion_replay_stop` | Aborts a running replay and releases held actions. | `ogsr_engine/xrGame/ImmersionReplay.cpp:432` |
| `-immersion_replay <file>` (command line) | Arms a replay that starts once a level is loaded and the actor exists. Put `-start server(<save>/single/alife/load) client(localhost)` last. | `ogsr_engine/xrGame/ImmersionReplay.cpp:417` |
| `-immersion_sim` (command line) | With a replay whose script has `fixed_dt`: from the first playable frame the device clock advances by exactly `fixed_dt` per frame; settle and flash are counted in frames. | `ogsr_engine/xrGame/ImmersionReplay.cpp:768` |
| `-immersion_reference` (command line) | Reproducible reference mode. Needs `-immersion_sim`, `-immersion_replay <file>` and `fixed_dt 0.01` in the script, otherwise the launch is refused with an `immersion_replay: error` log line. Details below. | `ogsr_engine/xrGame/ImmersionReplay.cpp:785` |

#### `-immersion_reference`

Off by default. Normal play, benchmarking and plain `-immersion_sim` runs are unchanged. Launch example (put `-start` last): `xrEngine.exe -nodlssg -immersion_sim -immersion_reference -immersion_replay immersion_replay\cordon.imr -start server(test/single/alife/load) client(localhost)`.

| Source of run-to-run difference | What reference mode does |
| :--- | :--- |
| Fixed clock started at the first playable frame, from the then-current wall reading, after about 80 real-time frames (`dev_time_ms` differed by seconds, game time by one second, actor physics started from a different sub-step phase) | The clock runs from the first frame at a constant base (10000 ms). It holds its value while no level exists or the game is paused or inactive, and ticks `fixed_dt` per frame afterwards. Level loading does not tick it. |
| Net-event stamps and latency (`Level().timeServer()`) read the wall timer, so events arrived a varying number of frames later | `IPureClient::timeServer()` reads `Device.TimerAsync()` (the simulated clock; the wall timer otherwise). |
| Physics sub-step remainder at the first recorded frame | Reset to zero when the CSV opens. Actor, collision and input are untouched. |
| Main-thread `Random` | Seeded at clock start and again at the first recorded frame. |
| Camera effects (zoom sway, shot kick, psy shake, controller hand shake) shared the main-thread generator with AI, sound and particles | They draw from a dedicated fixed-seed generator (`ImmersionReplay::CameraRandom()`). |
| Game script `math.random` (weather wind, sun shafts, forecast) is seeded from `os.time()` by `_g.script` | After `_G` loads, `math.randomseed` gets a constant and `os.time()` follows the simulated clock. |
| Scheduler and ALife level update sliced by wall time | The scheduler has no wall-time budget; the ALife level registry updates a fixed 512 objects per pass. |

Real timers (`CTimer`, `GetTickCount`, the frame time used by the PiP bench and DLSS) stay real. Not covered: AI, sound and particle worker threads (their `Random` is per thread), Lua garbage collection timing, DirectInput timing and shader/texture streaming order. The `-immersion_reference` replay must be the command-line one: arming another replay from the console is refused. Unit tests: `tests/test_immersion_sim_clock.cpp`.

*`-immersion_sim` and `-immersion_reference` rows and section by Claude Sonnet 5.5 (claude-sonnet-5-5). Not engine-built or run in game when written.*

## Credits

* OGSR team: engine.
* LVutner, party_50: [Shader 3D Scopes](https://www.moddb.com/mods/stalker-anomaly/addons/shader-3d-scopes). The PiP shaders are based on their shaders shipped with OGSR.
* xrSimpodin: `ogsr_3dss.script`, the base of `s3dss.script`.
* This software contains source code provided by NVIDIA Corporation. DLSS is used under the NVIDIA RTX SDKs license.
