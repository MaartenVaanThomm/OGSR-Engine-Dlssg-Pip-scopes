# N7 M2 interleaved tree sun-batch checker

**Muse Spark 1.3 (Meta, T3 Code) · 14 December 2026**

Offline CPU-only checker for one inventory play of interleaved tree sun
batches. It validates the R4 `TREEINV tree` side records of a single device
frame (pip/main x backend contexts) against the six ordered `LEVELINV cast`
instanced slots of that frame, then compares the six native
`<view>.sun<c>.trees` receipts against that windowed reference, per the
frozen N7 M2 slice. Python 3.11 standard library only: no NumPy, no engine
build, no GPU calls. Test fixtures live in the system temporary directory,
never in the repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/tree_cast.py `
  --dump <nativeLiveDir> --reference <R4LogFile> --play 250 `
  --route <routeCsv> --output report.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_tree_cast.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. The JSON report is
written for every analysed play. No parity or depth claim: this is
diagnostic validation of ordered ranges and exact batch bytes only, and the
report carries no visual names.

## Route mapping

`--route` is the required R4 route CSV handling from
[static_cast.py](E:\Programming Projects\OGSR-dx12-native-level\tools\renderer_research\level_lighting\static_cast.py):
it maps the requested `--play` to exactly one device frame
(`play_frame` to `dev_frame`, extra columns allowed, warmup `-1` rows
skipped). The device frame selects the `LEVELINV` block and the `TREEINV`
records; the native `.trees` receipts stay under `f<play>/`. The report
carries both `play` and `device_frame`.

## Reference grammar

One `LEVELINV begin cast <dev> <visuals>` … `LEVELINV end cast <dev>
<total>` block is selected by device frame; inside, the six lists appear in
canonical order pip 0/1/2 then main 0/1/2 with the same row grammar and
gates as [static_cast.py](E:\Programming Projects\OGSR-dx12-native-level\tools\renderer_research\level_lighting\static_cast.py)
(contiguous ordinals from 0, one generation, accumulation suffix, capped
lengths). Only the `instanced` rows matter here: their
`(baseV, startI, count)` triples are the join keys.

`TREEINV tree` records come from `tree_inventory.h`: `TREEINV tree <view>
<frame> <ctx> <ord> <kind> <vb> <ib> <vbase> <ibase> <shader> <countV>
<startI> <pc> <lod> <lodCount> <swoff> <swverts> <swtris> <inst> <digest>
<name...>`, with the name read to end of line. `view` is main, pip or
frame (only main/pip join the lists), `frame` must equal the routed device
frame, `ctx` is the backend context id (only 0/1/2 join the six shadow
lists), `ord` is the per-ctx call order, `kind` is `st` (lod -1, zero
window words, `startI == ibase`) or `pm` (`0 <= lod < lodCount`, positive
window count, `swverts == countV`, `swtris == pc`,
`startI == ibase + swoff`), `inst`
is the nonzero batch size, and `digest` is the FNV-1a32 of the exact
ordered 64-byte instance rows (`%08x`). Per context the union of ordinals
must be exactly `0..n-1` with each view's run increasing.

## Window join

Per `(view, cascade)` the `TREEINV` `(vbase, startI, pc*3)` triples must
hold the `LEVELINV` instanced-slot triples as their unique matching window
starting at index 0. Trailing extra `TREEINV` records past the window are
allowed (they carry non-shadow tails). A list with no instanced slots and
no `TREEINV` records is a legitimate zero-tree group.

## Native receipts

`<dump>/f<play>/<view>.sun<c>.trees` (or directly under `<dump>`), exactly
one candidate per list: one 18-word little-endian header per batch
(ordinal, visual, shader, vb, ib, stride, baseVertex, vertexCount,
firstIndex, indexCount, lod signed, alternate, mode, image, alphaRef,
uvOffset, kind, num) followed by `num` exact 64-byte rows of 16 finite
floats. Structural rules: stride 32, alternate 0, kind Trunk/Still/Branch
(1/2/3), nonzero vertex/index counts with `indexCount % 3 == 0`, Branch
cutout words (mode 2, image below 1035, alphaRef `0x3f48c88a`, uvOffset 24)
and the opaque sentinel (mode 1, image `UINT32_MAX`, alphaRef 0, uvOffset
0) for Trunk/Still. Bounds are checked before allocating: at most 65536
batches and 1048576 instances per file.

## Comparison

The batch count must equal the instanced-slot count, and every batch must
match the windowed reference exactly and in order: the real interleaved
`LEVELINV` ordinal, shader, vb, ib, base, vertex count, windowed start
(`startI`, already slid by `swoff`), index count, lod, instance count, and
the FNV-1a32 of the exact ordered 64-byte rows against the `TREEINV`
digest. Reorder and membership deviations are
reported with observed values, capped at 8 entries per group. The report
holds per-group counts (submitted, static, instanced, missing as dynamic,
accumulation as pending, tree records, batches, instances) and capped
diagnostics.

## Limits

The checker never infers visual identity or materials beyond the
reference: the `.trees` visual word is unchecked, batch kind is validated
structurally only (never joined to a shader family or catalog entry), and
no LEVELMAT/LEVELTEX/WGROUP observer, wind table, transform, or depth
claim is involved. Non-shadow contexts, `frame` views, other device
frames, and trailing name words are ignored, not validated. A zero batch
count with a present but nonempty `.trees` file fails; a missing file only
passes the legitimate zero-tree group.
