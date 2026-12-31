# Route validator (N0 milestone 2)

Author: Claude Sonnet 5.5 (AI-generated). Revised by Claude Haiku 5.5 (AI-generated): ray hit/miss handling, strict JSON output, sector lag limit 0.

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

## R5 DX12 Cordon diagnostics on the GA test machine

Added by GPT-6.3 Astra, 21 December 2026.

Use [Invoke-GaDiagnostic.ps1](Invoke-GaDiagnostic.ps1) for local iteration on the
pinned GA install. Run from the repository root in PowerShell 7 with a unique
tag and the path to your private candidate. Add `-DryRun` to see the selected
route and check command length without queuing a game. The runner takes
AgentMutex itself. Run each invocation separately, outside any other lock.

```powershell
& ./tools/renderer_research/route/Invoke-GaDiagnostic.ps1 -Tag zoom01 -Exe $candidate -Through Early -Frames 127,128
& ./tools/renderer_research/route/Invoke-GaDiagnostic.ps1 -Tag scope01 -Exe $candidate -Through Early -Frames 250,251 -DxDbg
& ./tools/renderer_research/route/Invoke-GaDiagnostic.ps1 -Tag turn01 -Exe $candidate -Through Turn -Frames 510,511
```

Choose the last **event** needed, including any observation period after the capture.
The runner extends the route for the highest requested play frame. The first
ten replay frames precede play frame zero. The cutoffs leave extra frames after capture.

| Through | Highest requested play frame | Last replay frame | Expected presents |
|---|---:|---:|---:|
| Early (zoom held) | 1–260 | 300 | 687 |
| Early or Turn (zoom released and camera turned) | up to 530 when short is insufficient | 560 | 947 |
| Walk or Acceptance (default), or any later capture | up to 1900 | 1910 | 2297 |

Use the existing full campaign for qualification, whole-route timing, delayed
faults, walk and doorway regressions. Keep the dedicated re-entry, hook,
negative-control and R4 runs. This helper cannot certify a milestone.
The engine's 512-character command buffer limits capture lists, especially
with `-DxDbg`. Split oversized lists or use the existing campaign.

The helper pins the original fixture, save, TAA profile and prefetch file.
It preserves the initial settle, fixed timestep and input history and ends by
issuing `quit`. The two shorter CSV hashes are SHA-256 over the full frozen
route's header and first 301 or 561 data rows, including original line endings.
The full route hash is unchanged. Check the actual images separately for every
new hypothesis. Route equality alone cannot establish visual parity.

Outputs go to `D:\BzExcluded\R5\R5-Scratch\DX12\<tag>`. The runner verifies existing GA and GQ junctions under D: against the physical folders in BzExcluded/R5. Temporary short paths under
`D:\GQ` move into that folder after exit. The staged script becomes `c.imr`
there. The shared `D:\GA` route stays untouched. Preserve valuable evidence
under `V:\BzExcluded\R5-Archive\DX12`, verify hashes and replay paths,
and release disposable outputs after each batch.
