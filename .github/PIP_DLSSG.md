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
| `r_3dss_pip_smaa` | 0 | SMAA on the scope view |
| `r_3dss_pip_scissor` | 1 | GPU scissor outside the lens |
| `r_3dss_pip_share_sun` / `_share_rain` | 0 | 1 = reuse the main view's sun shadows / rain map (faster, less exact) |
| `r_3dss_pip_lens_ramp` | 0.5 | Part of the raise-to-eye motion from which PiP starts and the glass grows |

### 3D eyecup

| Command | Default | Meaning |
| :--- | :--- | :--- |
| `r_3dss_pip_eyecup` | 1 | Real eyecup grows with the glass |
| `r_3dss_pip_eyecup_body` | 1 | How much of the glass scale the whole scope body gets |
| `r_3dss_pip_eyecup_flare` | 0.5 | Part of the eyecup height that flares out with the glass (0 to 1) |
| `r_3dss_pip_eyecup_fit`, `_radius`, `_depth` | 0 | Manual overrides of the automatic eyecup fit (0 = automatic) |

### Exit pupil shadow

PSO and SUSAT lenses only. The shadow works like looking into a tube: the image fills a field circle that slides off centre inside the glass when the eye leaves the scope axis, and the uncovered part shows the dark inside of the scope. The reticle is painted on the glass and stays in place. Only the geometry of the eye against the glass drives it, without delay: the sideways eye offset from the lens axis (relative to its value at full aim, remembered per scope model; the image goes towards the eye's side, the dark appears on the side the eye left) moves the image, and an eye distance that leaves its value at full aim (aim-in, shot kick) shrinks the field circle into a tunnel. The weapon motion (see [ImmersionMotion](#immersionmotion)) is what moves the glass. Before a scope model has been aimed fully once, the full-aim eye distance is assumed to be 13.8 glass radii (`kTubeDefaultRestRadii`), so the first aim-in also shows the tunnel. Formula: `Tube*` in `ogsr_engine/Include/pip_dlssg_math.h`.

| Command | Range | Default | Meaning |
| :--- | :--- | :--- | :--- |
| `r_3dss_pip_pupil` | 0 to 2 | 1 | Strength: scales the image shift (0 = off, the static PSO/SUSAT funnel returns) |
| `r_3dss_pip_pupil_shift` | 0 to 5 | 1.6 | Image shift, in glass radii, per glass radius of eye offset from the axis (0 = the image stays) |
| `r_3dss_pip_pupil_edge` | 0.01 to 1 | 0.08 | Width of the image edge, in glass radii |
| `r_3dss_pip_pupil_relief` | 0 to 3 | 1 | Tunnel: field radius = 1 / (1 + 8 * relief * eye distance change); 0 = no tunnel |
| `r_3dss_pip_pupil_info` | | | Prints dark share of the glass and image shift (now and peak), eye offset from the axis, eye distance, full-aim distance (or that it is still the first-aim default) and field radius |
| `r_3dss_pip_pupil_log` | 0 or 1 | 0 | 1 = one log line per frame for 1.5 s from the first PiP frame of an aim and 0.6 s after each shot through the scope: time, aim factor, image shift, eye offset, eye distance / full-aim distance, field radius, dark share; `STRZAL` marks a shot |

Sources: `ogsr_engine/Layers/xrRender/xrRender_console.cpp:113-117` (values), `:1024-1029` (commands); `pec_update_view` in `ogsr_engine/Layers/xrRender/SkeletonX.cpp:1253` (pupil block from :1289). The PiP image (and with it the shadow) starts at `r_3dss_pip_lens_ramp` of the raise-to-eye motion, so a lower value shows more of the approach.

### Per-weapon settings

`pip_scopes.ltx`: section = weapon section, keys `lens_scale`, `body`, `z_offset`. The related commands are `r_3dss_pip_cfg 0/1`, `r_3dss_pip_cfg_info`, `r_3dss_pip_cfg_save` and `r_3dss_pip_cfg_reload`. The file header describes them.

### Shader options

`shaders/r3/pip_optics_config.h` holds the glass, dispersion, rim and funnel parameters and `PIP_PUPIL_WALL_LIGHT` (how much the dark inside of the scope outside the image is lit; 0 = pure black), and can override `PIP_SCOPE_TRANSMISSION` (light transmission, 0.90 = 90%).

## ImmersionMotion

ImmersionMotion applies damped spring motion to the camera and HUD weapon. Hip-fire shots stay on the unswayed weapon ray. While aiming, the camera motion fades to `g_immersion_ads_keep` (always 0 with a 3D PiP scope), and the weapon keeps a reduced sway and roll, the same for every sight (iron sights and PiP scopes): roll ×0.44, rotation ×0.30, X/Y ×0.34 and Z ×0.38, limited to 2.6° yaw, 2.4° pitch, 6.8° roll and 12 mm sideways (`ogsr_engine/xrGame/ImmersionMotion.cpp:531-534`, `:682-689`). While aiming the weapon hangs on a hinge: it turns about the wrist of the hand on the trigger (bone `bip01_r_hand` of the hands model) and rolls about the bore (the weapon's fire point); a camera turn no longer slides it sideways, so the eyepiece swings off the eye axis and the PiP exit pupil reacts. By default the front of the weapon leads a turn (`g_immersion_ads_lead`). Weapons whose models lack the hand bone or a fire point keep the earlier pivots on the sight line (`:740-777`). Hip fire is unchanged.

| Command | Type | Range | Default | Description | Source |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `g_immersion_motion` | Integer | 0 to 1 | 1 | Enables ImmersionMotion; 0 disables it. | `ogsr_engine/xrGame/console_commands.cpp:1831`; `ogsr_engine/xrGame/ImmersionMotion.cpp:22` |
| `g_immersion_weight_scale` | Integer | 0 to 1 | 1 | Enables weapon-mass scaling for weapon motion. | `ogsr_engine/xrGame/console_commands.cpp:1832`; `ogsr_engine/xrGame/ImmersionMotion.cpp:23` |
| `g_immersion_cam_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for camera movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1833`; `ogsr_engine/xrGame/ImmersionMotion.cpp:24` |
| `g_immersion_wpn_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for HUD weapon movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1834`; `ogsr_engine/xrGame/ImmersionMotion.cpp:25` |
| `g_immersion_wpn_roll` | Float | 0.0 to 2.5 | 1.0 | Scale for weapon roll motion and roll impulses. | `ogsr_engine/xrGame/console_commands.cpp:1835`; `ogsr_engine/xrGame/ImmersionMotion.cpp:26` |
| `g_immersion_wpn_stiffness` | Float | 0.4 to 2.5 | 1.0 | Stiffness multiplier for weapon springs. | `ogsr_engine/xrGame/console_commands.cpp:1836`; `ogsr_engine/xrGame/ImmersionMotion.cpp:27` |
| `g_immersion_wpn_damping` | Float | 0.5 to 1.8 | 1.0 | Damping multiplier for weapon springs. | `ogsr_engine/xrGame/console_commands.cpp:1837`; `ogsr_engine/xrGame/ImmersionMotion.cpp:28` |
| `g_immersion_cam_stiffness` | Float | 0.4 to 2.5 | 1.0 | Stiffness multiplier for camera springs. | `ogsr_engine/xrGame/console_commands.cpp:1838`; `ogsr_engine/xrGame/ImmersionMotion.cpp:29` |
| `g_immersion_ads_keep` | Float | 0.0 to 0.35 | 0.0 | Amount of camera motion retained in ADS; PiP ADS forces it to zero. | `ogsr_engine/xrGame/console_commands.cpp:1839`; `ogsr_engine/xrGame/ImmersionMotion.cpp:30` |
| `g_immersion_ads_wpn` | Integer | 0 to 1 | 1 | Enables weapon motion while aiming; 0 fades it to zero (rigid ADS). | `ogsr_engine/xrGame/console_commands.cpp:1840`; `ogsr_engine/xrGame/ImmersionMotion.cpp:31` |
| `g_immersion_ads_wpn_scale` | Float | 0.0 to 2.0 | 1.0 | Scale for weapon motion while aiming. | `ogsr_engine/xrGame/console_commands.cpp:1841`; `ogsr_engine/xrGame/ImmersionMotion.cpp:32` |
| `g_immersion_shot_axis` | Integer | 0 to 1 | 0 | Scope axis: 1 = shots and the PiP scope image follow the visible weapon, sway included (see below); 0 = shots ignore the sway. | `ogsr_engine/xrGame/console_commands.cpp:1842`; `ogsr_engine/xrGame/ImmersionMotion.cpp:35` |
| `g_pip_aim_align` | Float | 1 to 6 | 3 | PiP scope aim-in: sideways/up-down position and rotation reach the aim pose this many times faster than the distance, so the scope reaches the eye axis first and then comes to the eye (the pupil shadow shows a tunnel). 1 = vanilla. | `ogsr_engine/xrGame/console_commands.cpp:1843`; `ogsr_engine/xrGame/ImmersionMotion.cpp:36`; `ogsr_engine/xrGame/HudItem.cpp:915` |
| `g_pip_kick` | Float | 0 to 3 | 1 | Visual kick of the weapon on each shot through a PiP scope (towards the eye, eyepiece down, muzzle up; peaks ~40 ms after the shot), scaled by the weapon's `cam_dispersion` (`PipKickRecoilScale`). Applied after the cached sway, so bullets, recoil and the PiP image are unchanged. Needs `g_immersion_motion 1`. 0 = off. | `ogsr_engine/xrGame/console_commands.cpp:1844`; `ogsr_engine/xrGame/ImmersionMotion.cpp:37`, `:847`, `:827`; `ogsr_engine/xrGame/WeaponMagazined.cpp:833` |
| `g_immersion_ads_lead` | Integer | 0 to 1 | 1 | While aiming, the weapon turns about the hand on the trigger: 1 = the front (hand on the handguard) leads a turn, 0 = it lags behind. | `ogsr_engine/xrGame/console_commands.cpp:1845`; `ogsr_engine/xrGame/ImmersionMotion.cpp:33` |
| `g_immersion_hinge_info` | Command | | | Prints once, to the console and log, the hinge points relative to the eye in cm (right, up, forward): the hand, the bore and the current turn pivot, with `MISSING` when the model lacks the bone or fire point. | `ogsr_engine/xrGame/console_commands.cpp:1846`; `ogsr_engine/xrGame/ImmersionMotion.cpp:779` |

### Scope axis (`g_immersion_shot_axis 1`)

- Hip fire: the shot leaves along the visible barrel, with the sway, the hand animations and the HUD FOV correction; `hud_crosshair_hard` is not needed (`ogsr_engine/xrGame/Actor_Weapon.cpp:86-96`).
- Aiming: the shot goes through the screen centre turned by the weapon's current ImmersionMotion sway (clean to visible barrel). At rest the sway is zero, so the sights keep their zero (`Actor_Weapon.cpp:97-102`).
- PiP scopes: the lens shows the image from that same direction. `Actor.cpp:813` exports `s3ds_pip_axis` (xy: the direction in the PiP image, zw: the same direction on screen); the lens shaders shift their image by it (`3dss_reticle.ps:810`, `3dss_reticle_pso.ps:1003`, `3dss_reticle_susat.ps:1031`), and the PiP scissor rect and culling cone grow by the offset (`ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:471-477`, `:501-504`). With the sway, the scene moves inside the tube by about the scope's magnification times the weapon's turn, and the reticle stays on the point the shot goes to.
- With the crosshair on (`hud_crosshair 1`, and `g_crosshair_dbg 1` while aiming), the crosshair marks where the shot goes.
- After changing the shaders, clear `_appdata_\shaders_cache`.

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
