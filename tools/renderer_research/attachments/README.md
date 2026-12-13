# Attachment dump pair comparison

Author: Claude Sonnet 5.5 · Full-gate (`--require-full-gate`) additions by Muse Ember 1.1

Offline, API-independent comparison of two raw attachment dump directories written by
`ogsr_engine/Layers/xrRenderPC_R4/r4_attachment_dump.h` (manifest schema 1). Python >= 3.10 and NumPy only.

**Diagnostic measurement. A result never states that two renderers match.** The report always carries
`"parity_claimed": false`, and no tolerance is built in. Bounds exist only when the caller passes `--tolerances`.

## Run

```powershell
$env:PYTHONPATH = 'E:/Build/native-N0-20261213/analysis'   # NumPy location on this PC
py -3.11 -B tools/renderer_research/attachments/attachment_compare.py --a <dirA> --b <dirB> --expect expect.json [--out report.json]
py -3.11 -B -m unittest discover -s tools/renderer_research/attachments -p "test_*.py"
```

Exit code: 0 = `measured` or `gate_passed`; 1 = `invalid` or `gate_failed`; 2 = bad caller input.

| Option | Meaning |
|---|---|
| `--expect FILE` | Required. Frames and targets the caller expects (below). |
| `--tolerances FILE` | Optional caller bounds, keyed `view/stage/role`: `{"main/gbuffer/color": {"require_raw_identical": false, "groups": {"color": {"max_abs": 0.01, "mae": ..., "p99": ..., "changed_pixel_ratio": ...}}}}`. Enables status `gate_passed`/`gate_failed`. |
| `--change-threshold X` | A pixel is "changed" when any channel differs by more than X (default 0, exact). |
| `--skip-fnv-check` | Skip recomputing the manifest FNV-1a64 (pure Python, about seconds per 16 MB). Recorded as `fnv_checked: false`. |
| `--require-same-phase` | Fail when jitter differs between A and B. |
| `--require-full-gate` | Opt-in full gate over `--tolerances` (below). Without it, partial gating is unchanged. Forces same phase. |

## Full gate (`--require-full-gate`)

Bylined: Muse Ember 1.1.

Partial gating stays the default: without `--require-full-gate`, missing tolerance keys, groups, and metrics
simply mean those targets, groups, or metrics are not gated, and a report can still say `gate_passed`.
`--require-full-gate` (library kwarg `require_full_gate=True` on `compare`) removes that partial success:

- Tolerances are required, and their keys must cover every and only applicable `view/stage/role` target from the
  expectation file. Applicable means measured targets; `not_applicable` targets take no tolerance entry.
- For each target, tolerance `groups` must cover every and only measured group (for example both `depth` and
  `stencil` for D24S8/D32S8X24).
- Every group must carry all four metrics — `max_abs`, `mae`, `p99`, `changed_pixel_ratio` — even when the target
  sets `require_raw_identical`.
- Empty bounds or groups, extra entry/group/metric keys, and non-finite, boolean, or negative bound values fail
  (`full_gate_invalid` / `full_gate_incomplete`, status `gate_failed`).
- `--change-threshold` must be 0, and same phase is forced, so differing jitter fails the run.
- `gate_passed` under a full gate therefore means every applicable target was measured against a complete bound
  set. It still never claims renderer parity (`"parity_claimed": false`).

## Expectation file

```json
{"frames": [100, 220],
 "targets": [
  {"view": "main", "stage": "gbuffer", "role": "depth", "format": "d24_unorm_s8_uint"},
  {"view": "pip", "stage": "pip_out", "role": "scope_color", "frames": [220]},
  {"view": "pip", "stage": "gbuffer", "role": "velocity", "not_applicable": "velocity_unbound_pip"}]}
```

`frames` must equal both manifest headers. A target may restrict `frames` to a subset, require a `format`, or set
`allow_array_slice0` (otherwise array resources, which are dumped as slice 0 only, fail). The only accepted
`not_applicable` reason is `velocity_unbound_pip` on `pip/gbuffer/velocity`: both sides must then carry exactly that
error record and no dump.

## Failures (fail closed)

`missing_record`, `extra_record`, `extra_file`, `duplicate_record`, `wrong_format`, `size_mismatch`, `seq_mismatch`,
`unexpected_error` (any error record that is not an expected not-applicable one), `file_truncated`, `file_oversize`,
`fnv_mismatch`, `nonfinite_float`, `path_outside_dir` / `dump_record_invalid` (file name must be exactly
`f<play>_<view>_<seq:02>_<stage>_<role>.raw`; links rejected), `incompatible_aa`, `incompatible_reset_state`,
`incompatible_size`, `frame_list_mismatch`, manifest syntax/schema errors (unknown keys, duplicate JSON keys, `NaN`
literals, missing final newline). Jitter differences are reported (`temporal`, `jitter_phase_differs`) and warned,
not failed, unless `--require-same-phase`.

## Measurements

Per target and per group (`color`, or `depth` and `stencil` split for D24S8 / D32S8X24), overall and per component:
max absolute error, MAE, p99 of absolute error (NumPy linear interpolation over all values), changed-pixel count and
ratio, and position of the max error. Raw SHA256 of both files and `raw_identical` are reported. Values are in
decoded units: float as stored, UNORM as code / max code (`lsb` and `max_abs_lsb` give code units), sRGB formats
compared in encoded space, stencil as integer. Non-numeric packed bits (the 24 padding bits of D32S8X24) are listed
under `non_numeric_channels` with a rationale, counted but excluded from metrics.
