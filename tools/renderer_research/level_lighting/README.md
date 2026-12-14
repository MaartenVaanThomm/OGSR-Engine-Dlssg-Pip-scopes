# R4 G-buffer CPU decoder and validation

Author: Qwen 3.8 Flash (OpenAI)

Offline, independent re-implementation of the R4 deferred G-buffer packing on the CPU.
It reads one raw attachment dump directory (`manifest.jsonl` written by
`ogsr_engine/Layers/xrRenderPC_R4/r4_attachment_dump.h`, schema 1, plus its `.raw` planes)
and validates the `gbuffer` position/color/depth planes of the selected views straight from
the bytes, without any GPU, device, engine or shader round-trip. Python >= 3.10 and NumPy.

**Diagnostic validation of a single dump. It computes no A/B differences, applies no
tolerances, masks nothing and never claims renderer parity** (`"parity_claimed": false`).
It complements, and deliberately does not reuse, `attachments/attachment_compare.py`: that
reader is A/B-pair-scoped and fails every record outside its expectation file, while this
tool must accept one side with unrelated extra stages (below).

## Run

```powershell
$env:PYTHONPATH = '<N0 analysis directory providing NumPy>'   # NumPy location on this PC
py -3.11 -B tools/renderer_research/level_lighting/gbuffer.py `
    --dump <R4 attachment dump directory> `
    --frames 80,250,251,800,1775 --pip 250,251 --size 2560x1440 --output report.json
py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_*.py"
```

Exit code: 0 = `valid`; 1 = `invalid`; 2 = bad caller input.

| Option | Meaning |
|---|---|
| `--dump DIR` | Dump directory (`manifest.jsonl` + referenced raw files). Read-only. |
| `--frames LIST` | Comma-separated play frames. Must equal the manifest run header list. |
| `--pip LIST` | Comma-separated subset of `--frames` whose `pip` views are expected. |
| `--size WxH` | Required size of every selected gbuffer attachment. |
| `--output FILE` | Write the JSON report here (default: stdout). |

The expected views are `main` for every `--frames` entry plus `pip` for every `--pip`
entry. FNV-1a64 re-hashing is pure Python (~20 MB/s); a 7-view 1440p run takes tens of
seconds. There is no skip option: whole-plane checksum verification is the acceptance gate.

## Decoding (CPU re-derivation of the packing)

- **position, RGBA16F.** `.xy` = octahedral-encoded unit normal in [0,1]²; `.z` = view-space
  depth (positive for drawn geometry); `.w` = the hemisphere/material bit word stored as a
  float value. The word is recovered by widening the half back to float32 and reinterpreting
  its IEEE-754 bits (the encoding keeps the round-trip exact: mantissa bits 0..12 are zero
  and an exponent guard bit prevents the half from becoming infinity). Hemisphere =
  bits 13..20 scaled by 1/254.8; material index = bits 21..24 plus bit 31 as bit 4, scaled
  to [0, 4/3). Both code histograms are reported.
- **color, RGBA8.** rgb = encoded material colour bytes, alpha = gloss.
- **depth, D24S8.** low 24 bits = UNORM depth; high byte = stencil; stencil bit 0 marks
  foreground (non-sky) pixels.

## Required structure (fail closed)

- Manifest schema 1 records with exact key sets, unknown/duplicate JSON keys, `NaN`
  literals and missing final newline rejected; blank line rejected; 16 MiB manifest cap.
- One complete, ordered `position, color, depth` gbuffer record set for **each** expected
  view **exactly once**, with `pip` view records preceding `main` records of the same
  frame. Within a view the three records must appear in that order with ascending `seq`.
- Validated metadata, dimensions and formats: required formats are
  `r16g16b16a16_float` / `r8g8b8a8_unorm` / `d24_unorm_s8_uint`, size == `--size`,
  `array_slice0` rejected; matching `play_frame` / `device_frame` / `view` / jitter (taa)
  block across the three planes of a view.
