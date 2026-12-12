# Synthetic GPU interval reconciliation

**Author — GPT-6.1 Terra (Codex)** · 12 December 2026

This Python 3.10+ standard-library tool validates and reconciles offline synthetic interval data. It does not collect GPU timestamps or establish that unresolved time is idle.

```powershell
python tools/renderer_research/timing/reconcile.py tools/renderer_research/timing/example.json
python -m unittest discover -s tools/renderer_research/timing -v
```

The CLI writes indented JSON to stdout on success (exit 0), or a JSON `error` object to stderr on invalid input or file errors (exit 1). The callable API is `reconcile(data)` in `reconcile.py`; it returns the same result object or raises `ValidationError`. The CLI also rejects duplicate JSON object keys.

## Input contract

All objects have exactly the fields described below; extra and missing fields are errors. IDs and reasons are nonempty strings. Integers exclude booleans. Ticks are nonnegative raw integers; `frequency_hz` is a positive integer. No timestamp conversion or wraparound is performed. Intervals have positive duration and use `[start, end)`; touching edges are permitted.

- Top level: `frequency_hz`, boolean `disjoint`, nonnegative integer `dropped_records`, `expected_views`, `observed_views`. Disjoint must be false and dropped records zero. At least one expected view is required.
- A view key is `{ "frame": nonnegative integer, "view": "main" or "pip", "invocation": nonnegative integer }`. Keys uniquely identify views. Both view lists contain objects `{ "key": key, "root": span }`; every expected view must occur exactly once among observations. View list order is immaterial.
- Each expected root is an independently supplied schema node `{ "id": string, "children": [schema nodes] }`. Children specify the complete ordered list of direct children; sibling IDs must be unique. The same ID may occur under different parents.
- Every observed span repeats the enclosing view `key`. An enabled span is `{ "id": string, "key": key, "status": "enabled", "start": integer, "end": integer, "children": [observed spans] }`. A disabled span is `{ "id": string, "key": key, "status": "disabled", "reason": string, "children": [observed spans] }`. Its children must also be explicitly disabled with reasons. The root must be enabled.
- Observation children must match the schema exactly in number, ID and order, including disabled spans and their descendants. Enabled children must be contained in their parent, ordered, and nonoverlapping. Missing, duplicate, unexpected, mismatched, overlapping or out-of-bounds observations reject the entire input; no partial accounting is returned.

## Output contract

The output has `frequency_hz` and `views`, in observed-view order. Each view repeats its `key` and has a recursive `root`. Enabled spans report `id`, `status`, `start`, `end`, `duration_ticks`, `covered_ticks`, `unresolved_ticks`, and `children`. Covered ticks sum only direct enabled child durations; unresolved ticks are the parent duration minus that sum. Disabled spans report `id`, `status`, `reason`, and `children`, with no ticks. Unresolved time includes all portions not covered by enabled direct children, including any disabled work; it is not evidence of GPU idleness. The example's Render is 1000 ticks, with 940 covered and 60 unresolved; its nested gap has 240 covered and 160 unresolved.

## Provisional R4CAP game logs

`python tools/renderer_research/timing/r4_log.py path/to/game.log` extracts R4CAP v1 records from mixed logs and prints JSON. Exit 0 means every explicit enabled-to-summary session passed validation; exit 1 means incomplete or invalid data (or an input error). The callable API is `parse_log(lines)` in `r4_log.py`. Record keys and values are strict; unrelated log lines are ignored. Records outside a session, malformed records, duplicate keys or records, missing counterparts, events, and nonzero pending, dropped, invalid, error or cancellation counts prevent qualification. A summary is required. Pending is the adapter's estimate, not a proof of complete coverage.

