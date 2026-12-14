# N7 M2 dynamic model sun-cast checker

**Muse Spark 1.3 (Meta, T3 Code) · 14 December 2026**

Offline CPU-only checker for one inventory play of dynamic model sun
casters. It validates the ordered R4 `DYNINV cast`/`DYNMAT cast` pairs of a
single device frame — one pair per `LEVELINV cast` missing slot of the six
ordered lists pip/main × cascades 0/1/2 — against the six native
`<view>.sun<c>.models` receipts of the play that routes to that frame, per
the frozen N7 M2 slice. Python 3.11 standard library only: no NumPy, no
engine build, no GPU calls. Test fixtures live in the system temporary
directory, never in the repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/model_cast.py `
  --dump <nativeLiveDir> --log <nativeLog> --reference <R4LogFile> `
  --play 250 --route <routeCsv> --output report.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_model_cast.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. The JSON report is
written for every analysed play. No parity or depth claim: this is
diagnostic validation of submitted dynamic draws only, and the report
carries no visual names (model hashes only).

## Reference grammar

One `DYNINV begin cast <dev> <total>` … `DYNINV end cast <dev> <total>`
block is selected by device frame (see route mapping below); any other
frame's block is out of scope, including a block numbered like `--play`.
Inside, every `DYNINV cast` row is immediately followed by its `DYNMAT cast`
row for the same (view, cascade, ordinal):

`DYNINV cast <view> <casc> <ordinal> <type> <pass> <count> <base> <start>`
`<lodBits> <xfp> <digest> <material> <object> <model...> <tx> <ty> <tz>`

`<view>` is pip|main, `<type>` is 4|5, `<pass>` is 0, `<count>`/`<base>`/
`<start>` are exact uint32 (count a positive multiple of 3), `<lodBits>`
is 8 lowercase hex digits decoding to a finite float, `<xfp>`/`<digest>`
are 8 hex or `unknown`, `<material>` is uint or `unknown`, `<object>` is a
real uint32 below 65535 (`unknown` rejected), `<model>` is one or more
tokens — spaces preserved, hashed whole with FNV-1a64 — and the trailing
triple parses as finite floats.

`DYNMAT cast <view> <casc> <ordinal>` carries 16 lowercase hex words
decoding to a finite affine matrix, or the single token `unknown`, which
fails closed here as an incomplete inventory.

Pairs arrive grouped in canonical list order with strictly increasing
ordinals; keys are unique. Per list the pair ordinals must equal the
`LEVELINV` missing-slot ordinals exactly, and each pair's
(base,start,count) must equal its slot triple exactly. Stray rows outside
any block, nested or truncated blocks, duplicate blocks, begin/end frame
or total mismatches, and over-cap blocks (6×2048 pairs) all fail. The
`LEVELINV` block itself is validated through the shared static gates
(ordinal contiguity, reasons, generation, accumulation suffix, end total).

## Route mapping

`--route` is a required R4 route CSV with `play_frame` and `dev_frame`
columns (extra columns allowed), loaded through the shared static mapping:
it must map the requested `--play` to exactly one device frame, with the
same warmup-sentinel and uniqueness rules. The device frame selects the R4
`LEVELINV`/`DYNINV` blocks only; the native log rows and receipts stay
under `f<play>/`. The report carries both `play` and `device_frame`.

## Native log rows

`--log` is the native engine log. Exactly six `LEVELSUN` rows for the
requested play in canonical order pip 0/1/2 then main 0/1/2:

`LEVELSUN <dev> <play> <view> <casc> <statics> <treeBatches>`
`<treeInstances> <dynamic> <pending> <16 hex cull words>`

Every row's dev must equal the routed device frame, and the cull transform
must be finite and affine. `<statics>`/`<treeBatches>` must equal the R4
static/instanced counts for that list; `<dynamic>` must equal the rows
actually stored in the receipt file.

## Native receipts

`<dump>/f<play>/<view>.sun<c>.models`, mandatory regular files (symlinks
rejected), size-capped before reading. One row per dynamic draw, each row
exactly 65+12*bones little-endian u32 words in frozen order: ordinal,
type, object, child, model lo/hi, lod, first, count, vertices, influences,
meshHash lo/hi, alphaHash lo/hi, alphaRef, bones, 16 objectWorld, 16 world,
16 wvp, then 12 words per palette bone row. Total draws across the play are
capped at 65536.

Ordinals are dense from statics+treeBatches. Rules mirror
`level_shadow_model.h` validateDraw: type 4/5, object < 65535, nonzero
model and meshHash, lod in [0.09,1], first+count inside the 3145728 index
cap, count a positive multiple of 3, 1..65536 vertices, influences 0..4,
alphaHash nonzero implies alphaRef bits `0x3f48c88a` (else both zero),
finite affine objectWorld/world with bitwise skin equality when skinned,
1..128 finite palette rows (rigid draws carry none), and world*cascade
matching wvp in double precision within 1e-5*(sum of abs terms + abs
reference) per element. Trailing words fail.

## Comparison

Per (view, cascade) and overall, staged multiset overlaps of
(view,cascade,type,object,model), then +range (first,count), then +lod
bits, then +objectWorld bits, then +ordinal — the leading view/cascade
means one list can never borrow another's rows. A reference/native length
mismatch fails outright (`count_mismatch`), including an empty side, so a
silent subset can never clear the stages. Independent ordered
identity/range counts (position-wise over canonical order) are reported as
metrics. Any shortfall fails with no exemptions; the order diagnostic
carries the cumulative staged counts, not only the order overlap. Counts
are always reported even when they differ, never conflated with structural
errors.
