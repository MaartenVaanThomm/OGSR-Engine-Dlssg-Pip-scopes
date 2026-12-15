# N7 M4 level receiver regression gate

**Flint 1.1 (free) (receiver code) · Claude Haiku 5.5 (claude-haiku-5-5, synthetic tests and this document) · 15 December 2026**

Local-light profile (`--local`), the `direct._predict` light-scale callback
and `local_visibility.py`: Muse Code (Muse Spark, T3 Code).

Offline CPU replay of the shadowed receiver accumulation for the frozen N7 M4
level receiver contract (`N7 M4 level receiver contract v1`, ancestor
`f95697588`). Python 3.11 + NumPy; no D3D/DXGI/Vulkan calls and no engine
APIs. The lighting rows are validated by the sibling `direct.py`
(`scan_log`, `check_samples`, `_load_view_planes`); `direct._predict` and
`direct.split_brdf` are reused unmodified. Source: [receiver.py](receiver.py).

The gate does not claim per-light shadowing, submitted counts or R4 image
parity. It is one-sided for the sun term: it checks that the observed
accumulation matches the replayed visibility, not that the shading is correct.

## Command line

```
py -3.11 -B receiver.py --log <run.log> --dump <live_root> --pins <pins.json> ^
   --frames 80,250,251,800,1775 --pip 250,251 --size 2560x1440 [--output report.json]
```

| Option | Required | Meaning |
| --- | --- | --- |
| `--log` | yes | Engine log with the lighting and receiver rows |
| `--dump` | yes | Native receiver live root: one `f<play>` folder per sampled play |
| `--pins` | yes | Pinned R4 receiver JSON (`R4.maps`, at most 1 MiB) |
| `--frames` | yes | Sampled plays, comma-separated, unique, at most `MAX_FRAMES` |
| `--pip` | no | Subset of `--frames` that also has a pip view (default: none) |
| `--size` | yes | Plane size `WxH`; each axis at most 16384, at most 33554432 pixels |
| `--output` | no | Write the JSON report here instead of stdout |
| `--local` | no | Opt-in local-light receiver profile (default off; see below) |

`--output` is refused (exit 2) when it resolves to the log, the pins file or
a path inside the dump root.

| Exit | Meaning |
| --- | --- |
| 0 | `status: valid`, no failures |
| 1 | `status: invalid` (report still written), or the report could not be written |
| 2 | Bad arguments, unreadable pins, or refused `--output` |

The report is strict JSON (`allow_nan=False`) with `status`, `failures`,
`warnings`, per-view `views` and `totals`. `parity_claimed` is always `false`.

## Checks

1. **Pins.** `R4.maps` must list the 21 frozen entries in frozen order
   (plays 80, 250, 251, 800, 1775; views and cascades 0..2), with a `dev`
   and a 16-word `shadow` matrix each.
2. **LEVELSUN** (26 fields). The native log writes one cascade 0, 1, 2 triple
   for **every** armed active view, sampled or not. The whole ordered list is
   checked first: each contiguous triple shares one `dev`, `play` and `view`,
   has cascades 0, 1, 2 in that order, belongs to a frozen (play, view) and
   appears once. Split, incomplete, reordered and duplicate triples fail. Then
   only sampled views go on: they must appear in frozen order with a `dev`
   equal to the pin. Words must be finite. Unsampled triples are otherwise
   ignored. Unsampled `LEVELSUNWIND` and `LEVELRECV` rows still fail.
3. **LEVELSUNWIND** (14 fields): exactly one per sampled view, matching `dev`.
4. **LEVELRECV** (22 fields): six rows per sampled view in the order
   cascade 0 volume, 0 shadow, 1 volume, 1 shadow, 2 volume, 2 shadow.
   Shadow words must equal the pinned words exactly. Volume words must equal
   `inv(cameraView) @ LEVELSUN.transform` within **2e-6** absolute per word.
5. **Dump.** Only the expected `f<play>` folders. Each sampled view needs the
   four tight planes (`id`, `position`, `albedo`, `accum`), the tight
   `depth.raw` and `sun0.raw`/`sun1.raw` (2048x2048 uint32 D24) and
   `sun2.raw` (1024x1024). Upper byte of every D24 word must be zero. Depth
   must be finite float32 in [0, 1].
6. **Replay.** Per sampled pixel (strided foreground plus background ids):
   cascade select (volume clip test for cascades 0 then 1, else 2), mask gate
   (`N·L * sqrt(sun·k + 1e-5) < 0.1/255` gives visibility 0), shadow lookup at
   the packed position offset 0.015 along the normal, 2x2 bilinear D24
   comparison with the fixed jitter, and for cascade 2 the far fade
   `smoothstep(0, 0.1, ·)` on u, 1-u, v, 1-v. Prediction is
   `local + sun * vis**2.2` with `direct._predict`.
7. **Acceptance.** Per sample, `max |prediction - accum| <= 0.001`
   (`DIFF_TOL`). Run-level: if the unshadowed sum already passes everywhere,
   the run fails with `unshadowed_would_pass`, because no shadow was exercised.

## Failure codes

