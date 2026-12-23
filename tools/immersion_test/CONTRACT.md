# ImmersionMotion replay autotest contract

The interface between the engine replay code (`ogsr_engine/xrGame/ImmersionReplay.cpp`) and the scripts in this folder.

*Timing clarification and benchmark contract by GPT-6.3 Astra.*
*Menu input extension by Kimi K3.2 Flash*

## Replay script (`.imr`, UTF-8 text, one command per line, `#` starts a comment)

| Command | Meaning |
|---|---|
| `fixed_dt <seconds>` | Optional, first line(s) only. Step for replay input and ImmersionMotion in seconds (0 = real frame time). World physics and zoom progress still use game time. |
| `settle <ms>` | Optional. Wait after the level is loaded and the actor exists before the flash (default 3000). |
| `cmd <console command...>` | Run a console command (e.g. `cmd cfg_load pip_test`). |
| `cmd pip_bench replay` | Leading command for moving scope benchmarks. Use a positive `fixed_dt`. The replay controls zoom and movement. For a replay named `foo.csv`, read real frame times from counted rows in `foo.bench.csv`. |
| `wait <ms>` | Do nothing for this long. |
| `mouse <dx> <dy> <ms>` | Inject this total raw mouse delta (same units as `IR_OnMouseMove`), spread linearly over `<ms>`; carry the remainder so the per-frame integer deltas sum exactly to dx/dy. `<ms>` 0 = all in one frame. |
| `mouse_smooth <dx> <dy> <ms>` | Same, with a smoothstep velocity profile (ease in/out). |
| `action <name> down\|up` | Press/release a game action by its key-binding action name (e.g. `wpn_zoom`, `forward`, `back`, `lstrafe`, `rstrafe`, `sprint`, `crouch`, `wpn_1`..`wpn_6`). Goes through the normal actor input path, as if the bound key was pressed. |
| `key <name> down\|up` | Press/release a physical key or mouse button by its engine key-table name (`keyboards` in `xr_level_controller.cpp`, e.g. `kB`, `mouse1`; case-insensitive). `down` on an unheld key marks the key injected in `CInput` so `iGetAsyncKeyState(dik)` returns true, then calls `Level().IR_OnKeyboardPress(dik)`; `down` while already held is ignored. Every following played frame while held calls `Level().IR_OnKeyboardHold(dik)`. `up` on a held key clears the injected state, then calls `Level().IR_OnKeyboardRelease(dik)`; `up` when not held is ignored. This goes through the normal `CLevel` input routing (UI dialogs, bindings, actor) and works without window focus, because dispatch does not use `KeyUpdate` and the key state comes from the `iGetAsyncKeyState` overlay. Unknown key names fail at load time with an `immersion_replay: error` log line. |
| `cursor <x> <y>` | Move the UI cursor to 1024x768 virtual coordinates (clamped to 0..1024 and 0..768) and send a hover (`WINDOW_MOUSE_MOVE`) event to the current main input dialog, if one exists. A following `key mouse1 down` then `key mouse1 up` clicks at that position. |
| `give <section>` | Spawn one inventory item for the actor via the `g_spawn_to_inventory <section>` console command, the same route fixture setup uses. If `<section>` does not exist in game settings, log `immersion_replay: error ... section does not exist ...` and keep running. |
| `marker <label>` | Write `<label>` into the CSV `marker` column for this frame and a log line. |
| `quit` | Stop the replay, flush the CSV, write the done line, quit the game. |

Execution: leading `cmd` lines run when settling starts, once the level and actor are ready; later commands run in order; `mouse*` and `wait` take time, everything else is instant. All held actions and all held injected `key` keys are released when the replay ends, is aborted (including `immersion_replay_stop`), hits an error or unloads its level. Releasing an injected key clears its `CInput` overlay entry and sends `Level().IR_OnKeyboardRelease(dik)`; the overlay is also cleared on every cleanup path, so it never has an effect when no replay is running.

## Start

- Console: `immersion_replay <file> [csv_out]`; `immersion_replay_stop` aborts.
- Command line: `-immersion_replay <file>` arms it; it starts once a level is loaded, the actor exists and `settle` ms passed. Use `-start server(<save>/single/alife/load) client(localhost)` last.
- `<file>` relative paths resolve against `$app_data_root$` (`_appdata_`). Default CSV: `_appdata_\immersion_replay\<script-name>_<yyyymmdd_hhmmss>.csv`.

## Log lines (game log, exact prefixes)

- `immersion_replay: start <script> csv=<absolute csv path>`
- `immersion_replay: flash frame=<n>`
- `immersion_replay: marker <label> frame=<n>`
- `immersion_replay: done frames=<n> csv=<absolute csv path>`
- `immersion_replay: error <message>`

## Sync flash

On replay start, after leading `cmd` lines: at least 3 consecutive presented frames and 100 ms with a full-screen solid white overlay (drawn on top of everything, HUD included). CSV rows for those frames have `marker` = `flash`. Remaining commands start on the frame after the flash.

