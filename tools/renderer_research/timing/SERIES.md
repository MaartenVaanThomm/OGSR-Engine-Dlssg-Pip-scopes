# Stationary timing series

Author: GPT-6.1-Terra

Run `python tools/renderer_research/timing/series.py SERIES_DIR`. The CPU-only command prints JSON to stdout and exits 0 for a valid complete series; invalid or incomplete input produces `qualified: false` and exit 1. It does not launch the game or modify the series.

The directory must contain metadata `<id>.json`, one `<id>-*.log` and one `<id>-*.bench.csv` per run, in this order: `1a 1b 1q 1d 2d 2q 2b 2a 3q 3a 3d 3b 4b 4d 4a 4q 5a 5q 5b 5d`. Metadata must specify `mode` as the ID, a 40-digit revision, 64-digit SHA256 values `exe`, `profile`, `save`, `scenario`, a `command`, timezone-qualified ISO `start` and `end`, and integer `exit` 0. Revision and input hashes must match across runs; time intervals must be positive, ordered and nonoverlapping. Hashes in metadata are claims: the original input files are not rehashed by this tool.

Commands must have matching non-mode tokens, exactly one `-nodlssg` and `-r4_stationary`, and mode flags: none for a/b, `-r4_capture -r4_capture_pip_window` for q, and `-r4_cpu -r4_cpu_detail` for d. The archived CSV filename after removing the ID prefix must match the logged bench CSV basename. The logged original path is passed to `stationary.validate`, which checks the full lifecycle, rows, capture and path consistency. Existing validation JSON files are not trusted or required.

The output includes SHA256 hashes of each metadata file, log and bench CSV, plus per-run frame-time mean and nearest-rank p95 for the aligned 256 frames and full 400-frame segment. Each block reports signed B−A, Q−(A+B)/2 and D−(A+B)/2 for both statistics and windows; summary values are the median, minimum and maximum across five blocks. These are descriptive measurements, with no speed or statistical-significance verdict.