| Code | Trigger |
| --- | --- |
| `pins_malformed`, `pins_duplicate`, `pins_order`, `pins_missing` | Pins file shape, duplicates or order |
| `native_malformed` | A LEVELSUN, LEVELSUNWIND or LEVELRECV row has the wrong field count, a bad token or a non-finite matrix word |
| `sun_group` | LEVELSUN is not a contiguous cascade 0, 1, 2 triple of one dev/play/view, or has trailing rows |
| `sun_duplicate` | A (dev, play, view) LEVELSUN triple appears more than once |
| `sun_sequence`, `sun_dev_mismatch`, `sun_missing` | Sampled LEVELSUN order, device, or absent row |
| `wind_count`, `wind_unexpected`, `wind_dev_mismatch` | LEVELSUNWIND count, unsampled view, device |
| `recv_count`, `recv_order`, `recv_unexpected`, `recv_dev_mismatch` | LEVELRECV count, order, unsampled view, device |
| `shadow_mismatch` | Shadow words differ from the pin |
| `volume_mismatch`, `volume_nonfinite` | Volume words outside 2e-6, or singular camera view |
| `dir_missing`, `dir_not_regular`, `frame_dir_missing`, `extra_frame` | Dump root or frame folders |
| `raw_size_mismatch`, `raw_read_error`, `raw_stat_error`, `symlink_raw`, `path_outside_dir` | Plane, depth or D24 file size, read or link problems |
| `stencil_nonzero` | D24 upper byte nonzero |
| `depth_range` | Depth non-finite or outside [0, 1] |
| `view_size_mismatch` | LEVELIVE size differs from `--size` |
| `nonfinite_accum`, `accum_alpha_nonzero`, `nonfinite_position` | Bad accumulation or position values |
| `no_positions`, `nonfinite_predicted*`, `nonfinite_visibility`, `nonfinite_diff` | Replay produced non-finite or empty values |
| `receiver_mismatch` | A sampled view exceeds 0.001 |
| `unshadowed_would_pass` | Run-level: the unshadowed comparison already passes |
| `log_unreadable` | Log could not be read |

Log-row failures from `direct.scan_log` and `direct.check_samples`
(LEVELIVE, LEVELLIGHT, LEVELLIGHTDATA, LEVELBRDF) are reported with their own
codes from `direct.py`.

## Local-light profile (`--local`)

Opt-in only; the default profile never reads the local rows, tiles or
cookie and its report carries no `local` keys. With `--local`, the
sampled-only `LEVELLOCAL` / `LEVELLOCALVOL` / `LEVELLOCALMAT` rows (6 or
8, 26 and 22 tokens, in the order the live bridge logs them: one `LOCAL`
row per sampled view in sample order, then per volume one `VOL` and two
`MAT` rows, shadow then lmap) are joined to the lighting receipts in
dev/play/view order, including 0-volume views. Single-cookie and
zero-volume views keep the 6-token row; a view with two distinct projected
Spot images appends the second cookie hash and the cookie2 mask (both
lowercase hex16) for 8 tokens.

The row count must equal the receipt's leading `shadow == 1` prefix
(`kind` 2/Spot or 3/OmniFace only, at most 64 volumes, ordinal exact,
1024..1536 edges, finite transform/shadow/lmap words); a Spot prefix needs
a nonzero cookie hash, OmniFace-only a zero hash. A two-cookie view needs a
nonzero second hash different from the first plus a nonzero mask: bit `i`
(0..63, by original ordinal) set iff shadow volume `i` replays cookie2,
with no bits on OmniFace volumes, on the first Spot (which always replays
the first cookie) or past the volume count. A zero or duplicate second
hash, a zero mask, and any such bad bit fail the view. Every sampled view also
requires the `<view>.local` companion draw receipt, emitted by the live
bridge alongside the tiles: exactly one regular file of that name per
sampled view (an empty file is legal for 0-volume views); extra `.local`
variants, a directory or a symlink in its place fail. This tool checks the
receipt for presence only and never reads its binary; the coordinator
checks the binary separately. Each volume loads its
`<view>.local<ordinal>.raw` tile (one map at a time, `edge^2` uint32 LE,
upper byte zero) plus the shared `<view>.cookie` for Spot views (and
`<view>.cookie2` in the same binary format exactly when the row carries a
second hash; a stray cookie2 on a single-cookie view fails): a 24-byte
little-endian `<4IQ` header (width, height, levels, formatEnum, image.hash)
then the tight level bytes. Only the six UNORM contract formats are
accepted (`level_texture.h` numbering: BC1=0, BC2=2, BC3=4, RGBA8=14,
BGRA8=16, BGRX8=18); the layout and length of every level must validate
and the FNV-1a64 of the payload must equal both the header and the log
hash. Empty graphs (`statics + treeBatches + models == 0`) must be all
clear and contribute zero. An extra failure family (`local_malformed`,
`local_unexpected`, `local_missing`, `local_count`, `local_order`,
`local_dev_mismatch`, `local_prefix`, `local_edge`, `local_cookie_missing`,
`local_cookie_unexpected`, `local_cookie_read`, `local_cookie_format`,
`local_cookie_layout`, `local_cookie_mismatch`, `local_cookie2_missing`,
`local_cookie_duplicate`, `local_mask`, `local_map_read`, `local_map_size`,
`local_stencil`, `local_not_clear`, `local_extra_file`, `local_nonfinite`)
reports join, file and cookie problems (`local_map_read` also reports a
missing, directory or symlink receipt, `local_extra_file` an extra `.local`
variant or a stray cookie2 on a single-cookie view).

