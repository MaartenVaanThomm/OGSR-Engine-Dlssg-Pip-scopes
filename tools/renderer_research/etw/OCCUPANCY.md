# Conditional scheduler coverage

Author: GPT-6.1-Terra

First qualify the original log and bench CSV with `python -B tools/renderer_research/timing/stationary.py LOG BENCH_CSV --mode sun`. This tool does not repeat that qualification, or establish trace completeness. Then run:

```powershell
python -B tools/renderer_research/etw/occupancy.py LOG schedule.csv
python -B -m unittest discover -s tools/renderer_research/etw -p test_occupancy.py
```

This is a sensitivity experiment assuming raw scheduler GPU ticks and R4 query GPU ticks are directly comparable. That assumption is unverified. It requires 512 matched samples and R4GAP records across 256 consecutive frames, one PiP and one main per frame, with 1 GHz sample frequency. It measures the half-open interval from g4 to g5, at its original location and shifted by -10,000 and +10,000 ticks (10 microseconds). It reports the ratio of summed covered ticks to summed span ticks and the number of wholly covered spans for each view. Same-context coverage uses the opaque scheduler context running at the shifted left edge; when idle there, same-context coverage is zero. Adjacent runs can cover an entire span. Equal timestamp boundaries are allowed.

The CSV must have one adapter and only node 0, engine 0. For the measured range including shifts and a 10 ms margin, scheduler records in export order must be monotone and consist of unambiguous same-context running-to-idle pairs; pairs must bracket the measurement. Other states, overlapping running records and missing boundaries reject the analysis. The check is restricted to that local range because historical batches outside it are not monotone. Truncated pairs at the outer margin are allowed only outside the measurement. Missing events cannot be proven absent from the CSV; the pair checks and exporter loss counters do not prove complete collection. No PID attribution, shader utilization, or causality follows from these numbers. See [SCHEDULER.md](SCHEDULER.md) for the export format and limitations.

## Saved runs

Both logs were supplied as previously qualified stationary sun captures. Results below are ratios of sums; whole is the number of 256 spans wholly covered. Each cell is `any / same context`, followed by `any whole / same whole`.

| Run | Shift (ticks) | View | Coverage | Whole |
|---|---:|---|---|---|
| sun-20261212155750 | -10000 | PiP | 0.980089 / 0.975308 | 242 / 242 |
| sun-20261212155750 | -10000 | main | 0.994661 / 0.993985 | 250 / 250 |
| sun-20261212155750 | 0 | PiP | 0.980089 / 0.975308 | 242 / 242 |
| sun-20261212155750 | 0 | main | 0.994661 / 0.993985 | 250 / 250 |
| sun-20261212155750 | +10000 | PiP | 0.980121 / 0.971498 | 242 / 242 |
| sun-20261212155750 | +10000 | main | 0.994658 / 0.993981 | 248 / 248 |
| mapped-20261212160158 | -10000 | PiP | 0.968625 / 0.964483 | 237 / 237 |
| mapped-20261212160158 | -10000 | main | 0.868637 / 0.859364 | 161 / 161 |
| mapped-20261212160158 | 0 | PiP | 0.968581 / 0.964439 | 237 / 237 |
| mapped-20261212160158 | 0 | main | 0.868623 / 0.862664 | 162 / 162 |
| mapped-20261212160158 | +10000 | PiP | 0.968581 / 0.964439 | 237 / 237 |
| mapped-20261212160158 | +10000 | main | 0.868623 / 0.862664 | 162 / 162 |

Inputs are `E:/Gry/OGSR-R4-smoke-1797084300128/{run}/schedule.csv` and the corresponding `0s-*.log`. Run the command above to obtain integer tick sums and full precision.
