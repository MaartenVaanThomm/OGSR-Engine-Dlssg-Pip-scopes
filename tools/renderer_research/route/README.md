# Route validator (N0 milestone 2)

Author: Claude Sonnet 5.5 (AI-generated). Revised by Claude Haiku 5.5 (AI-generated): ray hit/miss handling, strict JSON output, sector lag limit 0.
Vulkan N0 preview section, `pip_policy`, `ads` phase and camera-path check added by Claude Sonnet 5.5 (`claude-sonnet-5-5`), 13 December 2026.

Offline checks for the route CSVs written by `immersion_route_capture 1`
(`ogsr_engine/xrGame/ImmersionReplay.cpp`, `WriteRouteSample`, commit `e46dd55dc`; file `<replay csv>.route.csv`).
Python standard library only. No graphics API, no vendor SDK, no game or GPU.

Status: run once against a real capture, `walk1` (Cordon, 1911 rows), which predates the camera-sector column
(commit `fd293314a`): every `sector` is the old invalid actor sector `4294967295`. It is kept as a negative control and
must fail the portal and sector checks while passing every route phase. The camera-sector column has been validated on four
post-fix captures of build `native-N0-20261213`: `route-a`, `route-b`, `capture-a` and `capture-b` (Cordon, `profiles/cordon.json`,
`portals/l01_escape_portal39.json`). All four pass every check with a measured sector lag of 0 frames, so
`sector_lag_frames` is set to 0 (the earlier limit was 2).

## Files

| File | Role |
| --- | --- |
| `route_validator.py` | Logic and CLI. Holds no portal data, route thresholds or tolerances. |
| `portals/l01_escape_portal39.json` | Portal 39 geometry and sectors, decoded from the Cordon level file portals chunk (chunk 4). Reusable format: any axis-aligned rectangle. |
| `profile.template.json` | Route expectations and limits. **Template: numbers are illustrative, review and freeze them before using as evidence.** |
| `profiles/cordon.json` | Frozen profile for `fixtures/cordon.imr`: 10 ms steps, exact 1911 rows (1901 play + 10 flash), weather `default_swtc_etalon`, phases stationary, pip, walk, turn (>= 45 deg), portal. |
| `fixtures/cordon.imr` | The route script (coordinator-authored `walk1.imr`, copied unchanged, SHA-256 pinned in the tests). No captured data. |
| `profiles/cordon-vulkan-n0-preview.json` | Vulkan N0 preview: same route limits as `cordon.json`, PiP forbidden, ADS verified from the weapon zoom factor, camera must follow the actor. Thresholds under `ads` are unverified until the first real preview capture. |
| `test_route_validator.py` | Synthetic positive and negative tests. All fixtures are generated in memory; no private assets. |

A missing or non-finite key in the profile, portal or tolerances file is a configuration error (exit 2). There are no silent defaults.

## Invocation

```
cd tools/renderer_research/route
python -B -m unittest discover -s . -p "test_*.py"                  # self-tests

# validate one route
python route_validator.py run1.route.csv --profile profiles/cordon.json --portal portals/l01_escape_portal39.json --out run1.report.json

# validate two routes and compare them as a pair (tolerances are mandatory with two CSVs)
python route_validator.py run1.route.csv run2.route.csv --profile profiles/cordon.json --portal portals/l01_escape_portal39.json --tolerances tol.json --out pair.report.json
```

Exit codes: 0 pass, 1 validation or comparison failure, 2 configuration error. `--portal` may be omitted to skip the portal check. The `--out` report is written with `allow_nan=False`: a non-finite value is a bug and stops the write rather than producing invalid JSON.
The JSON report holds errors, per-run phase windows (replay frames), PiP entries and exits, portal crossing rows and sector lag, per-frame metric summaries, marker frames, and for pairs the per-metric max, mean, worst frame, first frame over tolerance and drift slope.

## Per-run checks

