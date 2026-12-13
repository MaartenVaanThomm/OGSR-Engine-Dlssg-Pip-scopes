# Attachment dump pair comparison

Authors: Claude Sonnet 5.5 · Full-gate (`--require-full-gate`) by Muse Ember 1.1 ·
Preview profile, calibration and commands by mai-code-2

Offline, API-independent comparison of two raw attachment dump directories written by
`ogsr_engine/Layers/xrRenderPC_R4/r4_attachment_dump.h` (manifest schema 1). Python >= 3.10 and NumPy only.

**Diagnostic measurement. A result never states that two renderers match.** The report always carries
`"parity_claimed": false`, and no tolerance is built in. Bounds exist only when the caller passes `--tolerances`.

## Cordon profiles

Both profiles use frames `80,250,251,800,1775`, native render/display dimensions and a required
`pre_present/base_color` dump; an active DLSS-G bridge would emit `dlssg_bridge_base_rt` instead and fails
the gate. Plane lists are exact, so every missing and extra manifest record fails.

| Profile | Expectation | Engine-observed planes |
| --- | --- | --- |
| Single-view preview | `cordon_preview.json` | 11 main-view target types, 55 dumps per run: G-buffer (4), `pre_aa` resources (4), `post_combine2`, `post_pp`, `pre_present`. AA must be `none`; no PiP record and no `post_aa` plane is accepted. |
| Full delivery | `cordon.json` | The original 14 main target types plus five PiP target types (78 dump files and two explicit PiP-velocity errors). Main AA must be `taa`; PiP records must carry `none`. |

The preview list follows `r4_rendertarget_phase_combine.cpp`: its `pre_aa` dump block runs before the
`ps_r_pp_aa_mode` branch, while all `post_aa` dumps are inside `PhaseAA`; the no-AA branch proceeds
directly to post-processing. The PiP G-buffer and `pip_out` hooks are unreachable in a no-PiP run.
The full list and formats are unchanged from the reviewed DX12 N0 Cordon contract.

`aa_mode` and `native_resolution` are optional fields in an expectation. When present, they are checked
on every applicable manifest record on each side. Old expectation files without these fields retain
their previous behavior. `calibrate_attachment_limits.py` accepts only clean, same-phase, ungated
diagnostic reports with exact FNV and full expectation coverage.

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

## Calibration and independent holdout

Limits are the exact per-target/group maximum of `max_abs`, `mae`, `p99`, and
`changed_pixel_ratio` over the explicitly named calibration reports. There is no multiplier,
round-up, fallback, fitted tolerance, or built-in value. Every calibration report must be a fresh
ungated measurement (`status: measured`), pass all structural/profile checks, use
`--change-threshold 0`, check FNV, and require the same phase.

Preview example; use only calibration pairs in the first three commands:

```powershell
py -3.11 -B tools/renderer_research/attachments/attachment_compare.py `
  --a E:/evidence/preview-calibration/run-01-r4 --b E:/evidence/preview-calibration/run-02-r4 `
  --expect tools/renderer_research/attachments/cordon_preview.json `
  --require-same-phase --out E:/evidence/preview-calibration/pair-01.json

py -3.11 -B tools/renderer_research/attachments/attachment_compare.py `
  --a E:/evidence/preview-calibration/run-03-r4 --b E:/evidence/preview-calibration/run-04-r4 `
  --expect tools/renderer_research/attachments/cordon_preview.json `
  --require-same-phase --out E:/evidence/preview-calibration/pair-02.json

py -3.11 -B tools/renderer_research/attachments/calibrate_attachment_limits.py `
  --expect tools/renderer_research/attachments/cordon_preview.json `
  --report E:/evidence/preview-calibration/pair-01.json `
  --report E:/evidence/preview-calibration/pair-02.json `
  --out E:/evidence/preview-calibration/limits.json
```

Do not pass a holdout report to the calibrator. Verify an unseen holdout only after limits have been
frozen:

```powershell
py -3.11 -B tools/renderer_research/attachments/attachment_compare.py `
  --a E:/evidence/preview-holdout/reference --b E:/evidence/preview-holdout/candidate `
  --expect tools/renderer_research/attachments/cordon_preview.json `
  --tolerances E:/evidence/preview-calibration/limits.json `
  --change-threshold 0 --require-full-gate --out E:/evidence/preview-holdout/report.json
```

For the full TAA/PiP profile, replace only `cordon_preview.json` with `cordon.json`; keep calibration
and holdout directories separate. A holdout failure does not justify widening the calibration limits:
collect and review new calibration evidence first.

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
`allow_array_slice0` (otherwise array resources, which are dumped as slice 0 only, fail). `aa_mode`
(`none`, `dlss`, `fsr3`, `taa` or `smaa`), boolean `native_resolution` and
`resolution: [width, height]` additionally constrain each side's record when supplied. The Cordon
profiles pin the documented `2560,1440` N0 render/display resolution. The only accepted
`not_applicable` reason is `velocity_unbound_pip` on `pip/gbuffer/velocity`: both sides must then carry exactly that
error record and no dump.

## Failures (fail closed)

`missing_record`, `extra_record`, `extra_file`, `duplicate_record`, `wrong_format`, `size_mismatch`, `seq_mismatch`,
`unexpected_error` (any error record that is not an expected not-applicable one), `file_truncated`, `file_oversize`,
`fnv_mismatch`, `nonfinite_float`, `wrong_aa_mode`, `wrong_resolution`,
`path_outside_dir` / `dump_record_invalid` (file name must be exactly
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
