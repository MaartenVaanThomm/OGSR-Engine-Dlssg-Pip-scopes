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
