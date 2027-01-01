# Level texture validator

Terrain class validation by GPT-6.3 Astra (Codex).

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
python level_texture.py --level-dir DIR --log native.log --surface --shaders-ltx shaders.ltx   # M2 surface mode
python level_texture.py --level-dir DIR --log native.log --foliage --shaders-ltx shaders.ltx   # M3 foliage (implies --surface)
```

With `--other-log` the pair must be native then r4 and must match on every field except
`verifiedHash` and mode. No counts or digests are hardcoded; everything is derived from
the level file and the logs. Exit code 0 on success, 1 on any failure; `--output` writes
a JSON report with the per-image hashes and all checks.

## Surface mode (opt-in)

Author: mistral-large-4-0

`--surface` together with `--shaders-ltx FILE` (a pinned cp1251 `shaders.ltx`, required
pair; each flag alone is a usage error) enables the M2 surface validation on top of the
unchanged M1 checks. Without `--surface` the validator behaves exactly as before and any
`LEVELMAT` markers in the log are ignored.

The validator independently resolves the original chunk-2 shader entries (family plus the
comma-separated texture slot map per shader id) and the cp1251 config sections. Terrain
shaders (blender class `BmmDold`) append five extras after the original unique
names, in shader-id order and deduped by first use (shader id, then slot):
`<base>_mask` followed by the config `r2_r`, `r2_g`, `r2_b`, `r2_a` detail channels.
`LEVELTEX` must then cover the extended name list, so `begin textures`, the image id
range, and the `ready`/`unload` counts all include the extras.

Between `LEVELTEX ready` and `LEVELTEX unload`, exactly one bind row per shader id
`1..n-1`, in id order:

```text
LEVELMAT bind <shader> <kindUInt> <base> <mask> <r> <g> <b> <a> <scale> <alphaRef>
```

is verified against the independently resolved model:

- kind: `default` / `def_shaders\def_vertex` = 1 (Base), class `BmmDold` = 2
  (Terrain), `def_shaders\def_aref_noblend` / `flora\leaf_wave` = 3 (Cutout), else 0
  (Diagnostic);
- slots: the six slots are canonical decimal image ids — indices into the dense
  texture name list derived from chunk 2 plus the terrain extras (names, noncanonical
  numbers such as leading zeros, and out-of-range ids all fail closed); `base` is the
  id of the first chunk-2 texture; terrain `mask` is the id of `<base>_mask` and
  `r/g/b/a` the ids of the config `r2_r/g/b/a` textures; nonterrain fills the unused
  slots with the `base` id;
- `scale`: exactly `1` for nonterrain; terrain must be positive finite and agree across
  all binds sharing the same base;
- `alphaRef`: the config `alpha_ref` first number divided by 255 as float32 (printed with
  `%.9g`), defaulting to `0.5` only for Cutout and `0` otherwise.

In pair mode the `LEVELMAT` rows must additionally be identical between the native and
r4 logs. Any duplicate, out-of-order, malformed or missing row fails closed.

## Foliage mode (opt-in, N4 M3)

Author: mistral-large-4-0

`--foliage` implies `--surface` and therefore still requires `--shaders-ltx FILE`
(`--foliage` alone without the config is a usage error, as is `--shaders-ltx` without
either flag). On top of the unchanged surface gates it applies the two extra Base
mappings from the frozen contract B: `flora\trunk_wave` and
`def_shaders\def_objects_lod` resolve as Base (kind 1, `alpha_blend=false`, alphaRef 0,
scale exactly 1) only in foliage mode, while `flora\leaf_wave` stays Cutout with its
0.5 default alphaRef. Without `--foliage` those two families remain Diagnostic (kind
0) and no other gate changes. The JSON report carries a `foliage` boolean.

Tests (synthetic data only, no private level content is copied or named):

```text
python test_level_texture.py
```
