# N7 M1 static material validator

**Muse Code (Muse Spark, T3 Code) · 14 December 2026**

Offline CPU-only validator for the sampled static material stream (`LEVELGBMAT`)
of the frozen N7 M1 contract (branch `dx12-native-level` ancestor `8719b5a5c`; the
private `n7-mataudit.py` draft is held outside the repository). It checks one
decorated engine log against one native deferred live dump. Python 3.11 standard
library + NumPy only: no D3D/DXGI/Vulkan calls and no engine APIs. Test fixtures are
generated in the system temporary directory, never in the repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/materials.py `
  --log <native.log> --dump <native-deferred-live-root> `
  --frames 80,250,251 --pip 250,251 --size 2560x1440 --output report.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_materials.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. The JSON report is written
for every analysed pair. `--pip` is optional; when absent, no `pip` views are
expected, and every `--pip` play must be a `--frames` play. Native dimensions are
1..16384 per axis with at most 33554432 pixels.

## Rows

One `LEVELLIGHT` summary follows every accepted `LEVELIVE view`; sampled views
also carry the material receipt as ordered `LEVELGBMAT` chunks after it. Counts are
canonical decimal uint32, digests lowercase 16-hex FNV-1a64, words lowercase 8-hex.

| Row | Fields |
| --- | --- |
| `LEVELIVE view` | `dev play main\|pip sector generation width height draws digest16 16×hex8 VP` |
| `LEVELLIGHT` | `dev main\|pip point spot shadowed digest16` (placement only; values are `inputs.py` property) |
| `LEVELLIGHTDATA` | ignored, but must not appear after the view's first `LEVELGBMAT` chunk |
| `LEVELGBMAT` | `dev main\|pip firstWordDecimal 1..16×8hex float bits` |

Any `error` row on these markers fails the run, as does `LEVELGBMAT` on an
unsampled play or before the view's `LEVELLIGHT` summary. The sampled
`(play, view)` key order in the log must equal the expected order exactly
(`pip` before `main` per play, in `--frames` order).

## Dump

The root holds exactly the `f<play>` folders for `--frames` (no more, no less,
no symlinked entries). Each sampled view needs exactly these regular non-link
files; other files in the folder are ignored:

| File | Bytes |
| --- | --- |
| `<view>.id.raw` | R32_UINT, `pixels × 4` |
| `<view>.position.raw` | RGBA16F, `pixels × 8` |
| `<view>.issued` | dense decimal ten-word LF rows `ordinal visual material vb ib stride baseVertex vertexCount firstIndex indexCount`, size-capped at 16 MiB |

The issued rows must be dense from ordinal 0 with unique visuals, their count must
equal the `LEVELIVE` draw count, and their FNV-1a64 must equal the `LEVELIVE`
digest. The `LEVELIVE` width/height of every sampled view must equal `--size`.

## Checks

- **Grammar**: canonical decimals, lowercase hex, exact token counts, 1..16 words per
  chunk, row length cap.
- **Chunks**: offsets `0, 16, 32, …`, 16 words each with only the last chunk shorter;
  the total word count equals the view's draw count.
- **Factors**: every logged word is a finite float32 in `[0, 4/3]`.
- **Pixels**: every static pixel (`0 < id < 0x80000000`) resolves `visual = id - 1`
  to exactly one issued draw; background (`0`) and high-bit ids are skipped.
- **Nibbles**: each static pixel's expected nibble `trunc(m * 23.25f) & 31` in
  float32 must equal `((bits >> 21) & 15) + ((bits >> 31) << 4)` of the float32
  bits of the `position.raw` half alpha, exactly, with no tolerance.
- **Run**: at least one static pixel overall; at least one maps to a nonzero
  nibble; the words rotated by one draw must not also match everywhere (an
  insensitive check is rejected); all-zero words on both sides are rejected.
- **Report**: per-view static/background/nonstatic counts, visible visuals,
  mismatch counts, the nibble histogram and the word SHA-256, plus run totals.
  The histogram names the dominant nibbles; which nibble means terrain or foliage
  is unverified.

## Limits

Identical nibbles prove that the dumped planes encode the logged factors. They do
not prove the original material assignment, surface behaviour, lighting or image
parity, and the report states `parity_claimed: false`. Only sampled views carry
words; unsampled views are placement-checked without receipts.
