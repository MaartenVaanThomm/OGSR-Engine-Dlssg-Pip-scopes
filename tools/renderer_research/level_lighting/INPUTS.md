# N7 M1 lighting input validator

**DeepSeek V4.1 Flash (T3 Code) · 14 December 2026**

Offline CPU-only validator for the lighting input rows of the frozen
[N7 M1 contract](../../../ogsr_engine/Include/level_lighting.h) in two real engine
logs. Python 3.11 standard library only: no NumPy, no dump directories, no
D3D/DXGI/Vulkan calls and no engine APIs. It complements
`level_live.py --hands`, which owns the view, skin, hands and sample receipts;
this tool owns the lighting rows and reads no sample directory. Test fixtures are
generated in the system temporary directory, never in the repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/inputs.py `
  --log <native.log> --other-log <opaque-control.log> `
  --frames 80,250,251,800,1775 --last 2550 --output report.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_inputs.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. The JSON report is written
for every analysed pair. `--last` is optional; it requires the main plays to be
exactly `0..last`.

## Rows

One `LEVELLIGHT` summary follows every accepted `LEVELIVE view`, after that
view's `LEVELSKIN` row and, for main, its `LEVELHANDS` row. Sampled plays also
carry the receipt as ordered `LEVELLIGHTDATA` chunks. Counts are canonical
decimal uint32, digests lowercase 16-hex FNV-1a64, data words lowercase 8-hex.

| Row | Fields |
| --- | --- |
| `LEVELIVE view` | `dev play main\|pip sector generation width height draws digest16 16×hex8 VP` (row-major row-vector VP) |
| `LEVELSKIN` | `dev view selected history digest16 keyDigest16` |
| `LEVELHANDS` | `dev main selected history digest16 keyDigest16 16×hex8 handsProjection` |
| `LEVELLIGHT` | `dev main\|pip point spot shadowed digest16` |
| `LEVELLIGHTDATA` | `dev main\|pip wordOffset 1..16×8hex` |
| `LEVELLIGHTBOOT` | `dev main` |

`LEVELSKINISSUE` / `LEVELHANDSISSUE` success rows belong to the legacy R4 issue
gate and are ignored here; their `error` rows fail the run. `LEVELIVE present`
rows are ignored.

The three summary counts are the frozen candidate groups, in receipt order
`shadowed`, `point`, `spot` (the row lists them as `point`, `spot`,
`shadowed`). `point` counts kind Point, `spot` counts unshadowed Spot,
`shadowed` counts `shadow == 1` (OmniFace and shadowed Spot); the three must sum
to the receipt count. The digest is FNV-1a64 over the little-endian bytes of the
whole receipt.

## Boot exception

The first accepted view of a generation is still logged with the identity
projection, so no perspective lighting stream can exist there. `LEVELLIGHTBOOT`
is the only substitute for `LEVELLIGHT`, and it is accepted only when all of
these hold:

- it is the first view row of the log (first view of the generation);
- `play` is `UINT32_MAX`, `sector` is `-1`, the view is `main`, and the play is
  not sampled;
- the `LEVELIVE` VP has `[3,7,11,15]` exactly `0,0,0,1` as numbers (either zero
  sign is accepted);
- no `LEVELLIGHTDATA` chunk follows it;
- both logs take the exception at their own first view. One-sided use fails.

No device number is hardcoded and no other view qualifies. The producer also
verifies the identity `Device.mProject` before taking the exception; the
verifier can only enforce the observable VP tail and placement.

## Checks

- **Grammar**: canonical decimals, lowercase hex, exact token counts, 16 VP
  words, 1..16 data words, row length cap. Explicit `error` rows fail.
- **Placement**: one summary per view, after `LEVELSKIN`/`LEVELHANDS` where those
  rows exist, before the next view row; chunks contiguous immediately after
  their summary with offsets `0, 16, 32, …`, 16 words each and only the last
  chunk shorter; chunks only on sampled plays.
- **Size**: the receipt count is rejected above 1024 and above the
  `58 + 16 × 1024` word cap as soon as the count word arrives, before any
  further allocation.
- **Receipt structure**: independent CPU re-implementation of the frozen
  `validate()` (finite scalars, affine orthonormal view rows within 1e-4,
  perspective projection, unit active sun direction, per-light kind/shadow/lod/
  range/`invRange2` formula within 1e-5 relative, colour/specular signs,
  Point unshadowed with zero direction and `cosHalf`, OmniFace shadowed,
  shadowed → point → spot grouping with nonincreasing range).
- **Consistency**: recomputed digest equals the summary; group counts equal the
  decoded groups and the receipt count; receipt generation equals the view
  generation; `view × projection` (row-vector, `Fmatrix::mul(mProject, mView)`)
  equals the `LEVELIVE` VP within a conservative float32 bound
  `1e-5 × (sum|terms| + |S|)` per element, sixteen times the worst-case scalar
  float32 accumulation error.
- **Pair**: identical ordered active view keys `(play, view)`, identical
  summaries and bit-exact sampled receipt words in both logs, and identical
  boot usage.
- **Coverage**: at least one sampled view carries a local light and at least one
  has an active sun. Rain is reported, never required. Counts, weather floats
  and per-group range keys are reported per sample.

## Limits

Identical input words prove that both runs logged the same lighting candidates.
They do not prove rendered shading, shadowing, visibility, submitted counts or
image parity, and the report states `parity_claimed: false`. Unsampled views are
grammar-checked and compared across runs by summary only; their receipts are not
in the log. Only the sampled views carry words, and only those are decoded.