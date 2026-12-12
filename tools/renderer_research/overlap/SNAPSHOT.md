# Snapshot log validation

Author: GPT-6.1-Terra

Run `python -B tools/renderer_research/overlap/snapshot.py game.log` on a UTF-8 mixed log. It prints JSON only after validating the complete capture; errors go to stderr with a nonzero exit. The input must pass `casters.analyze`, including its R4DRAW and R4CAST frame, ordering and count checks. See [CASTERS.md](CASTERS.md).

Every eligible R4DRAW and R4CAST draw must be followed by exactly these renderer records, in order (ordinary non-renderer messages may intervene):

```text
R4SNAP draw OBJECT MATERIAL PASSINDEX VB IB LAYOUT VS PS GS RT0 RT1 RT2 RT3 DSV STRIDE TOPOLOGY BASEV STARTI COUNT VERTEXCOUNT VB_BYTES IB_BYTES
R4SNAP matrix W <16 float bits>
R4SNAP matrix V <16 float bits>
R4SNAP matrix P <16 float bits>
```

Opaque draws additionally require matrices `Wold`, `Vold`, `Pold` in that order. Each float bit pattern is exactly eight hexadecimal digits, representing an IEEE 754 binary32 value; non-finite values are rejected. Numeric draw fields are decimal uint32. VB, IB, LAYOUT, VS, DSV, stride, count and vertex count must be nonzero; opaque RT0 must also be nonzero. PS, GS, other render targets and shadow RT0 may be zero. Object, material and pass must match the parent; shadow stride, topology and draw ranges must also match its R4CAST draw. Across both opaque views, R4DRAW pool IDs map one-to-one to snapshot `(VB, IB, LAYOUT, STRIDE, TOPOLOGY)` tuples; mesh IDs map one-to-one to those fields plus `(BASEV, STARTI, COUNT)`. Vertex count is not part of either capture key. For each of layout, VB and IB, R4CAST IDs and R4SNAP IDs must have a stable one-to-one mapping across all shadow lists; the numbers themselves need not match because the two streams use different ID namespaces. The complete R4DRAW block must precede the complete R4CAST block, without interleaving. Topology is 1 through 5. The validator requires `(BASEV + VERTEXCOUNT) * STRIDE <= VB_BYTES` and `(STARTI + COUNT) * 2 <= IB_BYTES`, assuming R16 indices. It cannot inspect index contents or establish the actual referenced vertices.

Each opaque view/family and shadow view/cascade reports submitted draws, snapshots, fallback counts, distinct geometry tuples, target binding tuples and counts of distinct bitwise matrices per name. Snapshot and fallback counts must reconcile to submissions. The output also includes the caster analysis. IDs and counts are capture-local; these observations do not establish resource lifetime, visual parity, or compatibility.
