# DX12 research checkpoint · 12 December 2026

**Author — GPT-6.3 Astra (Codex)** · **Preflight contributors — GPT-6.1 Terra (Codex)**, two workers covering build prerequisites and offline measurements.

**Ready for phase 0.** The [execution plan](DX12_RESEARCH_PLAN.md) is the starting brief. Branch `dx12-research` starts at `origin/pip-dlssg` commit `9d07d8e4c`. The local worktree is `E:\Programming Projects\OGSR-dx12-research`. Use the branch tip for the planning commit. The active PiP worktree remains separate. No engine changes, fixture, new executable or game runs in this checkpoint.

## Verified

- The base includes the three investigations and existing standalone probes. The new fixture needs its own build entry point. Use a VS 2022 x64 developer environment. The local Windows SDK 10.0.26100.0 has the D3D12 and DXGI development files. The debug-layer DLL is present. Runtime validation is still pending. Follow [the probe's debug check](../tools/dx12_research/dxbc_probe.cpp#L176-L182) before creating the device.
- Reprocessed eight historical GA manifests with [intervals.py](../tools/renderer_research/intervals.py). All eight completed. Control `pip_run_opt_20261212_120358`, executable hash prefix `54e1e2fe339fa88d`, had 8,095 GPU intervals. Counted frame means were 6.8200 ms off and 8.3134 ms on. The mean gap between G-buffer and lights was 0.746137 ms out of 1.655326 ms PiP GPU time. These numbers belong to the separate optimization build.

Reproduce locally from the research root with Python 3.10+ and the original exports available.

```powershell
$runs = (Get-ChildItem 'E:\Gry\OGSR-GA\_appdata_\logs\pip_run_opt*20261212*.json').FullName
if ($runs.Count -ne 8) { throw 'Check the historical manifest set' }
python tools/renderer_research/intervals.py @runs
```

## Next session

1. Verify `git status -sb` shows the research branch. Read the first section of the plan. Check current Codex capacity. The five-hour reading was stale at planning time and the promotional expiry was unverified.
2. Start the three phase 0 assignments. Freeze the fixture and comparison policy before dependent implementation. Keep GPU runs exclusive. Coordinate with the PiP owner before any live capture.
3. Keep the existing eight-run analysis as a reproduction check. The exports lack per-draw records, copy volume and timestamps inside the gap. They cannot establish driver cost, view overlap or a DX12 speedup. New R4 captures and visual acceptance remain open.
4. At handoff, record tested commit IDs, commands, results, unresolved failures and the next assignment here. Keep the game data and raw captures external.
