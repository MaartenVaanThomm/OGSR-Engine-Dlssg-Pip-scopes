# Level catalog validator

Author: mistral-large-4-0, Gemini 4 Hydrogen (Medium)

Portable, offline validator for the `LEVELCAT` marker stream emitted by the N2 M1 level
catalog work. Python 3.11 standard library only; CPU only; no D3D/DXGI/Vulkan dependency.

It independently parses the private level sources `<level-dir>/level`, `<level-dir>/level.geom`
and `<level-dir>/level.geomx` (read-only), recomputes every expected marker field, and checks
the marker sequence in an engine log:

```text
LEVELCAT begin native=1|0
LEVELCAT buffer n v <id> <count> <stride> <layoutHash> <srcHash> <verifiedHash>
... in order nv, ni, xv, xi with ids ascending from 0; index buffers use stride 2 and
layoutHash '-'; in native mode verifiedHash must equal srcHash, and in r4 mode it is '-'
LEVELCAT ready shaders=<N> visuals=<N> normal=<N> alternate=<N> windows=<N> materials=<hash> geometry=<hash>
LEVELCAT unload
```

Only raw `LEVELCAT ...` lines and actual `[DD.MM.YY HH:MM:SS.mmm] [thread] LEVELCAT ...`
prefixes are recognized; embedded `LEVELCAT` tokens inside other log messages are ignored. All
hashes are lowercase 16-hex FNV1a64 (offset 14695981039346656037, prime 1099511628211, restarted
per digest). `srcHash`/`verifiedHash` cover raw buffer bytes; `layoutHash` covers each portable
layout element (stream, type, usage, usageIndex, method, offset as LE uint32, type/usage shifted
+1, sentinel excluded); `materials` covers the ordered shader strings including NULs and the
reserved empty entry; `geometry` feeds, per visual in chunk order, index/type/shaderId then
the normal and alternate sets (valid flag, and when valid vbId, vBase, vCount, ibId, iBase,
iCount, windowCount and each window offset/num_tris/num_verts as LE uint32), resolving global
SWIs for progressive trees and inline windows for progressive meshes, counting repeats.

Source validation enforces strict chunk lengths (`GCONTAINER` 24 bytes, `SWICONTAINER` 4 bytes,
exact `SWIDATA` byte size, no compressed chunks, no ambiguous `SWIDATA`+`SWICONTAINER` or SWI
without `GCONTAINER`), strict stream-0 default-method vertex declarations (contiguous offsets,
valid type/usage, exact `D3DDECL_END` sentinel, non-empty, max 32 elements), NUL-terminated
shader string count matching `shader_count` and per-visual `shaderId < shader_count`, and
offline range checks on all referenced u16 indices (`< vCount` even without windows) as well as
per-window bounds (`off + ntri*3 <= iCount`, `nvert <= vCount`, and `max(window indices) < nvert`
for nonempty spans). Zero-triangle windows are preserved in hashes and counts (reported as
`zero_tri_windows`); no clamping is applied to empty spans.

Usage (no defaults; every evidence argument is required):

```text
py -3.11 -B tools/renderer_research/level_catalog/level_catalog.py --log <engine.log> --level-dir <dir> --mode native|r4 [--output report.json]
py -3.11 -B -m unittest discover -s tools/renderer_research/level_catalog -v
```

On success it prints compact per-kind counts and the two digests and exits 0. Any duplicate,
truncation, reorder, error marker, missing/malformed field, duplicate `ready` key, trailing
token on `unload`, marker after `unload`, hash/count mismatch, out-of-range buffer or window
span, or out-of-bounds u16 index exits 1 with the reason on stderr. Tests cover synthetic
CPU-built sources plus negative marker/source mutations, and, when `LEVEL_CATALOG_DIR` points
to private level sources, a read-only parse of the real files.