## CSV (comma-separated, header row, `.` decimal point, one row per rendered frame from the first flash frame to the end)

Fixed columns, in this order:

`frame,t_ms,dt,zoom,z,pip,in_dx,in_dy,cam_yaw,cam_pitch,actions,marker`

- `frame`: 0-based from the first flash frame. `t_ms`: ms since the first flash frame. `dt`: the step used by ImmersionMotion this frame (seconds).
- `zoom`: weapon zoom/aim progress 0..1 as the engine has it; `z`: the ADS blend ImmersionMotion uses; `pip`: 1 if a 3D PiP scope is active.
- `in_dx,in_dy`: mouse delta injected this frame. `cam_yaw,cam_pitch`: actor camera angles (radians). `actions`: held actions joined with `+` (empty if none). `marker`: label or empty.

Then for each channel, in this order: `cam_roll, cam_pitch_s, cam_y, cam_surge, cam_lat, wpn_yaw, wpn_pitch, wpn_roll, wpn_x, wpn_y, wpn_z`,
five columns `<ch>.tgt,<ch>.x,<ch>.v,<ch>.out,<ch>.clamp`:
spring target, spring position, spring velocity, final value applied after scale/ADS multiplier/limit, and `1` if the limit/soft clamp reduced it by more than 1 % this frame (else `0`).
Units: radians for angles, metres for positions. Missing channel in a build: empty cells.

### Menu input extension columns

*Menu input extension by Kimi K3.2 Flash*

After all of the columns above (including the fixture telemetry columns when present), every motion CSV appends these 17 columns in this order:

`ui_menu,cursor_x,cursor_y,hud_yaw,hud_pitch,hud_roll,hud_x,hud_y,hud_z,shot_yaw_err,shot_pitch_err,active_section,addon_flags,scope_section,inv_count,hud_state,ammo`

- `ui_menu`: 1 when HUD UI exists and has a `MainInputReceiver`, else 0. `cursor_x,cursor_y`: current UI cursor position in 1024x768 virtual coordinates (`GetUICursor()->GetCursorPosition()`, 0 if no cursor object).
- `hud_yaw,hud_pitch,hud_roll` (radians, `getHPB` of `rel`) and `hud_x,hud_y,hud_z` (metres, `rel.c`): attached HUD item 0 (`g_player_hud->attached_item(0)` `m_item_transform`) expressed in the camera basis as `rel = inverse(camBasis) * m_item_transform`, where `camBasis` is the HUD camera matrix (`Cameras().hud_camera_Matrix` in first-person view, `Cameras().camera_Matrix` otherwise) with translation zeroed. `m_item_transform` has world-space rotation axes and a camera-relative origin, so multiplying on the left by `inverse(camBasis)` puts both its rotation and offset into the camera frame; turning the camera with an unchanged item pose leaves all six values constant. All six cells are empty when there is no attached item 0 or no active camera.
- `shot_yaw_err,shot_pitch_err` (radians): signed offset between the fire direction returned by `CActor::g_fireParams` for the active `CHudItem` and the active camera direction. Yaw uses `atan2(-x, z)` and the error is wrapped to [-pi, pi]; pitch uses `atan2(y, sqrt(x*x + z*z))`. Both cells are empty when no weapon or no active camera is present.
- `active_section`: section name (`cNameSect`) of the active inventory item, or empty if no item is active. `addon_flags`: integer `CWeapon::GetAddonsState()` bitmask (0 when no weapon). `scope_section`: attached scope section (`GetScopeName()`, falling back to the weapon section like `scope_id`), or empty when no scope is attached or no weapon is active. `inv_count`: total number of items in the actor's inventory list (`inventory().m_all.size()`). `hud_state`: `GetState()` of the active `CHudItem` (0 when the active item is not a HUD item). `ammo`: `GetAmmoElapsed()` of the active weapon (0 when no weapon).
- None of these names repeats an unconditional column from the fixed header. When a replay is also a `pip_bench replay` benchmark, `active_section` equals the bench `host_id` and `scope_section` equals bench `scope_id` for a scoped weapon; those bench columns only exist in benchmark CSVs, so the new columns are still written for regular replays.

## Replay benchmark CSV

After the leading `cmd pip_bench replay`, use `marker seg:<name>` to start a timed segment. Names must match `[A-Za-z0-9_-]{1,32}`. Another segment start replaces the current segment. Use `marker seg_end` to stop counting before the cooldown. Ordinary markers still label frames. The supplied scenarios assume hold-to-zoom. The static bench reserves the tag `replay` for this mode.

The sibling `.bench.csv` starts with the static bench columns and adds `replay_frame,play_frame,seg_name,marker,flash,zoomed,last_sample`. Join to the motion CSV using `replay_frame`. Use `frame_ms` only where `counted=1`. This excludes flash frames, frames outside segments, stale render snapshots and invalid durations. Zoom cycles deliberately include transitions and unzoomed frames.

