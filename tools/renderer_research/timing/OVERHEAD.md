# Instrumentation overhead series

Author: GPT-6.1-Terra

Run `python -B tools/renderer_research/timing/overhead.py DIRECTORY`. This CPU-only command reads the series and prints JSON; it does not launch the game. It requires the concurrent `legacy.py` validator and the existing stationary validator. Invalid input returns `qualified: false` and exit status 1.

Each ordered run directory contains `run.json`, `game.log`, and the CSV named by `csv`. The required order is `0a 0c 1a 1b 1c 1d 1q 1s 2s 2q 2d 2c 2b 2a 3c 3a 3s 3q 3b 3d 4d 4b 4q 4s 4a 4c 5b 5q 5a 5c 5d 5s`. Zero runs are validated warmups, excluded from summaries.

Metadata fields: `id`, `revision` (40 hex), `exe_sha256`, `profile_sha256`, `save_sha256`, `imr_sha256`, `content_sha256`, `csv_sha256`, `log_sha256` (64 hex each), `args`, offset-qualified ISO timestamps `started` and `ended`, integer `exit` 0, and a CSV basename `csv`. Log and CSV hashes are verified against files; input hashes are recorded claims, so archive the inputs separately. Input hashes must remain constant. Runs a/b use one clean revision and executable hash; c/d/q/s use a distinct instrumented revision and executable hash. The report includes both revision IDs. Runs must be nonoverlapping and in the specified order.

Arguments must exactly equal `-nodlssg`, followed by the arm flags below and ` -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)` with single spaces.

| Arm | Additional flags |
| --- | --- |
| a, b, c | none |
| d | `-r4_stationary` |
| q | `-r4_stationary -r4_capture -r4_capture_pip_window` |
| s | `-r4_stationary -r4_capture -r4_capture_pip_window -r4_gap -r4_sun` |

The log's bench CSV basename must match the archived CSV. Legacy validates a/b/c, which must also contain no R4 markers recognized by the stationary validator and no `engine_frame` CSV column; stationary validates d/q/s as control/queries/sun. Per launch the report gives mean and nearest-rank p50, p95 and p99 for play frames 314–569. Five block differences B−A, C−A, D−C, Q−D and S−Q are summarized by median, minimum and maximum. Compare their spread with B−A as the clean-run noise reference; these descriptive values make no acceptance or performance claim.
