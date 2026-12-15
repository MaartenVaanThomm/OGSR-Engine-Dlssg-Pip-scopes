# HIGHLIGHTS — Witness-only HDR-readiness checker

Author: Flint 1.1 (OpenRouter; T3 Code)

Offline, stdlib-only CPU checker for the N7 lighting stage planes. It reads
one dump directory (`--dump`) and one frozen witness specification
(`--witnesses`) and checks only the witness-selected pixels of the required
stage files and display files. Inputs are linear Rec.709/D65 with
pre-exposure 1.0. This tool is witness-only: it claims no renderer parity.

## Run

```powershell
py -3.11 -B tools/renderer_research/level_lighting/highlights.py `
    --dump <dump DIR> --witnesses <witnesses FILE> --output <report FILE>
```

Exit codes: 0 = valid, 1 = mismatches, 2 = usage/invalid witness
specification.

## Witness JSON (frozen input)

```json
{"size":[2,1],"witnesses":[{"play":250,"view":"main","x":0,"y":0,"channel":0,"expected":[1.25,1.25,1.25,1.25]},{"play":250,"view":"pip","x":1,"y":0,"channel":0,"expected":[1.5,1.5,1.5,1.5]}]}
```

Top level must have exactly the keys `size` and `witnesses`. `size` is
`[width, height]` with positive integers. Each witness must have exactly the
keys `play`, `view`, `x`, `y`, `channel`, `expected`. `play` is a
non-negative integer; `view` is `main` or `pip`; `x`/`y` are integers within
the size bounds; `channel` must be 0..2 (only the RGB channels are
luminance-bearing); `expected` is a list of four floats, one pinned value per
stage in order (`lit`, `bloom_input`, `transparent`, `scene`). Each expected
value must be a finite number that stays above 1 after rounding to binary16
(for example 1.00001 rounds to 1 and is rejected). A duplicate witness
coordinate/channel is rejected, but the duplicate key includes the play, so
the same coordinate in two plays is allowed. Every play must carry witnesses
in both views (`main` and `pip`).

## Dump layout

For every witness play `P`, the tool requires these files (exact lengths
from `size`, 8 bytes per RGBA16F pixel, 4 bytes per RGBA8 pixel):

| File | Format | Stage |
| --- | --- | --- |
| `fP/<view>.lit.raw` | RGBA16F LE | lit |
| `fP/<view>.bloom_input.raw` | RGBA16F LE | bloom_input |
| `fP/<view>.transparent.raw` | RGBA16F LE | transparent |
| `fP/<view>.scene.raw` | RGBA16F LE | scene |
| `fP/<view>.color.raw` | RGBA8 | display |

Required files must exist, be regular non-link files, and have exactly
`width*height*bpp` bytes. A missing, symlinked or wrong-length file is a
rejection (exit 2).

## Check semantics

For each witness the tool reads only the pixel at `(x, y)` (top-down,
tight) from each stage file and from the display file. Per stage in order it:

1. compares the stored half bit code of the selected component (index
   `channel`) with the bit code of the pinned expected value (exact
   half-rounded bit code comparison);
2. requires the value to be above 1 at each stage boundary;
3. requires the display selected component to be 255.

Violation codes: `stage_value_mismatch`, `stage_nonfinite`,
`stage_clamp`, `display_component_not_255`. Any violation is a mismatch
(exit 1, report status `failed`).

## Rejections (exit 2)

Bad CLI usage; unreadable or malformed witness JSON; NaN/Infinity literals;
wrong top-level or witness keys; invalid types; invalid `size`; out-of-bounds
coordinates; `channel` outside 0..2; `expected` not finite, not representable
in half, or not > 1 after rounding; duplicate `(play, view, x, y, channel)`;
a play missing a view; dump directory missing/symlink/not a directory;
required file missing/symlink/not a regular file/wrong length; `--output`
aliasing the witnesses file, any dump file, the dump directory, or any input
(including hardlink aliases, checked with `os.path.samefile`).

## Report

JSON with `status` (`valid`/`failed`), `failures` (each with `code`,
`target`, `detail`), `observations` (each witness with `play`, `view`,
`x`, `y`, `channel`, per-stage `actual`/`expected`/`bits_match`/
`above_one`, and the display component), `size`, `witness_count`,
`parity_claimed: false`, and a note that this is a witness-only check with
no parity claim.

## First run

Synthetic fixture (unique temp directory), size `[2,1]`, play 250:

- main witness `(0, 0)`, `expected` 1.25 for each stage: stage pixel
  values 1.25, display component 255 -> passes.
- pip witness `(1, 0)`, `expected` 1.5 for each stage: stage pixel values
  clamped to 1.0 (intermediate-only clamp), display unchanged (255) ->
  fails 4 `stage_value_mismatch` failures (lit, bloom_input, transparent,
  scene), while the display still reads 255.

Command:

```powershell
py -3.11 -B highlights.py --dump <dump DIR> --witnesses <witnesses FILE> --output <report FILE>
```

Result: exit code 1, report status `failed`, 4 failures, 2 observations.
The main witness is positive; the pip witness is the intermediate-only
clamp (1.0) and fails the comparison even though its display is unchanged.

## Tests

```powershell
py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_highlights.py"
```

Synthetic CPU-only fixtures in a temp directory; covers the frozen input,
the clamp case, display component check, unselected-pixel isolation,
duplicate keys (with the play in the key), channel 0..2 only, expected
representability, file length/link problems and `--output` alias protection.
