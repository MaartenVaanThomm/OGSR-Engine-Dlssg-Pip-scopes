# Paired sun-draw reporter

Author: gpt-6.1-terra

Run with Python, without creating bytecode files:

```powershell
python -B tools/renderer_research/timing/sun_pairs.py <series-directory> --mode control
python -B tools/renderer_research/timing/sun_pairs.py <series-directory> --mode cpu-detail
python -B -m unittest discover -s tools/renderer_research/timing -p 'test_*.py'
```

The reporter requires five blocks in order `1a 1b 2b 2a 3a 3b 4b 4a 5a 5b`. A is `r_mt_sun_draw on`, B is off. Diagnostic warmups `0s` and `0i` are ignored. It verifies metadata, chronological ordering, command flags, common revision and input hashes, stable per-arm profile hashes, B's profile hash against `inline.ltx`, and each archived end configuration. It binds each archived bench CSV to the path recorded in its log and revalidates the raw log and CSV with `stationary.py`; archived validation JSON is not trusted. Output includes archive hashes. In CPU-detail mode, each view must have 256 expected draw or inline records and sync samples.

Each block reports B minus A for the matched 256-frame mean and nearest-rank p95. CPU-detail adds per-view `sun_sync`, `total_sync`, `swap_wait`, and `present_cpu`. `total_sync` sums the two view sync durations per frame before computing its statistics. The summary is the median of the five block differences, including the differences of p95s; it is not the p95 of paired frame differences. All times are milliseconds.

This is an observational comparison of two profiles, not proof that the sun-draw setting alone caused any difference. Profile hashes do not establish that the profiles differ only in that setting; end configurations verify this flag only. Alternating order reduces some order bias but five blocks do not eliminate drift, noise, carryover, or confounding. CPU-detail instrumentation can perturb timings; CPU sync and present spans are not GPU execution times. Do not compare control and instrumented series as though instrumentation had no effect.
