# Level-actor lifecycle validator (N6 M2 supplemental)

Author: Mistral Large 4
Fixture: GPT-6.3 Astra (Codex)

Small portable (Python standard library only, Python >= 3.10, no NumPy) fail-closed
offline validator for one actor registration lifecycle in a native live log plus its
sampled dump. CPU only; no D3D/DXGI/Vulkan dependencies. Supplemental to
`level_live.py --skin`: run it after that tool has validated the log/dump files and pair.

## Run

```powershell
py -3.11 -B tools/renderer_research/level_actor/level_actor.py --log <game.log> --dump <dump-root> --object 34022 [--output report.json]
py -3.11 -B -m unittest discover -s tools/renderer_research/level_actor -p "test_*.py"
```

| Option | Meaning |
|---|---|
| `--log FILE` | Required. Engine log with `LEVELACTOR` / `LEVELIVE` / `LEVELSKIN` rows. |
| `--dump DIR` | Required. Dump root holding the sampled `f<play>` folders (`main.skin`, `main.id.raw`). |
| `--object N` | Required. Target actor object id (uint32). |
| `--output PATH` | Optional. Also write the JSON report to `PATH`. |

Exit code: `0` = pass, `1` = validation failed, `2` = bad caller input. The JSON report
is always printed to stdout.

## Contract

- Markers count only at the start of the message part of a line (raw line start or after
  a genuine `[dd.mm.yy hh:mm:ss.mmm] [thread]` prefix).
- `LEVELACTOR <dev> <add|remove> <object> <lifetime>` — canonical uint32 fields; any
  malformed row fails. The target needs exactly one `add` and one `remove`, in device
  frame order (same frame allowed), with matching lifetime; missing/extra/stale events,
  an unload between them, or a generation change inside the interval fail.
- `LEVELIVE view <dev> <play> main <sector> <generation> ...` rows with
  `play != 4294967295` are the active main views. The add/remove device frames must both
  be strictly bracketed by earlier and later active main views (never before the first or
  after the final one).
- Sampled `f<play>` folders are classified by device frame, in numeric device-frame order
  (never lexicographic folder order), into before / boundary (dev == add or dev == remove) /
  strictly inside / after the registration interval. At least one before, one strictly
  inside and one after sample are required; boundary (same-frame) samples are allowed but
  are insufficient alone as the interior witness. Every sample must hold a `main.skin`
  receipt with valid exact framing (frozen N6 M2 grammar) and a
  `LEVELSKIN <dev> main <selected> <history> <digest16> <keyDigest16>` row whose selected
  count, history row sum (sum of per-draw history flags), FNV-1a64 digest and key digest
  all match the file. The key digest hashes, per draw and as one FNV-1a64 stream across
  ordered rows, `row[:6] + row[8:13] + row[15:31] + current palette[boneCount*12]`
  (ordinal object lifetime modelLo modelHi child, first count vertices influences
  boneCount, world[16], current palette); meshLo/meshHi, history, generation, previous[16]
  and the previous palette are excluded. Before/after samples must contain no target
  draws. Every sampled target row must carry the actor lifetime and the active view
  generation. Strictly inside samples must contain target draws (a mere visibility gap
  fails) and at least one strict interior witness: a sample with add < dev < remove holding
  a target draw with boneCount > 1 and at least one real target pixel in `main.id.raw`
  equal to `0xc0000000 | ordinal` of that multibone draw. All file reads are bounded
  before reading.
- The report carries add/remove frames, lifetime, generation, first/last sampled
  appearances (numeric chronological) and per-sample plus total target pixel counts.
- `test_level_actor.py` checks `skin_key_digest` against an independent reference
  implementation over rows with distinct field values (never by calling the function under
  test), plus field inclusion/exclusion and the failure controls above.

## Files

- `level_actor.py` — validator and CLI.
- `test_level_actor.py` — synthetic tests including failure controls.
- `cordon-actor.imr` — verbatim cordon copy of the coordinator-authored replay script.