| Area | Rejected when |
| --- | --- |
| Parsing | Header differs from the writer schema, wrong field count, non-numeric, NaN or Inf, BOM, NUL, invalid UTF-8, empty file, header only, missing final newline (truncated row) |
| Frames | `route_idx` or `replay_frame` not equal to the row index, `play_frame` not 0,1,2,... on non-flash rows, `dev_frame` step outside `[1, max_dev_frame_gap]`, `dev_time_global_s` decreasing or stepping too far, `script_t_ms` not `play_frame * fixed_dt_s * 1000`, row count outside bounds (`min_rows` = `max_rows` fixes it exactly), non-flash row count differing from `expected_play_frames`, flash rows after the replay started |
| Clock | `dev_time_ms` step differing from `dev_time_step_ms` (exact simulated step, -1 = off); the `dev_time_global_s` step in ms differing from the raw `dev_time_ms` step by more than `dev_time_ms_tol_ms` |
| Sector | Any non-flash row with `sector` -1 (renderer has none) or 4294967295 (pre-`fd293314a` actor sector) |
| Level | `level` differs from the profile in any row |
| Cuts | `cam_jump` above `max_cam_jump_m` or a recorded `cut` event outside `allowed_cut_play_frames`; recorded `cam_jump` differs from the distance recomputed from `cam_x/y/z` |
| Events | Recorded `pip_on/off`, `zoom_on/off`, `sector`, `weather` do not match the changes in the columns; unknown event names |
| Matrices | View rotation not orthonormal or mirrored, projection diagonal degenerate, eye position encoded in the view matrix differing from `cam_x/y/z` (`view_position_tol_m`, set negative to disable), `actor_dir` not unit length |
| Weather | Changes unless the profile allows it; any row differing from `expected_weather` when it is set |
| Markers | A required marker is missing, or out of order when `markers_ordered` |
| Phases | No actual stationary view, in-place turn, walk, PiP entry or PiP exit measured from the data (not from markers), or phases start out of the profile's `phase_order`. When `walk` precedes `turn` in the order, the turn must be a separate one starting at or after the end of the first walk |
| Portal | The actor chest (`actor_y + chest_offset_y`) and the camera must each cross the plane exactly once, in the portal direction, inside the rectangle, within `max_crossing_gap_frames`; enough frames outside before and inside after; any plane crossing outside the rectangle or in the wrong direction fails. The `sector` column is the renderer main-camera sector, so it is checked against the **camera** crossing row: `from_sector` on the row before it, `to_sector` not earlier than `sector_early_frames` before it and reached within `sector_lag_frames` after it |

## Pair comparison

Rows are paired strictly by `replay_frame`, and `replay_frame`, `play_frame` and `flash` must be equal on every paired row. The tool never shifts, resamples or re-aligns; a one-row offset fails as `pair_alignment`. The device clock starts after a variable load time, so the absolute `dev_time_global_s`, `dev_time_ms` and `dev_frame` of two runs differ by an arbitrary offset. That offset (B minus A) is reported under `metrics.dev_clock_offset` and is never judged; the `dev_time_global_s` tolerance applies to the relative clock error, each run's time since its own first row. Every tolerance is an explicit, user-supplied, non-negative number in a JSON file. All of these keys are required:

`row_count, marker_frame, window_frame, sector_lag_frames, cam_pos_m, actor_pos_m, actor_dir, view_abs, proj_abs, cam_jump_m, drift_slope_m_per_frame, script_t_ms, dev_time_global_s, dev_time_step_s, game_time_s, ray_m, pip_fov, zoom_factor`