In the bench CSV, `pip` records the console setting and `pip_ran` records whether the renderer ran the pass. The motion CSV's `pip` instead describes whether the scope was active. A frame outside the aiming phase can legitimately have the setting enabled and no scope pass.

Bench `t_ms` resets at each segment start. Outside segments it measures elapsed replay time. Use the motion CSV's `t_ms` for video alignment. The final row (`last_sample=1`) ends at Present and omits the post-Present tail. End the last segment before `quit` to exclude that partial sample.

### Fixture telemetry

*Author — OpenAI GPT-6.3 Astra*

Benchmark replays append `level,weather,actor_x,actor_y,actor_z,god_mode,host_id,scope_id,dynamic_zoom,pip_fov,opt_mask` to the motion CSV. Positions refer to the actor. A built-in sight uses its host section ID. Read the optimization mask as a seven-character string in the order combine_direct, details_cull, lens_bounds, light_faces, mrt_trim, skip_dead, sun_frustum. See `ogsr_engine/xrGame/ImmersionReplay.cpp:289,804`. The optional launch argument `-scope_inventory` writes a CSV-formatted sibling with extension `.inventory` from the merged settings before the first flash. The runner gives it a stable filename separate from the motion and timing CSVs.

For the generated Phase 5 setup probes, use this leading directive after `cmd pip_bench replay` with `-scope_inventory` and an isolated copy of the GA test save.

```text
# fixture <scene> <dry|rain> <pip|control>
fixed_dt 0.01
settle 3500
cmd pip_bench replay
cmd scope_fixture <source> <scope> <runtime_host> <level> <x> <y> <z> <yaw> <pitch> <cycle> <seconds>
```

The header is the first line of the scenario. Camera angles are radians. The clock fixes environment lighting in seconds since midnight. Simulation and AI continue on game time. Only use surveyed walkable positions on the loaded map. A level change aborts setup. The benchmark begins after the new item is active, teleport has reset velocity, and the settle period has elapsed. A setup timeout or rejected attachment fails the launch. The runner restores the profile and checks the save. Run setup only on disposable installs, since it modifies the live actor and weather until exit.

The motion CSV also includes `env_seconds,rain_density,zoomed,active_id`. The ID must match the equipped object in the log. It can differ between runs. Even an identical section name can correspond to a new object after attachment. The renderer setting stays on for both paths. Controls require actual zoom with no PiP activity. The generator and checker agree on 100 counted stationary frames. The setup gate accepts at most 0.15 world units of displacement from a surveyed target, 0.0001 radians of angular error, and 0.001 units of movement after settling. Check measured rain density ≤ 0.001 for dry and ≥ 0.5 for rain. The setup gates do not establish image correctness.

## Tagged capture extension

*Author — OpenAI GPT-6.3 Astra*

`-scope_capture` with a replay benchmark reapplies the 60 FPS cap after benchmark initialization and before input starts. The benchmark restores its saved settings on exit. The flag is absent from timing runs. See `ImmersionReplay.cpp` at `PipBench_ReplayStart` and `xr_ioc_cmd.cpp:388,526` for the cap token and registration.

After the flash, the D3D11.1 present hook writes the low 16 bits of the play index followed by their complement, least significant bit first, in 32 black or white 8 × 8 cells along the top left. Supported scripts must stay below 65,536 play frames. The decoder rejects ambiguous cells, reversed order, mismatched dimensions and missing tags. Only the first sample per ID enters comparison. The top-left 256 × 8 strip is blacked out before downsampling. Compare exact play IDs, segment, injected input, pose, FOV, zoom and PiP state, then check an outside landmark. Never interpolate absent ticks. A recording repeat and a new ID with frozen content are separate observations. Raw video PTS and engine present times have distinct origins.

For a configured fixture, `cmd scope_wheel up` and `cmd scope_wheel down` during playback inject a +120 or −120 wheel delta through `CLevel::IR_OnMouseWheel`. They are replay directives. GA handles magnification through the script callback in `Level_input.cpp:64`. Actor keyboard actions alone cannot change it because `CWeapon::ZoomChange` returns immediately for 3DSS in `Weapon.cpp:1287–1295`. Require the actual PiP FOV to change in both directions. Use the script hash and recorded FOV trace to reproduce the sweep.

## Inventory sections column (inv_sections)

*Author — Kimi K3.2 Flash*

Every replay motion CSV appends `inv_sections` as the last CSV column, after all other columns (after `ammo` on builds with the menu input extension columns). Its value is sorted `section:count` entries of all items in the actor's `inventory().m_all` (`std::map` key order), joined by `;` (section names contain no CSV delimiter characters). Duplicate sections appear once with their count, so a lost item can be told apart from a duplicated weapon; an empty inventory writes an empty cell.
