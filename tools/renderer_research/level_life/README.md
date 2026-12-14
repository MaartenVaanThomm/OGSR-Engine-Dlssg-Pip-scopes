# Level-life telemetry validator (N5, N7 M1 gloss profile, detail profile, parallax profile)

Author: Mistral Large 4; Muse Spark (Meta, T3 Code)

Small portable (Python standard library only, Python >= 3.10) fail-closed
offline validator for one same-process game log holding N repeated level
load/unload cycles plus one shutdown, as emitted by the N5 native live path.
CPU only; no D3D/DXGI/Vulkan dependencies.

## Run

```powershell
py -3 -B tools/renderer_research/level_life/level_life.py --log <game.log> --cycles 3 [--resizes 1280x720,1280x720,2560x1440,2560x1440] [--gloss | --detail | --parallax | --wind] [--output report.json]
py -3 -B -m unittest discover -s tools/renderer_research/level_life -p "test_*.py"
```

The `--resizes` example above is window mode: each `vid_restart` emits one
`LEVELLIFE resize` followed by two identical `R5RESIZE` lines, so two
resize events are listed as `1280x720,1280x720,2560x1440,2560x1440`.

| Option | Meaning |
|---|---|
| `--log FILE` | Required. The real game log of the run. |
| `--cycles N` | Required. Number of same-process level cycles; LEVELLIFE generations must be exactly 1..N. |
| `--resizes WxH,WxH` | Optional. Comma-separated decimal `WxH` list of expected in-level `R5RESIZE` lines, one entry per line in order (e.g. `1280x720,1280x720,2560x1440,2560x1440` for two window-mode `vid_restart` events, each emitting two identical lines). Without the flag no in-level resizes are expected. The mandatory startup resize pair (below) is not part of this list. |
| `--output PATH` | Optional. Also write the JSON report to `PATH`. |
| `--gloss` | Optional, default off, mutually exclusive with `--detail`. Require the N7 M1 `-level_deferred` gloss cordon on every active load/resize row: `textures=704`, `texBytes=551347240` (default 403 + 301 catalogued static gloss textures, 244023348 + 307323892 bytes). No auto-detection: a gloss log validated without the flag fails, and a default log validated with it fails. All other rules (geometry, heaps, zero counts on unload/shutdown, fences, arena, sequencing) are unchanged. The JSON report records the chosen profile (`gloss`/`default`). |
| `--detail` | Optional, default off, mutually exclusive with `--gloss` and `--parallax`. Require the detail cordon on every active load/resize row: `textures=792`, `texBytes=601506576`. No auto-detection: a detail log validated without the flag fails, and a default (or gloss) log validated with it fails. All other rules (geometry, heaps, zero counts on unload/shutdown, fences, arena, sequencing) are unchanged. The JSON report records the chosen profile (`detail`/`default`). |
| `--parallax` | Optional, default off, mutually exclusive with `--gloss`, `--detail`, and `--wind`. Require the parallax cordon on every active load/resize row: `textures=1035`, `texBytes=821343872` (detail 792 + 243, 601506576 + 219837296). No auto-detection: a parallax log validated without the flag fails, and a default (or gloss/detail/wind) log validated with it fails. All other rules (geometry, heaps, zero counts on unload/shutdown, fences, arena, sequencing) are unchanged. The JSON report records the chosen profile (`parallax`/`default`). |
| `--wind` | Optional, default off, mutually exclusive with `--gloss`, `--detail`, and `--parallax`. Require the wind cordon on every active load/resize row: `textures=1036`, `texBytes=821693396` (parallax 1035 + 1, 821343872 + 349524). No auto-detection: a wind log validated without the flag fails, and a default (or gloss/detail/parallax) log validated with it fails. All other rules (geometry, heaps, zero counts on unload/shutdown, fences, arena, sequencing) are unchanged. The JSON report records the chosen profile (`wind`/`default`). |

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
- `LEVELIVE view <dev> <play> <main|pip> <sector> <generation> ...` — the generation field (the field after sector) must equal the cycle gen, each cycle must contain at least one `main` view between its load and unload life lines, and no view may appear outside a loaded interval.
- `LEVELCAT buffer ...`, `LEVELTEX image ...`, `LEVELIVE present ...` — per-resource / per-frame telemetry noise emitted by the real engine; accepted and ignored. Any other unknown subcommand of those prefixes fails.
- `R5RESIZE <width> <height>` — decimal dimensions.
- `R5AA taa=<n> other=<n>` — shutdown profile marker; the single `LEVELLIFE shutdown` must follow it.
- `R5NATIVE end presents=<n> retired=<n>` — exactly one, `presents == retired > 3`.

## Structure

The lifecycle events must form one strict, in-order, non-overlapping
sequence:
- Exactly one mandatory startup pair before the first `LEVELCAT begin`:
  a `LEVELLIFE resize gen=0` line with all count fields (`buffers`,
  `geoBytes`, `textures`, `texBytes`, `heaps`, `targets`, `arenaBytes`,
  `arenaDesc`, `stale`) zero and a signalled fence (`fence > 0`,
  `completed >= fence`), immediately followed by exactly one
  `R5RESIZE 2560 1440` line. Missing, duplicated, populated or wrongly
  dimensioned startup pairs fail.
