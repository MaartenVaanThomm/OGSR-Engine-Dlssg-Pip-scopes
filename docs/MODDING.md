# Modding guide: adding PiP (true 3D) scopes to a weapon

Step-by-step for a modder. Engine-side details are in [ARCHITECTURE.md](ARCHITECTURE.md); console commands and defaults are in [.github/PIP_DLSSG.md](../.github/PIP_DLSSG.md).

A weapon shows a true PiP scope only when all of these hold:

1. its HUD model has a 3D lens mesh using the scope shader (`models_lense_scope`, element 0 has `scopelense(true)`);
2. its config has `3dss_enabled = true` and the `3d_*` lens parameters;
3. `s3dss.script` runs every frame (wired into `bind_stalker.script`);
4. `g_3d_scopes 1` and `r_3dss_pip 1`.

On vanilla weapons scopes stay 2D.

---

## 1. HUD model: the lens mesh

- In the weapon's HUD model (.ogf), the scope glass must be a separate surface whose shader is `models_lense_scope` (the shipped [models_lense_scope.s](../Game/Resources_SoC_1.0006/gamedata/shaders/r3/models_lense_scope.s) just re-exports the `3dss` shader from [3dss.s](../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss.s)). The engine detects the lens by the `scopelense` flag on element 0, not by the mesh name.
- The lens texture (`t_base` of that element) decides the shader variant and the eyecup/pupil treatment — the name is matched case-insensitively:
  - contains `susat` -> `3dss_reticle_susat` geometry + pixel shader, 3D eyecup + exit pupil;
  - contains `3dss_pso` -> `3dss_reticle_pso` pixel shader, 3D eyecup + exit pupil;
  - anything else (`g36`, `fn2000`, `ft2000`, `f2000`, `rpg`, `pgo`, `bino`, ...) -> generic `3dss_reticle`, no growing eyecup.
- The lens UVs must map affinely onto the lens disc (UV (0.5, 0.5) = lens center): the engine fits center/axis/radius from the mesh on the CPU for the eyecup. Keep the 2D reticle overlay in the `u > 1.5` region of the texture, as the stock shaders expect.

## 2. Weapon config keys

In the weapon section (SoC config, e.g. `gamedata\config\weapons\wpn_*.ltx`):

```ini
[wpn_example]
; ...
scope_status          = 2                 ; 1 = scope params in this section, 2 = attached scope (scope_name)
scope_name            = wpn_scope_example ; only for scope_status = 2
scope_lense_hud_fov   = 0.6               ; HUD FOV factor while aiming through the lens; must be > 0 for PiP HUD handling
3dss_enabled          = true              ; enables the 3D scope path (read by s3dss.script)
; lens parameters, read from the weapon section first, then the scope section (s3dss.script):
3d_zoom_factor        = 4                 ; magnification, exported in s3ds_param_2.y/.w
3d_min_zoom           = 0
3d_reticle_size       = 4
3d_eye_relief         = 4
3d_exit_pupil         = 0.3
3d_ffp                = 0
3d_reflection_hue     = 0
3d_image_type         = 0
3d_reticle_type       = 0
3d_dirt_intensity     = 0
3d_chroma_power       = 0.02
3d_lens_color         = 1, 1, 1
3d_liquid_glass       = 0                 ; liquid-glass rim strength
3d_liquid_glass_width = 0.075
3d_reticle_offset     = 0, 0              ; aim-point correction, "x, y"
3d_nvg_blur           = false
3d_parallax_shadow    = true
3d_see_through        = true
3d_thermal_pixelation = true
3d_chromatism         = true
```

`scope_dynamic_zoom = true` (optional, with optional `zoom_step_count` and `min_zoom_k` after it) marks a scope whose zoom is driven by script — see section 5.

The engine-side zoom for fixed-zoom scopes comes from the usual `scope_zoom_factor` / `ironsight_zoom_factor` keys; `CWeapon::Is3dssEnabled()` additionally requires `s3ds_param_2.w != 0` (set by the script), no grenade-launcher mode, and `g_3d_scopes 1`.

## 3. Script wiring: `s3dss.script`

Copy [s3dss.script](../Game/Resources_SoC_1.0006/gamedata/scripts/s3dss.script) into `gamedata\scripts\` and call it every frame from `actor_binder:update` in `gamedata\scripts\bind_stalker.script`:

```lua
function actor_binder:update(delta)
    ...
    if s3dss then s3dss.update() end
