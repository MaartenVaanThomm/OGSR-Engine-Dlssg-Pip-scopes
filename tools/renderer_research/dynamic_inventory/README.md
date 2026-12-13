# Dynamic inventory validation

Author: Muse Ember 1.1

Validates the `DYNINV draw` and `DYNINV cast` blocks in a single frame of an xray log against the `R4DRAW` dynamic scopes, the `R4CAST` lists, the `LEVELINV cast` rows, and the `R4CASTMISS` attribution block from the same frame. It is API-neutral (standard library only, no graphics API) and does not replace `tools/renderer_research/level_inventory/`, which owns buffer, shader, and layout validation; this tool consumes only the ordering, geometry, and identity fields it needs.

Run from the repository root:

```text
python -B tools/renderer_research/dynamic_inventory/dynamic_inventory.py <xray.log>
python -B tools/renderer_research/dynamic_inventory/dynamic_inventory.py <a.log> <b.log> [--output report.json]
python -B -m unittest discover -s tools/renderer_research/dynamic_inventory
```

Single mode prints a JSON summary and exits nonzero with the error on stderr otherwise. Pair mode prints a JSON report (`match`, `differences`, `first`, `second`) and exits nonzero on any difference; `--output` also writes that report to a file. The two logs must be the same frame.

## Coverage rules

- `DYNINV draw` records must cover every `dynamic` fallback in the `R4DRAW` dynamic scopes (`pip`, then `main`), in submitted order, with ordinals matching the scope record index. Extra, duplicate, missing, or reordered records are rejected.
- `DYNINV cast` records must cover every `missing` `R4CAST` fallback whose `R4CASTMISS` cause has bit 1 (outside any leaf), in per-view cascade/ordinal order (play order: `pip` cascades 0-2, then `main` cascades 0-2). A `missing` row without bit 1 must have no `DYNINV cast` record.
- Every `R4CASTMISS` row must be a `missing` entry of its list, in the same order, with a cause using only the defined bits (1|2|4|8|16|32), a valid topology and stride, and no duplicates.
- Cast geometry (`count`, `base`, `start`) must agree across `DYNINV cast`, `R4CASTMISS`, and the `LEVELINV cast` tail for the same list and ordinal; the `LEVELINV cast` range of a bit-1 row must be `unk`. Block begin/end counts, list/scope submitted counts, frames, and ordinals must all match.
- Malformed field counts, duplicate records, out-of-bounds cascades or ordinals, uint32 index-range overflow, non-hex LOD/fingerprint/digest tokens, and nonfinite translations or LOD values are rejected.

## Identity, transforms, and unknowns

Pair comparison reports counts and digests separately so a diagnosis can tell identity drift from motion drift:

- The identity/order digest covers, in submission order, kind, view, cascade, ordinal, visual type, pass, geometry range, canonical model digest, level material id, and gameplay object id. Object and material may be integers or the literal `unknown`; both are preserved as printed.
- The transform digest covers LOD bits, transform fingerprint, and world translation, in the same order.
- The canonical model identity is the printed digest token, because it is computed over the full original name while the printed name is truncated at 63 characters (`r4dyninv::kModelChars`). A name shorter than 63 characters must reproduce its digest; a 63-character name is accepted with any digest and compared by digest only. A name containing whitespace changes the token count and is rejected as malformed. `unknown` model and `unknown` digest must appear together.
- Literal `unknown` values are never replaced, guessed, or converted. Each summary quantifies them per field (`type`, `xfp`, `model`, `material`, `object`) for draw and cast separately, so missing identity is measured rather than hidden. No memory addresses are used or emitted.

Verified privately (not committed, read in place) against the N0 `capture-s` and `capture-t` logs: each passes single validation with 169 dynamic draw records, 510 dynamic cast records, and 510 bit-1 `R4CASTMISS` rows; the S/S self-pair matches; the S/T pair correctly fails with matching identity digests and differing transform digests (LOD bits, fingerprints, and translations), which isolates the difference to transforms. In both captures every material and object slot is the literal `unknown` (169 draw, 510 cast), quantified in the summary; newer captures may carry integer gameplay object ids, which the same literal-preserving comparison handles.

Limitations: exactly one frame per log, with one `R4DRAW`, `LEVELINV draw`, `DYNINV draw`, `R4CAST`, `LEVELINV cast`, `R4CASTMISS`, and `DYNINV cast` block. Draw-side dynamic geometry has no `LEVELINV` counterpart (dynamic scopes have no inventory rows), so it is bound-checked internally and compared across a pair; cast geometry is cross-checked in-log. Buffer and shader correctness inside `LEVELINV` remains the level inventory tool's job.
