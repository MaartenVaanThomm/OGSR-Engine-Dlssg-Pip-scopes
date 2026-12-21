# Phase 4 static visibility inputs

Run from the root of the research checkout with Python 3.10 or later.
Use the isolated stationary replay described in the [Phase 2 record](../../../docs/renderer/phases/PHASE_2.md).
Add the exact switches below to a legacy issue launch. Choose one offset
from 64 through 319 in the still segment. No frozen texture export is needed.

```text
-r4_stationary -r4_draw_capture -r4_draw_offset 64 -r4_snapshot -r4_bounds
```

```powershell
python -B tools/renderer_research/timing/stationary.py game.log replay.bench.csv --mode draw --draw-offset 64
python -B tools/renderer_research/overlap/candidates.py game.log fresh-directory
python -B -m unittest discover -s tools/renderer_research/overlap
```

Use the original absolute replay CSV path recorded in the log. Check its
SHA-256 against the archived copy. Require the frame reported by the
stationary check to match the export. Retain the summary with the original
log and input hashes. Reject incomplete exports, even if a partial output
directory exists.

## Files and identities

* Each eligible opaque draw has a preceding `R4BOX` with its decimal leaf ID
  and six binary32 hex words in min XYZ then max XYZ order. The same leaf
  must have identical bounds across passes and both views. The static world
  matrix must be identity. IDs have meaning only within this frame.
* `input.json` holds the first-seen union of submitted static leaves and
  the two view records. Ordered scopes retain repeated passes, actual draw
  arguments, snapshot IDs, current and previous matrices and fallback reasons.
  These references alone cannot reconstruct textures or draw state.
* `geometry.bin` is the only frustum shader input. All values are little
  endian. Bytes 0–15 contain ASCII R5VS, uint32 version 1, frame and leaf
  count. At byte 16 come PiP view, PiP projection, main view and main
  projection, each 16 row-major binary32 values. At byte 272 begin tightly
  packed 28-byte rows of uint32 ID followed by six binary32 bounds values.
  Decode rows before uploading if the GPU uses another stride.
* `reference.json` holds the CPU result for each view in candidate order.
  Compare every ID and keep duplicate draw slots separate. The sorted
  submitted IDs are a separate observation. Extra IDs passed the frustum
  but lack a submitted slot in this view. Rejected submissions require
  investigation before suppressing any draw. Retain all fallback slots.

The CPU transforms all eight corners in double precision using row vectors
and tests the D3D clip half-spaces. Reject only if all corners lie outside
one plane by more than 0.0001 homogeneous clip units. This conservative
test can retain boxes outside a frustum edge. It does not evaluate portals,
occlusion, LOD, lens scissor or shadow visibility. No box culled by both
original views can enter this population. See [decision 0017](../../../docs/renderer/decisions/0017-visibility.md).
The exporter cross-checks the packed blob before creating the destination.
It multiplies view and projection, extracts six planes from the columns and
chooses the most positive box corner for each plane. The ordered IDs must
match the eight-corner calculation for both views. This catches transposed
matrices, wrong camera offsets and disagreement at the clip boundary. It
does not independently check the correctness of the engine's boxes.

The engine uses the fallback reason `bounds` if an otherwise eligible draw
has no valid box. Keep these records in the ledger and reject such captures
for the initial comparison. Without draw capture the bounds switch is inert.
