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

### Lens shadows (exit pupil and field stop)

The lens is the 3DSS for GAMMA lens (`shaders/r3/3dss_gamma.h`): the exit pupil shadow and the field stop come only from where the glass is relative to the eye, so they follow the weapon's own movement. The weapon keys `3d_eye_relief`, `3d_exit_pupil` and `3d_reticle_size` set them per scope (see [docs/MODDING.md](../docs/MODDING.md)); the commands below override them live.

| Command | Default | Meaning |
| :--- | :--- | :--- |
| `r_3dss_pip_eye_relief` | 0 | Exit pupil distance, in glass diameters (0 = weapon key `3d_eye_relief`) |
| `r_3dss_pip_exit_pupil` | 0 | Exit pupil size (0 = weapon key `3d_exit_pupil`) |
| `r_3dss_pip_reticle_fit` | 1 | 1 = reticle and field stop span the glass enlarged by `lens_scale`; 0 = weapon key `3d_reticle_size` |
| `r_3dss_pip_eye_relief_fit` | 0 | 0 to 2. Above 0 the exit pupil sits at this multiple of the real eye-to-glass distance (1 = the whole glass is clear with the eye on the scope's axis); overrides `r_3dss_pip_eye_relief` and `3d_eye_relief`. 0 = off |
| `r_3dss_pip_edge_width` | 0.3 | 0 to 0.6. Glass edge ring with PiP, as a fraction of the aperture radius (the glass up to where the field stop or exit pupil shadow starts): its zones bend the light, then compress the picture more and more until it is crushed and wrapped around the glass where the shadow starts, with colour dispersion. 0 = off |
| `r_3dss_pip_edge_strength` | 1 | 0 to 2. Strength of the ring's bending, compression and dispersion |
| `r_3dss_pip_pincushion` | 0.05 | 0 to 0.3. Pincushion distortion of the whole glass with PiP (sampled radius `r * (1 - k r^2)`), together with the edge ring |
| `r_3dss_pip_ca` | 0.006 | 0 to 0.05. Chromatic aberration with PiP on the outer 20% of the aperture (colour split in aperture radii, red outward) |
| `r_3dss_pip_transmission` | 0.9 | 0.5 to 1. Light the scope lets through with PiP |
| `r_3dss_pip_ghost` | 1 | 0 to 2. Ghost reflections inside the scope with PiP: each of the 4 strongest light sources in the scope view (point and spot lights, the sun) gives two sharp images of itself on the opposite side: a copy mirrored through the centre, 1.2x as large and as far out, and a copy on the edge, stretched along it. Both are the brightest parts of the picture around the light (its own shape and colour), seen through the pincushion and the edge ring, which crushes the edge copy into an arc on the last zone before the shadow; both move against the light. A light is skipped when the picture is dark where it is (hidden). 0 = off |
| `r_3dss_pip_center` | 1 | 0 or 1. While a 3D scope is aimed, the engine turns and shifts the hands so that the glass axis passes through the eye (measured from the glass when the aimed weapon is still, kept per weapon and scope, at most 8 deg and 3 cm; needs `r_3dss_pip` and `r_3dss_pip_opt_lens_bounds` to measure). The log prints `[3DSS] scope centring` once per weapon |

### Per-weapon settings

`pip_scopes.ltx`: section = weapon section, keys `lens_scale`, `body`, `z_offset`. The related commands are `r_3dss_pip_cfg 0/1`, `r_3dss_pip_cfg_info`, `r_3dss_pip_cfg_save` and `r_3dss_pip_cfg_reload`. The file header describes them.

### Shader options

`shaders/r3/3dss_gamma.h` holds the lens constants: the static environment reflection `REFLECTIONS_FACTOR` (0 = off), the specular, the glass edge ring (`pip_edge_gain`, the slope gain of its 12 zones; `PIP_EDGE_DISPERSION`) and the ghost reflections (`PIP_GHOST_*`). `SCOPE_PRECISION_MODE` 2 takes the glass normal from the plane of the glass. With PiP the picture is the PiP view as rendered: the lens adds no digital zoom or image parallax (`3d_zoom_factor` only applies without PiP).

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

## Credits

* OGSR team: engine.
* LVutner, party_50: [Shader 3D Scopes](https://www.moddb.com/mods/stalker-anomaly/addons/shader-3d-scopes). The PiP shaders are based on their shaders shipped with OGSR.
* 3DSS for GAMMA (Redotix99, Andtheherois, party_50) as installed in GAMMA Romeo with its OWC changes: the lens in `3dss_gamma.h`, ported by Claude Opus 5.5 (Anthropic).
* xrSimpodin: `ogsr_3dss.script`, the base of `s3dss.script`.
* This software contains source code provided by NVIDIA Corporation. DLSS is used under the NVIDIA RTX SDKs license.
