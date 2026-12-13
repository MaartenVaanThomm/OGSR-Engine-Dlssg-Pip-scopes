# Level inventory validation

Author: Muse Ember 1.1

Validates the `LEVELINV draw` and `LEVELINV cast` blocks in an xray log against the `R4DRAW` static scopes and the `R4CAST` lists from the same frame. The separate R4 issue/snapshot stream stays with `tools/renderer_research/overlap/issue.py`.

Run from the repository root:

```text
python -B tools/renderer_research/level_inventory/level_inventory.py <xray.log>
python -B tools/renderer_research/level_inventory/level_inventory.py <a.log> --pair <b.log>
python -B -m unittest discover -s tools/renderer_research/level_inventory
```

Single mode emits JSON only after full validation and exits nonzero with the error on stderr otherwise. Pair mode emits a comparison report and exits nonzero on any per-view or per-cascade order hash, submitted count, fallback reason count, unknown count, dynamic fallback sequence, buffer-record count, exact buffer digest, shader digest, visual count, or frame mismatch (the two logs must be the same frame).

Validation covers submitted counts, contiguous ordinals, scope/list order, LEVELINV-to-R4DRAW/R4CAST alignment (object and pass for draws; pass, base vertex, start index, count and stride for casters), shader records against used shader ids, buffer record counts and ids, vertex layout elements against stride, index ranges against `ib` records, LOD window bounds (`lodId < lodCount`, `count == winTris * 3`, window within the `vb` record), and range tokens. Truncated, duplicated, extra, malformed, or `error` records are rejected.

Exact descriptions are compared through stable digests, not counts alone. The buffer digest covers, per buffer set and id, vertex counts, strides, every layout element (stream, offset, type, usage, usage index), and index counts, so a vertex-count edit or a same-size type/usage substitution in one log changes the pair result. The shader digest covers the merged shader id-to-name map. Within one log, an id printed in both the draw and cast blocks must carry the same name in both (the draw set may legitimately be a subset of the cast set), and a layout marked `;truncated` is rejected outright. The `LEVELINV begin` visual count must be identical in the draw and cast blocks, and every known level id must be smaller than that count.

Fallbacks are accounted explicitly: dynamic draw scopes have no LEVELINV rows, so their reasons are tracked in submission sequence separately per view (`dynamic_views`), in addition to the aggregate counts, while static and caster fallbacks must match their LEVELINV row reason at the same ordinal. Moving a dynamic fallback from one view to the other, or reordering reasons within a view, therefore fails a pair comparison even when aggregate counts stay equal. Rows with range `unk` may claim no buffer, LOD, or window identity; their hash entry is only the fallback reason, so transient offsets (for example accumulation ring offsets) identify nothing and never affect a pair comparison. Known-geometry fallbacks such as `unsupported` still carry validated identity. Hashes cover, in submission order with no sorting, level index, type, shader id, buffer set and ids, ranges, LOD and window values, and fallback reason per view (draw) or per cascade (cast). Frame-local encounter ids (visual, mesh, material, pool, pipeline) are checked inside one log but excluded from hashes.

Verified privately (not committed, read in memory only) against the N0 `capture-d`/`capture-e` and `capture-f`/`capture-g` logs: all four pass single validation; the D/E pair correctly fails because main cascade 2 differs in submitted, fallback, unknown, and order hash; the F/G pair correctly fails on cascade submitted/fallback/unknown/order differences and the main dynamic fallback sequence; the F/F self-pair matches; and in-memory edits to F (first shader name replaced, first `vb n 0` vertex count 65535 to 65536, a `;truncated` layout marker, a same-size `c4u8:nrm0` to `u4:nrm0` layout substitution) are each rejected alone or fail the pair comparison.

Limitations: exactly one `R4DRAW`, `LEVELINV draw`, `R4CAST`, and `LEVELINV cast` block per log; `ok` records must have range `ok`; geometry reference bounds (`vBase`/`iBase`) are not printed in the log, so LOD windows are checked against buffer records and producer range invariants rather than the unprinted reference origin. A single log cannot prove a shader name or a layout type is the correct one; wrong material metadata and same-size layout substitutions are caught by cross-block consistency inside one log and by the digests in a pair comparison, not by single-log validation alone. No graphics API is involved.