Samples and copy records are matched by frame, view and invocation, regardless of arrival order. Each sampled frame must contain main alone or nonoverlapping pip then main with equal frequency. Marker ordering and interval accounting are checked with `reconcile`; Gbuffer, gap, lights and combine must have positive duration. Only t0=t1, t4=t5 and t6=t7 may coincide. Reports sum per-view counts, logical read/write copy bytes, and render, Gbuffer, gap, lights, combine and unresolved durations in milliseconds. Copy errors invalidate that record's byte totals. These are observed hooks and descriptor-derived sizes, not independent submission coverage or measured memory traffic. The marker schema comes from the same adapter; this report makes no performance claim and does not establish independent coverage.

Successful main copy records require three observed and issued copies and no skips. PiP requires either one observed and issued copy or one skip. Read and write bytes must match; skipped copies have zero bytes, while issued bytes are positive multiples of four, bounded by the issued count times 16384 × 16384 × 4. Frame and detail fields are unsigned 32-bit integers; other decimal fields are unsigned 64-bit integers.

For captures made with `-r4_capture_pip_window`, pass `--pip-window` to require 256 main frames per session, a PiP/main pair in the first recorded frame, and unique contiguous invocation IDs within each session. The invocation base may differ between sessions and records may arrive out of order. Every sample still requires its matching copy record. The callable equivalent is `parse_log(lines, pip_window=True)`; the default retains generic capture validation.

## Stationary replay qualification

`python tools/renderer_research/timing/stationary.py LOG BENCH_CSV --mode control|queries|gap|sun|draw|cpu|cpu-detail` checks a replay recorded with `-r4_stationary`. It writes a JSON report to stdout and exits 0 on success; invalid input produces `qualified: false`, an error and exit 1. The input paths must be the same bench CSV named in the log. This is a CPU-only validator.

The CSV must include `play_frame` and the appended `engine_frame` on every row. The log must contain exactly one `R4ALIGN start <engineFrame>`, matching the first `seg:still` row. Replay and engine frames must each be consecutive throughout the CSV; logged marker frames match `replay_frame`. Replay start, completion, marker and bench summary logs must agree with the CSV and report success. The 400 rows from `seg:still` to just before `seg_end` must be counted, aimed, snapped, PiP enabled and run, zoomed, and have neither flash nor last-sample flags. Their `play_frame` values must be 250 through 649; replay frames can start later due to flash frames. The logged fixed step must be 0.01 seconds. No other rows may be counted. The report includes the mean and nearest-rank p95 of these rows' `frame_ms` for diagnostics, not GPU timings. `matched_frame_ms` separately reports count, mean and nearest-rank p95 for the 256 rows at offsets 64 through 319 in every mode.

Control permits no R4CAP or R4DRAW records. Queries requires one qualified `r4_log.py` PiP-window session and exactly one PiP/main pair on each of the 256 engine frames starting 64 frames after the marker. Draw requires one complete `overlap/r4_draw.py` block for the PiP/main pair at `seg:still` plus `--draw-offset N` replay rows, default 64; N must be 64..319 inclusive. The validator checks the block's frame against that row's `engine_frame`, and reports it as `capture_start_engine_frame`. The Python API accepts the same offset as `validate(..., draw_offset=N)`. The CLI option is only accepted in draw mode; other modes retain their fixed capture window. `matched_frame_ms` remains the 256-row window at offsets 64..319. Conflicting capture types, extra sessions or alignment records are rejected. These checks do not prove independent GPU submission coverage.

Gap mode has the queries contract and also requires exactly one `R4GAP <frame> <pip|main> <invocation> <g0> <g1> <g2> <g3> <g4> <g5> <g6>` record per sample, matched by frame, view and invocation in any arrival order. Fields are unsigned decimal integers; frame is 32-bit and invocation and ticks are 64-bit. Each sample must satisfy `t2 <= g0 <= g1 <= g2 <= g3 <= g4 <= g5 <= g6 <= t3`; ties are valid. Other modes reject R4GAP records.

The capture's `gap_views` reports per-view count, mean and nearest-rank p95 in milliseconds for the ordered intervals `light_wait_occq`, `scene_part1`, `depth_decision`, `wallmarks`, `rain`, `sun`, `emissive`, and `tail`, bounded by successive points from `t2` through `t3`. Tick differences exactly partition the parent gap before conversion. These boundaries can include optional skipped work; a span alone does not establish that work executed.

