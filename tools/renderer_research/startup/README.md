# Game startup log validator

**Authors — Muse Ember 1.1, GLM 5.3 Flash (Z.ai), Mistral Large 4 (Mistral Vibe)**

Small portable (Python standard library only, Python >= 3.10) fail-closed
validator for real game logs from the four renderer modes. It checks the
exact requested/active startup markers for the mode, first-present and
shutdown markers where the mode emits them, and the process exit code.
Any missing, duplicated, malformed or out-of-order marker, any mixed-mode
marker, any `R5YARD` marker, any fatal-error text, or a non-zero exit code
fails validation.

The report never claims a native world. Native mode is a hybrid
(D3D11On12 present path over an R4 world) and is reported as `"partial": true`
with `"native_world_claimed": false` in every report; the N3 `live` mode
(synthetic static diagnostic geometry, no R4 world import) keeps the same
never-full-coverage semantics.

## Run

```powershell
py -3 -B tools/renderer_research/startup/startup.py --mode r4     --log <game.log> --exit-code 0 [--live-control] [--opaque-control]
py -3 -B tools/renderer_research/startup/startup.py --mode compat --log <game.log> --exit-code 0 [--debug]
py -3 -B tools/renderer_research/startup/startup.py --mode native --log <game.log> --exit-code 0 [--debug] [--require-memory] [--require-pipeline] [--output report.json]
py -3 -B tools/renderer_research/startup/startup.py --mode live  --log <game.log> --exit-code 0 [--require-path direct|no-import] [--output report.json]
py -3 -B -m unittest discover -s tools/renderer_research/startup -p "test_*.py"
```

