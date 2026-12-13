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

Matrix validation is opt-in and off by default, so old logs without `DYNMAT` records keep the exact behaviour above:

```text
python -B tools/renderer_research/dynamic_inventory/dynamic_inventory.py <xray.log> --require-matrices
python -B tools/renderer_research/dynamic_inventory/dynamic_inventory.py <a.log> <b.log> --matrix-tolerances tolerances.json
python -B tools/renderer_research/dynamic_inventory/dynamic_inventory.py <a.log> <b.log> --object-tolerances object-tolerances.json
```

No tolerances file and no tolerance defaults are provided by this tool; a tolerances file is supplied by the operator and must contain `translation_m`, `basis_abs`, and `lod_abs`. `--object-tolerances` is mutually exclusive with `--matrix-tolerances` and is described under [Matrix validation](#matrix-validation-dynmat-opt-in) below.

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

## Matrix validation (`DYNMAT`, opt-in)

The paired producer records are `DYNMAT draw <pip|main> <ordinal> <matrix>` and `DYNMAT cast <pip|main> <cascade> <ordinal> <matrix>`, where `<matrix>` is 16 lowercase hex8 words in original memory order, or the single token `unknown` when no matrix was supplied.

- Default: unchanged. `DYNMAT` records are not required, old logs still pass, and pair comparison stays exact.
- `--require-matrices`: exactly one `DYNMAT` per `DYNINV`, in the same order for every draw and cast entry. Missing, extra, duplicate, reordered, or `unknown` matrices fail closed. Every word must decode to a finite float32, the FNV-1a 32-bit fingerprint over the 16 float32 little-endian words must equal the `DYNINV` `xfp`, the affine last column words `[3,7,11,15]` must be exactly `00000000 00000000 00000000 3f800000`, and matrix translations `[12..14]` must agree with the rounded (three-decimal) `DYNINV` translation text. The summary gains a `matrices` section with the per-entry words, LOD bits, and gameplay object id.
- `--matrix-tolerances FILE`: implies `--require-matrices`, plus full evidence — every entry must carry a known gameplay object id and a known model digest. The JSON file must contain exactly the finite, nonnegative keys `translation_m`, `basis_abs`, and `lod_abs`; missing, extra, negative, nonfinite, boolean, or non-numeric values are rejected. In pair mode only these numeric changes may differ, and only within bound: `translation_m` is the Euclidean distance between translations `[12..14]`, `basis_abs` is the maximum absolute delta over the 3x3 basis words `[0,1,2,4,5,6,8,9,10]`, and `lod_abs` is the absolute difference of the continuous float32 LOD values. The affine last column stays bit-exact. There are no exceptions for identity, counts, geometry, material, pass, range, ordinal, or order: all remain exact, including the identity digest and unknown counts.
- Tolerance pair reports add a `matrix_comparison` section with the tolerances, full maxima per metric, `differing_entry_count` (entries exceeding any bound), `entries_with_any_difference`, the affine difference count, and `per_slot` entries for `draw pip`, `draw main`, and each `cast <view> <cascade>` slot. Each slot reports its count, differing and any-difference counts, per-metric maxima, and the worst entry per metric by ordinal and gameplay object (`worst` and `worst_object`).
- `--object-tolerances FILE`: the strict per-object alternative to `--matrix-tolerances`. It implies `--require-matrices` and the same full-evidence rule (every entry must carry a known gameplay object id and a known model digest), and it is mutually exclusive with `--matrix-tolerances`: passing both fails before either log is read. The file is one flat JSON object mapping canonical decimal gameplay object id strings (no sign, no leading zeros, no fraction) to the same three-key tolerance objects as above, for example `{"<object-id>": {"translation_m": <bound>, "basis_abs": <bound>, "lod_abs": <bound>}}`. Only an object listed in the file may differ numerically, and only within its own bounds. Every object absent from the file must match bit-exactly: identical matrix words and identical LOD bits, with no silent rounding (a sign-bit-only word change, such as `0.0` to `-0.0`, fails). An empty map `{}` therefore means all objects bit-exact, subject to the evidence rule. Duplicate keys at either JSON level, non-canonical or out-of-range ids (including the `4294967295` unknown sentinel), missing or unknown bound keys, negative, nonfinite, boolean, or non-numeric bounds, `NaN`/`Infinity` tokens, and a non-object top level are all rejected with an error on stderr and no JSON on stdout. An object id listed in the file but absent from a log is not an error. Identity, counts, geometry, material, pass, ranges, ordinals, order, and the affine last column stay exact for listed and unlisted objects alike. The summary gains an `object_tolerances` section with the file contents keyed by decimal object id string. Pair reports keep every `matrix_comparison` field above (in this mode `tolerances` and the added `object_tolerances` both carry the per-object map) and add `violations` (one entry per exceeding log entry, with slot, ordinal, object, per-metric values, effective bounds, exceeded metrics, and whether bit-exact equality was required) and `violations_by_object` (the same violations grouped by gameplay object id, with the group's per-metric maxima). No tolerances file is shipped or committed by this tool; the operator supplies and signs off the values.

Limitations: exactly one frame per log, with one `R4DRAW`, `LEVELINV draw`, `DYNINV draw`, `R4CAST`, `LEVELINV cast`, `R4CASTMISS`, and `DYNINV cast` block. Draw-side dynamic geometry has no `LEVELINV` counterpart (dynamic scopes have no inventory rows), so it is bound-checked internally and compared across a pair; cast geometry is cross-checked in-log. Buffer and shader correctness inside `LEVELINV` remains the level inventory tool's job. Matrix validation applies only when `--require-matrices`, `--matrix-tolerances`, or `--object-tolerances` is given; without them `DYNMAT` content is not consumed.
