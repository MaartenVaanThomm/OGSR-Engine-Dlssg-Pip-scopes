# SPRITES.md — N7 M4 C Sprite Particle Validation

**Author: Nemotron 3 Ultra (NVIDIA, T3 Code)**

## Scope

Independent offline validator (`tools/renderer_research/level_lighting/sprites.py`) for the N7 M4 C sprite particle log contract. Reads one decorated level-live engine log and validates against public pins (`docs/renderer/evidence/2026-12-15-n7-sprites.json`).

Validates:
- LEVELPART / LEVELPARTDRAW grammar and ordering
- Phase 1/2/3 ascending, ordinal strictly increasing within phase
- Blend per phase: Add/AlphaAdd for phase 1, Alpha for phases 2/3
- Positive quad counts within bounds
- Fog plane exact match (4 hex8 words)
- Dev/play/view exact match against pins

Phase 1 (Additive) permits permutation of entire contiguous groups with same (blend, imageHash). Internal order, hashes, sizes, multiplicities preserved. Phases 2/3 compare exact including ordinals.

**Additive group validation fails closed** unless the unordered multiset of contiguous (blend, imageHash) groups matches exactly by ordered tuple of (blend, quads, imageHash, vertexHash) rows per group, preserving duplicates. Ordinal is ignored only for this cross-log group comparison; strict increasing ordinal and exact receipt comparison are always enforced.

With `--dump`, verifies `f<play>/<view>.particles` binary receipts (phase 1+2 only): raw `struct.pack('<IIIIQQ', phase, ordinal, blend, quads, image_hash, vertex_hash)` in log order.

With `--distortion` (requires `--dump`), verifies receipts for all three phases (phase 1+2+3 appended in order, same `<IIIIQQ>` record format).

JSON report: status, failures, per-view + totals of quads, draws, issued, additive order differences.

## CLI

```powershell
py -3.11 -B tools/renderer_research/level_lighting/sprites.py ^
  --log <engine.log> ^
  --pins docs/renderer/evidence/2026-12-15-n7-sprites.json ^
  --output <report.json> ^
  [--dump <native_live_root>] ^
  [--distortion] ^
  [--prefix]
```

- `--log`: Engine log with LEVELPART rows (required)
- `--pins`: Public pins JSON (required)
- `--output`: JSON report output path (required, must not overwrite inputs)
- `--dump`: Native live root for `.particles` receipt verification (optional)
- `--distortion`: Verify receipts for all three phases (phase 1+2+3); requires `--dump`
- `--prefix`: Use first 5 views only (main80, pip250, main250, pip251, main251)

No `--frames` argument; pins freeze the view sequence.

## Exit Codes

- `0` — Valid (log matches pins, receipts verified if --dump)
- `1` — Malformed log or mismatch (missing receipt, fog/dev/draw/order mismatch, additive group multiset mismatch, etc.)
- `2` — Bad CLI or pins (missing file, invalid JSON, output overwrites input, --distortion without --dump)

## Run Examples

```powershell
# Log-only validation (collector build, no GPU)
py -3.11 -B tools/renderer_research/level_lighting/sprites.py ^
  --log native.log ^
  --pins docs/renderer/evidence/2026-12-15-n7-sprites.json ^
  --output report.json

# With receipt verification (native live build, phase 1+2)
py -3.11 -B tools/renderer_research/level_lighting/sprites.py ^
  --log native.log ^
  --pins docs/renderer/evidence/2026-12-15-n7-sprites.json ^
  --output report.json ^
  --dump E:\native_live_root

# With receipt verification (native live build, phase 1+2+3)
py -3.11 -B tools/renderer_research/level_lighting/sprites.py ^
  --log native.log ^
  --pins docs/renderer/evidence/2026-12-15-n7-sprites.json ^
  --output report.json ^
  --dump E:\native_live_root ^
  --distortion

# Prefix mode (first 5 views)
py -3.11 -B tools/renderer_research/level_lighting/sprites.py ^
  --log native.log ^
  --pins docs/renderer/evidence/2026-12-15-n7-sprites.json ^
  --output report.json ^
  --prefix
```

## Test Suite

```powershell
py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_sprites.py"
```

61 synthetic CPU-only tests: positive fixtures from committed pins, negative mutations (malformed, order, phase, blend, ordinal, quads, receipt, additive group multiset, distortion), receipt verification (phase 1+2 and 1+2+3), report structure.

## Real Runs (Collector Build, Log-Only)

- Full 7 views: `totals.issued = 0`
- Prefix 5 views: `totals.issued = 0`

## Real Runs (Native Live Build, With --dump)

- Full 7 views: `totals.issued = 107` (phase 1+2 draws verified)
- Prefix 5 views: `totals.issued = 77` (phase 1+2 draws verified)

## Real Runs (Native Live Build, With --dump --distortion)

- Full 7 views: `totals.issued = 121` (phase 1+2+3 draws verified)
- Prefix 5 views: `totals.issued = 87` (phase 1+2+3 draws verified)

No pixel parity claimed. Additive phase order differences reported but do not fail validation when groups match.