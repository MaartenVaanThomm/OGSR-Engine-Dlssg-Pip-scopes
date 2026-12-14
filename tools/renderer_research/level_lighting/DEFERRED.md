# N7 M1 deferred-lighting plane validator

**Muse Code (Muse Spark, T3 Code) · 14 December 2026**

Offline CPU-only validator for the four extra per-view planes of the frozen
[N7 M1 deferred-lighting first integration contract v1.1](../../../../ogsr_engine/Include/level_deferred_shader.h)
(branch `dx12-native-level` ancestor `669738fa1`; the private
`n7-geometry-v11.txt` / `n7-deferred-v11.txt` are held outside the repository).
Python 3.11 standard library + NumPy: no dump manifests, no logs, no D3D/DXGI/
Vulkan calls and no engine APIs. It complements `inputs.py`, which owns the
lighting log rows and reads no sample directory; this tool owns the sample
planes and reads no log. Test fixtures are generated in the system temporary
directory, never in the repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/deferred.py `
  --dump <native-deferred-live-root> --control <native-input-only-live-root> `
  --frames 80,250,251 --pip 250,251 --size 2560x1440 --output report.json `
  [--weather]
```

Exit code `0` valid, `1` invalid, `2` bad arguments. The JSON report is written
for every analysed pair. `--pip` is optional; when absent, no `pip` views are
expected. Native dimensions are 1..16384 per axis with at most 33554432 pixels.

## Roots

Both roots hold exactly the `f<play>` folders for `--frames` (no more, no
less, no symlinked entries). Each sampled folder holds exactly the files for
`main` plus `pip` for every `--pip` play:

| File | Dump | Control | Bytes |
| --- | --- | --- | --- |
| `<view>.id.raw` | R32_UINT, byte-identical | same | `pixels × 4` |
| `<view>.depth.raw` | D32_FLOAT, byte-identical | same | `pixels × 4` |
| `<view>.color.raw` | RGBA8 display, differs in RGB | input-only display | `pixels × 4` |
| `<view>.issued/.trees/.rigid/.skin`, `main.hands` | opaque receipt, byte-identical (possibly empty) | same | capped at 256 MiB |
| `<view>.position.raw` | RGBA16F deferred only | absent | `pixels × 8` |
| `<view>.albedo.raw` | RGBA8 deferred only | absent | `pixels × 4` |
| `<view>.accum.raw` | RGBA16F deferred only | absent | `pixels × 8` |
| `<view>.scene.raw` | RGBA16F deferred only | absent | `pixels × 8` |
| `<view>.sky.raw` | RGBA16F sky draw, `--weather` dump only | absent | `pixels × 8` |
| `<view>.weather.raw` | RGBA16F post-cloud weather, `--weather` dump only | absent | `pixels × 8` |

`main.hands` exists on main only; a hands file on `pip` fails. All planes are
tightly packed little-endian. Raw sizes are stat-checked before any read;
receipts are size-capped and stream-compared in 1 MiB windows (never fully
buffered), and pixel planes are decoded in bounded 128-row chunks.

## Checks

- **Structure**: exact folder and file sets on both roots, regular non-link
  files resolving inside their folder, exact tight raw sizes.
- **Common pair**: every common file except `.color.raw` byte-identical to the
  control; at least one display pixel changes RGB across the run.
- **Background** (`id == 0`): depth exactly `1`, zeroed position/albedo/accum.
- **Foreground** (`id != 0`): finite depth in `[0, 1)`; oct `xy` in `[0, 1]`;
  strictly positive view `z`; packed surface word valid per `gbuffer.py`
  (low 13 bits zero, mandatory bit set, exponent guard, sign guard) with a
  finite unit decoded normal (1e-3); hand-flagged ids (`>= 0xE0000000`)
  main-only with depth at most 0.02.
- **Accum**: finite and nonnegative everywhere.
- **Scene**: finite, nonnegative RGB, alpha exactly 1 (sky is prepopulated here).
- **Display**: alpha 255 everywhere; RGB equals
  `pow(saturate(scene), 1/2.2)` to nearest unorm within 1 code per channel.
- **Coverage**: at least one foreground pixel and at least one nonzero
  accumulation value across the run.
- **Weather** (`--weather` only, dump side only): both extra planes are tight
  RGBA16F, finite everywhere with nonnegative RGB; sky alpha is exactly 0
  and weather alpha is finite-only. Every background (`id == 0`) pixel must
  satisfy `scene.rgb == pow(weather.rgb, 2.2)` within
  `max(0.000002, 0.0011 * expected)` per channel, with no saturation above 1;
  foreground pixels are untouched by this check. The run additionally needs
  at least one `id == 0` pixel, one cloud-changed RGB pixel (anywhere,
  including occluded pixels) and nonzero sky RGB. A view may still carry an
  empty background. The control side never carries these planes.

Failure codes: `dir_missing`, `dir_not_regular`, `frame_dir_missing`,
`control_frame_missing`, `extra_frame`, `control_extra_frame`, `missing_file`,
`extra_file`, `symlink_raw`, `raw_stat_error`, `raw_size_mismatch`,
`raw_oversize`, `raw_read_error`, `path_outside_dir`, `receipt_oversize`,
`receipt_byte_mismatch`, `common_byte_mismatch`, `no_changed_rgb`,
`bg_depth_not_one`, `nonfinite_depth`, `fg_depth_out_of_range`, `hands_in_pip`,
`hands_depth_out_of_range`, `nonfinite_position`, `oct_out_of_range`,
`bg_plane_not_zero`, `view_depth_nonpositive`, `packed_word_structure`,
`normal_not_normalized`, `nonfinite_accum`, `negative_accum`, `nonfinite_scene`,
`negative_scene`, `scene_alpha_not_one`, `display_alpha_not_255`,
`transfer_mismatch`, `no_foreground`, `no_accumulation`, `nonfinite_sky`,
`negative_sky_rgb`, `sky_alpha_not_zero`, `nonfinite_weather`,
`negative_weather_rgb`, `weather_conversion_mismatch`, `no_sky_pixels`,
`no_cloud_change`, `no_sky_light`.

## Report

`status`, `failures`, `warnings`, per-view `files` evidence (bytes, SHA-256,
control sizes, identity), pixel ranges, packed-structure counters, transfer
error, changed-RGB counts, and a `highlight` block with foreground/background
stats side by side, plus run `totals`. With `--weather` each view also reports
a `weather` block (sky pixel count, cloud-changed RGB pixel count, maximum
absolute conversion error, conversion bad-pixel count, sky and weather RGB
maxima) with per-plane SHA-256 in `files`, and `totals` gains the matching
run-wide counters.

## Limits

Shares the id/depth/hands and packed surface-word semantics with
`level_live.py --hands` and `gbuffer.py`; receipts are compared opaquely and
never parsed, so no draw counts, ordinals or digests are checked. Lighting rows
are not read here, see `inputs.py`. No per-light contribution or R4 parity
claims, and the report states `parity_claimed: false`.
