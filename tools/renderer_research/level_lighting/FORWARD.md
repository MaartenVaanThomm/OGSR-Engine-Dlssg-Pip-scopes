# Forward Lighting Receipt Checker

`forward.py` is an offline checker. It reads an existing engine log and the existing per-view receipt files under the dump root. It never builds or runs the engine and it never generates logs or receipts.

## Run

```powershell
py -3.11 -B "tools/renderer_research/level_lighting/forward.py" --log "logs/n7/engine.log" --pins "docs/renderer/evidence/2026-12-15-n7-forward-stream.json" --water-pins "docs/renderer/evidence/2026-12-15-n7-water-inputs.json" --dump "build/dump" --output "build/report.json"
```

Add `--vertex-only` after the command when the receipts hold only vertex rows. That flag is explained below and is not part of the default command.

## Rows read from the log

- `LEVELFORWARD` holds the global lighting settings for one view.
- `LEVELFORWARDDRAW` holds one row per forward draw.
- `LEVELWATER` holds the underground water flag and the water draw count for one view.
- `LEVELWATERDRAW` holds one row per water draw with four FNV-1a 64 hashes in stages 6 through 9.
- `LEVELWATERSKY` holds the sky rotation as binary32 angle bits.

Both modes require the complete pinned draw set in pinned per-view order. The pinned set totals 54 input draws with 40 Vertex draws of kind 1 and 14 Water draws of kind 2. Each view carries three SHA-256 hashes. They cover all rows and the kind 1 subset and the kind 2 subset. Subsets keep the original ordinal of every row.

## Receipt rows

Each receipt row is 56 bytes in little-endian order. The layout is 13 uint32 fields followed by one signed int32 `lod`. The fields are ordinal kind visual material vb ib stride baseVertex vertexCount firstIndex indexCount image uvOffset lod.

Every `f<play>/<view>.forward` file is mandatory even when the view has zero rows. An empty file is valid only when the profile expects zero rows for that view.

## Modes

The default mode requires one trailing `LEVELWATERSKY` row with finite binary32 angle bits in each view. Its receipts hold both kinds.

The `--vertex-only` mode forbids `LEVELWATERSKY`. Its receipts hold only the original kind 1 ordinals.

## Exit codes and limits

- 0 means every check passed.
- 1 means a hash or ordinal or content check failed.
- 2 means a usage error or a missing or invalid input.

The checker does not prove rendered pixels or GPU submission order or image content. It checks bytes only.

---

Original draft 6035861f9 by GPT-OSS 120B through a Cloudflare proxy via OpenCode. Corrections and this rewrite by Muse Ember 1.0.