Checks: row counts; exact `level`, `weather`, `env`, `state`, `pip`, `zoomed`, `pip_cvar`; exact per-frame event strings; marker names and order exactly, with frames within `marker_frame`; actor sector within `sector_lag_frames` of A; per-frame camera and actor position, direction, full view and projection matrices, `cam_jump`, script time, device time, game time, PiP FOV and zoom factor against their tolerances; frame-pacing difference per step (`dev_time_step_s`); static rays: a hit/miss mismatch on any ray column fails as `pair_ray_hit` with the count of mismatched frames and the first `replay_frame` (those frames are not measured as distances, so no infinite or NaN value is produced); distances (`ray_m`) are compared only where both runs hit; the slope of camera separation over the run (`drift_slope_m_per_frame`, catches drift that stays inside the per-frame tolerance); and the start and end frames of stationary, turn and walk windows, PiP entries and exits and the portal crossing within `window_frame`.
A tolerance of 0 means exact equality.

## Limitations

- Route agreement only. Matching camera, actor, timing, event and marker data does **not** show deterministic draw submission, identical images or identical object and LOD selection. Those need the separate capture and image checks. Every report carries this note.
- Thresholds in `profile.template.json` are placeholders and not derived from a real capture. `profiles/cordon.json` takes its turn thresholds from `walk1` (walking head bob stays below 0.04 deg of yaw per row; the large turn peaks at 2 deg per row). Tolerances are never defaulted.
- The writer's semantics were read from source only: `view_position_tol_m` (eye recovered from the row-vector view matrix equals `Device.vCameraPosition`) and the look-axis column used for yaw are assumptions to confirm on the first real CSV; disable the first with a negative value if it does not hold.
- The sector column is the renderer main-camera sector (R4 `last_sector_id`), not the actor's sector. The renderer-side lag between the camera crossing and the sector change is 0 frames on the four post-fix captures listed above; it has not been measured on other builds, levels or portals. The camera's rectangle test uses its own height, so the actor origin height has to keep both the chest (`+chest_offset_y`) and the eye inside the rectangle's y range.
- Phase detection: stationary needs every frame within the drift limits of the window's first frame; a turn is a run of rows whose per-row yaw change is at least `turn.min_step_deg` (gaps up to `turn.max_gap_frames`, ended by a direction reversal), starting on the last row before the yaw begins to change, with the net change at least `min_yaw_deg` and the camera inside a drift radius; walk needs consecutive horizontal actor steps in `[min_step_m, max_step_m]`. Slow walks below `min_step_m` are not walks.
- Crossings are found between consecutive rows by linear interpolation, so a fast crossing within one frame is interpolated, not sampled.
- Rays: hit or miss must match exactly; distance is compared only where both runs hit. The 3 m cap of the writer is not enforced.
- No GUI, plots or image analysis. Pair comparison covers two runs only.

## Vulkan N0 preview (PiP off)

*Section by Claude Sonnet 5.5 (`claude-sonnet-5-5`), 13 December 2026. Offline tests only; no capture of the preview exists yet.*

The preview replays the **same** `fixtures/cordon.imr` (same weapon, same ADS inputs) with the PiP pass off, native resolution, no AA and no frame generation. It is a reduced profile, not the delivery gate: `profiles/cordon.json` (PiP required) is unchanged and still fails a route without PiP.

```
python route_validator.py preview.route.csv --profile profiles/cordon-vulkan-n0-preview.json --portal portals/l01_escape_portal39.json --out preview.report.json
```

| Profile key | Meaning |
| --- | --- |
| `pip_policy` | Optional. Absent = `required` (frozen full profile, behaviour unchanged). `forbidden` rejects any row with `pip`, `pip_cvar` or `pip_fov` nonzero (error code `pip_active`) and needs `phase_order` without `pip` and `pip.min_entries` = `pip.min_exits` = 0. Other values are a configuration error. |
| `ads` | Required with `forbidden` or an `ads` phase. An ADS window is a run of non-flash rows with `zoom_factor >= min_zoom_factor` (weapon aim progress 0..1, recorded even with `r_3dss_pip 0`), at least `min_frames` long, with at least `min_off_frames_before` and `min_off_frames_after` rows below the threshold on each side (a route that starts or ends aimed has no ADS entry or exit). `require_zoomed_flag` also requires the `zoomed` column (3D scope attached and enabled) on `min_frames` rows of the window. |
| `walk.min_cam_path_m` | Optional. The best walk window must move the **camera** at least this far horizontally, so an actor that walks while the view stays put fails. |
| `phase_order` | `ads` is a valid phase (order checked like the others). |

