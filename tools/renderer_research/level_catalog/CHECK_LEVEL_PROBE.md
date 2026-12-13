# R4 two-load level probe

**Author — mai-code-2 (model ID: mai-code-2) · 13 December 2026**

`check_level_probe.py` is the CPU-only verifier for Vulkan N1.2/N1.3. It reuses the
portable level catalog validator pinned from DX12
`ad9dcf4b038e603f5112138c4f887e5117cf928e`; it does not replace that implementation.

## Input and output

Run from the checkout root. The CLI reads private unpacked level data:

```powershell
py -3.11 -B .\tools\renderer_research\level_catalog\check_level_probe.py --log "..\private-unpacked\engine.log" --level-dir "..\private-unpacked\level-folder" --output (Join-Path $env:TEMP ("level-probe-{0:yyyyMMdd-HHmmss}.json" -f (Get-Date)))
```

The log must contain exactly two complete, sequential R4 `LEVELCAT` cycles. Each
cycle must be `begin native=0` through `unload`, with one `VKGRAPH` line after its
begin and before the next begin. The script splits the cycles and submits each
marker stream to the original `level_catalog.validate(..., mode="r4")` validator.
Raw and timestamp/thread-prefixed engine lines are accepted.

`VKGRAPH` has the exact shape:

```text
VKGRAPH visuals=N children=N sectors=N portals=N graph=hhhhhhhhhhhhhhhh
```

The graph digest is FNV-1a 64 with little-endian scalar fields. Its ordered feed is:
visual count; for each visual, ID, type, shader ID, ten raw float words from the
OGF header, child count and child IDs; sector count; for each sector, ID, root,
portal count and portal IDs; portal count; for each portal, ID, front sector,
back sector, active vertex count and active XYZ float words. Raw float bytes are
fed without numeric conversion.

## Checks and fail-closed behavior

The original catalog validator checks materials, layouts, normal/alternate
geometry, window spans, counts, buffer hashes, and every referenced 16-bit index
without a draw. The probe additionally parses R4 visual headers, linked child IDs,
sectors, roots, sector portal IDs, and packed portal records independently from
the log. It rejects malformed chunks, unknown visual types, embedded child
objects without stable level IDs, out-of-range references, duplicate references,
non-finite bounds or portal vertices, hierarchy cycles, sector/portal asymmetry,
invalid active portal vertex counts, missing graph lines, non-R4 cycles, changed
digests, and incomplete or additional cycles.

The JSON contains aggregate coverage, stable counts, SHA-256 for each of the four
input files, material/geometry digests, the ordered graph digest, a digest of the
actual referenced 16-bit index sequence, and unsupported material/draw type
counts. It intentionally omits material names, raw visual data, child IDs, portal
vertices, and the raw private census. Unsupported types remain visible rather
than being silently treated as covered. Hierarchy and LOD container types are
reported separately as structural; they are not claimed as directly drawable
types. The two-cycle CPU probe matches the R4 marker grammar, but it is not a
real R4 level load and does not validate renderer or GPU behavior.

## Synthetic verification

From the checkout root, run the synthetic CPU-only test suite:

```powershell
py -3.11 -B .\tools\renderer_research\level_catalog\test_check_level_probe.py -v
```

Tests create only synthetic files in `tempfile.TemporaryDirectory()` and use
imports adjacent to the tool. They cover both raw and timestamped two-cycle logs
plus truncation, catalog drift, graph digest drift, duplicate graphs,
out-of-range child/portal references, hierarchy cycles (including chains beyond
Python's recursion depth), exact portal endpoints, invalid OGF/level versions,
invalid bounds/radii, active vertices, bad 16-bit indices, zero-triangle windows,
private-field omission, source hashes, exclusive output paths, and separate
structural/draw-type reporting.

The tests do not read private levels. Neither the CLI nor its tests access a
game, GPU, WARP, benchmark, window focus, install, or upstream checkout.