`sun` extends `gap`: for every measured frame and view it requires `R4SUN frame view qpc_frequency calc_enqueue calc_begin calc_end draw_enqueue draw_begin draw_end sync_begin ready flush_begin flush_end`, followed by three `R4CAS frame view index enqueue begin end finish_begin finish_end execute_begin execute_end` records in index order (0, 1, 2). Values are unsigned 64-bit decimal ticks; every CPU QPC tick and the frequency must be positive, and the frequency must remain constant. CPU records cover every measured frame/view exactly once, in ascending frame order with PiP then main; successive view intervals from calc enqueue through flush end cannot overlap. Calc enqueue precedes sync begin, which can occur before calc begin or draw enqueue. Calculation and drawing follow their own enqueue/begin/end order and drawing completes before ready. Each cascade recording interval (enqueue, begin, end) is contained in draw begin through draw end; cascade recordings can overlap. Finish and Execute occur later within flush begin through flush end, in cascade index order, with each Execute ending before the next Finish begins. Inline work uses enqueue equal to begin.

Each query sample also needs `R4SUNGPU frame view invocation t0 t1 t2 t3 t4 t5`, matched independently of arrival order. The three playback intervals are `(t0,t1)`, `(t2,t3)`, and `(t4,t5)` within the sun interval bounded by gap markers 4 and 5 (zero-based). `sun_views` reports per-view count, mean and nearest-rank p95 for CPU scheduling, worker duration, wait, flush, cascade Finish and Execute, each GPU playback interval, and the sun interval remaining after subtracting playback. CPU QPC and GPU query ticks use their own frequencies; their absolute timestamps are never compared.



CPU mode requires exactly one whitespace-delimited decimal QPC record sequence:

```text
R4CPU begin <firstFrame> <frequency>
R4CPU view <frame> <pip|main> <begin> <static0> <static1> <dynamic0> <dynamic1> <light0> <light1> <sync|apply> <rain0> <rain1> <sync|apply|off> <sun0> <sun1> <end>
R4CPU present <frame> <start> <end>
R4CPU end <lastFrame> 256
```

The view and present records repeat for 256 consecutive frames at marker offsets 64–319, with PiP then main then Present for each frame. Frequency is positive; ticks and frequency fit nonnegative signed 64-bit integers. Ticks are nondecreasing across all active spans, views, Presents and frames. A disabled sun uses `off 0 0`; PiP cannot use `apply`. Errors, missing, extra or reordered records and other capture types reject the run. R4CPU records are rejected in other modes.

The CPU capture reports call count, mean and nearest-rank p95 in milliseconds per view for the full view, static, dynamic, light, rain by mode (`rain_sync` or `rain_apply`) and enabled sun by mode, plus Present CPU. These are CPU-side elapsed intervals; they do not attribute GPU latency.


CPU detail mode (`--mode cpu-detail`, or `cpu_capture(records, first, detailed=True)`) retains the CPU contract and inserts these records:

```text
R4CPU sun <frame> <pip|main> <calc0> <calc1> <draw|inline|none> <work0> <work1> <flush0> <flush1>
R4CPU swap <frame> <start> <end>
```

Each sun record immediately follows its view line. Each swap record follows main and precedes Present, with its interval between the main end and Present start. For sync sun, the optional calculation wait is `0 0` when absent; otherwise it precedes exactly one draw wait or inline render interval, followed by a flush interval. All active intervals are ordered and contained in the parent sun span. Apply and off sun use `0 0 none 0 0 0 0`. The report adds per-view `sun_calc_wait`, `sun_draw` or `sun_inline`, `sun_flush`, and `sun_unassigned` call statistics for sync sun, and `swap_wait` statistics. The residual is the parent sun duration less its nonoverlapping detail intervals; do not add the parent to its breakdown. The calc statistic counts only observed waits. Draw and inline counts reflect their respective occurrences. These timings are CPU elapsed time, not GPU latency.
