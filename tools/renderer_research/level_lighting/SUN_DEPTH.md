# N7 M2 native sun-depth checker

**Muse Spark 1.3 (Meta, T3 Code) · 14 December 2026**

Offline CPU-only checker for the 21 frozen native sun shadow planes: full
stock plays 80/250/251/800/1775, pip before main on 250/251, cascades 0/1/2
(2048/2048/1024). Each native `LEVELSUN` matrix must equal the pinned R4
matrix word-for-word, and each native depth map is diffed pixel-by-pixel
against its pinned R4 reference raw. Python 3.11 with NumPy; no engine
build, no GPU calls. Test fixtures live in the system temporary directory,
never in the repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/sun_depth.py `
  --dump <nativeLiveDir> --log <nativeXrayLog> --route <nativeRouteCsv> `
  --reference <r4DumpDir> `
  --pins docs/renderer/evidence/2026-12-14-n7-sun-reference.json `
  --output report.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_sun_depth.py"
```

Exit code `0` compared (depth numbers may still differ), `1` matrix or
structure failure with a `failures` list, `2` bad arguments. A structurally
valid comparison never claims parity: `depth_equal` is a diagnostic flag,
not a pass mark. Independent definitions live in the read-only
`n7-summary72.py` / `n7-resid72.py` helpers; this tool pins their contract
but infers nothing from live input.

## Native log grammar

One line per map (brackets are the log prefix):

`[...] LEVELSUN <dev> <play> <main|pip> <c> <5 uint counts> <16 hex words>`

The log may carry other plays; only the frozen 21 are selected, exactly
once each, in frozen order (80/main, 250/pip, 250/main, 251/pip, 251/main,
800/main, 1775/main, cascades ascending). Each `<dev>` is validated through
the `static_cast.py` route helper (`play_frame` to `dev_frame`); the native
receipts stay under `f<play>/`. Matrix words must be 16 hex words with
finite float values, exactly equal to the pins.

## Pins and reference raws

`shadowPlanes` must hold exactly the 21 maps in frozen order, each with a
play/view/cascade key, `info.map` as the numeric string matching its
cascade edge, `rawSHA` as 64 lowercase hex, and `words` as exactly 16
lowercase hex words. Each reference file is
`f<play>_<view>_<seq02>_sun72_sun<c>.raw`: exactly one per map, safe path,
exact byte length (`edge*edge*4`), SHA equal to the pins, upper byte zero.

## Native depth maps

`f<play>/<view>.sun<c>.raw` per map: exact byte length, upper byte zero
(D24 in the low 24 bits), at least one non-clear pixel. The `.sun*.raw`
set under each selected `f<play>/` must hold exactly the expected files:
no missing, no extra.

## Comparison

Per map the report carries the native SHA plus `nativeOnly`, `refOnly`,
`both`, `exactDepth`, `within4` (inclusive, over shared pixels), `nearer`
(native depth smaller), `farther`, and `maxSharedDelta` (zero when nothing
is shared), with summed `sums` and an overall `depth_equal` flag (no
private pixels either way and every shared pixel exact). Numeric depth
differences keep exit code `0` with status `compared`; only matrix or
structure errors fail with status `invalid`.