- Each cycle gen i = 1..N (sequential, no gaps, cycles never overlap):
  `LEVELCAT begin`, `LEVELCAT ready`, `LEVELTEX begin`, `LEVELTEX ready`,
  `LEVELLIFE load gen=i`, zero or more `LEVELIVE view` / in-level
  `LEVELLIFE resize` + `R5RESIZE` pairs, then `LEVELLIFE unload gen=i`,
  `LEVELCAT unload`, `LEVELTEX unload`. In-level `R5RESIZE` lines must match
  `--resizes` exactly (count, order, dimensions); without the flag no
  in-level resizes are expected. Every `LEVELLIFE resize` (including gen=0)
  must be immediately followed by an `R5RESIZE` line, and every `R5RESIZE`
  must follow a `LEVELLIFE resize` or an identical `R5RESIZE` (window mode
  emits two identical `R5RESIZE` lines per `vid_restart`) — orphan or extra
  resize lines fail.
- Finally `R5AA`, then exactly one `LEVELLIFE shutdown` carrying the final
  generation and the final unload's `arenaBytes`/`arenaDesc` high-water
  values, then `R5NATIVE end`.

## Invariants

- Cordons: on load and in-level resize `buffers=50`, `geoBytes=88171692`,
  `textures=403`, `texBytes=244023348`, `heaps=2`; on unload and shutdown
  all five are zero. `targets=0` at every measured boundary. With `--gloss`
  the active load/resize cordon is `textures=704`, `texBytes=551347240`
  (buffers, `geoBytes` and `heaps` unchanged; unload/shutdown still zero).
  With `--detail` the active load/resize cordon is `textures=792`,
  `texBytes=601506576` (buffers, `geoBytes` and `heaps` unchanged;
  unload/shutdown still zero). With `--parallax` the active load/resize
  cordon is `textures=1035`, `texBytes=821343872` (detail 792 + 243,
  601506576 + 219837296; buffers, `geoBytes` and `heaps` unchanged;
  unload/shutdown still zero). With `--wind` the active load/resize
  cordon is `textures=1036`, `texBytes=821693396` (parallax 1035 + 1,
  821343872 + 349524; buffers, `geoBytes` and `heaps` unchanged;
  unload/shutdown still zero).
- `stale=0` for gen 1, `stale=1` for every later generation (and the gen=0
  startup row).
- `fence`/`completed` are nonzero, never `UINT64_MAX`, never decrease in log
  order, `completed >= fence`; `fence` strictly increases at each unload,
  resize and shutdown line (loads may retain the previous drained value,
  including zero initially).
- `arenaBytes`/`arenaDesc` are zero on load, bounded by `arenaBytes <= 8 MiB`
  and `arenaDesc <= 256` on every row of a loaded era, and positive at
  unload. The report carries the per-generation high water (`high_water`);
  a strictly increasing high-water sequence across generations (permanent
  heap growth) fails.
- `--cycles` is hard-bounded (1..1,000,000) so absurd callers fail fast
  without the validator allocating `range(cycles)`.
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
increase / UINT64_MAX / completed < fence / completed decrease violations,
arena bounds and permanent growth, resize count/dimension/adjacency
mismatches, missing, duplicated, populated and wrongly dimensioned startup
pairs, orphan and extra resize lines, strict lifecycle ordering, views
outside loaded intervals, window-mode doubled `R5RESIZE`, accepted noise
lines (`LEVELCAT buffer`, `LEVELTEX image`, `LEVELIVE present`), shutdown
gen/arena/ordering, missing main views, view generation mismatch, error
lines, malformed life lines, the absurd `--cycles` bound and `R5NATIVE end`
checks. `GlossTests` covers the N7 M1 `--gloss` profile only: valid gloss
single/multi-cycle logs, the gloss cordon on in-level resize rows, both
wrong-profile directions, `texBytes` off by one, a missing texture, mixed
gloss/default cycles rejected under either profile, a populated unload
(cleanup failure) in gloss mode, and the `--gloss` CLI flag with the
reported profile. `DetailTests` covers the `--detail` profile only:
valid detail single/multi-cycle logs, the detail cordon on in-level resize
rows, both wrong-profile directions (plus gloss/detail cross-profile
rejection), conflicting `--gloss --detail` flags failing CLI usage,
`texBytes` off by one, a missing texture, a populated unload (cleanup
failure) in detail mode, and the `--detail` CLI flag with the reported
profile. `ParallaxTests` covers the `--parallax` profile only: valid
parallax single/multi-cycle logs, the parallax cordon on in-level resize
rows, both wrong-profile directions (plus gloss/parallax and detail/parallax
cross-profile rejection), conflicting `--parallax --gloss` and `--parallax
--detail` flags failing CLI usage, `texBytes` off by one, a missing texture,
mixed parallax/default cycles rejected under either profile, a populated
unload (cleanup failure) in parallax mode, and the `--parallax` CLI flag
with the reported profile. `WindTests` covers the `--wind` profile only: valid
wind single/multi-cycle logs, the wind cordon on in-level resize rows, both
wrong-profile directions (plus parallax/wind, detail/wind, and gloss/wind
cross-profile rejection), conflicting `--wind --parallax`, `--wind --detail`,
and `--wind --gloss` flags failing CLI usage, `texBytes` off by one, a
missing texture, mixed wind/default cycles rejected under either profile, a
populated unload (cleanup failure) in wind mode, and the `--wind` CLI flag
with the reported profile.
