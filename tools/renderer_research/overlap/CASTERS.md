# Shadow caster diagnostic census

Author: OpenAI GPT-6.1-Terra

Run `python -B tools/renderer_research/overlap/casters.py game.log` to print JSON. The UTF-8 mixed log must contain exactly one complete R4DRAW block and one complete R4CAST block for the same frame. Errors go to stderr with a nonzero exit; no partial JSON is emitted. R4DRAW is validated by `r4_draw.py`.

R4CAST records, optionally preceded by a log prefix, are:

```text
R4CAST begin FRAME
R4CAST list VIEW CASCADE GENERATION SUBMITTED
R4CAST draw OBJECT MATERIAL LAYOUT VB IB STRIDE TOPOLOGY BASEV STARTI COUNT PASSINDEX
R4CAST fallback REASON
R4CAST end FRAME TOTAL
```

Six lists occur in playback order: pip cascades 0, 1, 2, then main cascades 0, 1, 2. Generation IDs are unique and positive. Each list has exactly SUBMITTED draw or fallback records; TOTAL counts all of them. Numeric fields are decimal uint32. Object, material, layout, VB, IB, stride and count are positive; topology is 1 through 5. Reasons contain lowercase ASCII letters and underscores. Missing, malformed, duplicated or out-of-order records fail validation.

Each list reports eligible draw count, distinct static visual leaf object IDs, their intersection with eligible R4DRAW static object IDs in the same view, and distinct caster IDs absent from that opaque set. Fallbacks are counted by reason. Totals sum list counts, including distinct-ID counts, so the same ID appearing in multiple lists is counted more than once. IDs are local to the capture. Intersection establishes only matching IDs; it does not establish equivalent geometry, state, visibility or shareability.

Run CPU tests with `python -B -m unittest discover -s tools/renderer_research/overlap -p "test_*.py"`.
