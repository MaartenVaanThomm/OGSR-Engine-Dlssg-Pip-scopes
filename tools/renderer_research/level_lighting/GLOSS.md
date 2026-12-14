# N7 M1 static gloss validator

**GLM 5.3 Flash (Z.ai, T3 Code) · 14 December 2026**

Offline CPU-only validator for the sampled static gloss stream (`LEVELGBGLOSS`)
of the frozen N7 M1 static gloss v1 contract (branch `dx12-native-level`,
ancestor `c3c6988ca`; the frozen contract text is held outside the repository).
Python 3.11 standard library + NumPy only: no D3D/DXGI/Vulkan calls and no
engine APIs. It reuses the row and receipt helpers of `materials.py` and the
root/plane helpers of `deferred.py` without editing them. Test fixtures are
generated in the system temporary directory, never in the repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/gloss.py `
  --log <native.log> --dump <native-deferred-gloss-live-root> `
  --control <earlier-deferred-zero-gloss-live-root> `
  --frames 80,250,251 --pip 250,251 --size 2560x1440 --output report.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_gloss.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. The JSON report is written
for every analysed run. `--pip` is optional; every `--pip` play must be a
`--frames` play. Native dimensions are 1..16384 per axis with at most 33554432
pixels. `--control` is the earlier deferred zero-gloss run of the same level
in the same flat `f<play>/<view>.*` layout — never the prior SDR pair.

## Log rows

One decorated log carries, in order: the `LEVELTEX` inventory, the sampled
`LEVELIVE view` rows with their `LEVELLIGHT` summaries and `LEVELLIGHTDATA`
receipt chunks, then `LEVELGBMAT` material chunks and `LEVELGBGLOSS` gloss
chunks per sampled view. Counts are canonical decimal, hashes lowercase 16-hex,
words lowercase 8-hex; any `error` row on these markers fails the run.

| Row | Fields |
| --- | --- |
| `LEVELTEX begin` | `native=<u32> shaders=<u32> textures=<u32> aniso=<u32> bias=<decimal>` (keyed fields, exactly once) |
| `LEVELTEX image` | `id name... format w h mips bytes source16 verified16`; the name may span several tokens (spaces), the fixed fields are anchored at both ends; ids dense ascending from 0; `verified` must equal `source` |
| `LEVELTEX ready` | `count totalMips totalBytes`, all equal to the collected image rows and their sums |
| `LEVELTEX unload` | at most once after ready, count equal to the image rows |
| `LEVELIVE view` | frozen 27-token grammar (see `inputs.py`); must follow a completed inventory |
| `LEVELLIGHT` | placement per view; values are `inputs.py` property |
| `LEVELLIGHTDATA` | `dev view wordOffset 1..16 words`; dense offsets, sampled views only, before `LEVELGBMAT`; word 55 is the wetness float32 |
| `LEVELGBMAT` | `dev view firstWord 1..16 words`; dense, after the summary, complete before any gloss row (semantics are `materials.py` property) |
| `LEVELGBGLOSS` | `dev view firstOrdinal 1..4 records per line`, each record 8 words `[mode, images[0..3], floatBits(scale), floatBits(dry), floatBits(wet)]`; first ordinal 0, dense record order, only the last line shorter |

Gloss rows are sampled-only: any gloss row on an unsampled play, without a
current view, with a mismatched key, or before the view's material words are
complete fails the run. The record count must equal the `LEVELIVE` draw count
and the unique issued visuals.

## Roots

Both roots hold exactly the `f<play>` folders for `--frames` (no more, no
less, no symlinked entries) and each sampled folder holds exactly the deferred
file set (`id`, `depth`, `color`, `issued`, `trees`, `rigid`, `skin`,
`main.hands`, `position`, `albedo`, `accum`, `scene`). Byte-identical across
the pair: `id.raw`, `depth.raw`, `position.raw`, `accum.raw` and every
geometry receipt; `issued` is additionally parsed (dense ten-word rows, count
and FNV-1a64 equal to the `LEVELIVE` row, unique visuals). The albedo RGB must
be byte-identical, the control albedo alpha zero everywhere, and the new
alpha zero outside static pixels.

## Pixel checks

Every static pixel (`0 < id < 0x80000000`) resolves `visual = id - 1` to
exactly one issued draw, whose gloss record must validate per the engine
contract: known mode, exact stage-slot sentinels, used image ids below the
catalog count, finite scale `> 0` on Detail/DetailBump/Terrain and exactly 1
elsewhere, finite dry/wet in `[0, 1]` on Foliage and exactly 0 elsewhere.
The dumped alpha byte must equal the record's gloss: Flat the constant 2,
TerrainFlat 0 (`0.001f` through UNORM8), Foliage the binary32 dry/wet lerp at
the logged wetness (word 55), clamped and rounded to UNORM8 with at most 1
code of slack for rounding ties; Bump/Detail/DetailBump/Terrain pixels cannot
be recomputed offline and are only counted. The run needs at least one visible
constant-mode static pixel with positive gloss, at least one textured-mode
static pixel with nonzero gloss, static scene RGB changed against the control
over the run, and basic scene structure (finite nonnegative RGB, alpha 1) on
both sides. Display color change is recorded, not gated.

## Limits

The alpha agreement proves that the dumped gloss bytes encode the logged
bindings. It does not prove the independent correctness of the textured UV
sampling, the material source assignment, per-light behaviour or image
parity, and the report states `parity_claimed: false`. Constant-mode bytes
and Foliage weights are exact; textured modes are distribution-only evidence.
