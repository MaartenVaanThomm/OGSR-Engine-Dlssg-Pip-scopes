# Ordered grouping export v1

**Author — GPT-6.1 Terra (Codex)** · 12 December 2026

This CPU-only tool estimates consecutive compatible runs using `renderer_validation::grouping`; it does not sort draws. It is a synthetic experiment, not a full scene schema, capture hook, renderer, or timing measurement. D minus B and B minus M indicate grouping potential, not time saved. The existing validation library defines the exact compatibility and material-indexing rules.

## Contract

UTF-8 ASCII-subset text, whitespace separated, one record per line; blank lines are allowed, comments are not. The first nonblank line is exactly `draw-export 1`. Each subsequent line is one of:

```text
draw ordinal frame view pass draw_id mesh_pool pipeline depth_state texture material_indexable
fallback ordinal frame view pass reason
```

All numeric fields are unsigned decimal integers in the C++ `unsigned` range. Ordinals start at zero and increase by one across all records; this catches gaps and reorderings in the exported sequence, but cannot detect a producer assigning new ordinals after losing or reordering draws. IDs are opaque equality keys, not API handles. `material_indexable` is exactly `0` or `1`. A fallback reason is a nonempty lowercase ASCII token containing only `a-z`, `0-9`, and `_`. Unknown records, versions, extra or missing fields, invalid numbers and invalid booleans are errors. An empty record stream after the header is valid. On error the exit code is nonzero and any partial stdout must be discarded.

The producer must assign distinct pass IDs to consecutive ordered segments on either side of every non-draw ordering boundary, including clears, copies and resource dependencies. A pass ID is an opaque segment key within its frame and view, not merely a render-pass type or name; it must change across each such boundary even when the surrounding draws have identical state. A later segment may reuse an earlier ID only after a different context has appeared in the record stream. Non-draw boundaries are represented by this pass transition, not by fallback records, and therefore do not increase the fallback count. This v1 format cannot verify that the producer has represented every boundary.

Each frame, view or pass change closes the current eligible segment, even if a previous context recurs. Each fallback closes a segment and is counted separately by reason. Only nonempty eligible segments are printed. D is eligible draws, B is compatible consecutive batches including texture equality, and M is compatible consecutive material runs that can ignore texture differences only under the library's indexability rules. Totals sum segment counts; fallback records are excluded from all D/B/M denominators. `records` is eligible D plus fallback count. No ratios or full-scene coverage are inferred.

## Example and tests

`renderer_grouping example.txt` prints three segments with D/B/M of 4/1/1, 4/4/1 and 4/4/4. The total is eligible D/B/M 12/9/6, one fallback, 13 records. The test also covers context changes, non-draw pass boundaries, fallback barriers, non-indexable materials, CRLF input and malformed inputs including a Ctrl+Z suffix. Configure with Visual Studio 2022 and build the `renderer_grouping` target, then run `ctest -C Release -R ^grouping_cli_tests$ --output-on-failure` in the build directory.
