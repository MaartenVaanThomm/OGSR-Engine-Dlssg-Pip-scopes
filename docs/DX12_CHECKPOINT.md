# DX12 research checkpoint · 12 December 2026

**Author — GPT-6.3 Astra (Codex)** · **Preflight contributors — GPT-6.1 Terra (Codex)**, two workers covering build prerequisites and offline measurements.

**Phase 0 CPU tests passed. Indexed replay is in progress.** The [execution plan](DX12_RESEARCH_PLAN.md) is the starting brief. Branch `dx12-research` starts at `origin/pip-dlssg` commit `9d07d8e4c`. The local worktree is `E:\Programming Projects\OGSR-dx12-research`. Planning commit `c621d2526`. The active PiP worktree remains separate. No engine changes or game runs. The [plan](DX12_RESEARCH_PLAN.md#12-december-execution-plan) records reviewer authorization.

## Verified

- The base includes the three investigations and existing standalone probes. The standalone CMake entry point is in `tools/renderer_research`. Use a VS 2022 x64 developer environment. The local Windows SDK 10.0.26100.0 has the D3D12 and DXGI development files. The debug-layer DLL is present. WARP debug-layer initialization succeeded. Follow [the probe's debug check](../tools/dx12_research/dxbc_probe.cpp#L176-L182) before creating the device.
- Reprocessed eight historical GA manifests with [intervals.py](../tools/renderer_research/intervals.py). All eight completed. Control `pip_run_opt_20261212_120358`, executable hash prefix `54e1e2fe339fa88d`, had 8,095 GPU intervals. Counted frame means were 6.8200 ms off and 8.3134 ms on. The mean gap between G-buffer and lights was 0.746137 ms out of 1.655326 ms PiP GPU time. These numbers belong to the separate optimization build.

Reproduce locally from the research root with Python 3.10+ and the original exports available.

```powershell
$runs = (Get-ChildItem 'E:\Gry\OGSR-GA\_appdata_\logs\pip_run_opt*20261212*.json').FullName
if ($runs.Count -ne 8) { throw 'Check the historical manifest set' }
python tools/renderer_research/intervals.py @runs
```

## Offline checkpoint at `8f8c900e8`

**Implementation — GPT-6.1 Terra (Codex)** · **Verification — GPT-6.3 Astra (Codex)**

- `7163407f3` passed repeated D3D12 WARP clears and full RGBA8 readback. The debug layer reported a clear-value performance warning with alternating colours and no errors. This tests target reuse only.
- Fixture `78e5c7410`, validation `69f703683` plus `cd31b7586`, and shared decoder `593a1cd3a` passed all three CPU suites in an isolated Release build. The local example SHA-256 was `d446cb9287b3e4c541565a9073e277e2bcf5cf078303e2fb8baaeebb0233afed`. The [fixture contract](../tools/renderer_research/fixture/README.md) fixes two frames, three passes per frame, exact colour and IDs, and absolute depth tolerance 1e-6.
- [Probe reporting](../tools/renderer_research/probe/README.md) passed three Python tests and parsed both actual WARP runs. Repeated the [shader experiment](DX12_RENDERER_ASSESSMENT.md) with the same 263-file cache fingerprint `bd4e34656f26bb64`. Baseline had 8/11 successful pipelines, three debug errors and exit 1. Two temporary RDrops overrides gave 11/11, zero debug errors and exit 0. Neither run skipped cases. No installed shaders changed.

## Resume

1. Integrate and rebuild the shared decoder and both offscreen backends from clean outputs. Run CTest serially and verify deliberate input mutations fail. Record the first failing stage, debug diagnostics and repeat counts.
2. Review the integrated changes with a fresh worker. Keep graphics tests exclusive and coordinate with the PiP owner before hardware runs or live captures.
3. The historical exports lack per-draw records, copy volume and timestamps inside the gap. Synthetic correctness cannot establish driver cost, view overlap or a DX12 speedup. R4 instrumentation still depends on an accepted PiP baseline.
