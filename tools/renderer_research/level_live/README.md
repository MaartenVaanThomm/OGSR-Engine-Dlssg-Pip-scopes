# Level live diagnostic validator

**Author — Mistral Large 4**

Offline CPU-only validator for N3 live level diagnostic (`LEVELIVE`) logs and `f<play>` sample dump directories. Requires Python 3.11 and NumPy (no D3D/DXGI/Vulkan dependencies, no engine APIs).

Run from the repository root with NumPy installed for the chosen interpreter:

```powershell
py -3.11 -B tools/renderer_research/level_live/level_live.py --log <native.log> --dump <native-root> --other-log <r4-control.log> --other-dump <r4-root> --frames <comma-separated play frames> --output <report.json>
py -3.11 -B -m unittest discover -s tools/renderer_research/level_live -v
```

`--last <n>` (for example `--last 1900` for Cordon) additionally requires gapless main coverage from play 0..n.

## What it checks

- **Log parsing**: ignores non-`LEVELIVE` lines and strips real `[date time] [thread]` prefixes; any `LEVELIVE error` line or `R4PRESENT` line fails immediately.
- **`LEVELIVE view` rows**: exact field format (`dev play main|pip sector generation width height draws digest vp`), canonical uint decimal fields, signed sector, lowercase 16-hex FNV-1a64 digest, 16 lowercase hex8 VP words parsed as finite float32 bits; optional `pip` then `main` per device frame with `main` required; contiguous device frames; a single generation per run; dimensions in `1..16384`; sampled plays exactly matching `--frames`; `UINT32_MAX` plays allowed only at the initial/ending edges; non-stale camera (sampled main VP bits must not all be identical).
- **`LEVELIVE present` rows**: exactly one per frame with `main_draws`/`main_digest` and `pip_draws`/`pip_digest` matched against the view rows (`0` and `-` when no pip), `import=0` enforced, no dropped or extra presents.
- **Pair mode** (`--other-log`/`--other-dump`): every row with `play != UINT32_MAX` must be exactly equal across both runs.
- **Sampled `f<play>` directories**: exact 8-file N2 set (`pip`/`main` x `id.raw`/`color.raw`/`depth.raw`/`issued`), no symlinks or extra entries, tightly packed `width*height*4` raws, bounded foreground IDs (`visual + 1`), foreground color `material | 0xff000000`, zero background color, finite depth in `[0, 1]` with background depth `1.0`, LF-only 10-field receipts that recompute the FNV-1a64 digest, and byte-exact receipt/raw equality across both runs.

Frames are validated one `f<play>` at a time and raw arrays are released per frame, so long runs never hold many raw images simultaneously. Exit code is nonzero on any failure; the JSON report is always written with `allow_nan=False`.