Everything else is checked as for the full profile: exact row counts, 10 ms clock, weather, markers, actual stationary view, actual turn of at least 45 deg separate from and after the first walk, actual walk of at least 10 m, camera and actor crossing portal 39 once each, camera sector 15 on the row before the camera crossing and 4 on the crossing row (lag 0), `-1` and `4294967295` sectors rejected. Pair comparison needs two preview runs: a PiP-on run against a preview run fails on `pip`, `pip_cvar` and the projection, which is intended.

### Install configuration for the preview (verified in the engine source, branch `vulkan-native`)

| Setting | Where | Why |
| --- | --- | --- |
| `r_3dss_pip 0` | `_appdata_\user_ogsr.ltx` of the preview install (executed at startup, `x_ray.cpp:185-201`; cvar `xrRender_console.cpp:1016`, default 0 at `:92`) | Do not add `cmd r_3dss_pip 0` to the script: it is SHA-pinned. `pip_bench replay` saves and restores the cvar but does not set it (`pip_bench.cpp`, `PipBench_ReplayCommand`). |
| `g_3d_scopes 1` and the same scoped weapon as the full run | install config and save | `Is3dssZoomed` needs the 3D-scope flag and an attached 3DSS scope (`Actor.cpp:838`, `Weapon.cpp:2104`). It is set in `CActor::UpdateCL`, independent of the renderer and of `r_3dss_pip`, so `zoomed` and `zoom_factor` stay valid with PiP off. Without the scope `zoomed` is 0 and `require_zoomed_flag` fails the ADS check. |
| `r_aa_mode st_opt_off` | `user_ogsr.ltx` | The default is DLSS (`xrRender_console.cpp:36`). With AA off there is no jitter, so `proj` stays constant. Whether the Vulkan module registers this command is unverified. |
| native resolution | same `vid_mode`/window size as the R4 control; no upscaler | `r_aa_dlss_quality` and `r_3dss_scale_factor` only matter when DLSS is on. |
| frame generation off | automatic | `pip_bench replay` forces `r_dlssg off`, `rs_v_sync 0` and `r_fps_lock nofpslock` after the leading commands and restores them (`pip_bench.cpp`, `PipBench_ReplayStart`). Do not pass `-forcedlssgbridge`. |

Gotchas:

- With `r_3dss_pip 0` the camera FOV narrows during ADS (`CActor::currentFOV`, `Actor.cpp:770-780`; with PiP on it stays at `g_fov`). `proj0` and `proj5` therefore differ from the full profile during ADS. The view matrices do not. Do not compare a preview CSV with a full-profile CSV.
- `-1` in the `sector` column means the renderer returned no camera sector (`IRender_interface::get_camera_sector_id`, commit `fd293314a`; the base implementation returns invalid). The Vulkan renderer must override it with the sector of its camera, or every non-flash row fails and so does the portal check. Never fill it from the actor.
- The route writer (`WriteRouteSample`, `ImmersionReplay.cpp`, `e46dd55dc`/`fd293314a`) is not on `vulkan-native` yet. Its `pip_cvar` column reads `ps_r_3dss_pip`; it must link to the real cvar so the column is 0, not uninitialised.
- `cmd pip_bench replay` logs a warning when the active weapon has no attached 3D scope; treat that line as a failed preview setup.
- Thresholds under `ads` (0.95 for 30 rows, 30 rows off on each side) come from the script timing (700 ms stationary, 2500 ms ADS hold, 1100 ms release) and are unverified. Freeze them from the first real preview capture and keep an unseen run for validation.
