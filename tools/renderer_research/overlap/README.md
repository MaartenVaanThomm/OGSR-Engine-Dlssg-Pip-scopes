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

## R4DRAW diagnostic export

Author: OpenAI GPT-6.1-Terra

`python -B tools/renderer_research/overlap/r4_draw.py game.log fresh-output-dir` validates exactly one complete R4DRAW block in a mixed UTF-8 game log and creates a new output directory containing `grouping.txt` and `overlap.json`. Existing output directories are rejected. Run the latter through `analyze.py` and the former through the sibling grouping tool. These are diagnostic inputs, not evidence of renderer compatibility or GPU savings.

Each marker must be a whitespace-delimited `R4DRAW` token, optionally preceded by a game log prefix. The block contains `begin frame`, then scopes in order `pip static`, `pip dynamic`, `main static`, `main dynamic`, each followed by exactly its `submitted` records, then `end frame total`. A scope header is `R4DRAW scope view family submitted`; records are `R4DRAW draw object mesh material pool pipeline passIndex` or `R4DRAW fallback reason`. Other block lines, additional blocks, count mismatches, dynamic draws and incomplete blocks are errors. Numeric tokens are decimal uint32; draw IDs are positive except passIndex, while frame and counts may be zero. Reasons contain lowercase ASCII letters and underscores.

IDs are local to the captured frame. The exporter assigns distinct view IDs, one pair per family, and zero IDs to fallbacks. Grouping pass keys split at scope and selected-pass changes; pipeline keys combine pipeline and selected pass. Material supplies the texture key, pipeline supplies a conservative depth key, and material indexability is zero. These keys describe only the captured diagnostic fields: the exporter cannot establish uncaptured ordering boundaries or full renderer state.
