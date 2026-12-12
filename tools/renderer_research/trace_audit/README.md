# December Tracy GPU trace audit

Author: GPT-6.1-Terra

Run with Python 3 (standard library only):

```powershell
python tools/renderer_research/trace_audit/audit.py trace1_gpu.csv trace2_gpu.csv
python tools/renderer_research/trace_audit/audit.py --timings trace1_gpu.csv trace2_gpu.csv
python -m unittest discover -s tools/renderer_research/trace_audit -v
```

The CLI reads the December 2026 Tracy GPU CSV format and prints per-file counts of complete main and PiP Render windows, plus main windows missing lights before the first PiP. It returns nonzero if any input fails; other files are still processed. CSV files are read only.

Each Render must contain exactly the ordered, nonoverlapping gbuffer, lights and combine zones for one view. Each PiP Render must be contained by one `pip_render` wrapper, including equal boundaries. Render and wrapper intervals must each be nonoverlapping. The sole incomplete case accepted is a main Render containing gbuffer and combine but no lights before the first PiP. Orphaned, duplicate, mixed, overlapping, out-of-order and malformed input fails. Other named GPU zones are ignored after their CSV fields are validated. The optional `--timings` report uses the same validation and reports each file and view population separately. It excludes the counted incomplete main views. For complete views it reports count, mean and nearest-rank p50/p95/p99 for the full Render duration and the gap from gbuffer end to lights start, in milliseconds (CSV values are nanoseconds). The gap share is the sum of those gaps divided by the sum of complete Render durations, not an average of per-view percentages. The slowest `ceil(N/20)` views are selected by Render duration, with earlier start timestamps breaking ties; their mean gap and Render duration are also shown. Empty populations are reported explicitly and zero-length gaps are valid.

These intervals describe GPU timestamps in the historical export, not CPU time or a causal attribution of the gap. Views are not paired into frames; the PiP duration is the contained Render, not its wrapper. This format and the accepted incomplete case are specific to these captures.
