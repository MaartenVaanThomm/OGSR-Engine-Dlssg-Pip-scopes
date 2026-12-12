# Moving R4 archive collection (Phase 3.3 setup)

**Author — Claude Sonnet 5.5** · 13 December 2026

Setup for a private, opt-in collection of two successive moving frames, each with a PiP and a main archive. This document records the offline preparation only. No game, GPU or focus run was made, and no moving archive from this checkout exists yet.

## What is reused

| Item | Source | Status here |
| --- | --- | --- |
| Engine capture | `-r4_freeze_motion` in `ogsr_engine/Layers/xrRenderPC_R4/r4_draw_capture.cpp:59` and `r4_freeze_bridge.cpp:143` | Present on this branch; no engine change |
| Validators | `tools/renderer_research/overlap/{motion,freeze,selection,r4_draw,casters}.py` | Identical to DX12 `70c6f65fe` apart from line endings |
| Replay script | `E:\Build\r4-p3-motion-6674fe592\r5_motion.imr`, SHA-256 `b43077c3…7015ff` | Staged into the install for the launch only |
| Profile and save | `LN64.ltx` (`cdb53f3c…`), `test.sav` (`7bd26e88…`) | Same hashes as the DX12 `LM64` and `LM192` runs |
| Flags | `-r4_stationary -r4_snapshot -r4_freeze -r4_freeze_motion -r4_draw_capture -r4_draw_offset N` | `-r4_lens_trace` optional, off by default |

DX12 reference archives (`LM64`, `LM192`, frames 1022 and 1023) stay in `E:\Build\r4-p3-motion-6674fe592` and `E:\Build\r4-p3-freshmotion-6674fe592`. Moving captures are separate launches; do not join their frame numbers or hashes with the DX12 ones.

## Engine contract

- `-r4_freeze_motion` needs `-r4_freeze -r4_draw_capture -r4_stationary -r4_snapshot`, and none of `-r4_ordered`, light, pip, lens or link (`r4_draw_capture.cpp:84`, `r4_freeze_bridge.cpp:148-150`).
- `OGSR_FREEZE_COUNT` must be unset or 1 (`r4_freeze_bridge.cpp:161`). `OGSR_FREEZE_PATH` is an absolute base; the bridge appends `.0.pip`, `.0.main`, `.1.pip`, `.1.main` (`r4_freeze_bridge.cpp:227`).
- One `OGSR_FREEZE_ORDINAL` applies to all four captures (`r4_freeze_bridge.cpp:206-207`). Ordinals count static opaque slots of that view in submission order, fallbacks included.
- With `OGSR_VK_PROOF=1` each archive gets a `.provenance` sidecar (`r4_freeze_bridge.cpp:279`).
- The log carries `R4MOTION begin N` ... `R4MOTION end N+1`, with both views' freezes, `R4DRAW` and `R4CAST` ledgers for each frame (see [motion validator](../../../tools/renderer_research/overlap/MOTION.md)).

## Selecting the ordinal and shader pair

The ledger holds capture-local VS/PS ids, not shader hashes. Pick candidates from any existing motion log, then confirm the pair by hash after capture.

~~~powershell
python -B tools/vulkan_research/moving.py survey E:/Build/r4-p3-freshmotion-6674fe592/LM192/game.log
~~~

The survey lists main-view groups per frame, then **joint candidates**: ordinals that are non-fallback slots in all four lists with equal pass, base, start and count, and equal VS/PS/GS ids between PiP and main of each frame. Only joint candidates can pass `motion.analyze`.

On the published LM192 log (main 1103/1104 slots, PiP 352/353) the only joint candidates are ordinals 0 and 1, both ids 4/5. Other shader groups exist only in the main list. Selecting them needs a per-view ordinal in the bridge and a relaxed `motion.py`. Neither is implemented. Both are outside this task's files.

## Capture command

The lead runs this; the wrapper takes the shared lock around each game launch, so run captures one at a time. No builds during timing. Output must be under `D:\Build\OGSR-vulkan-research` and must not exist.

