# Game startup log validator

Author: Muse Ember 1.1

Small portable (Python standard library only, Python >= 3.10) fail-closed
validator for real game logs from the three renderer modes. It checks the
exact requested/active startup markers for the mode, first-present and
shutdown markers where the mode emits them, and the process exit code.
Any missing, duplicated, malformed or out-of-order marker, any mixed-mode
marker, any `R5YARD` marker, any fatal-error text, or a non-zero exit code
fails validation.

The report never claims a native world. Native mode is a hybrid
(D3D11On12 present path over an R4 world) and is reported as `"partial": true`
with `"native_world_claimed": false` in every report.

## Run

```powershell
py -3 -B tools/renderer_research/startup/startup.py --mode r4     --log <game.log> --exit-code 0
py -3 -B tools/renderer_research/startup/startup.py --mode compat --log <game.log> --exit-code 0 [--debug]
py -3 -B tools/renderer_research/startup/startup.py --mode native --log <game.log> --exit-code 0 [--debug] [--output report.json]
py -3 -B -m unittest discover -s tools/renderer_research/startup -p "test_*.py"
```

| Option | Meaning |
|---|---|
| `--mode r4\|compat\|native` | Required. `r4` = plain R4/D3D11, `compat` = `renderer_r5` D3D12+11On12 compatibility path, `native` = future `renderer_r5_native` hybrid path. |
| `--log FILE` | Required. The real game log of the run. |
| `--exit-code N` | Required. Process exit code of the logged run; must be `0`. |
| `--debug` | Optional strict debug run. Requires the debug layer to be enabled and debug warnings to be `0`. Not applicable to `r4` (fails). |
| `--output PATH` | Optional. Also write the JSON report to `PATH`. |

Exit code: `0` = pass, `1` = validation failed, `2` = bad caller input
(missing/unreadable log, unwritable `--output`, argparse error). The JSON
report is always printed to stdout.

## Marker contract

Formats for `r4` and `compat` are read from the engine at `79712f8b0`:
requested at `ogsr_engine/xr_3da/EngineAPI.cpp:70`, active, first-present
and shutdown markers at `ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:224`,
`ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:741`,
`ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:329` and
`ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:330`.

| Mode | Required markers (exact) |
|---|---|
| `r4` | `R5START requested=renderer_r4`; `R5START active=renderer_r4 d3d11 vendor=%04x device=%04x size=%ux%u feature=%x` |
| `compat` | `R5START requested=renderer_r5`; `R5START active=renderer_r5 d3d12 11on12 vendor=%04x device=%04x size=%ux%u feature=%x`; `R5PRESENT first d3d12`; `R5DEBUG enabled=<0\|1> errors=<n> warnings=<n>`; `R5END retired=<n>`, `n > 0` |
| `native` | `R5NATIVE requested=renderer_r5_native`; `R5NATIVE active=renderer_r5_native api=d3d12 mode=hybrid partial=1 d11on12=1 world=r4 present=unwrap` (optionally followed by ` vendor=%04x device=%04x size=%ux%u`); `R5NATIVE services=load,resources,world,ui,imgui`; `R5NATIVE first_present=1`; `R5NATIVE debug=<0\|1> errors=<n> warnings=<n>`; `R5NATIVE end presents=<n> retired=<n>` with `presents == retired > 3` |

Rules that apply across modes:

- R4 emits no first-present, debug or end markers, so `--mode r4` does not
  require them; if they appear in an R4 log the run fails as mixed-mode.
- Native uses no `R5START`/`R5PRESENT`/`R5DEBUG`/`R5END` markers; any of
  them in a native log fails as mixed-mode. The shared `R5AA taa=<n> other=<n>`
  line (`dx10HW.cpp:312`, emitted for both R4 and compat) is allowed in
  every mode, is never required, and is format- and duplicate-checked when
  present.
- No `R5YARD` marker is accepted in any mode: this validator covers normal
  startup only, not yard test/bench runs.
- Debug counts: `errors > 0` always fails. `warnings > 0` is reported in the
  `debug` field of the report and fails only with `--debug`, which also
  requires the debug layer to be enabled. An `R5INFO` line with
  `severity >= 2` (ERROR or CORRUPTION in `D3D12_MESSAGE_SEVERITY`;
  `dx10HW.cpp:326`) is a diagnostic fault and always fails.
- Order is checked: requested before active before first-present before
  debug before end (native inserts `services` after active).
- Fatal-error text (`FATAL`, `fatal error`, `Unhandled exception`,
  `access violation`, `stack trace`) anywhere in the log fails validation.
- Missing end-of-run markers count as truncation and fail. For `r4` there
  is no end marker to check, so truncation detection there rests on the
  exit code and fatal-error text only.

## Evidence at insertion time

Validated against the plain R4 log
`E:/Build/native-N0-20261213/plain-b8377d682/xray_kpawe_13-12-26_13-42-24.log`
(`--mode r4`, contains `R5START requested=renderer_r4`, the matching
`renderer_r4 d3d11` active line and `R5AA`, and no present/debug/end lines)
and the historical `-r5` log `E:/Build/r5-game-motion/0r/game.log`
(`--mode compat`, contains `R5START requested=renderer_r5`, the
`renderer_r5 d3d12 11on12` active line, `R5PRESENT first d3d12`,
`R5DEBUG enabled=0 errors=0 warnings=0` and `R5END retired=1921`).
No native-mode game log exists yet; the `R5NATIVE` formats above are the
frozen N1 contract and are covered by synthetic unit tests only.