end
```

`s3dss.update()` checks `g_3d_scopes`, reads `3dss_enabled` from the active weapon, picks the scope section (`scope_status` 1/2), and exports `s3ds_param_1..4` + `mark_number` via `shader_set_custom_param`. When no 3D scope is active it writes `s3ds_param_2.w = 0`, which turns the 2D texture path back on.

## 4. Console settings

```text
g_3d_scopes 1        ; master switch for 3D scopes (AF_3D_SCOPES)
r_3dss_pip 1         ; true PiP: second scene render through the lens
r_3dss_pip_3d_body 1 ; real 3D scope body/weapon around the enlarged glass
```

Then tune (defaults in brackets, full table in [PIP_DLSSG.md](../.github/PIP_DLSSG.md)): `r_3dss_pip_res_scale` [0.80], `r_3dss_pip_lens_scale` [1.85], `r_3dss_pip_hud_fov` [55], `r_3dss_pip_scope_size` [0.55], `r_3dss_pip_z_offset` [0], `r_3dss_pip_lens_ramp` [0.5], plus the eyecup (`r_3dss_pip_eyecup*`) and exit-pupil (`r_3dss_pip_pupil*`) groups.

After changing any shader, delete the shader cache (`_appdata_\shaders_cache`) or the old compiled shaders keep being used.

## 5. Fixed-zoom vs dynamic-zoom scopes

- **Fixed zoom** (default): the engine zoom factor (`zoom_factor`/`scope_zoom_factor`) sets the scope FOV; `s3dss.script` writes the configured `3d_zoom_factor` into `s3ds_param_2.w`. The PiP view is rendered at `FOV/zoomFactor`, and the lens shader adds its digital zoom/parallax on top as before.
- **Dynamic zoom** (`scope_dynamic_zoom = true`, OGSR GA style): the script keeps the *current* zoom in `s3ds_param_2.w` every frame and the engine zoom factor stays 1.0. The engine then renders the scope view at `base FOV / current zoom` and exports `s3ds_pip_params.y = 2`, so the lens shader skips its own digital zoom and parallax — a true optical zoom (`PipScope_ScopeFov`, `ogsr_engine/xrGame/Weapon.cpp`). Without this, low-zoom settings render the PiP view at base FOV and the shader's digital zoom flips the image.

## 6. Per-weapon tuning: `pip_scopes.ltx`

Optional overrides in `gamedata\config\pip_scopes.ltx`, section = weapon section:

```ini
[wpn_svd]
lens_scale = 1.35    ; like r_3dss_pip_lens_scale, 1.0..2.5
body       = 0.8     ; like r_3dss_pip_eyecup_body, 0..1 (SUSAT/PSO lenses)
z_offset   = 0.0     ; like r_3dss_pip_z_offset, -0.15..0.20 m
```

Used only when `r_3dss_pip_cfg 1` (default). In game, with the weapon raised to the eye: `r_3dss_pip_cfg 0`, adjust the console values, `r_3dss_pip_cfg_save` writes them for the weapon in hands, `r_3dss_pip_cfg 1` re-enables the file. `r_3dss_pip_cfg_info` prints the section and current values; after hand-editing the file during a game use `r_3dss_pip_cfg_reload`.

## 7. Reference pack: SWR scopes

A worked example of everything above is `scopes_swr.zip` in the [`scopes` release](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/scopes): HUD models with lens meshes, weapon configs with `3dss_enabled` and the `3d_*` keys, and SWR's `unique_items.ltx` scope keys, on top of SWR 1.5. It needs SWR 1.5: its weapon HUDs use SWR's separated hands (`[actor_hud*]` in SWR's `actor.ltx`, `wpn_hand_*.ogf`); on vanilla SoC without SWR the game crashes in `player_hud_motion_container::load` ([player_hud.cpp:37](../ogsr_engine/xrGame/player_hud.cpp#L37), null model dereferenced at :118) when the first weapon is drawn.

To test a modded weapon the same way: build the SWR test install with your pack (`tools\setup_swr_test.ps1 -LensPack <pack>`), spawn the weapon in game (`cfg_load pip_test`, then attach the scope), and scan the log with `tools\check_scope_test_log.ps1` — see [SCOPE_TEST_PLAN.md](SCOPE_TEST_PLAN.md).

## 8. Troubleshooting

| Symptom | Likely cause / fix |
| :--- | :--- |
| Scope stays 2D (flat texture) | One of the four conditions in the intro is missing: lens mesh without `models_lense_scope`/`scopelense`, `3dss_enabled` absent or false, `s3dss.script` not called every frame (so `s3ds_param_2.w` stays 0), or `g_3d_scopes`/`r_3dss_pip` off. Check the log for `[PiP cfg]`/`[PiP eyecup]` lines. |
| Wrong reticle shader variant (PSO lens looks generic, or SUSAT gets the wrong funnel) | Routing is by **lens texture name**: it must contain `3dss_pso` (PSO family) or `susat` (lowercase match). Rename the lens texture, then clear `_appdata_\shaders_cache`. |
| Image in the lens flipped or wrongly scaled at low zoom | Dynamic-zoom scope without `scope_dynamic_zoom = true`, or the script not writing the current zoom into `s3ds_param_2.w`. The engine then renders the PiP view at base FOV while the shader still applies digital zoom. |
| Eyecup doesn't grow / exit pupil missing | Only `susat` and `3dss_pso` lenses get them (same name rule). Also needs `r_3dss_pip_eyecup 1`, `r_3dss_pip_3d_body 1`, and a lens mesh whose UVs fit affinely onto the disc; log lines `! [PiP eyecup] ...` tell what failed to calibrate. |
| Shader changes have no effect | Clear `_appdata_\shaders_cache` and restart. |
| Scope too small/large or misplaced | `r_3dss_pip_lens_scale` (glass), `r_3dss_pip_hud_fov` (fixed HUD FOV, 0 = derive from `r_3dss_pip_scope_size`), `r_3dss_pip_z_offset` (distance from the eye); per-weapon in `pip_scopes.ltx`. |
| Scope view too blurry/sharp | `r_3dss_pip_res_scale` (0.35..1, default 0.80; implemented as FOV scaling + UV zoom in the lens PS); `r_3dss_pip_smaa 1` for SMAA on the scope view. |
| Grass missing inside the scope | `r_3dss_pip_details 1` (default). |
| Sun shadows/rain look off in the lens | `r_3dss_pip_share_sun` / `r_3dss_pip_share_rain` reuse the main view's maps (faster, less exact); 0 = independent per-pass maps (default). |
