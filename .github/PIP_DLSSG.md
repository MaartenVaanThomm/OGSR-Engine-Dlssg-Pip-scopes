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

PSO and SUSAT lenses only. The shadow works like looking into a tube: the image fills a field circle that slides off centre inside the glass when the eye leaves the scope axis, and the uncovered part shows the dark inside of the scope. The reticle is painted on the glass and stays in place. Only the geometry of the eye against the glass drives it, without delay: the sideways eye offset from the lens axis (relative to its value with the weapon in its aim pose; the image goes towards the eye's side, the dark appears on the side the eye left) moves the image, and an eye distance that leaves its aim-pose value (aim-in, shot kick) shrinks the field circle into a tunnel. The tunnel closes to a fully dark glass: sooner when the eye comes nearer (the kick pushes the eyepiece to the eye), later when it goes farther (the weapon forward on the arms during the aim-in). The default model (`r_3dss_pip_pupil_tunnel 2`, after the GAMMA reference) keeps the centre clear for small moves: the image goes from the side the eye leaves to, with a soft gradient on the eye's side and a sharp crescent of the far tube end on the other, both at once as the weapon leaves its axis; only when the eye leaves the exit pupil altogether (a kick) does the whole glass go dark. A wrong eye distance gives a soft tunnel and a defocus blur that clears as the eye comes to its place (`pipdlssg::PupilVisibility`, `pip_pupil_visibility` in `pip_eyecup.h`; the blur stays off the refracting rim of the glass). The parts not seen show the dim inside of the scope with the glass highlights on top. The weapon motion (see [ImmersionMotion](#immersionmotion)) is what moves the glass. The aim-pose values are geometry, not remembered: each frame the game exports where the eye would be relative to the weapon if the weapon stood exactly in its aim pose (`s3ds_pip_rest`, `ogsr_engine/xrGame/HudItem.cpp:1280`), so every aim, the first after starting the game included, behaves the same for every scope. Formula: `Tube*` in `ogsr_engine/Include/pip_dlssg_math.h`.

| Command | Range | Default | Meaning |
| :--- | :--- | :--- | :--- |
| `r_3dss_pip_pupil` | 0 to 2 | 1 | Strength: scales the image shift (0 = off, the static PSO/SUSAT funnel returns) |
| `r_3dss_pip_pupil_shift` | 0 to 8 | 3.5 | Image shift, in glass radii, per glass radius of eye offset from the axis (0 = the image stays). The whole glass is dark from a shift of 1 + field radius + edge; 1.6 was the default before the closing tunnel |
| `r_3dss_pip_pupil_edge` | 0.01 to 1 | 0.08 | Width of the image edge, in glass radii: the softness of the shadow's border (0.08 = sharp, 0.3-0.4 = soft gradient) |
| `r_3dss_pip_pupil_relief` | 0 to 3 | 1 | Tunnel strength: scales the eye distance change (share of the aim-pose distance); 0 = no tunnel |
| `r_3dss_pip_pupil_tunnel` | 0 to 2 | 2 | 2 = exit-pupil model (below; no field circle, `r_3dss_pip_pupil_relief` scales the distance term); 1 = closing tunnel: field radius = (1 - change × relief / close)², 0 from `close` on, the soft edge closing with it (`TubeFieldRadiusClosing`, `TubeFieldWithEdge`); 0 = the curve before it, 1 / (1 + 8 × relief × change), which never reaches 0 |
| `r_3dss_pip_pupil_exit` | 0.02 to 1 | 0.08 | Exit-pupil model: exit-pupil radius in glass radii; the eye offset is measured in it, so smaller = stronger reaction to small moves |
| `r_3dss_pip_pupil_depth` | 0.02 to 2 | 0.25 | Exit-pupil model: eye distance change (share of the aim-pose distance) at which the edge of the glass is gone; smaller = a tighter tunnel when the eye is too far or near |
| `r_3dss_pip_pupil_ring` | 0 to 2 | 0.15 | Exit-pupil model: far tube end shifted by the eye offset (glass radii per exit-pupil radius); with `r_3dss_pip_pupil_tilt` it sets the sharp crescent (`r_3dss_pip_pupil_edge` wide) on the side away from the shift |
| `r_3dss_pip_pupil_tilt` | 0 to 60 | 15 | Exit-pupil model: far tube end shifted by the scope tilt against the aim pose (glass radii per radian; `s3ds_pip_rest_dir`), towards the side the muzzle swung to: a turn gives a crescent, a translation a gradient, a move along the line of sight a tunnel |
| `r_3dss_pip_pupil_soft` | 0.05 to 2 | 0.3 | Exit-pupil model: width of the soft gradient on the eye's side, in glass radii (the field circle moves half the eye offset away from the eye) |
| `r_3dss_pip_pupil_lose` | 0.2 to 5 | 2.5 | Exit-pupil model: eye offset in exit-pupil radii at which the whole image is gone (from half of it on); below, only the sides react |
| `r_3dss_pip_pupil_blur` | 0 to 0.3 | 0.06 | Exit-pupil model: largest defocus blur radius in glass radii (8 taps over the whole glass, the refracting rim through the same refraction, eased in); 0 = sharp. How much of it: √((blur_move × eye offset)² + (blur_depth × axial term)²), up to 1 |
| `r_3dss_pip_pupil_blur_move` | 0 to 3 | 0.7 | Exit-pupil model: how much an eye offset (a move while aiming) blurs the image; higher = a smaller move loses focus; 0 = moves keep focus |
| `r_3dss_pip_pupil_blur_depth` | 0 to 3 | 1 | Exit-pupil model: how much a wrong eye distance (the aim-in) blurs the image |
| `r_3dss_pip_pupil_close_near` | 0.02 to 1 | 0.12 | Closing tunnel, eye nearer than in the aim pose: the change at which the glass is fully dark (0.12 = 12% nearer) |
| `r_3dss_pip_pupil_close_far` | 0.05 to 3 | 1 | Closing tunnel, eye farther than in the aim pose: the change at which the glass is fully dark (1 = twice as far; a third farther leaves ~0.44 of the field) |
| `r_3dss_pip_pupil_info` | | | Prints dark share of the glass and image shift (now and peak), eye offset from the axis, eye distance, aim-pose distance (from geometry) and field radius |
| `r_3dss_pip_pupil_log` | 0 to 2 | 0 | 2 = one log line every frame while aiming (corrections too); 1 = one log line per frame for 1.5 s from the first PiP frame of an aim and 0.6 s after each shot through the scope (exit-pupil model: `os` = axial term, `przechyl` = scope tilt in degrees): time, aim factor, image shift, eye offset, eye distance / aim-pose distance, field radius, dark share; `STRZAL` marks a shot |

Sources: `ogsr_engine/Layers/xrRender/xrRender_console.cpp:113-129` (values), `:1036-1053` (commands); `pec_update_view` in `ogsr_engine/Layers/xrRender/SkeletonX.cpp:1250` (pupil block from :1284). The PiP image (and with it the shadow) starts at `r_3dss_pip_lens_ramp` of the raise-to-eye motion, so a lower value shows more of the approach.

### Per-weapon settings

`pip_scopes.ltx`: section = weapon section, keys `lens_scale`, `body`, `z_offset`. The related commands are `r_3dss_pip_cfg 0/1`, `r_3dss_pip_cfg_info`, `r_3dss_pip_cfg_save` and `r_3dss_pip_cfg_reload`. The file header describes them.

### Shader options

`shaders/r3/pip_optics_config.h` holds the glass, dispersion, rim and funnel parameters and `PIP_PUPIL_WALL_LIGHT` (how much the dark inside of the scope outside the image is lit; 0 = pure black), and can override `PIP_SCOPE_TRANSMISSION` (light transmission, 0.90 = 90%).

## ImmersionMotion

ImmersionMotion applies damped spring motion to the camera and HUD weapon. Hip-fire shots stay on the unswayed weapon ray. While aiming, the camera motion fades to `g_immersion_ads_keep` (always 0 with a 3D PiP scope), and the weapon keeps a reduced sway and roll, the same for every sight (iron sights and PiP scopes): roll ×0.88, rotation ×0.60, X/Y ×0.68 and Z ×0.76, each × `g_immersion_ads_wpn_scale` (default 0.75), limited to 5.2° yaw, 4.8° pitch, 13.6° roll and 24 mm sideways (`ogsr_engine/xrGame/ImmersionMotion.cpp:575-578`, `:799-806`); these amounts follow the aim factor with a ~0.18 s lag, so the motion from before aiming carries into the aim-in. The hip and aiming springs are set apart and blended by the aim factor (`:761-762`): the hip uses `g_immersion_wpn_stiffness`/`_damping` (defaults 0.65 / 1.3, heavier than the PR #8 1.0 / 1.0), aiming only `g_immersion_ads_stiffness`/`_damping` (defaults 1.0 / 0.65, a small overshoot), so a heavier hip leaves the aim as it is. The front of the weapon leads a camera turn, from the hip and aiming (`g_immersion_ads_lead`); from the hip with the PR #8 amount and progressively, light on slow turns and full on fast ones (`g_immersion_hip_turn`, `g_immersion_hip_turn_soft`). While aiming the weapon hangs on a hinge: it turns about the wrist of the hand on the trigger (bone `r_hand` of the hands model, or `bip01_r_hand`) and rolls about the bore (the weapon's fire point); a camera turn no longer slides it sideways, so the eyepiece swings off the eye axis and the PiP exit pupil reacts. Weapons whose models lack the hand bone or a fire point keep the earlier pivots on the sight line (`:858-899`). Each aim-in starts from an approach error (`g_immersion_aim_settle`) and a mount (`g_immersion_aim_mount`): as the weapon leaves the hip it also goes forward on the arms, then comes back in one smooth move until the stock beds at the shoulder, differently each time. Each shot while aiming gives a different springy kick (`g_pip_kick`).

| Command | Type | Range | Default | Description | Source |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `g_immersion_motion` | Integer | 0 to 1 | 1 | Enables ImmersionMotion; 0 disables it. | `ogsr_engine/xrGame/console_commands.cpp:1831`; `ogsr_engine/xrGame/ImmersionMotion.cpp:22` |
| `g_immersion_weight_scale` | Integer | 0 to 1 | 1 | Enables weapon-mass scaling for weapon motion. | `ogsr_engine/xrGame/console_commands.cpp:1832`; `ogsr_engine/xrGame/ImmersionMotion.cpp:23` |
| `g_immersion_cam_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for camera movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1833`; `ogsr_engine/xrGame/ImmersionMotion.cpp:24` |
| `g_immersion_wpn_scale` | Float | 0.0 to 2.5 | 1.0 | Master scale for HUD weapon movement and impulses. | `ogsr_engine/xrGame/console_commands.cpp:1834`; `ogsr_engine/xrGame/ImmersionMotion.cpp:25` |
| `g_immersion_wpn_roll` | Float | 0.0 to 2.5 | 1.0 | Scale for weapon roll motion and roll impulses. | `ogsr_engine/xrGame/console_commands.cpp:1835`; `ogsr_engine/xrGame/ImmersionMotion.cpp:26` |
| `g_immersion_wpn_stiffness` | Float | 0.4 to 2.5 | 0.65 | Stiffness multiplier of the weapon springs from the hip (aiming: `g_immersion_ads_stiffness`). Lower is heavier and slower; 1.0 = PR #8. | `ogsr_engine/xrGame/console_commands.cpp:1836`; `ogsr_engine/xrGame/ImmersionMotion.cpp:27`, `:761` |
| `g_immersion_wpn_damping` | Float | 0.5 to 1.8 | 1.3 | Damping multiplier of the weapon springs from the hip (aiming: `g_immersion_ads_damping`). Higher bounces less; 1.0 = PR #8. | `ogsr_engine/xrGame/console_commands.cpp:1837`; `ogsr_engine/xrGame/ImmersionMotion.cpp:28`, `:762` |
| `g_immersion_cam_stiffness` | Float | 0.4 to 2.5 | 1.0 | Stiffness multiplier for camera springs. | `ogsr_engine/xrGame/console_commands.cpp:1838`; `ogsr_engine/xrGame/ImmersionMotion.cpp:29` |
| `g_immersion_ads_keep` | Float | 0.0 to 0.35 | 0.0 | Amount of camera motion retained in ADS; PiP ADS forces it to zero. | `ogsr_engine/xrGame/console_commands.cpp:1839`; `ogsr_engine/xrGame/ImmersionMotion.cpp:30` |
| `g_immersion_ads_wpn` | Integer | 0 to 1 | 1 | Enables weapon motion while aiming; 0 fades it to zero (rigid ADS). | `ogsr_engine/xrGame/console_commands.cpp:1840`; `ogsr_engine/xrGame/ImmersionMotion.cpp:31` |
| `g_immersion_ads_wpn_scale` | Float | 0.0 to 2.0 | 0.75 | Scale for weapon motion while aiming. | `ogsr_engine/xrGame/console_commands.cpp:1841`; `ogsr_engine/xrGame/ImmersionMotion.cpp:32` |
| `g_immersion_shot_axis` | Integer | 0 to 1 | 0 | Scope axis: 1 = shots and the PiP scope image follow the visible weapon, sway included (see below); 0 = shots ignore the sway. | `ogsr_engine/xrGame/console_commands.cpp:1842`; `ogsr_engine/xrGame/ImmersionMotion.cpp:50` |
| `g_pip_aim_align` | Float | 1 to 6 | 3 | PiP scope aim-in: sideways/up-down position and rotation reach the aim pose this many times faster than the distance, so the scope reaches the eye axis first and then comes to the eye (the pupil shadow shows a tunnel). 1 = vanilla. | `ogsr_engine/xrGame/console_commands.cpp:1843`; `ogsr_engine/xrGame/ImmersionMotion.cpp:51`; `ogsr_engine/xrGame/HudItem.cpp:918` |
| `g_pip_kick` | Float | 0 to 3 | 1 | Visual kick of the weapon on each shot while aiming (any sight): muzzle up and a little sideways about the shoulder (`g_immersion_kick_shoulder`), roll about the bore, push towards the eye, eyepiece down. Every shot differs (`ShotKickPeaks`: ±30% rise, random side and roll; wider on the move, narrower crouched) and the weapon bounces about twice before it settles (spring 34 rad/s, damping 0.32, ~0.4 s). Scaled by the weapon's `cam_dispersion` (`PipKickRecoilScale`). Applied after the cached sway, so bullets and camera recoil are unchanged. Needs `g_immersion_motion 1`. 0 = off. | `ogsr_engine/xrGame/console_commands.cpp:1844`; `ogsr_engine/xrGame/ImmersionMotion.cpp:52`, `:965`, `:1002`; `ogsr_engine/xrGame/WeaponMagazined.cpp:833` |
| `g_pip_kick_axes` | Integer | 0 to 1 | 1 | 1 = each kick axis springs back at its own rate (pitch as before, sideways slower and less damped), so the weapon comes back along a curving path and the lens shadow comes from different sides; the peaks are the same. 0 = one spring for all axes (before). | `ogsr_engine/xrGame/console_commands.cpp:1858`; `ogsr_engine/xrGame/ImmersionMotion.cpp:45`, `:87-90` |
| `g_pip_romeo_support` | Liczba całkowita | 0 lub 1 | 1 | W ADS PiP Romeo włącza wpływ obu barków i obrót wokół dłoni zależny od prędkości widoku. Wartość 0 pozwala sprawdzić samą reakcję lokalną z warstwami animacji i zdarzeniami. | [Próba A/B](../docs/migracja/14_PODPARCIE_DLONI.md) |
| `g_pip_scope_axis` | Liczba całkowita | 0–1 | 1 | W ADS PiP pierwszeństwo ma reakcja myszy z `scope-axis`. Od #391 PSO i SUSAT w trybie źrenicy 2 korzystają też z ruchu sceny pod siatką i geometrii cienia. 0 przywraca wybór trybu z #389. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1847) · [Test](../docs/migracja/19_OBROT_SCOPE_AXIS.md) |
| `g_pip_trigger_pivot` | Liczba całkowita | 0–1 | 1 | Przy `g_pip_scope_axis 1` obrót w poziomie i pionie wokół spustu, przechył wokół lufy i brak osobnego dosunięcia od myszy. 0 przywraca prowadzenie #392. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1848) · [Test](../docs/migracja/25_PRZECHYL_W_ADS.md) |
| `g_pip_return_speed` | Liczba | 0 lub 0.5–2.5 | 1.35 | Szybkość powrotu po zatrzymaniu myszy. 0 przywraca odpowiedź #393. Dodatnie wartości poniżej 0.5 działają jak 0.5. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1849) · [Test](../docs/migracja/23_OSTROSC_I_ODBICIE_ADS.md) |
| `g_pip_rebound` | Liczba | 0–0.25 | 0.12 | Odbicie przy powrocie. 0 oznacza tłumienie krytyczne. Działa przy włączonym powrocie wokół spustu. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1850) · [Test](../docs/migracja/23_OSTROSC_I_ODBICIE_ADS.md) |
| `g_pip_romeo_366` | Liczba całkowita | 0–1 | 1 | Przy `g_pip_scope_axis 0` wartość 1 wybiera ruch #366 z hamowaniem #389. Przy 0 działają wcześniejsze ustawienia `g_pip_romeo_momentum` i `g_pip_romeo_pan`. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1848) · [Test](../docs/migracja/18_ADS_I_OSTROSC.md) |
| `g_pip_brake` | Liczba | 0–2 | 1 | Siła dodatkowej reakcji dłoni przy zmianie prędkości myszy. 0 wyłącza tę reakcję. Wymaga `g_pip_scope_axis 0`, `g_pip_romeo_366 1` i podparcia. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1849) · [Test](../docs/migracja/18_ADS_I_OSTROSC.md) |
| `g_pip_blackout` | Liczba | 0–32 | 1 | Czułość winiety na obrót broni w ADS z aktywnym okularem 3D. 0 usuwa wkład obrotu, 0.25 daje duży zapas, 1 zachowuje skalę #396, 4–8 uwidacznia drobne ruchy. Zostawia przesunięcie obrazu, chód i sterowanie bez zmian. Starsze pole ekranowe zachowuje ograniczenie do 8. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1853) · [Pomiar](../docs/migracja/26_KROK_I_CZULOSC_LUNETY.md) |
| `g_pip_walk_optics` | Liczba | 0–2 | 1 | Podążanie obrazu i zejście oka z osi podczas kroku w ADS PiP z okularem 3D. 0 wyłącza obie składowe kroku. Przy `g_immersion_shot_axis 1` pozostaje sam cień od kroku. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1854) · [Opis](../docs/migracja/26_KROK_I_CZULOSC_LUNETY.md) |
| `g_pip_move_blur` | Liczba | 0–1 | 0.55 | Utrata ostrości przy ruchu myszy lub chodzeniu w ADS. 0 wyłącza składnik ruchu. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1854) · [Test](../docs/migracja/23_OSTROSC_I_ODBICIE_ADS.md) |
| `g_pip_move_time` | Liczba | 0.03–1.5 | 0.16 | Sekundy do 10% siły po ustaniu ruchu. Mniej oznacza szybszy powrót. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1855) · [Test](../docs/migracja/23_OSTROSC_I_ODBICIE_ADS.md) |
| `g_pip_shot_blur` | Liczba | 0–1 | 0.8 | Utrata ostrości po każdym strzale, również przy wyłączonym kopnięciu modelu. 0 wyłącza składnik strzału. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1856) · [Test](../docs/migracja/23_OSTROSC_I_ODBICIE_ADS.md) |
| `g_pip_shot_time` | Liczba | 0.03–1.5 | 0.22 | Sekundy do 10% siły po ostatnim strzale. Mniej oznacza szybszy powrót. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1857) · [Test](../docs/migracja/23_OSTROSC_I_ODBICIE_ADS.md) |
| `g_pip_springs` | Liczba całkowita | 0–1 | 1 | 0 wyłącza sprężyny obrotu myszy w ADS PiP, zachowując rozmycie i reakcję na strzały. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1858) · [Test](../docs/migracja/24_SPREZYNY_I_PROG_RUCHU.md) |
| `g_pip_move_threshold` | Liczba | 0–5 | 0.5 | Próg rozmycia od myszy w stopniach zmiany kierunku w ciągu 100 ms. 0 przywraca pobudzenie po każdej korekcie. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1859) · [Test](../docs/migracja/24_SPREZYNY_I_PROG_RUCHU.md) |
| `g_pip_turn_stiffness` | Liczba | 0.5–2.5 | 1.12 | Mnożnik częstotliwości obu sprężyn przy spuście. 1 zachowuje tempo #395. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1860) · [Test](../docs/migracja/25_PRZECHYL_W_ADS.md) |
| `g_pip_roll_stiffness` | Liczba | 0–2.5 | 1.40 | Mnożnik częstotliwości przechyłu wokół lufy w wariancie z osią spustu. 0 wyłącza przechył, 1 daje tempo #392. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1861) · [Test](../docs/migracja/25_PRZECHYL_W_ADS.md) |
| `g_pip_romeo_momentum` | Liczba całkowita | 0 lub 1 | 1 | Przy `g_pip_romeo_366 0` włącza prowadzenie wybrane przez `g_pip_romeo_pan` przy aktywnym podparciu. Wartość 0 przechodzi do wyprzedzenia przodu z #366. | [Próba porównawcza](../docs/migracja/17_PROWADZENIE_PIP.md) |
| `g_pip_romeo_pan` | Liczba całkowita | 0 do 2 | 1 | 1 łączy ruch z bazy i część szybkiej reakcji przodu. 2 wyłącza tę szybką składową. 0 przywraca prowadzenie #368. Wymaga `g_pip_romeo_366 0`, aktywnej obsługi PiP Romeo, podparcia, pędu i `g_immersion_ads_wpn`. | [Porównanie wariantów](../docs/migracja/17_PROWADZENIE_PIP.md) |
| `g_pip_aim_path_log` | Liczba całkowita | 0 lub 1 | 0 | Podstawowy zapis podczas celowania PiP obejmuje względne zmiany myszy w grze, widok, model i okular. Limit wynosi 30 s łącznego ruchu HUD w PiP lub 4800 kroków na uruchomienie. 1 przedłuża zapis i włącza dodatkowe dane. | [Opis pomiaru](../docs/migracja/17_PROWADZENIE_PIP.md) |
| `g_immersion_ads_lead` | Integer | 0 to 1 | 1 | Turn direction of the weapon, from the hip and aiming: 1 = the front leads a turn, 0 = it lags behind (the PR #8 hip behaviour). While aiming the weapon turns about the hand on the trigger. | `ogsr_engine/xrGame/console_commands.cpp:1846`; `ogsr_engine/xrGame/ImmersionMotion.cpp:33`, `:651` |
| `g_immersion_hip_turn` | Float | 0 to 4 | 1 | Hip fire: scale of the turn-driven weapon rotation (1 = the PR #8 amount, with the front leading); above 1 the hip yaw/pitch limits grow (12° / 9.75° at 2). | `ogsr_engine/xrGame/console_commands.cpp:1847`; `ogsr_engine/xrGame/ImmersionMotion.cpp:34`, `:655` |
| `g_immersion_hip_turn_soft` | Float | 0 to 1 | 0.35 | Hip fire: share of the turn rotation on slow turns; it grows to the full amount on fast flicks (camera turn speed 1.5 to 6 rad/s), so the front only sways lightly in normal aiming around and swings more on a jerk. | `ogsr_engine/xrGame/console_commands.cpp:1848`; `ogsr_engine/xrGame/ImmersionMotion.cpp:35` |
| `g_immersion_ads_stiffness` | Float | 0.4 to 2.5 | 1.2 | Aiming: stiffness multiplier of the weapon springs at full aim, independent of the hip setting (1.14 = PR #8 with the hip at 1.0). Higher reacts and settles faster. The shot kick has its own springs. | `ogsr_engine/xrGame/console_commands.cpp:1849`; `ogsr_engine/xrGame/ImmersionMotion.cpp:37`, `:761` |
| `g_immersion_ads_damping` | Float | 0.3 to 1.2 | 0.85 | Aiming: damping of the weapon's yaw/pitch springs at full aim (0.69 = PR #8; 0.40 overshoots ~25%, 0.55 ~13%, 0.65 ~7%, 0.8 ~2%); roll and position keep their ratios. Independent of `g_immersion_wpn_damping`. | `ogsr_engine/xrGame/console_commands.cpp:1850`; `ogsr_engine/xrGame/ImmersionMotion.cpp:36`, `:762` |
| `g_immersion_aim_settle` | Float | 0 to 3 | 1 | Aim-in approach error: when aiming starts the weapon arrives off its aim pose and settles on a spring. Still: low (the image enters the eyepiece from the top) and a little far; after moving or turning in the last ~0.5 s: further, to the side the motion carried it, plus a per-aim random part (`AimApproachError`). 0 = off. | `ogsr_engine/xrGame/console_commands.cpp:1851`; `ogsr_engine/xrGame/ImmersionMotion.cpp:38`, `:667` |
| `g_immersion_aim_settle_time` | Float | 0.3 to 3 | 1 | Scale of the settle time of the approach error (1 = ~0.4 s still, ~1 s after moving). | `ogsr_engine/xrGame/console_commands.cpp:1852`; `ogsr_engine/xrGame/ImmersionMotion.cpp:39` |
| `g_immersion_aim_mount` | Float | 0 to 3 | 1 | Aim-in mount (any sight): as the weapon leaves the hip it also goes forward on the arms, then comes back in one smooth move (smootherstep, no hold) until the stock beds at the shoulder. Still and standing: 4.5 cm, bedded at 0.5 s; walking or running: further and longer; after a camera turn: from the side of the turn; crouched: less and shorter; a quick re-aim with the weapon still near its aim pose: almost none; plus a per-aim random part (`AimMountProfile`, `AimMountDecay`). The same for every weapon (a per-weapon term has a hook, `kMountWeight`). 0 = off. | `ogsr_engine/xrGame/console_commands.cpp:1853`; `ogsr_engine/xrGame/ImmersionMotion.cpp:40`, `:689-729` |
| `g_immersion_aim_mount_time` | Float | 0.3 to 3 | 1 | Scale of the mount's time (1 = 0.5 s still). | `ogsr_engine/xrGame/console_commands.cpp:1859`; `ogsr_engine/xrGame/ImmersionMotion.cpp:46` |
| `g_immersion_aim_pivot` | Liczba | 0–1 | 0.3 | W starszym wariancie ustawia punkt od nadgarstka (0) do wylotu lufy (1). Przy aktywnym obrocie wokół spustu w ADS PiP nie jest używany. | [Rejestracja](../ogsr_engine/xrGame/console_commands.cpp#L1869) · [Obrót](../ogsr_engine/xrGame/ImmersionMotion.cpp#L675) |
| `g_immersion_ads_push` | Float | 0 to 3 | 1 | Aiming on the arms: the support hand pushes the front the way the weapon swings -- a swing right also pushes it forward, left pulls it back, less (`AdsPushZ`, from the sway angles the springs hold) -- so the eye distance lives and corrections leave different shadows. 0 = off. | `ogsr_engine/xrGame/console_commands.cpp:1855`; `ogsr_engine/xrGame/ImmersionMotion.cpp:42` |
| `g_immersion_ads_push_pitch` | Float | -3 to 3 | 1 | Aiming on the arms: a pitch slides the stock along the shoulder, forward/back by -0.30 m/rad x this; the sign is adjustable if up and down feel swapped. | `ogsr_engine/xrGame/console_commands.cpp:1856`; `ogsr_engine/xrGame/ImmersionMotion.cpp:43` |
| `g_immersion_ads_breath` | Float | 0 to 3 | 1 | Breathing while aiming: a slow cycle (0.25 Hz, faster after moving) of 1.2 mm along the line of sight, 0.5 mm up/down and 0.15 deg pitch, up to 2.5x after moving (`AdsBreathing`). 0 = off. | `ogsr_engine/xrGame/console_commands.cpp:1857`; `ogsr_engine/xrGame/ImmersionMotion.cpp:44` |
| `g_immersion_kick_shoulder` | Vector | ±0.5 m | `0,-0.1,-0.1` | Shoulder pivot of the shot kick, metres from the eye (right, up, forward); an approximation, the models have no stock point. Syntax: `g_immersion_kick_shoulder 0,-0.1,-0.1`. | `ogsr_engine/xrGame/console_commands.cpp:1860`; `ogsr_engine/xrGame/ImmersionMotion.cpp:48`, `:904` |
| `g_immersion_hinge_info` | Command | | | At the next full aim (opening the console ends the aim) prints once, to the console and log, the points relative to the eye in cm (right, up, forward): the hand, the bore, the current turn pivot and the kick shoulder, with `MISSING` when the model lacks the hand bone (`r_hand` or `bip01_r_hand`) or the fire point. | `ogsr_engine/xrGame/console_commands.cpp:1861`; `ogsr_engine/xrGame/ImmersionMotion.cpp:916` |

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
