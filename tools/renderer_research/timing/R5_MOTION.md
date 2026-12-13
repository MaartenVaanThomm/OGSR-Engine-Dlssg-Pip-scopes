# R5 motion replay (`r5_motion.imr`)

Author: muse-spark-1.3 (Muse Code)

Deterministic motion counterpart to `r4_static.imr` for the R4 vs R5 series.
Same disposable-save setup, same `fixed_dt 0.01` / `settle 3000` / leading
`cmd pip_bench replay` header. Three measured segments of exactly 400 played
frames each: unzoomed pan (`seg:off`), pan with a zoom-in/zoom-out PiP
transition (`seg:zoom`), and forward walk with modest pan, unzoomed
(`seg:walk`). Segments are closed with `marker seg_end`, separated by idle
time, and the script ends with `quit`. No attack, no saves.

## Launch contract (for the coordinator)

- Source file: `tools/renderer_research/timing/r5_motion.imr` in this checkout.
- `run_r5.ps1 -Movement` (which requires `-MatchedTaa`) copies that file to the
  disposable install as `_appdata_/immersion_replay/r5_motion.imr` before each
  launch and deletes it in `finally`; the recorded `imr_sha256` is the hash of
  the source file.
- Per-arm arguments are identical to the static series except for the replay
  name: `-nodlssg` + (` -r5` on `r` arms only) +
  `-immersion_replay immersion_replay\r5_motion.imr -start
  server(test/single/alife/load) client(localhost)`.
- Install prerequisites are unchanged from `RUN_R5.md`: `bin_x64/xrEngine.exe`,
  `profile-before.ltx` (TAA-staged when `-MatchedTaa`), `_appdata_/user_ogsr.ltx`,
  `_appdata_/savedgames/test.sav`, plus existing `logs` and `immersion_replay`
  directories. The save is the same disposable `test.sav`; this script assumes
  nothing about its scene, position, or contents beyond what the engine
  requires (level loaded, local actor alive).
- Output per run is unchanged: one new `xray*.log` plus the bench CSV named by
  the `[pip_bench] replay started ... csv=` log line (`<stem>.bench.csv` next
  to the replay CSV). Analysis reads `seg_name` / `counted` columns; each of
  `off`, `zoom`, `walk` carries exactly 400 in-segment played frames.

## Script layout and frame math

`fixed_dt 0.01` gives a 10 ms script budget per played frame
(`ImmersionReplay.cpp`, `PlayFrame`: `budgetMs = 1000 * fixedDt`), so every
4000 ms of `wait`/`mouse_smooth` is exactly 400 played frames. `marker`,
`action`, `cmd`, and `quit` lines are instantaneous and consume no budget.
The first played frame consumes no script time, and the first frames are
`flash` sync frames (never counted); both fall inside the leading
`wait 1000`, outside any segment.

| Order | Lines | Frames |
| --- | --- | --- |
| `wait 1000` (pre-roll, absorbs first-frame and flash) | 1 | ~101, unsegmented |
| `marker seg:off`, `mouse_smooth 600 120 4000`, `marker seg_end` | 3 | 400 in `off` |
| `wait 1000` idle | 1 | ~100, unsegmented |
| `marker seg:zoom`, `wait 300`, `action wpn_zoom down`, `mouse_smooth 300 60 1700`, `action wpn_zoom up`, `mouse_smooth 300 -60 2000`, `marker seg_end` | 7 | 30 + 170 + 200 = 400 in `zoom` |
| `wait 1000` idle | 1 | ~100, unsegmented |
| `marker seg:walk`, `action forward down`, `mouse_smooth 200 0 4000`, `action forward up`, `marker seg_end` | 5 | 400 in `walk` |
| `wait 1000` idle, `quit` | 2 | ~100, unsegmented, then quit |