- Safe lengths and names: exact dump-relative file name (`f<frame>_<view>_<seq:02>_<stage>_<role>.raw`),
  regular non-link file inside the dump directory, `byte_size == width*height*bpp`, on-disk
  size equal to the manifest, exactly that many bytes read.
- FNV-1a64 re-computed over the **whole** plane and matched to the manifest before the
  plane is accepted and decoded. SHA-256 of each accepted plane is recorded.
- Pixel validity per view: all position values finite; oct `xy` components within [0,1];
  foreground non-empty (stencil bit 0 set by at least one pixel); positive view-space Z on
  every foreground pixel; packed-word invariants on every foreground pixel (low 13 bits
  zero, mandatory exponent bit set, guard bit present, exponent not all ones, sign bit
  equals the material-bit-4 guard); decoded normals finite and unit length.

Failure codes: `dir_missing`, `manifest_*`, `header_invalid`, `frame_list_mismatch`,
`dump_record_invalid`, `error_record_invalid`, `duplicate_record`, `missing_record`,
`unexpected_gbuffer_record`, `unexpected_error`, `order_violation`, `wrong_format`,
`size_mismatch`, `array_slice0`, `device_frame_mismatch`, `jitter_mismatch`,
`path_outside_dir`, `file_not_regular`, `file_missing`, `file_truncated`, `file_oversize`,
`fnv_mismatch`, `nonfinite_float`, `oct_out_of_range`, `no_foreground`,
`view_depth_nonpositive`, `packed_word_structure`, `normal_not_normalized`.

Unselected records are still schema-validated but not hashed or decoded: other valid
stages (e.g. `pre_aa`), the `velocity` role, and the tolerated `velocity_unbound_pip`
error record on `pip/gbuffer/velocity` are allowed. Warnings (not failures):
`plane_metadata_differs`, `position_payload_on_background`, `foreground_checks_skipped`.

## Report

`status`, `failures`, `warnings`, and per expected view a summary carrying: pixel and
foreground counts, the shared taa/jitter block, and per plane the accepted-file evidence
(file, FNV, SHA-256) plus ranges and **bounded sample values** — a deterministic 5×5
pixel grid of decoded oct coords, view depth, normal, hemisphere/material codes and
values, colour codes/rgb/gloss, and depth code/UNORM/stencil/foreground. Histograms
(hemi 256, material 32, stencil 256 bins, non-zero bins only) are bounded by their bin
count. Foreground-conditioned check counters separate sky/background pixels (which are
legally cleared to zero position + far depth) from real geometry violations.

## Reusable decoder API

`import gbuffer` exposes the pure decoders for other CPU work:
`decode_position_plane(data, pixels) -> (xy, z, bits)`,
`decode_oct_normal(xy) -> (unit normals, raw lengths)`,
`decode_hemi_mtl(bits) -> (hemi codes, mtl codes)`, `hemi_value`, `mtl_value`,
`decode_color_plane`, `decode_depth_plane -> (depth_code, stencil, foreground)`,
`packed_structure_counts(bits)`, `fnv1a64`, plus reference encoders
`pack_oct_normal`, `pack_hemi_mtl_bits`, `f32_bits_to_half_words`, and the whole-dump
entry point `analyze_dump(dump_dir, frames, pip_frames, size) -> report dict`.

## Limitations

- Background (stencil bit 0 clear) pixels are reported, not required to be zeroed;
  position payload on them only warns. Positive-Z and packed-word invariants are enforced
  on foreground pixels only, because sky pixels legitimately carry a cleared plane.
- Only the selected gbuffer planes are checksum-verified and decoded; velocity and other
  stages get metadata validation only. Orphan raw files on disk are not scanned.
- The hemisphere/material, colour and gloss semantics are the packing layout itself; the
  report validates ranges and structure, not lighting correctness. No statistical image
  checks and no comparisons of any kind.
- Synthetic `unittest` coverage only (no private data). See `test_gbuffer.py`.
