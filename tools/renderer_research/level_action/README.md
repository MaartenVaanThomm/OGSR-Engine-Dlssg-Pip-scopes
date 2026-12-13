# Cordon torch interaction & identity verifier (N6 M3)

Author: MiMo-V2.6-Pro (Xiaomi, T3 Code); route script `cordon-hands.imr` by GPT-6.3 Astra
(Codex), copied byte-exact from the frozen coordinator input (SHA-256 pinned in the tests).

Offline checks for the Cordon (`l01_escape`) torch press/switch fixture observed under the
exact `-level_hands` + reference gate. The verifier reads two engine logs of the same
fixture against each log's own `<replay csv>.route.csv` capture
(`ogsr_engine/xrGame/ImmersionReplay.cpp`, `WriteRouteSample`) and against each other.
Python standard library only: no graphics API, no vendor SDK, no engine build, no game,
GPU or device. Input and torch state are validated independently of arm pictures.

## Files

| File | Role |
| --- | --- |
| `level_action.py` | Logic and CLI. Holds no captured data and no private paths. |
| `test_level_action.py` | Synthetic unit tests: two positive log orders plus one negative per check, generated in memory. The only captured data is the byte-exact IMR. |
| `cordon-hands.imr` | The coordinator's action script, copied byte-exact (SHA-256 `90a97de7300e906f45ee9556bdc6a660dd312432887e0eb91af8b062fc2d8466`). |
| `README.md` | This file. |

## Log rows

Written by `ImmersionReplay.cpp` (SetAction and the after-dispatch route sampler) and
`Torch.cpp` (`CTorch::Switch`), single spaces, canonical unsigned decimals, bools 0/1:

```
LEVELACTION <dev> <play> <down|up> <actorID> <torchID> <onBefore>
LEVELSWITCH <dev> <actorID> <torchID> <onBefore> <onAfter> <spotActive> <omniActive>
LEVELTORCH <dev> <play> <actorID> <torchID> <on>
LEVELTORCH error <dev> <play> <actorID> absent
```

Any line whose first token (after the decoration) is one of the three marker names must
match its grammar exactly; unknown rows inside these three namespaces fail as well. The
engine log's anchored decoration (`[dd.mm.yy hh:mm:ss.mmm] [tid] `) is stripped before
parsing and bare rows are accepted too. Every other log line is noise and ignored —
including other workers' `LEVELACTOR`, `LEVELIVE`, renderer and control-only `ISSUE`
rows. `LEVELTORCH error` rows (an absent or invalid torch, never silently skipped) always
fail the run.

## Fixture

The pinned `cordon-hands.imr` walk (fixed 10 ms step, play frames 0..2550 after the
leading flash samples) starts with the torch off and carries exactly two torch presses,
each switching the torch exactly 50 ticks (500 ms) later:

| Play | Row |
| --- | --- |
| 440 | `LEVELACTION down` (press 1) |
| 442 | `LEVELACTION up` |
| 490 | `LEVELSWITCH` 0 -> 1, spot and omni 1 |
| 710 | `LEVELACTION down` (press 2) |
| 712 | `LEVELACTION up` |
| 760 | `LEVELSWITCH` 1 -> 0, spot and omni 0 |

## Invocation

```
cd tools/renderer_research/level_action
py -3.11 -B -m unittest discover -s . -p "test_*.py"                # self-tests

py -3.11 -B level_action.py --log run1.log --other-log run2.log ^
    --route run1.csv.route.csv --other-route run2.csv.route.csv --output report.json
```

Exit codes: 0 = all checks pass, 1 = at least one check failed (invalid data), 2 = usage
error (bad arguments, or an input that cannot be loaded: unreadable file, undecodable
bytes, missing route columns, malformed route values). The report JSON is deterministic:
two runs over the same inputs produce byte-identical reports.

## Checks

Each of the first sixteen runs for both `--log` (prefix `log.`) and `--other-log`
(prefix `other_log.`), each against its own route CSV.

