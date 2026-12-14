# CASCADES.md — sun72 cascade plane checker

Author: GLM 5.3 Flash (Z.AI)

`cascades.py` is a bounded offline CPU checker for the R4 shadow-cascade planes of one
schema-1 `r4_attachment_dump` directory. It scopes stage `sun72`, roles `sun0`, `sun1`,
`sun2`, and reuses only `fnv1a64` and `strict_loads` from [gbuffer.py](gbuffer.py).
Validation grammar was verified against the pinned R4 baseline
`E:/Build/native-N0-20261213/dump-n7ra/manifest.jsonl` (header + rows, no footer) and
positively against the real sun72 pilot `E:/Build/native-N0-20261213/dump-s7a`
(21 planes, status valid).

## Usage

| Command | Purpose |
| --- | --- |
| `py -3.11 -B cascades.py --dump DIR [--other DIR] --frames 80,250,251,800,1775 --pip 250,251 --size 2560x1440 --output report.json` | Validate one dump; with `--other`, strict A/B compare. |

Exit codes: `0` valid, `1` invalid (any structural failure or A/B depth/coverage
difference), `2` usage error. The report is JSON; no logs or matrices are produced.
Shadow edges are pinned 2048/2048/1024 (`sun0`/`sun1`/`sun2`); the CLI has no override
(only the library `edges=` argument, for tiny synthetic tests). Render/display size must
equal `--size` on every selected row.

## What is checked

- Manifest grammar (schema 1, header + dump/error rows, no footer): strict JSON, exact
  key sets, format-label consistency, `f<play>_<view>_<seq02>_<stage>_<role>.raw` names
  (rejects stale names and path escapes), unique records.
- `seq` is per play per view across all stages: rows of one view in file order must have
  strictly increasing `seq`. A pip view's rows precede that play's main rows.
- Each requested view carries exactly `sun0,sun1,sun2` in that file order, each
  individually `d24_unorm_s8_uint` at its pinned extent with `array_slice0` false. A row
  that mismatches the pinned format or extent (including a grammar-valid same-BPP RGBA8
  plane) fails closed before any read or decode; the report therefore never reshapes or
  misinterprets such bytes. The view's rows share one `device_frame` and one taa/jitter
  block inside the shadow stage (jitter is never compared against other stages;
  `history_reset_pending` is never compared because other stages may refresh it).
  Manifest `view` and taa `aa_mode` values are type-guarded, so malformed list values
  fail grammar instead of raising.
- Error rows: exactly one `{"kind":"error","play_frame":<pip frame>,"view":"pip",
  "stage":"gbuffer","role":"velocity","reason":"velocity_unbound_pip","detail":""}` per
  requested pip frame. It consumes no `seq`. Duplicates, other reasons/views/stages, or
  rows on non-requested frames fail. The tolerated count is reported.
- Planes: regular non-link files inside the dump directory, exact `byte_size`, complete
  FNV-1a64 re-verified per selected plane; report carries raw sha256 plus an FNV-1a64
  over the little-endian uint32 stream of masked low-24 depth codes.
- Depth stats per map: coverage (0xFFFFFF is clear), nonclear depth-code range (raw and
  unorm), stencil nonzero/bit0 counts.

## --other strict A/B

Requires equal selected keys, equal camera jitter per view and an aligned `device_frame`
between the dumps for this pinned R4 reference. Per map it reports
coverage XOR, intersection, differing raw depth count and max absolute depth-code delta
(low 24 bits only, no tolerances). Any depth or coverage difference exits 1. Stencil-only
changes are counted and warned, never failed. No native parity is claimed anywhere.

## Tests

`py -3.11 -B -m unittest test_cascades` — synthetic tests in unique temp dirs
(grammar, malformed types, selection, ordering, seq, drift, per-role format, fail-closed
RGBA8 sun2, error-row variants, plane IO, A/B with device alignment, CLI exit codes,
pinned-edges run) plus one test that re-validates the pinned baseline manifest
grammar (skipped when that read-only path is absent). NumPy comes from
`PYTHONPATH=E:/Build/native-N0-20261213/analysis`.
