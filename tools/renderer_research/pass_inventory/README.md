# Pass inventory validation

Author: Muse Ember 1.1

Validates the `R4PASS` pass-order blocks and the following `R4LAYOUT` vertex-layout blocks in xray logs (contracts in `ogsr_engine/Layers/xrRenderPC_R4/r4_pass_inventory.h`, `r4_pass_inventory_frame.h`, and `r4_layout_inventory.h`). Standard library only, no graphics API, read-only on the logs.

Run from the repository root:

```text
python -B tools/renderer_research/pass_inventory/pass_inventory.py <xray.log> --frames 80,250,251,800,1775
python -B tools/renderer_research/pass_inventory/pass_inventory.py <a.log> <b.log> --frames 80,250,251,800,1775 [--output report.json]
python -B -m unittest discover -s tools/renderer_research/pass_inventory
```

Single mode prints a JSON summary and exits nonzero when the log is invalid. Pair mode also compares the two logs, prints `match`, `difference_count`, and bounded `differences`, and exits nonzero on any difference or invalid log. `--frames` lists the expected play frames in order; without it, any complete blocks are accepted.

## What is checked

- Complete blocks only: `R4PASS begin`, events, `ctxdraws`, `R4PASS end`, then `R4LAYOUT begin`, layouts, one `unknown` line, `R4LAYOUT end`. An `incomplete=1` marker, a missing block half, an unknown `R4PASS`/`R4LAYOUT` record, or a malformed field rejects the log.
- Ordinals: event serials run `0..n-1`; layout ordinals run `1..n`; all `seq` begin/end values together are exactly `1..2n` with no gaps or duplicates.
- Nesting per context: scope intervals on one context must nest or be disjoint (no partial overlap), and the printed `depth` must equal the nesting depth. Interleaving between contexts is allowed and thread tags are ignored for ordering.
- Draw counts: printed `incl` must equal own draws plus all descendants on the same context. Per `(view, ctx)`, scoped own draws must equal `ctxdraws total - unscoped`; missing or duplicate `ctxdraws` lines reject. `dropped`, `open`, and `bad_ctx` must be zero in both end lines, and `play_at_end`, `play`, and `dev` must agree across the block.
- Layouts: `total` equals `main+pip+frame`; `nelem` equals the element token count (`-` only when zero); strides are `?` exactly when `sok=0`, otherwise one positive stride per stream; element tokens must parse as `s<stream>.<offset>.<type>.<usage><index>.<v|i>.<step>` with the portable type and usage names from `level_geometry`; duplicate layout content in one frame rejects. Per view, layout totals plus the `unknown` line must equal the `R4PASS ctxdraws` totals.

The summary reports, per frame and in total: distinct named scopes, backend draws per view and per context with unscoped draws separated, full layout declarations, and SHA-256 digests of the ordered per-context event sequences and of the layout contents.

## Pair comparison

- Events are compared within each context in recorded order (name, view, depth, own draws, inclusive draws). Draws are never sorted, so a reordered or resized scope fails. Global `seq` values are not compared across logs, because interleaving between contexts may differ between runs.
- `ctxdraws` totals and unscoped counts per `(view, ctx)` and the layout `unknown` line must match.
- Layouts are compared as content (`elems`, strides, `sok`) with hash, `bad`, and per-view counts. First-seen layout order is not compared, because it follows thread recording order.

`seq` is CPU recording order. Immediate-context scopes execute in that order; deferred-context scopes are recorded into a command list that executes later, which this tool does not observe. A pair match here means identical recorded order and counts per context, not identical GPU execution timing.

Verified read-only against the private N0 captures (not committed): capture-u validates with the expected `--frames 80,250,251,800,1775`, 16 distinct layout declarations across the five frames, 59 named scopes, and 34941 backend draws of which 222 are unscoped. The U/U self-pair matches; the X/Y pair fails on actual draw counts.
