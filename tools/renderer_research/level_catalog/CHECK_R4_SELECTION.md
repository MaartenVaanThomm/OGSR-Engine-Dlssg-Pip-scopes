# R4 selection/source binding

**Author — mai-code-2 (model ID: mai-code-2) · 13 December 2026**

`check_r4_selection.py` validates one R4 inventory capture against unpacked
private level files. It first runs the pinned
`tools/renderer_research/level_inventory/level_inventory.py` parser for record
grammar and R4 alignment, then independently binds the reported buffers,
shader metadata and assigned selections to the pinned
`tools/renderer_research/level_catalog/level_catalog.py` source parse.

## Usage

Run from the checkout root. The CLI reads only the private unpacked `level`,
`level.geom` and `level.geomx` files plus the supplied private log:

```powershell
py -3.11 -B .\tools\renderer_research\level_catalog\check_r4_selection.py --level-dir "..\private-unpacked\level-folder" --log "..\private-unpacked\xray.log" --output (Join-Path $env:TEMP ("r4-selection-{0:yyyyMMdd-HHmmss}.json" -f (Get-Date)))
```

`--main-only` is required for preview captures containing only the main draw
scope and three main shadow cascades. The output path is created exclusively
and an existing file is never removed or overwritten.

The checker calls `level_catalog.parse_level_sources()` and
`level_catalog.check_ranges()` once, then `level_inventory.analyze()` before
examining the `LEVELINV` records and `parse_tail()` fields. It verifies all
normal/alternate VB and IB IDs, counts, strides, element types, usages and
offsets, all used shader IDs/names, and every assigned draw/caster identity:
level ID, visual type, shader, geometry set, VB/IB, base vertex, first index,
count, actual LOD ordinal and all window fields. Fixed references must select
the full source range; progressive references must exactly select the reported
source window.

The JSON contains only file identities, digests and aggregate counts. Dynamic
draw submissions and `range=unk` draw/caster records are counted separately by
record kind and fallback reason. Their transient offsets are not retained.
Assigned records contribute distinct level-ID and `(ID, set, LOD)` counts plus
an ordered selection hash. A `LEVELINV` visual count must equal the source
catalog count, and a known level ID is rejected if its control has no
selection.

## Synthetic verification

From the checkout root, run the synthetic CPU-only test suite:

```powershell
py -3.11 -B .\tools\renderer_research\level_catalog\test_check_r4_selection.py -v
```

Tests create only synthetic files in `tempfile.TemporaryDirectory()` and use
imports adjacent to the tool. They cover full and `--main-only` captures,
visual-count binding, fail-closed known unassigned IDs, all source-bound buffer
and shader fields, fixed and progressive matches, same-size type/usage
corruption, ID/set/LOD/window mismatches, unassigned static and dynamic
accounting, aggregate-only output and exclusive output creation.

The tests do not read private levels. Neither the CLI nor its tests perform a
game, GPU, WARP, benchmark or window-focus run.
