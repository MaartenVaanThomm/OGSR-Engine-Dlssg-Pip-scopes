# Level live diagnostic validator

**Author — Mistral Large 4**

Offline CPU-only validator for N3 live level diagnostic (`LEVELIVE`) logs and `f<play>` sample dump directories. Requires Python 3.11 and NumPy (no D3D/DXGI/Vulkan dependencies, no engine APIs).

Run from the repository root with NumPy installed for the chosen interpreter:

```powershell
py -3.11 -B tools/renderer_research/level_live/level_live.py --log <native.log> --dump <native-root> --other-log <r4-control.log> --other-dump <r4-root> --frames <comma-separated play frames> --output <report.json>
py -3.11 -B -m unittest discover -s tools/renderer_research/level_live -v
```

`--last <n>` (for example `--last 1900` for Cordon) additionally requires the chronological main sequence to be exactly gapless from play 0..n (checked without materializing `0..n`, so a huge `--last` stays cheap). `--frames` rejects empty fields, non-canonical or `>= 2^32-1` values, duplicates, and more than 16 entries.

`--require-issue` (pair-only, requires `--other-log`/`--other-dump`) requires exactly one ordered `LEVELISSUE <dev> <main|pip> <selectedCount> <digest16> <progressiveCount> <progDigest16> <allStaticSubmittedCount>` row per `LEVELIVE view` row in the R4 control log, in the same `(dev, view)` order, and no `LEVELISSUE` rows in the native log. `selectedCount`/`digest16` must match the paired view row exactly, including `UINT32_MAX` edge frames, and `selectedCount + progressiveCount <= allStaticSubmittedCount`.

`--require-lod` implies `--require-issue` and additionally requires exactly one ordered `LEVELLOD <dev> <main|pip> <progressiveCount> <progDigest16>` row per `LEVELIVE view` row in EACH log. LEVELLOD progressive count/digest must match the R4 `LEVELISSUE` progressive count/digest for the same view, and LEVELLOD rows must match between runs for every active play key (`play != UINT32_MAX`).

Counts are canonical decimal uint32 and digests lowercase 16-hex FNV-1a64 over little-endian uint32 word sequences; a zero count requires the empty digest `cbf29ce484222325`. `LEVELISSUE`/`LEVELLOD` lines accept a raw or genuine `[date time] [thread]` prefix. Explicit `LEVELISSUE error` / `LEVELLOD error` lines are rejected even without the flags; legacy `R4DRAW` lines are never mixed in. The JSON report `issue_lod.streams` section carries per-stream, per-view counts, distinct digests, mismatches and totals over the play span for both streams. Without the flags the default run is unchanged (M1 logs without `LEVELLOD` pass).

## What it checks

- **Log parsing**: ignores non-`LEVELIVE` lines and strips real `[date time] [thread]` prefixes; any `LEVELIVE error` line or `R4PRESENT` line fails immediately. The log holds view rows for ALL play frames; `--frames` is only the sparse on-disk sample subset.
- **`LEVELIVE view` rows**: exact field format (`dev play main|pip sector generation width height draws digest vp`), canonical decimal uint32 fields (no signs, no leading zeros, value <= 2^32-1), sector `-1` or uint32, lowercase 16-hex FNV-1a64 digest, 16 lowercase hex8 VP words parsed as big-endian uint32 float32 bit strings (`3f800000` is 1.0) and required finite (e.g. `7fc00000` NaN fails); optional `pip` then `main` per device frame with `main` required and pip play/dev matched to its main; chronological main plays with no duplicates or reordering, exactly 0..`--last` when given; contiguous device frames inside the play span (UINT32_MAX edge rows allowed, loading gaps before play 0 may skip device numbers); a single generation per run and generation > 0; dimensions in `1..16384`; non-stale camera (sampled main VP bits must not all be identical).
- **`LEVELIVE present` rows** (native log only): exactly one per frame, positioned after that frame's main view and before the next view row; `main_draws`/`main_digest` and `pip_draws`/`pip_digest` matched against the view rows (`0` and `-` when no pip), `import=0` enforced. The R4 control log (`--other-log`) must contain no `LEVELIVE present` row at all; any present there fails.
- **Pair mode** (`--other-log`/`--other-dump`): every row with `play != UINT32_MAX` (all real play rows, sampled or not) must have equal keys and equal values across both runs.
- **Dump root**: holds exactly the `f<play>` folders for `--frames` — no extra, no missing, no symlinks or other entries.
- **Sampled `f<play>` directories**: exactly 4 files per view actually logged at that play (`main` x `id.raw`/`color.raw`/`depth.raw`/`issued`, plus `pip` x 4 only when a pip view was logged there — most samples are main-only and must have no pip files), no symlinks or extra entries, tightly packed `width*height*4` raws, bounded foreground IDs (`visual + 1`, visual <= 0xFFFFFFFE), foreground color `material | 0xff000000` with material <= 24 bits and no conflicting material per visual, zero background color, finite depth in `[0, 1]` with background depth `1.0` and no foreground pixel at depth `1.0`, LF-only 10-field receipts with canonical uint32 values and dense ordinals from 0 that recompute the FNV-1a64 digest, and byte-exact receipt/raw equality across both runs.

Frames are validated one `f<play>` at a time, each file is read at most once through a size-guarded cache, and unreadable or length-invalid files fail through the JSON report without large rereads, so long runs never hold many raw images simultaneously. Exit code is nonzero on any failure; the JSON report is always written with `allow_nan=False`.
