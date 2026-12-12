# Offline DXBC probe report

**Author — GPT-6.1 Terra (Codex)** · 12 December 2026

`report.py` parses saved stdout and the exit status from the existing `tools/dx12_research/dxbc_probe.cpp`. It does not execute the probe or access a GPU. Supply both from the same run; stderr is separate and should be retained for investigating setup failures. Capture stdout without merging stderr. For example, when a separately authorized probe run already exists, save its stdout and record `$LASTEXITCODE` immediately. Then run:

```powershell
python tools/renderer_research/probe/report.py path/to/probe-stdout.txt --exit-code 1
python -m unittest discover -s tools/renderer_research/probe -p 'test_*.py' -v
```

The report exits 0 when it successfully parses a complete, internally consistent run, even if the probe reported failed or skipped cases. It exits 2 for invalid, incomplete or inconsistent input. The supplied probe exit code must match the cases and debug error count; setup failures (exit 2) are not complete reports. Preserve the original output and exit status for audit. The parser is tied to the current probe's exact 11 cases and order; changes to its format require updating this tool. Debug messages are global and cannot be assigned to cases from stdout. A missing-shader record does not identify which stage is missing. HRESULT failures alone do not prove linkage errors.

The probe uses a fixed root signature: for each graphics stage, one stage-visible CBV/SRV table (14 CBVs at b0, 128 SRVs at t0) and one sampler table (16 at s0), all register space 0. It synthesizes per-vertex slot 0 inputs from reflected VS semantics, excluding vertex/instance ID, with four 32-bit components and 16-byte offsets. It derives MRT count from the highest reflected target index below 8; target 2 is R16G16_FLOAT, other targets R16G16B16A16_FLOAT. It enables depth writes with D32_FLOAT and LESS_EQUAL, one sample, and uses patch topology for the tessellation case. These are synthetic assumptions, not the engine's actual input layout, attachments or pass state. No draw, real resource bindings, output comparison or hardware compatibility is tested.

The assessment documents a WARP run with cache fingerprint `bd4e34656f26bb64`, 263 entries and 11 cases: three failures before, zero after two temporary VS overrides writing RDrops. The identified boundaries were VS → HS for tessellation and VS → GS for two 3dss cases. This historical evidence does not diagnose a new report. See [the assessment](../../../docs/DX12_RENDERER_ASSESSMENT.md#2-experiment--can-existing-dxbc-become-d3d12-pipelines) for reproduction and limitations. The unit test data are synthetic, not captured WARP results.
