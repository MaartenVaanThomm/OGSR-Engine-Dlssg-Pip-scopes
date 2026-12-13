# Level draw diagnostic validator

Author: Gemini 4 Hydrogen (Medium)

Offline CPU-only validator for N2 M2/M3/M4 per-view level diagnostic logs and raw dump directories. Requires Python 3.11 and NumPy (no D3D/DXGI/Vulkan dependencies).

Run from the repository root:

```text
$env:PYTHONPATH="E:/Build/native-N0-20261213/analysis"
py -3.11 -B tools/renderer_research/level_draw/level_draw.py --log <xray.log> --dump <dump-dir> --play 250 --output <report.json>
py -3.11 -B tools/renderer_research/level_draw/level_draw.py --log <a.log> --dump <a-dir> --other-log <b.log> --other-dump <b-dir> --play 250 --output <pair.json>
py -3.11 -B -m unittest discover -s tools/renderer_research/level_draw -v
```

## What it checks

- **Diagnostic marker stream (`LEVELDRAW`)**:
  - Requires one exact `LEVELDRAW` sequence per view in `pip` then `main` order, matching `--play`, sharing the same device frame as `R4DRAW` and `LEVELINV` draw blocks, with non-empty selections and valid dimensions (`1..16384`).
  - Treats `LEVELDRAW_FILTER` as a separate prefix and checks its breakdown sum against `source_static_count` and `selected_count` when present.
  - Fails immediately on any `LEVELDRAW error` or `LEVELDRAW_FAULT` marker.
- **Cross-check against `LEVELINV` and `R4DRAW` / `R4SNAP`**:
  - Matches `source_static_count` against all `LEVELINV draw <view>` rows (including excluded rows) and `R4DRAW scope <view> static`.
  - Selects `LEVELINV draw <view> <ord> <r4obj> ok 0 <id> 0 <mat> n <vb> <ib> <base> <first> <count> - - - - - ok` where `LEVELINV shader <mat>` starts with `default/`, and verifies exact order, `ordinal`, `visual`, `material`, `vb`, `ib`, `stride` (from `LEVELINV vb n`, requiring `s0:o0:f3:pos0`), `baseVertex`, `firstIndex`, and `indexCount`.
  - Bounds `vertexCount` (absent from `LEVELINV`) via `baseVertex + vertexCount <= vb_vertex_count` (`> 0`) and `firstIndex + indexCount <= ib_index_count` (`> 0`).
  - Verifies `W == identity` and a single repeated `V` and `P` matrix within each `R4DRAW` static scope (ignoring dynamic scopes), and requires `LEVELDRAW vp` to match `V @ P` computed in `float64` within `atol=2e-6, rtol=2e-7`.
- **Receipts and raw outputs (`--dump`)**:
  - Enforces the exact 8-file set (`pip.{id,color,depth}.raw`, `pip.issued`, `main.{id,color,depth}.raw`, `main.issued`), rejecting missing/extra files, subdirectories, symlinks, CRLF/blank/malformed receipt rows, and receipt mismatches against `LEVELDRAW draw`.
  - Verifies tightly packed `width * height * 4` byte sizes, non-empty foreground (`id != 0`), bound visual IDs (`id - 1` in selected view visuals), and finite `D32_FLOAT` depth values in `[0.0, 1.0]`.
- **Pair comparison (`--other-log`, `--other-dump`)**:
  - Enforces exact `LEVELDRAW vp` hex bits, exact `LEVELDRAW draw` rows (including `vertexCount`), exact receipts, and byte-for-byte equality across all raw images (zero tolerance).
  - Keeps `actual_log`, `diagnostic`, `receipt`, and `outputs` distinct in the JSON report, and reports per-view ID/color/depth `changed_pixels` even when receipt or log checks fail.