~~~powershell
pwsh -File tools/vulkan_research/run_capture.ps1 -Exe <xrEngine.exe> -Cache D:/Build/OGSR-vulkan-research/<cache> -Mode cold|warm -Moving [-Ordinal 0] [-Offset 64|192] [-ExpectVs <sha> -ExpectPs <sha>] [-LensTrace] -Output D:/Build/OGSR-vulkan-research/<new-dir>
~~~

| Option | Meaning | Rejected when |
| --- | --- | --- |
| `-Moving` | Two successive frames × PiP/main | Combined with `-LinkedLens`, `-Precise` or `-Shadow` |
| `-Ordinal N` | Static slot, default 0, 0–65535 | Without `-Moving` |
| `-Offset` | Replay window start; default 64 with `-Moving`, 64 or 192 allowed | 64 without `-Moving`; other values with `-Moving` |
| `-ExpectVs`, `-ExpectPs` | Lowercase SHA-256 of the DXBC the capture must use; give both | One only, malformed, or without `-Moving` |
| `-LensTrace` | Adds `-r4_lens_trace`, as the DX12 runs did; diagnostics only | Without `-Moving` |

Existing options (`-Mode`, `-LinkedLens`, `-Precise`, `-Shadow`, offsets 101/192/217/273) behave as before.

Wrapper behaviour for `-Moving`:

1. Hash-check the executable, profile, save and the pinned IMR, then confirm `r5_motion.imr` is absent from the install.
2. Inside the lock, copy the IMR into `_appdata_\immersion_replay`, run, then delete it in the `finally` block together with the existing executable, profile and cache restores. A failed restore throws.
3. Write `run.json` (adds `moving`, `offset`, `imr_sha256`, `lens_trace`, `expect_vs`, `expect_ps`), then run `moving.py verify`.

## Verification gate (`moving.py verify DIR`)

Offline, CPU only. It fails closed on any of:

- `run.json` not a successful moving run, a different argument string, offset outside 64/192, or profile, save or IMR hashes that differ from the pins;
- an output file set other than `run.json`, `game.log`, one `r5_motion_*.bench.csv`, four archives and four `.provenance` files (plus `moving.json`);
- any `motion.analyze` failure: markers or ledgers out of order, non-consecutive frames, differing ordinal or geometry, changed world matrix, unchanged view matrix;
- captured ordinal different from `-Ordinal`;
- archive SHA-256 values that differ from the validator's;
- provenance stage rows (name, entry, profile, flags, source hash, DXBC hash) that differ across the four sidecars. Cache hit or miss may differ and is recorded;
- VS/PS DXBC hashes that differ from `-ExpectVs/-ExpectPs`, or from the VS/PS lines of `vulkan_opaque_digest.exe` for each archive. The digest tool exits nonzero on PiP archives after printing both lines, so the gate reads the lines, not the exit code. `--no-digest` skips this cross-check.

`moving.json` records frames, ordinal, per-draw archive hashes, the history observations from `motion.py`, provenance hashes and the input hashes. History observations (for example `Pold` matching the prior main projection but not the PiP one on LM192) are reports, not pass conditions.

## Offline checks made

- `python -B tools/vulkan_research/moving_test.py`: 15 tests (synthetic outputs with the motion validator stubbed, plus a survey of the LM192 log).
- `motion.py` on LM192: frames 1022 and 1023, ordinal 0.
- PowerShell parse of `run_capture.ps1`, and twelve invalid option combinations that all throw before any file or process action.

## Limits

- No moving Vulkan replay, image comparison or timing is implied. Archives and sidecars are about 1 GB per capture; keep them private on D:, outside Git.
- The gate checks D3D11 shader identity and capture structure. It does not check payload integrity beyond the existing header and draw identity checks.
- `r5_motion.imr` movement was not re-measured here. Matching `LM64` and `LM192` view-matrix changes are the DX12 evidence.
