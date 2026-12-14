# N7 M2 static sun-cast inventory checker

**Muse Spark 1.3 (Meta, T3 Code) · 14 December 2026**

Offline CPU-only checker for one inventory play of static sun casters. It
validates the six ordered R4 `LEVELINV cast` lists (pip/main × cascades 0/1/2)
of a single play against the six native `<view>.sun<c>.issued` receipts, per
the frozen N7 M2 slice (`n7-int72.txt` sections 3, 4 and 8). Python 3.11
standard library only: no NumPy, no engine build, no GPU calls. Test fixtures
live in the system temporary directory, never in the repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/static_cast.py `
  --dump <nativeLiveDir> --reference <R4LogFile> --play 250 `
  --route <routeCsv> --output report.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_static_cast.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. The JSON report is written
for every analysed play. No parity or depth claim: this is diagnostic
validation of ordered ranges only, and the report carries no visual names.

## Reference grammar

One `LEVELINV begin cast <dev> <visuals>` … `LEVELINV end cast <dev> <total>`
block is selected by device frame (see route mapping below); any other
frame's block is out of scope, including a block numbered like `--play`.
Inside, the six lists appear in canonical order pip 0/1/2 then main 0/1/2,
each row:

`LEVELINV cast <view> <casc> <generation> <ordinal> <reason> <invPass>`
plus the frozen 15-field describe() tail
`<level> <type> <shader> <set> <vb> <ib> <baseV> <startI> <count>`
`<lod> <lodCount> <winOff> <winVerts> <winTris> <range>`.

Per list the ordinal is contiguous from 0, the length is capped at 65536, the
trailing accumulation suffix (2 rows on cascade 0, 1 row on cascades 1/2) is
excluded from the static range, `missing` counts as dynamic only, `instanced`
explains ordinal gaps only, `ok` (type 0) and `unsupported` (type 2) are real
static, and anything malformed or unknown fails. Optional
`LEVELINV shader <id> <name>` rows are shape-checked and then ignored.

## Route mapping

`--route` is a required R4 route CSV with `play_frame` and `dev_frame`
columns (extra columns allowed). It must map the requested `--play` to
exactly one device frame: both columns present exactly once, no duplicate
play frame, no missing target, no malformed or out-of-range frame value, and
no device frame claimed by two plays. Warmup rows with `play_frame` -1 are
skipped (their device frame must still be valid) — only -1 is a sentinel;
-2 and other negatives fail. The device frame selects the R4 block only; the
native receipts stay under `f<play>/`. The report carries both `play` and
`device_frame`.

## Native receipts

`<dump>/f<play>/<view>.sun<c>.issued` (or directly under `<dump>`), exactly
one candidate per list: no header, exactly 16 little-endian u32 per static, in
order: ordinal, visual, material, vb, ib, stride, baseVertex, vertexCount,
firstIndex, indexCount, lod (signed, -1 full-range), alternate, mode (1/2),
image, alphaRef, uvOffset. Structural rules: alternate stride 12 opaque,
regular stride 32 opaque or cutout, signed lod, cutout alphaRef pinned to
`0x3f48c88a`, image below 1035, UV offset 24 or 28, and zeroed unused words.

## Comparison

The static subsequence of each R4 list (ordinal gaps at instanced/missing
rows allowed, nothing else) must match the receipt file exactly and in order:
ordinal, visual, material, geom set, vb, ib, base, start, count, lod, plus
vertexCount wherever the R4 row carries a progressive window. Reorder and
membership deviations are reported with observed values, capped at 8 entries
per group. The report holds per-group counts (submitted, static, instanced,
missing as dynamic, accumulation as pending) and capped diagnostics.