| IDs | Requirement |
| --- | --- |
| `log.marker_grammar`, `other_log.marker_grammar` | Every marker row is a known row in the exact grammar: single spaces, canonical unsigned decimals, bools 0/1. Unknown rows in the three kinds' namespaces and malformed rows fail; all other log rows are noise. |
| `log.no_torch_error_rows`, `other_log.no_torch_error_rows` | No `LEVELTORCH error` rows at all. |
| `log.no_duplicate_rows`, `other_log.no_duplicate_rows` | No two rows share their marker, dev and play (direction is part of an action row). |
| `log.event_order`, `other_log.event_order` | Marker rows appear in chronological emission order (dev never regresses). |
| `log.route_frames`, `other_log.route_frames` | Flash samples lead only (`play_frame=-1`, `script_t_ms=-1`, marker `flash`), then plays 0..2550 strictly in order with no gaps; `dev_frame` increments by exactly 1 per row. |
| `log.route_cadence`, `other_log.route_cadence` | `script_t_ms` is `play * 10` on every playback row (-1 on flash): numeric 10 ms cadence. |
| `log.level_lifetime`, `other_log.level_lifetime` | Every route row is level `l01_escape`: one level lifetime. |
| `log.event_route_mapping`, `other_log.event_route_mapping` | Every event's dev maps to a real-playback (non-flash) route row, and `LEVELACTION`/`LEVELTORCH` rows carry the mapped row's play: the same chronological dev/play mapping per event, no gaps. |
| `log.identity_pair`, `other_log.identity_pair` | One constant `actorID`/`torchID` pair on all events across the level lifetime. |
| `log.action_fixture`, `other_log.action_fixture` | Exactly the fixture's action rows in order: down 440, up 442, down 710, up 712 (two presses, on then off). |
| `log.switch_causal`, `other_log.switch_causal` | Every switch links causally to the previous unlinked press and every press gets exactly one switch: no unmatched or gratuitous switch. |
| `log.switch_timing`, `other_log.switch_timing` | Each switch lands exactly 50 ticks after its press (plays 490 and 760 in this pinned fixture). |
| `log.switch_state_fields`, `other_log.switch_state_fields` | Real toggles only (`onBefore != onAfter`), `spotActive == omniActive == onAfter`, toggle sequence on then off. |
| `log.on_before_prior_state`, `other_log.on_before_prior_state` | Every `LEVELACTION`/`LEVELSWITCH` `onBefore` equals the prior observed state in log order. |
| `log.sample_completeness`, `other_log.sample_completeness` | Exactly one `LEVELTORCH` sample per play 0..2550: nothing missing, nothing extra. |
| `log.state_agreement`, `other_log.state_agreement` | Samples start off and agree with the state machine every frame; same-frame toggle/sample order is taken from the actual log order and a toggle is reflected no later than the next frame. |

| ID | Requirement |
| --- | --- |
| `pair.logs_exact` | The marker rows of both logs are identical (both logs exact). |
| `pair.routes_byte_identical` | Both route CSVs are byte-identical (two runs of the same fixture). |

## Report

`--output` gets a deterministic JSON report: one entry per check with a detail string, a
`switches` array with each press play, switch play, `latency_frames`, `latency_ms` and the
toggle, and `counts` / `other_counts` objects per launch (actions, presses, releases,
switches, samples, torch_errors). The same per-switch latency in frames and milliseconds
is printed to stdout.

## Limitations

- The verifier reads the recorded marker rows and the recorded route CSV. It is evidence
  about the delivered input and the torch state, not about rendering or arm pictures.
- The 50 tick (500 ms) press-to-switch delay is the pinned fixture's measured latency; a
  different torch build or fixture may time differently and must be verified with its own
  fixture constants.
- The flash-row count is not pinned: leading flash samples are ignored for the play
  mapping and the sample checks.
- Marker rows are recognized by their first token after the engine's anchored log
  decoration (`[dd.mm.yy hh:mm:ss.mmm] [tid] `); bare rows are accepted too, but rows with
  any other decoration must be extracted first. `pair.logs_exact` compares the marker rows
  modulo that decoration (wall-clock timestamps and thread ids differ per run). External
  logs are not committed.