| Option | Meaning |
|---|---|
| `--mode r4\|compat\|native\|live` | Required. `r4` = plain R4/D3D11, `compat` = `renderer_r5` D3D12+11On12 compatibility path, `native` = `renderer_r5_native` hybrid path (implemented in `cd2ae8b5f`), `live` = `renderer_r5_native` with the N3 `-level_live` producer (contract frozen at `2a2a394e4`). |
| `--log FILE` | Required. The real game log of the run. |
| `--exit-code N` | Required. Process exit code of the logged run; must be `0`. |
| `--debug` | Optional strict debug run. Requires the debug layer to be enabled and debug warnings to be `0`. Not applicable to `r4` (fails). |
| `--require-memory` | Optional, native only (M2). Requires exactly one validated `R5MEM` marker. Fails with `r4` or `compat`; redundant (accepted no-op) with `live`, which requires it implicitly. |
| `--require-pipeline` | Optional, native only (M3). Requires exactly one validated `R5PIPE` marker and implies `--require-memory`. Fails with `r4` or `compat`; redundant (accepted no-op) with `live`. The report records both `require_pipeline` and the effective `require_memory`. |
| `--require-path direct\|no-import` | Optional, live only. Requires exactly one validated `LEVELPATH disabled=<0\|1> unwrap=<n> compose=<n> direct=<n> blank=<n>` line whose `disabled` flag matches the requested path mode (see [below](#levelpath-shutdown-line---require-path-live-only)). Fails with `r4`, `compat` or `native`; a present `LEVELPATH` line is validated even without the flag. |
| `--live-control` | Optional, r4 only. Permits (and requires) genuine `LEVELIVE view` rows from a `-level_live_control` R4 control log (see [below](#r4-control-logs---live-control)). Without the flag any `LEVELIVE` marker in an r4 log fails as mixed-mode. |
| `--opaque-control` | Optional. Requires `--mode r4 --live-control` explicitly (N6 reference-only opaque graph experiment, see [below](#n6-opaque-control---opaque-control)). Requires exactly one `LEVELOPAQUE control=1` marker between `R5START active` and `R5AA`, plus `R5AA taa=0 other=0`. Fails with any other mode, without `--live-control`, or on an unrequested/malformed `LEVELOPAQUE` marker. |
| `--output PATH` | Optional. Also write the JSON report to `PATH`. |

Exit code: `0` = pass, `1` = validation failed, `2` = bad caller input
(missing/unreadable log, unwritable `--output`, argparse error). The JSON
report is always printed to stdout.

## Marker contract

Formats are read from the engine at `cd2ae8b5f` and later: requested at
`ogsr_engine/xr_3da/EngineAPI.cpp:71` (native) and `:73` (r4/compat),
active at `ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:234` (native) and
`:239` (r4/compat), first-present at `:775` (native) and `:777` (compat),
and the shutdown markers at `:327` (`R5AA`), `:345`/`357` (diagnostics),
`:348`/`360` (debug summary) and `:349`/`361` (end).

| Mode | Required markers (exact, in this order) |
|---|---|
| `r4` | `R5START requested=renderer_r4`; `R5START active=renderer_r4 d3d11 vendor=%04x device=%04x size=%ux%u feature=%x`; `R5AA taa=<n> other=0`, `n > 0` (the `CHW::DestroyDevice` shutdown marker at `ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:327`, emitted in every mode); with `--live-control` (below), at least one genuine `LEVELIVE view` row between `R5START active` and `R5AA` |
| `compat` | `R5START requested=renderer_r5`; `R5START active=renderer_r5 d3d12 11on12 vendor=%04x device=%04x size=%ux%u feature=%x`; `R5PRESENT first d3d12`; `R5AA taa=<n> other=0`, `n > 0`; `R5INFO severity=<0\|1\|2> id=<n> <text>` (zero or more, compat only); `R5DEBUG enabled=<0\|1> errors=<n> warnings=<n>`; `R5END retired=<n>`, `n > 0` |
| `native` | `R5NATIVE requested=renderer_r5_native`; `R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid partial=1 d11on12=1 world=r4 present=unwrap` (optionally followed by ` vendor=%04x device=%04x size=%ux%u`); `R5NATIVE services=load,resources,world,ui,imgui`; `R5NATIVE first_present=1`; shared `R5AA taa=<n> other=0`, `n > 0` (same `DestroyDevice` line as the other modes); `R5NINFO severity=<0\|1\|2> id=<n> <text>` (zero or more, native only); `R5NATIVE debug=<0\|1> errors=<n> warnings=<n>`; `R5NATIVE end presents=<n> retired=<n>` with `presents == retired > 3`; with `--require-memory`, exactly one `R5MEM uploads=<n> verified=<n> tables=<n> epochs=<n>` after `R5AA` and before `R5NATIVE end`; with `--require-pipeline` (implies `--require-memory`), exactly one `R5PIPE draws=<n> verified=<n> psos=1 hits=1` after `R5MEM` and before `R5NATIVE debug`/`R5NATIVE end` |
| `live` | Same native contract with the N3 (`-level_live`, contract frozen at `2a2a394e4`) changes: the active line reads `R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid partial=1 d11on12=1 world=static present=direct` (same optional ` vendor=%04x device=%04x size=%ux%u` suffix); `R5NATIVE services=load,resources,ui,imgui` (no `world` service); shared `R5AA taa=0 other=0` (static diagnostic profile, no TAA); `R5MEM` and `R5PIPE` required implicitly (native rules otherwise unchanged); plus at least one well-formed `LEVELIVE present` receipt (below). `R5NATIVE first_present=1` is still required and may follow the first live present (the emitter writes the receipt inside `PresentSwapChain` before the first-present counter bump); with `--require-path` (below), exactly one matching `LEVELPATH` line after `R5PIPE` and before `R5NATIVE end` |

The `R5NATIVE` lines are emitted by the engine since `cd2ae8b5f`. Native
does not reuse the `R5START`, `R5PRESENT`, `R5DEBUG` or `R5END` markers;
those remain the compat contract. The shared `R5AA` line keeps its
`DestroyDevice` meaning in all three modes; in native logs it sits between
`first_present` and `debug`, matching the compat shutdown order.

Diagnostics are mode-specific: compat emits `R5INFO severity=<n> id=<n> <text>`
(`dx10HW.cpp:357`), native emits the same shape under the `R5NINFO` prefix
(`dx10HW.cpp:345`). The other prefix in a log is a mixed-mode failure.

`R5MEM uploads=<n> verified=<n> tables=<n> epochs=<n>` is the M2 native
memory marker. It is not emitted by M1 builds. With `--require-memory` a
native log must carry exactly one such line, after `R5AA` and before
`R5NATIVE end`, with `verified == tables == presents == retired > 3` and
`uploads == 3 * epochs` with `epochs > 0`. A present `R5MEM` line is held
to the same rules even without the flag; in `r4` or `compat` logs it is a
mixed-mode failure, and M1 native logs without the marker still pass when
the flag is absent.

`R5PIPE draws=<n> verified=<n> psos=<n> hits=<n>` is the M3 native
pipeline marker, emitted by `CHW::DestroyDevice` in
`ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp` immediately after `R5MEM`.
With `--require-pipeline` (which implies `--require-memory`, native only)
a native log must carry exactly one such line, after `R5MEM` and before
the `R5NATIVE debug` summary and `R5NATIVE end`, with
`draws == verified == presents == retired > 3` and `psos == hits == 1`.
A present `R5PIPE` line is held to the same rules even without the flag,
including a preceding `R5MEM` line (the emitter always writes `R5MEM`
first); in `r4` or `compat` logs it is a mixed-mode failure, and M1/M2
native logs without the marker still pass when the flag is absent. The
report records `require_pipeline`, the effective `require_memory`, and
the `r5pipe` counters under `markers` when the line is well-formed.

## Live mode (N3) and the LEVELIVE present contract

`--mode live` validates a `-level_live` run (`-level_live` requires
`g_r5_native`; the R4 `-level_live_control` run is not a live-mode log).
It enforces the native contract above with the three marker changes from
the mode table, requires `R5MEM` and `R5PIPE` implicitly, and checks the
`LEVELIVE present <dev> <play> <main_draws> <main_digest> <pip_draws>
<pip_digest> import=0` receipt lines emitted by `CHW::PresentSwapChain`
(`ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:804`/`:811`) after a
successful present and queue signal:

- at least one well-formed actual receipt line is required; a receipt
  only counts at the start of the message part of a log line (real
  `[timestamp] [thread-id]` prefix or raw line start), like every marker;
- `dev`, `play`, `main_draws` and `pip_draws` are canonical uint32
  decimals (no leading zeros, no sign) in range (`0..4294967295`;
  `play=4294967295`/`UINT32_MAX` is valid and marks frames outside the
  sampled play range);
- digests are exactly 16 lowercase hex digits; `main_digest` is always a
  hash (defined for zero draws), and the literal `-` appears only as the
  pip digest of an absent pip (`pip_draws=0`; a pip view enqueued with
  zero draws still hashes, so a hex pip digest with `pip_draws=0` is
  well-formed);
- `import=0` is required verbatim (the live path bypasses R4
  import/Unwrap);
- any `LEVELIVE error ...` line fails the run, as does an unknown
  `LEVELIVE` line kind;
- receipts must sit after the active line and before `R5NATIVE end`
  (presents happen inside the frame loop, and the end marker counts
  them), and there may be no more receipts than the `R5NATIVE end`
  present count;
- `dev` values must be unique across receipts (the emitter pops one
  receipt per present and `dev` is the frame counter, so a duplicate dev
  is a double emission);
- duplicate, malformed, out-of-range or non-canonical receipts fail.

`LEVELIVE view ...` rows (the per-view receipts from
`ogsr_engine/Include/level_live.h`) are counted under
`markers.levelive_view_count` but their per-frame reconciliation —
gapless plays, digest recomputation, VP matrices, dump files — belongs to
`tools/renderer_research/level_live/level_live.py` and is deliberately
not attempted here. `LEVELIVE` markers in `r4`, `compat` or `native`
(non-live) logs are a mixed-mode failure. The live report records the
well-formed receipt count as `live_present_count` and under
`markers.live_presents`, and keeps `partial: true` with
`native_world_claimed: false`: a live run is synthetic static diagnostic
geometry with partial world coverage and never claims a full native
world.

## LEVELPATH shutdown line (--require-path, live only)

`--require-path direct|no-import` (live only; fails with `r4`, `compat`
or `native`) requires exactly one
`LEVELPATH disabled=<0|1> unwrap=<n> compose=<n> direct=<n> blank=<n>`
shutdown line, emitted after `R5PIPE` and before `R5NATIVE end`. All
four counters are canonical unsigned 64-bit decimals (no leading zeros,
no sign, `0..18446744073709551615`). Whenever a `LEVELPATH` line is
present it is validated the same way, with or without the flag; in
`r4`, `compat` or `native` logs it is a mixed-mode failure. Validation:

- `direct` is the count of actual live native main copies; it must equal
  the well-formed `LEVELIVE present` receipt count and be positive;
- `disabled=0` (direct path) additionally requires `blank=0`,
  `unwrap == compose` and `direct + compose == presents` (the
  `R5NATIVE end` present count);
- `disabled=1` (no-import path) additionally requires
  `unwrap == compose == 0` and `direct + blank == presents`;
- the flag value must match the line (`direct` -> `disabled=0`,
  `no-import` -> `disabled=1`) and the line must be present when the
  flag is given;
- duplicate, malformed, non-canonical or out-of-range lines fail
  explicitly.

The report records the flag as `require_path` and the counters under
`markers.levelpath`.

## R4 control logs (--live-control)

The N3 `-level_live_control` run is a plain R4 log (D3D11, no native
markers) that carries genuine `LEVELIVE view` rows. `--mode r4` alone
keeps the strict behaviour: any `LEVELIVE` marker fails as mixed-mode.
`--mode r4 --live-control` instead permits `LEVELIVE view` rows and
requires at least one of them, each after `R5START active` and before
`R5AA`. `LEVELIVE present`, `LEVELIVE error` and unknown `LEVELIVE`
lines still fail, as does a `LEVELPATH` line. The rows are only counted
(`markers.levelive_view_count`) and positioned here; their per-view
evidence validation (gapless plays, digest recomputation, VP matrices,
dumps) belongs to `tools/renderer_research/level_live/level_live.py`.

## N6 opaque control (--opaque-control)

`--opaque-control` (N6) is a reference-only opaque graph experiment gate. It
requires `--mode r4 --live-control` explicitly; with any other mode, or
without `--live-control`, it fails. On top of every `--live-control` r4 gate
(at least one genuine `LEVELIVE view` row after `R5START active` and before
`R5AA`, no `LEVELIVE present`/`error`/unknown lines, no `LEVELPATH`, no
native or mixed-mode markers) it requires:

- exactly one ASCII `LEVELOPAQUE control=1` marker, positioned after
  `R5START active` and before `R5AA` — missing, duplicate, malformed (any
  other text, e.g. `control=0`) or misordered markers fail;
- `R5AA taa=0 other=0` — a nonzero `taa` (late passes) or any other AA
  (`other != 0`) fails.

A `LEVELOPAQUE` marker in any other mode fails as mixed-mode, and in an r4
log without `--opaque-control` — including a plain `--live-control` log —
fails as unrequested. The full-r4 positive-TAA requirement (`taa > 0`) is
unchanged when the flag is absent. The opaque-control report is labelled
separately as `"partial": true` with `"opaque_control": true` in the JSON
(`native_world_claimed` stays `false`): the opaque graph is a reference-only
partial diagnostic, not a native-world claim. Exclusions: no engine build,
GPU, device, WARP or game run is involved; the marker contract is validated
against synthetic fixtures only until an N6 build emits a real log.

## Examples

```powershell
# Plain R4 run
py -3 -B tools/renderer_research/startup/startup.py --mode r4 --log E:/Build/native-N0-20261213/plain-b8377d682/xray_kpawe_13-12-26_13-42-24.log --exit-code 0

# Genuine -level_live_control R4 log with LEVELIVE view rows (verified, see Evidence)
py -3 -B tools/renderer_research/startup/startup.py --mode r4 --live-control --log E:/Build/native-N0-20261213/n3-pilot4/xray_kpawe_13-12-26_16-50-12.log --exit-code 0

# N3 -level_live run requiring the direct LEVELPATH line and a JSON report
py -3 -B tools/renderer_research/startup/startup.py --mode live --require-path direct --log <live.log> --exit-code 0 --output report.json

# N3 -level_live run in no-import mode
py -3 -B tools/renderer_research/startup/startup.py --mode live --require-path no-import --log <live.log> --exit-code 0

# Native M3 run with the full shutdown chain
py -3 -B tools/renderer_research/startup/startup.py --mode native --require-pipeline --log <native.log> --exit-code 0
```

Rules that apply across modes:

- R4 emits no first-present, debug or end markers, so `--mode r4` does not
  require them; if they appear in an R4 log the run fails as mixed-mode.
  Its shutdown marker is `R5AA`: a log truncated after `active` (no
  `R5AA`) or with `R5AA` before `active` fails.
- Native uses no `R5START`/`R5PRESENT`/`R5DEBUG`/`R5END` markers; any of
  them in a native log fails as mixed-mode. The shared `R5AA taa=<n> other=<n>`
  line (`dx10HW.cpp:327`, emitted by `CHW::DestroyDevice` in every mode) is
  mandatory in every mode, including native, and is checked for exact
  format, a single occurrence, correct position, `taa > 0` and `other = 0`
  (the TAA profile this validator is used for); live mode instead requires
  `taa = 0` and `other = 0` (static diagnostic geometry, no TAA passes).
- A marker only counts at the start of the message part of a log line:
  either at the raw line start, or after the real
  `[timestamp] [thread-id]` prefix. A token embedded in later message text
  (for example `R5END` inside an `R5INFO` description, or prose mentioning
  `R5START`) is not a marker and cannot satisfy a required marker.
- No `R5YARD` marker is accepted in any mode: this validator covers normal
  startup only, not yard test/bench runs.
- Debug counts and severities follow `D3D12_MESSAGE_SEVERITY` in SDK
  10.0.26100.0 (`d3d12sdklayers.h`): `CORRUPTION=0`, `ERROR=1`,
  `WARNING=2`, `INFO=3`, `MESSAGE=4`. `r5_device.cpp` `debugStatus()`
  emits one diagnostic line per message with severity `<= 2` — `R5INFO`
  in compat (`dx10HW.cpp:357`), `R5NINFO` in native (`dx10HW.cpp:345`) —
  counts `errors` as severity `<= 1` and `warnings` as severity `== 2`.
  Diagnostics belong to their mode: `R5INFO` in a native log, `R5NINFO`
  in a compat log, or either prefix in an r4 log fails as mixed-mode.
  Therefore:
  - a diagnostic line with severity `0` or `1` is a diagnostic fault and
    always fails, even when the summary counts claim zero;
  - a diagnostic line with severity `>= 3` is unknown for this contract
    (it cannot be emitted by the `<= 2` predicate) and always fails;
  - the summary `errors` and `warnings` fields must reconcile exactly
    with the actual diagnostic lines of the mode's own prefix (compat:
    `R5INFO` against `R5DEBUG`; native: `R5NINFO` against
    `R5NATIVE debug`); a missing summary marker also fails, so counts
    are never accepted on a summary alone;
  - summary `errors > 0` always fails; warnings fail with `--debug`
    (checked against both the summary and the actual diagnostic lines),
    which also requires the debug layer to be enabled;
  - a diagnostic line after the debug summary marker fails.
- `R5MEM` (native, M2) is accepted only in native logs, at most once, and
  only between `R5AA` and `R5NATIVE end`. Whenever present it must carry
  `verified == tables == presents == retired > 3` (against the
  `R5NATIVE end` line) and `uploads == 3 * epochs` with `epochs > 0`.
  `--require-memory` additionally makes the marker mandatory; without
  the flag an M1 native log with no `R5MEM` line passes unchanged.
- `R5PIPE` (native, M3) is accepted only in native logs, at most once,
  only after `R5MEM` and before `R5NATIVE debug` and `R5NATIVE end`.
  Whenever present it must carry
  `draws == verified == presents == retired > 3` (against the
  `R5NATIVE end` line) with `psos == hits == 1`.
  `--require-pipeline` additionally makes the marker mandatory and
  implies `--require-memory`; without the flag an M1/M2 native log with
  no `R5PIPE` line passes unchanged.
- Order is checked: requested before active before first-present before
  `R5AA` before debug before end (native inserts `services` after active;
  r4 is requested before active before `R5AA`; a present `R5MEM` must sit
  after `R5AA` and before `R5NATIVE end`; a present `R5PIPE` must sit
  after `R5MEM` and before `R5NATIVE debug`/`R5NATIVE end`; a present
  `LEVELPATH` must sit after `R5PIPE` and before `R5NATIVE end`; with
  `--live-control`, `LEVELIVE view` rows must sit after `R5START active`
  and before `R5AA`).
- Fatal-error text (`FATAL`, `fatal error`, `Unhandled exception`,
  `access violation`, `stack trace`) anywhere in the log fails validation.
- Missing end-of-run markers count as truncation and fail in every mode.
  For `r4` the end-of-run evidence is the mandatory `R5AA` shutdown
  marker, so truncation detection there rests on it plus the exit code
  and fatal-error text.

## Evidence at insertion time

Validated against the plain R4 log
`E:/Build/native-N0-20261213/plain-b8377d682/xray_kpawe_13-12-26_13-42-24.log`
(`--mode r4`, contains `R5START requested=renderer_r4`, the matching
`renderer_r4 d3d11` active line and `R5AA taa=1352 other=0`, and no
present/debug/end lines)
and the historical `-r5` log `E:/Build/r5-game-motion/0r/game.log`
(`--mode compat`, contains `R5START requested=renderer_r5`, the
`renderer_r5 d3d12 11on12` active line, `R5PRESENT first d3d12`,
`R5AA taa=1893 other=0`, `R5DEBUG enabled=0 errors=0 warnings=0` and
`R5END retired=1921`).
Native mode is implemented since `cd2ae8b5f`. The failed debug pilot
`E:/Build/native-N0-20261213/n1-pilot/xray_kpawe_13-12-26_14-24-59.log`
fails `--mode native` validation (fatal-error text after `R5AA`, no
`R5NATIVE debug`/`end` markers), as intended for that run. The N1 run
logs under `E:/Build/native-N0-20261213/n1-default/` (r4),
`n1-compat/` (compat), `n1-hybrid/` and `n1-alias/` (native) are checked
by the caller with the matching `--mode`; `R5MEM` is covered by synthetic
unit tests until an M2 build emits it, and `R5PIPE` likewise until an
M3 log from a build that emits it is available to validate. `--mode live`
(N3) is validated against synthetic fixtures shaped after the engine
emitters (`dx10HW.cpp:804`/`:811` present receipts, `level_live.h` view
rows) and the contract text frozen at `2a2a394e4`, until a real
`-level_live` log from an N3 build is available to validate. The
`-level_live_control` log
`E:/Build/native-N0-20261213/n3-pilot4/xray_kpawe_13-12-26_16-50-12.log`
(exit code 0, `R5START requested=renderer_r4`, 2519 genuine `LEVELIVE
view` rows after the active line and before `R5AA taa=2269 other=0`, no
`LEVELIVE present`/`error`/unknown lines) passes `--mode r4
--live-control` and fails plain `--mode r4` as mixed-mode, as intended.
`--require-path` and the `LEVELPATH` line are covered by synthetic unit
tests shaped after this contract until a real `-level_live` log from a
build that emits `LEVELPATH` is available to validate.
