# Issue stream validation

Author: GPT-6.1-Terra

Run `python -B tools/renderer_research/overlap/issue.py game.log --mode legacy` (or `--mode ordered`). The UTF-8 log must first pass all [snapshot validation](SNAPSHOT.md), including the complete draw and caster ledgers. Errors go to stderr and produce a nonzero exit; JSON is emitted only on success. R4ATTACH records are ignored.

Each eligible draw must have exactly one renderer record immediately after its complete snapshot, including all matrices; ordinary log messages and R4ATTACH may intervene:

```text
R4ISSUE <legacy|ordered> <object> <material> <passIndex> <baseV> <startI> <count> <shadow 0|1>
```

The mode must match the command. Decimal uint32 arguments must match the snapshot, and shadow is 0 for opaque and 1 for caster draws. Missing, duplicate, orphaned, misplaced, malformed and error records are rejected.

The output reports counts and SHA-256 digests per opaque view/family and per shadow view/cascade, plus aggregated opaque views. Order digests include eligible issue arguments and fallback reasons in submission order; aggregate view digests retain family boundaries. Separate digests cover current W/V/P matrices and opaque Wold/Vold/Pold history in eligible issue order. Digests hash compact ASCII JSON arrays; matrix bits are normalized to lowercase. Empty arrays have a digest too. Cascade history is null because shadow snapshots have no history matrices. Snapshot and fallback counts reconcile to submitted counts through the snapshot validator.

Numeric object and material IDs are frame-local correlation tokens and may change between launches. Therefore order digests can differ for logically identical captures, and matching IDs across launches do not establish matching resources or content. Digests do not prove visual parity, global order across views or blocks, or equivalence of uncaptured state. See the snapshot documentation for capture limitations.
