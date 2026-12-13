# Level projection receipt validator

**Author — GLM 5.3 Flash (Z.ai)**

Offline CPU-only check that N3 live main-view draw receipts match the original level
geometry and the replay camera. Requires Python 3.11 and NumPy; no D3D/DXGI/Vulkan
dependencies, no engine build, no game or GPU run, and no dependence on LEVELIVE or
other engine logs. It re-derives everything from the dump, the route CSV and the
level sources, so it is an independent witness next to the
[log-based N3 validator](../level_live/level_live.py) contract and the
[N2 geometry notes](../../../docs/renderer/N2_GEOMETRY.md).

```powershell
py -3.11 -B tools/renderer_research/level_projection/level_projection.py --level-dir <level-dir> --route <run.route.csv> --dump <dump-root> --frames 250,800 --output <report.json>
py -3.11 -B -m unittest discover -s tools/renderer_research/level_projection -v
```

`--level-dir` must contain the original `level` and `level.geom` of the captured
level (e.g. Cordon). `--route` is a route CSV with `play_frame,view0..15,proj0..15`
columns; the camera for each sampled frame is the row with the matching `play_frame`,
reconstructed as float32 matrices multiplied in float64 (`V @ P`). `--dump` holds one
`f<play>` folder per sampled play index with `main.issued`, `main.id.raw` and
`main.depth.raw` (N2 dump layout, main view only, dense ordinals 0..n-1).
`--width`/`--height` default to 2560x1440.

## What it checks

- **Receipt file**: LF text, ASCII, exactly 10 non-negative decimal fields per row
  (`ordinal visual material vb ib stride baseVertex vertexCount firstIndex
  indexCount`), ordinals dense 0..n-1 in order, no CRLF, blank rows or trailing
  junk. Wrong raw file sizes fail closed before reading pixels.
- **Independent resolution** of every issued draw from `level` and `level.geom`:
  the visual table entry must exist, be type 0 (non-LOD), carry the same material
  as the receipt, and that material's shader must start with `default/`. The
  24-byte geometry chunk must reproduce `vb`, `baseVertex`, `vertexCount`, `ib`,
  `firstIndex`, `indexCount` exactly; the vertex stride is decoded from the
  `level.geom` vertex declaration (chunk 9) and must match the receipt stride.
  Index ranges must stay inside the buffer (`firstIndex + indexCount <= ib count`,
  `baseVertex + vertexCount <= vb count`, all referenced vertices inside the VB).
  Unknown, out-of-range, malformed or partial draws are rejected and fail the
  sample; every sample must keep a nonzero eligible draw count.
- **Sparse pixel-centre oracle**: the N2 homogeneous barycentric method on an
  80 px grid, re-rendered in float64. Triangles are pre-binned per grid cell by
  projected bounds (a proven superset; mixed-sign-w triangles fall back to a
  global list) so full-frame receipts stay tractable. At every grid pixel where
  the nearest winner is well conditioned (interior min barycentric >= 0.04 and
  next-further depth gap > 1e-5) the dump must show winner `visual + 1` in
  `main.id.raw` and matching D32 depth in `main.depth.raw` within atol 1e-5,
  with no widening of the tolerance.

## Report and exit codes

The JSON report (finite, `allow_nan=False`) records per-sample counts (issued
lines, eligible, rejected with reasons, grid and checked points), max absolute
depth error, id/depth mismatch details, and example rays with their pixel
coordinates, expected/file id and depth, winner min barycentric and depth gap.
Exit status: 0 pass, 1 validation failure, 2 usage / IO / structural error. The
report is written even on failure.

## Limits

- Main view only; `pip.*` files, if present, are ignored by design.
- Only the type 0, `default/`, non-LOD selection is eligible, matching the N2/N3
  static default/ normal set selection; other draws are rejected rather than
  approximated.
- The oracle is sparse (576 grid pixels at 2560x1440), so it verifies sampled
  receipts, not every pixel; pixels whose winner is near an edge, weakly
  conditioned or z-fighting within 1e-5 are skipped.
- Camera comes from the route CSV; a missing or duplicated `play_frame` row is an
  error. Matrix values are parsed as float32 exactly as written by the route
  recorder.
