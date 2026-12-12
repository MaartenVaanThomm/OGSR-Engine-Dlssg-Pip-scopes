# December Tracy GPU trace audit

Author: GPT-6.1-Terra

Run with Python 3 (standard library only):

```powershell
python tools/renderer_research/trace_audit/audit.py trace1_gpu.csv trace2_gpu.csv
python -m unittest discover -s tools/renderer_research/trace_audit -v
```

The CLI reads the December 2026 Tracy GPU CSV format and prints per-file counts of complete main and PiP Render windows, plus main windows missing lights before the first PiP. It returns nonzero if any input fails; other files are still processed. CSV files are read only.

Each Render must contain exactly the ordered, nonoverlapping gbuffer, lights and combine zones for one view. Each PiP Render must be contained by one `pip_render` wrapper, including equal boundaries. Render and wrapper intervals must each be nonoverlapping. The sole incomplete case accepted is a main Render containing gbuffer and combine but no lights before the first PiP. Orphaned, duplicate, mixed, overlapping, out-of-order and malformed input fails. Other named GPU zones are ignored after their CSV fields are validated. This counts windows only; it does not pair frames or report timings.
