# Level inventory validation

Author: Muse Ember 1.1

Validates the `LEVELINV draw` and `LEVELINV cast` blocks in an xray log against the `R4DRAW` static scopes and the `R4CAST` lists from the same frame. The separate R4 issue/snapshot stream stays with `tools/renderer_research/overlap/issue.py`.

Run from the repository root:

```text
python -B tools/renderer_research/level_inventory/level_inventory.py <xray.log>
python -B tools/renderer_research/level_inventory/level_inventory.py <a.log> --pair <b.log>
python -B -m unittest discover -s tools/renderer_research/level_inventory
```

Single mode emits JSON only after full validation and exits nonzero with the error on stderr otherwise. Pair mode emits a comparison report and exits nonzero on any per-view or per-cascade order hash, submitted count, fallback reason count, unknown count, dynamic fallback, or buffer-record count mismatch.

Validation covers submitted counts, contiguous ordinals, scope/list order, LEVELINV-to-R4DRAW/R4CAST alignment (object and pass for draws; pass, base vertex, start index, count and stride for casters), shader records against used shader ids, buffer record counts and ids, vertex layout elements against stride, index ranges against `ib` records, LOD window bounds (`lodId < lodCount`, `count == winTris * 3`, window within the `vb` record), and range tokens. Truncated, duplicated, extra, malformed, or `error` records are rejected.

Fallbacks are accounted explicitly: dynamic draw scopes have no LEVELINV rows and are counted by reason, while static and caster fallbacks must match their LEVELINV row reason at the same ordinal. Rows with range `unk` may claim no buffer, LOD, or window identity; their hash entry is only the fallback reason, so transient offsets (for example accumulation ring offsets) identify nothing and never affect a pair comparison. Known-geometry fallbacks such as `unsupported` still carry validated identity. Hashes cover, in submission order with no sorting, level index, type, shader id, buffer set and ids, ranges, LOD and window values, and fallback reason per view (draw) or per cascade (cast). Frame-local encounter ids (visual, mesh, material, pool, pipeline) are checked inside one log but excluded from hashes.

Verified privately (not committed) against the `capture-d` and `capture-e` logs from the N0 session: both logs pass single validation, and the pair comparison correctly fails because main cascade 2 differs in submitted, fallback, unknown, and order hash.

Limitations: exactly one `R4DRAW`, `LEVELINV draw`, `R4CAST`, and `LEVELINV cast` block per log; `ok` records must have range `ok`; geometry reference bounds (`vBase`/`iBase`) are not printed in the log, so LOD windows are checked against buffer records and producer range invariants rather than the unprinted reference origin. No graphics API is involved.