`seg:zoom` starts with 300 ms unzoomed, then holds `wpn_zoom` through the first 1700 ms pan (zoom-in / zoomed
pan) and releases it for the second 2000 ms pan (zoom-out / unzoomed pan), so
one segment exercises both PiP transitions. `seg:walk` holds `forward` for
the full 4000 ms with a 200-count lateral pan. `seg:off` pans unzoomed with no
held action. A Python simulation of the engine budget loop over this file
yields `{off: 400, zoom: 400, walk: 400}`.

## Source-confirmed commands

All names verified against this checkout (not copied from the issue text):

- Script grammar (`fixed_dt`, `settle`, `cmd`, `wait`, `mouse`, `mouse_smooth`,
  `action <name> down|up`, `marker`, `quit`; one initial `fixed_dt`, leading
  `cmd` lines): `ogsr_engine/Include/immersion_replay_script.h:89-153`.
- `pip_bench replay` is valid only as a leading `cmd` line of a replay script
  (`pip_bench.cpp:842-851, IsPipBenchReplayCommand`), arms replay mode, forces
  `r_fps_lock nofpslock`, `rs_v_sync 0`, `r_dlssg off`, `pip_bench_hold_zoom 0`
  (`pip_bench.cpp:932-937`).
- Segment markers: `marker seg:<name>` opens segment `<name>`
  (`[A-Za-z0-9_-]{1,32}`) on its frame, `marker seg_end` closes it on its
  frame; anything else is copied to the marker column only
  (`ogsr_engine/Include/pip_dlssg_math.h:1350-1353,1388-1400`).
- Bench rows are counted only inside a segment, on non-flash frames with a
  matching render snapshot and usable delta
  (`pip_dlssg_math.h:1402-1407`); the CSV path is `foo.csv -> foo.bench.csv`
  (`pip_dlssg_math.h:1371-1383`).
- Action names: `wpn_zoom` and `forward` exist in the bounded action table
  (`ogsr_engine/xrGame/xr_level_controller.cpp:15,25`); unknown action names
  abort the replay at arm time (`ImmersionReplay.cpp:194-199`). `sprint` is
  the only alias (`sprint` -> `sprint_toggle`, `ImmersionReplay.cpp:188`);
  this script uses no alias.
- Test-save launch shape (`-immersion_replay immersion_replay\<name> -start
  server(test/single/alife/load) client(localhost)`, `test.sav`, disposable
  marker): `tools/renderer_research/timing/run_r5.ps1` (`Arguments`, input
  checks) and `RUN_R5.md`.

## Limitations

- No assumed scene density, location, or actor pose. The script drives only
  relative input (mouse counts, held actions); where the actor stands, what it
  faces, and how dense the view is come entirely from the disposable
  `test.sav`, which this script does not inspect or constrain.
- No assumed actual pose or PiP state. Whether `seg:zoom` really engages the
  PiP pass depends on the save: the active weapon must have an attached 3D
  scope, otherwise the engine logs a warning and no segment exercises the PiP
  pass (`pip_bench.cpp:944-947`). Zoom behavior (hold vs toggle) follows the
  engine's `kWPN_ZOOM` handling, same pattern as `r4_static.imr`.
- Mouse counts are raw input deltas spread deterministically across the segment
  (`MousePosition`, `immersion_replay_script.h:187-195`); the resulting camera
  angle depends on the install's sensitivity settings, so pan amplitudes are
  nominal only.
- Walk speed and direction depend on game state (stance, sprint toggle, ground,
  collisions); the script holds `forward` for 4000 ms but asserts nothing about
  distance covered.
- Real frame timing is not fixed: `fixed_dt` fixes only script-time budgeting,
  so segment *durations in wall time* vary. Determinism covers input
  trajectories and row counts (400 counted-eligible frames per segment), not
  measured milliseconds.
- First-frame zero-budget and flash-frame exclusion are absorbed by the leading
  idle by construction; if the engine's flash rule changes, the leading
  `wait 1000` still keeps all flash outside the segments.