The replay follows the deferred shader: row-vector `P4 = [P + N*0.015, 1]`
times the shadow matrix (invalid or `w <= 0` gives 0),
`SampleCmpLevelZero` D24 `LESS_EQUAL` with clamp over the physical tile
(`(shadow.xy/w)*edge + jitter - 0.5` bilinear; taps past the tile but
within 1536 read clear `0xffffff`), the Spot cookie projection
`(P4@lmap).xy / shadow.w` with bilinear clamp of mip0, and the per-light
scale `vis**2.2 * cookie.rgb**2.2` (white for OmniFace; each Spot volume
samples the cookie its mask bit selects). The scale is
applied through the optional `light_scale` callback of `direct._predict`
inside its active-light loop; with no callback the unshadowed math is
untouched. The combined prediction keeps the strict 0.001 acceptance, and
`suppressed_over_001` counts the pixels whose direct term changes when the
same `_predict` reruns with `light_scale=None` (i.e. the shadowed prefix
effect only, not the unshadowed lights). Per-view `local` entries carry
volumes, cookie presence, sampled pairs, occluded/partial/lit and
`suppressed_over_001`; totals add `local_totals` (plus `cookie_views`).
Two-cookie views report through the same keys (`cookie` stays true); the
mask-selected replay is verified by the 0.001 acceptance, not by new keys.
`--output` aliasing covers the log, pins and dump root as before.

## Fixes in this pass

| Change | Reason |
| --- | --- |
| LEVELSUN is checked as a whole-log structure: complete cascade 0..2 triples, unique per (dev, play, view), independent of frozen views, samples and pins (`sun_group`, `sun_duplicate`) | The native log writes three LEVELSUN rows for every armed active view (6453 rows for 2151 views in the full replay), but LEVELSUNWIND and LEVELRECV only for sampled views. Restricting LEVELSUN to frozen or sampled views rejected legitimate rows (2144 `sun_unexpected` failures, first at dev 397 play 0 main). |
| `_pcf_visibility` returns 0 (shadowed) for non-finite UV | `math.floor(inf)` raised `OverflowError`, crashing the CLI with a traceback instead of a report. |

No gate was loosened: volume tolerance (2e-6), diff tolerance (0.001),
frozen sample selection and the D24 layout checks are unchanged.

## Tests

`test_receiver.py` generates every input into a temp directory (no assets)
and calls the real `analyze`, `main` and helpers. Covered: PCF known answers
(bilinear weights, near clamp, far white border, inclusive depth compare,
non-finite UV), smoothstep, cascade select (0, 1, 2), mask gate, zero-w and
far fade, a valid mixed run (cascade-0 shadow with lit cascades 1 and 2), the
all-shadow and all-lit runs, broken visibility (accum or map layout
mismatch), ordered log rows, pins, dump layout, D24 length and high byte,
depth validity, and the CLI exit paths and output aliasing.

```
py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p test_receiver.py
py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p test_direct.py
py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p test_local_visibility.py
```

`test_local_visibility.py` covers the `--local` profile only: RGB565 and
BC1/BC2/BC3 mip0 decoders (uniform blocks, transparent BC1, odd-dimension
tails), channel order, bilinear clamp weights, tile PCF taps (bilinear
weights with jitter, inclusive compare, beyond-tile clear, non-finite),
projection guards, the cookie FNV-1a64 join, row-grammar errors, the
`_predict` callback (ones identical, zeros kill local only, sun intact),
one valid 3-volume run (lit Spot with cookie, shadowed OmniFace, empty
Spot), the default profile ignoring local rows, the zero-volume and
prefix-isolation regressions, hostile row/file/cookie mutations, a tile
tamper tripping `receiver_mismatch`, and the CLI flag. Two-cookie coverage
adds: 6- vs 8-token row grammar (including uppercase and 7-token rejects),
one valid two-cookie run (two lit Spots on distinct cookies plus a lit
OmniFace), a mask-cleared replay proving only the masked volume changes
cookie, hostile mask bits (first Spot, OmniFace, out-of-range, high bit,
zero mask), hostile hashes (duplicate, zeroed cookie2), cookie2 on
OmniFace-only and single-Spot views, missing/stray/tampered cookie2 files,
and the unchanged single-cookie `check_local_files` / `load_cookie` calls.

## Limits

- Synthetic only: the tests do not replace the live seven-view run. Live
  validation is the owner's check.
- Visibility from the mask gate, `w == 0` and non-finite shadow coordinates is
  set to 0 (shadowed), so these cases fail against a lit accumulation.
- The far cascade treats out-of-range taps as white (lit), as in the contract.
- One-sided: a shadowed accumulation that matches the replay is not proof of
  correct shading.
