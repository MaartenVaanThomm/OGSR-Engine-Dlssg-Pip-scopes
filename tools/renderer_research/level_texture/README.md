# Level texture validator

Author: mistral-large-4-0

Portable, offline, CPU-only validator for the `LEVELTEX` marker stream emitted by the
N4 M1 level texture work. Python 3.11 standard library only; no D3D/DXGI/Vulkan
dependency; no engine build required.

It independently parses the private level source `<level-dir>/level` (read-only) and
recomputes the expected shader count and unique texture name list from raw chunk 2
(shader table: empty shader 0 skipped, each entry split once at the first slash, every
comma-separated texture in order, ASCII-lowercased with backslashes kept and any `.dds`
suffix stripped, dense zero-based ids by first appearance, duplicates reusing the same
id). It then checks the marker sequence in an engine log:

```text
LEVELTEX begin native=<0|1> shaders=<N> textures=<M> aniso=<1..16> bias=<float>
LEVELTEX image <id> <name> <formatName> <width> <height> <mipCount> <activeBytes> <sourceHash> <verifiedHash|'-'>
LEVELTEX ready <uniqueTextureCount> <sumMipCount> <sumActiveBytes>
LEVELTEX unload <uniqueTextureCount>
```

Checks enforced (fail closed, exit nonzero on any failure): exact marker order with no
duplicates or truncation; `aniso`/`bias` pinned to 16/-0.5; image ids dense from 0 in
first-appearance order with names matching chunk 2; `formatName` restricted to the
frozen `level_texture::Format` spellings; nonzero 2D shape bounded to 16384; full or
partial mip chain only; `activeBytes` equal to the exact tightly packed sum of all listed
mip rows (block formats per 4x4 block, pixel formats per pixel) with an overflow guard;
`sourceHash` 16 lowercase hex; in native mode `verifiedHash` must equal `sourceHash`, in
r4 mode it must be `-`; ready/unload sums; no `LEVELTEX error` markers; no mixing of
error and ready. Engine log timestamp/thread prefixes are tolerated.

Parsing is strict and fails closed: chunk 2 must declare at least one shader, shader 0
must be empty, every shader entry needs a nonempty family before the first slash, and the
table must yield at least one unique texture. Log integers are ASCII digits only (no
Unicode digits, no leading zeros); ordinary fields are bounded to uint32 while byte
totals stay 64-bit and must remain below 2^63, with excessive digit strings rejected
cleanly. The pinned `bias` is compared by exact decimal value (`Decimal`), so text like
`-0.5000000000000001` that a float would round to `-0.5` still fails. In pair mode a
same-byte-size format swap between the two logs (e.g. `BC1` vs `BC1_SRGB`) is rejected
by the explicit per-image format comparison.

Usage:

```text
python level_texture.py --level-dir DIR --log native.log --other-log r4.log --output report.json
python level_texture.py --level-dir DIR --log native.log        # single, mode inferred
python level_texture.py --level-dir DIR --log r4.log            # single r4
```

With `--other-log` the pair must be native then r4 and must match on every field except
`verifiedHash` and mode. No counts or digests are hardcoded; everything is derived from
the level file and the logs. Exit code 0 on success, 1 on any failure; `--output` writes
a JSON report with the per-image hashes and all checks.

Tests (synthetic data only, no private level content is copied or named):

```text
python test_level_texture.py
```
