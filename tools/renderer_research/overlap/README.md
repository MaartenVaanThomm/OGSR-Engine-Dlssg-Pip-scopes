# Synthetic cross-view overlap, Phase 1A

Author: OpenAI GPT-6.1-Terra

This Python 3.10+ standard-library tool analyzes offline synthetic JSON. It reports overlap, not performance or expected GPU savings. Run from any directory:

```powershell
python tools/renderer_research/overlap/analyze.py tools/renderer_research/overlap/example.json
python -m unittest discover -s tools/renderer_research/overlap -p "test_*.py"
```

The CLI prints JSON to stdout; invalid input or unreadable files produce an error on stderr and a nonzero exit. `analyze.py` also exposes `analyze(data)`, returning the same result as a Python dictionary and raising `ValueError` on invalid data. The CLI rejects duplicate JSON object keys at every depth; when using the API, callers parsing JSON must reject duplicate keys themselves before constructing the dictionary.

## Input contract

All objects have exactly the fields shown in `example.json`; absent fields and extra fields are errors. The top-level `pairs` list may be empty. Each pair explicitly associates one main and one PiP invocation for a logical `frame_id`, `pair_id`, and shared `pass_family`. All IDs, including frame, pair, view, object, mesh and material, are exact nonnegative integers; booleans are invalid. Pass families are nonempty strings. A `(frame_id, pair_id)` key must be unique. A `(frame_id, view_id, pass_family)` invocation must occur only once, including across sides and pairs; the same view can occur in a different frame or pass family.

Each invocation has an independently supplied `expected_submitted` count and a `records` list. The count must equal the list length, including fallback records. Zero with an empty list is valid; an absent list is an error. Each record supplies all three IDs and `fallback_reason`: `null` marks an eligible record, while a nonempty string explicitly names a fallback reason. Fallback records still require IDs, but never participate in matching. Empty or whitespace-only reasons are invalid. Producers must supply the independently obtained expected counts; this tool cannot establish their provenance.

## Output contract

Each pair reports `unique_object_intersection`, the number of distinct eligible object IDs present on both sides, regardless of mesh or material. `exact_multiset_matches` sums the minimum multiplicity of each eligible `(object_id, mesh_id, material_id)` tuple on the two sides. `main_eligible_unmatched` and `pip_eligible_unmatched` count the remaining eligible records after exact matching. `fallback_counts` maps each reason to its record count independently for `main` and `pip`; an empty map means no fallbacks. Totals sum the per-pair numbers and reason counts, so the object intersection total is a sum, not a global distinct count. Matches never cross pair or frame boundaries. An empty input yields an empty pair list and zero totals.
