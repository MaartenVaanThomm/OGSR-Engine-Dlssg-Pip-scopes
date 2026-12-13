# Batch inventory validation

Author: Muse Ember 1.1

Validates the `TREEINV` instanced-tree batch records and `R4SORTINV` strict-sorted traversal records in xray logs against the `R4PASS` frame blocks (contracts in `ogsr_engine/Layers/xrRender/tree_inventory.h`, `ogsr_engine/Layers/xrRender/FTreeVisual.cpp`, and `ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp`). Standard library only, no graphics API, read-only on the logs.

Run from the repository root:

```text
python -B tools/renderer_research/batch_inventory/batch_inventory.py <xray.log> --frames 80,250,251,800,1775
python -B tools/renderer_research/batch_inventory/batch_inventory.py <a.log> <b.log> --frames 80,250,251,800,1775 [--output report.json]
python -B -m unittest discover -s tools/renderer_research/batch_inventory
```

Single mode prints a JSON summary and exits nonzero when the log is invalid. Pair mode also compares the two logs, prints `match`, `difference_count`, bounded `differences`, and continuous-field statistics under `continuous`, and exits nonzero on any exact difference or invalid log. `--frames` lists the expected R4PASS play frames in order; without it, any complete blocks are accepted.

## Frame association

`R4PASS begin play=<p> dev=<d>` is the only frame map used: `play` is the replay frame index and `dev` is `Device.dwFrame`, which is the frame field both side records carry. A `TREEINV`/`R4SORTINV` record whose dev has no R4PASS block, a duplicate `play` or `dev`, a `play_at_end`/`dev` mismatch, nonzero `dropped`/`open`/`bad_ctx`, or an event-count mismatch rejects the log. Full R4PASS block validation (nesting, seq, layouts) stays with `pass_inventory.py`; this tool checks only the fields the association and count checks consume, and rejects any malformed, unknown, or incomplete such record.

## What is checked in one log

- Complete evidence: at least one R4PASS block, one `TREEINV tree` record, and one `R4SORTINV item` record. Missing evidence, malformed lines, and unknown `TREEINV`/`R4SORTINV` sub-records reject.
- Tree ordinals: per `(dev frame, ctx)` in file order they must be `0..n-1`. The producer counter is per context across views, so a pip record continues the main numbering on the same context; no sorting across contexts is assumed, and Msg order across contexts is call order, not execution order.
- ST/PM selection and ranges: `st` requires `lod=-1`, `lodcount=0`, and a zero slide window. `pm` requires `0 <= lod < lodcount`, `swverts=countV`, `swtris=pc`, `swoff=startI-ibase`, and a nonzero window. These are the exact values `FTreeVisual_PM::RenderInstanced` draws from its selected slide window.
- Instance digest: `inst=0` exactly when the digest token is `unknown`; a nonempty batch requires an 8-digit lowercase hex FNV-1a digest over the ordered payloads.
- Sorted ordinals: per `(dev frame, ctx, view, scope)` they run `0..n-1` in file order per traversal; a later traversal of the same scope in the same frame legitimately restarts at 0, and restarts are counted in the summary. `scope` is `sorted` or `hud_sorted` only, the two scopes `r_dsgraph_render_sorted` traces.
- Finite fields: sort key and world translation must parse as finite decimal floats (`inf`/`nan` tokens reject).
- Count totals: per `(play, view, ctx)`, tree records (one backend draw each) must not exceed the R4PASS `ctxdraws` total, and every tree `(view, ctx)` must appear in `ctxdraws`. Per `(play, view, ctx, scope)`, summed R4SORTINV draws must not exceed the own draws of the matching R4PASS scope (`dsgraph_render_sorted` for `sorted`, `dsgraph_render_hud_sorted` for `hud_sorted`); sorted items with no such scope for their view/ctx reject. A sorted item with `draws>0` must also have its `(view, ctx)` in `ctxdraws`.

The summary reports, per frame and in total: tree batches split st/pm with instance totals and per-`(view, ctx)` counts, SHA-256 digests of the exact per-context tree sequences and per-`(ctx, view, scope)` sorted sequences, sorted item/draw counts per scope, and traversal restart counts.

## Pair comparison

- Exact order and identity: trees are compared per `(play, ctx)` and sorted items per `(play, ctx, view, scope)`, in recorded file order, over every non-float field (tree geometry ids, ranges, shader, call args, LOD/window, instance count, digest, name; sorted scope, type, object, draws, model, ordinal). Any reordering, identity change, or draw-count change fails the match. Groups are never merged or sorted across contexts or views.
- Continuous fields: sort key and translation are compared position-by-position only inside the same groups and are quantified separately — compared/differing positions, max and mean abs key delta, max abs x/y/z delta, overall and per group. Continuous drift alone does not fail the pair match; it is reported so a tolerance decision can be made from repeatability.

Recorded order is CPU Msg call order. Deferred-context records are written when the command list is recorded, not when it executes on the GPU, which this tool does not observe.

Verified read-only against the private captures `capture-aa`/`capture-ab` (not committed): both logs validate with `--frames 80,250,251,800,1775`, and the pair matches exactly — 7376 tree batches (1552 st, 5824 pm, 19692 instances) and 102 sorted items (102 draws, all in the `sorted` scope; no `hud_sorted` items occur in these five frames) per log, zero exact differences. Continuous drift is one differing position of 102: max key delta 0.0608, max translation delta 0.001 per axis, which stays inside the printed `%.3f` rounding.
