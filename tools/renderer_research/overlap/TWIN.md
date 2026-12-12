# Twin comparison evidence checker

Author: GPT-6.1 Terra.

Run `python tools/renderer_research/overlap/twin.py LOG`. This CPU-only checker first requires the complete **ordered** issue, snapshot and attachment ledger described in [ATTACHMENTS.md](ATTACHMENTS.md). It then requires exactly one record for each attachment in that profile's order:

```text
R4TWIN diff FRAME VIEW ROLE WIDTH HEIGHT FORMAT DRAWS DIFFERENT_PIXELS FIRST_X FIRST_Y
```

Fields are unsigned decimal uint32 values except VIEW (`pip` or `main`) and ROLE (`rt0`–`rt3`, `depth`, `sun0`–`sun2`). FORMAT is the numeric resource DXGI_FORMAT. Frame, dimensions and format must match the corresponding validated attachment. Every pixel comparison must be equal: DIFFERENT_PIXELS, FIRST_X and FIRST_Y must all be zero. Missing, extra, malformed, reordered and `R4TWIN error ...` records fail. Success emits JSON containing the validated ledger and twin records; failure emits an error on stderr and exits nonzero.

For each view, all G-buffer records use the sum of its static and dynamic `R4DRAW` submitted counts. Each sun record uses its matching `R4CAST` cascade count, excluding `accumulation` fallbacks. These counts include fallback backend calls: current labels are `dynamic`, `instanced`, `missing`, `unsupported` and `nonindexed`, with `accumulation` additionally allowed only for shadows. Unknown labels fail because their meaning cannot be inferred. The count is calls, not primitives or snapshot-eligible draws; it does not establish that a fallback was mirrored correctly.

The capture must initialize twins after the corresponding clear and before the first draw, mirror every supported backend draw call to twins before the production call, and seal the comparison before accumulation begins. This offline record format does not encode those events or the mirrored call sequence, so the checker cannot verify their timing, coverage, bindings, or the fidelity of the reported pixel comparisons. A passing result depends on trustworthy instrumentation and does not prove equivalence of unobserved work or configurations. Attachment readback limitations in [ATTACHMENTS.md](ATTACHMENTS.md) also apply.
