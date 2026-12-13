# Level-life telemetry validator (N5)

Author: Mistral Large 4

Small portable (Python standard library only, Python >= 3.10) fail-closed
offline validator for one same-process game log holding N repeated level
load/unload cycles plus one shutdown, as emitted by the N5 native live path.
CPU only; no D3D/DXGI/Vulkan dependencies.

## Run

```powershell
py -3 -B tools/renderer_research/level_life/level_life.py --log <game.log> --cycles 3 [--resizes 1280x720,2560x1440] [--output report.json]
py -3 -B -m unittest discover -s tools/renderer_research/level_life -p "test_*.py"
```

| Option | Meaning |
|---|---|
| `--log FILE` | Required. The real game log of the run. |
| `--cycles N` | Required. Number of same-process level cycles; LEVELLIFE generations must be exactly 1..N. |
| `--resizes WxH,WxH` | Optional. Comma-separated decimal `WxH` list of expected in-level resize events (e.g. `1280x720,2560x1440` for two events). Without the flag no in-level resizes are expected. The mandatory startup resize pair (below) is not part of this list. |
| `--output PATH` | Optional. Also write the JSON report to `PATH`. |

Exit code: `0` = pass, `1` = validation failed, `2` = bad caller input
(missing/unreadable log, bad `--resizes`, argparse error). The JSON report
is always printed to stdout.

## Marker contract

Markers only count at the start of the message part of a log line: either
at the raw line start or after a genuine engine timestamp prefix
`[dd.mm.yy hh:mm:ss.mmm] [thread]`. A token embedded later in the message
text is not a marker.

- `LEVELLIFE <load|unload|resize|shutdown> gen=<n> buffers=<n> geoBytes=<n> textures=<n> texBytes=<n> heaps=<n> targets=<n> fence=<n> completed=<n> arenaBytes=<n> arenaDesc=<n> stale=<n>` — all fields canonical unsigned 64-bit decimals (no sign, no leading zeros, `0..2^64-1`). Malformed life lines fail.
- `LEVELCAT begin|ready|unload`, `LEVELTEX begin|ready|unload` — one ordered triple per cycle.
- `LEVELIVE view <dev> <play> <main|pip> <sector> <generation> ...` — the generation field (the field after sector) must equal the cycle gen, and each cycle must contain at least one `main` view between its load and unload life lines.
- `R5RESIZE <width> <height>` — decimal dimensions.
- `R5AA taa=<n> other=<n>` — shutdown profile marker; the single `LEVELLIFE shutdown` must follow it.
- `R5NATIVE end presents=<n> retired=<n>` — exactly one, `presents == retired > 3`.

## Structure

- Exactly one mandatory startup pair before the first `LEVELCAT begin`:
  a `LEVELLIFE resize gen=0` line with all count fields (`buffers`,
  `geoBytes`, `textures`, `texBytes`, `heaps`, `targets`, `arenaBytes`,
  `arenaDesc`, `stale`) zero and a signalled fence (`fence > 0`,
  `completed >= fence`), immediately followed by one `R5RESIZE <w> <h>`
  line. Missing, duplicated or populated startup pairs fail.
- Each cycle gen i = 1..N (sequential, no gaps): `LEVELCAT begin`,
  `LEVELCAT ready`, `LEVELTEX begin`, `LEVELTEX ready`, `LEVELLIFE load
  gen=i`, zero or more in-level `LEVELLIFE resize` each immediately followed
  by the matching `R5RESIZE` from `--resizes` (count, order and dimensions
  must match exactly; without the flag no in-level resizes are expected),
  at least one `main` LEVELIVE view, then `LEVELLIFE unload gen=i` before
  `LEVELCAT unload` / `LEVELTEX unload`.
- Exactly one `LEVELLIFE shutdown` after the `R5AA` line and after the last
  cycle unload.

## Invariants

- Cordons: on load and in-level resize `buffers=50`, `geoBytes=88171692`,
  `textures=403`, `texBytes=244023348`, `heaps=2`; on unload and shutdown
  all five are zero. `targets=0` at every measured boundary.
- `stale=0` for gen 1, `stale=1` for every later generation (and the gen=0
  startup row).
- `fence`/`completed` are nonzero, never `UINT64_MAX`, monotone
  nondecreasing in log order, `completed >= fence`; `fence` strictly
  increases at each unload, resize and shutdown line (loads may retain the
  previous drained value, including zero initially).
- `arenaBytes`/`arenaDesc` are zero on load, positive at unload with
  `arenaBytes <= 8 MiB` and `arenaDesc <= 256`. The report carries the
  per-generation high water (`high_water`); a strictly increasing
  high-water sequence across generations (permanent heap growth) fails.
- No `LEVELIVE error`, `LEVELTEX error`, `LEVELCAT error` lines and no
  unknown subcommands of those prefixes.

The JSON report records `status`, `errors`, per-cycle detail
(`cycles_detail`), per-gen arena `high_water`, the shutdown gen and the
`R5NATIVE end` present/retired counts.

## Tests

`test_level_life.py` builds a synthetic valid three-cycle log shaped after
the real emitters and mutates it for every invariant: missing LEVELLIFE
rows, non-sequential generations, stale violations, cordon mismatches,
non-zero unload/shutdown counts, targets != 0, fence monotonicity / strict
increase / UINT64_MAX / completed < fence violations, arena bounds and
permanent growth, resize count/dimension/adjacency mismatches, missing,
duplicated and populated startup pairs, shutdown ordering, missing main
views, view generation mismatch, error lines, malformed life lines and
`R5NATIVE end` checks.
