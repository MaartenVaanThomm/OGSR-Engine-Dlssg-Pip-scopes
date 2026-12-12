# ImmersionMotion replay autotest contract

The interface between the engine replay code (`ogsr_engine/xrGame/ImmersionReplay.cpp`) and the scripts in this folder.

*Timing clarification and benchmark contract by GPT-6.3 Astra.*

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
| `marker <label>` | Write `<label>` into the CSV `marker` column for this frame and a log line. |
| `quit` | Stop the replay, flush the CSV, write the done line, quit the game. |

Execution: leading `cmd` lines run when settling starts, once the level and actor are ready; later commands run in order; `mouse*` and `wait` take time, everything else is instant. All held actions are released when the replay ends or is aborted.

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

## Replay benchmark CSV

After the leading `cmd pip_bench replay`, use `marker seg:<name>` to start a timed segment. Names must match `[A-Za-z0-9_-]{1,32}`. Another segment start replaces the current segment. Use `marker seg_end` to stop counting before the cooldown. Ordinary markers still label frames. The supplied scenarios assume hold-to-zoom. The static bench reserves the tag `replay` for this mode.

The sibling `.bench.csv` starts with the static bench columns and adds `replay_frame,play_frame,seg_name,marker,flash,zoomed,last_sample`. Join to the motion CSV using `replay_frame`. Use `frame_ms` only where `counted=1`. This excludes flash frames, frames outside segments, stale render snapshots and invalid durations. Zoom cycles deliberately include transitions and unzoomed frames.

In the bench CSV, `pip` records the console setting and `pip_ran` records whether the renderer ran the pass. The motion CSV's `pip` instead describes whether the scope was active. A frame outside the aiming phase can legitimately have the setting enabled and no scope pass.

Bench `t_ms` resets at each segment start. Outside segments it measures elapsed replay time. Use the motion CSV's `t_ms` for video alignment. The final row (`last_sample=1`) ends at Present and omits the post-Present tail. End the last segment before `quit` to exclude that partial sample.
