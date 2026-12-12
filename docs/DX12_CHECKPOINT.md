# DX12 research checkpoint · 12 December 2026

**Author — GPT-6.3 Astra (Codex)** · **Preflight contributors — GPT-6.1 Terra (Codex)**, two workers covering build prerequisites and offline measurements.

**Phase 0 CPU tests passed. Both indexed WARP replays passed. Review and recheck are recorded below.** The [execution plan](DX12_RESEARCH_PLAN.md) is the starting brief. Branch `dx12-research` starts at `origin/pip-dlssg` commit `9d07d8e4c`. The local worktree is `E:\Programming Projects\OGSR-dx12-research`. Planning commit `c621d2526`. The active PiP worktree remains separate. No engine changes or game runs. The [plan](DX12_RESEARCH_PLAN.md#12-december-execution-plan) records reviewer authorization.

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

## Integrated WARP checkpoint at `39269bce7`

**Implementation — GPT-6.1 Terra (Codex)** · **Verification — GPT-6.3 Astra (Codex)**

D3D11 `88eace708` and D3D12 `39269bce7` passed a clean VS 2022 x64 Release build and all six serial tests. Each replay passed 32 repetitions of the two frames with its debug layer enabled on WARP. Both reported unsupported material skips. In a temporary fixture, replacing `255 0 0 255 11 draw` with `127 0 0 255 11 draw` made both exit 1. The source fixture stayed unchanged. Local SHA-256 values for this build follow.

| Executable | SHA-256 |
| --- | --- |
| native12_replay.exe | `2397231D128304C405A237CA9F85590B262B04D1D2A09B8C1B040860932E0B3E` |
| reference11_replay.exe | `6147ACA9C4F9679D2E2BF7BAE88A7B8BF4D3D3F29ED6855AD7EC4A451980E1BB` |

```powershell
$out = Join-Path $env:LOCALAPPDATA "ogsr-research-$([guid]::NewGuid())"
cmake -S tools/renderer_research -B $out -G "Visual Studio 17 2022" -A x64
cmake --build $out --config Release --parallel 3
ctest --test-dir $out -C Release -j 1 --output-on-failure
foreach ($api in 'native12','reference11') {
    & "$out\$api\Release\${api}_replay.exe" --fixture tools/renderer_research/fixture/example.fixture --warp --repeat 32
    if ($LASTEXITCODE) { throw "$api replay failed" }
}
```

## Reviewed synthetic replay at `ed0bb7bf3`

**Coordinator, verification and documentation — GPT-6.3 Astra (Codex)** · **Implementation and fixes — GPT-6.1 Terra (Codex, medium)** · **Review and independent recheck — GPT-6.2 Sol (Codex, medium then low)**

The initial tests missed invalid target aliases and stale previous transforms. Both executables accepted those mutations before the fixes. The original skipped draw also duplicated the opaque geometry at equal depth, so an accidental submission could remain invisible.

- `ea793d2a2` validates attachment roles and previous matrices. The skipped draw is now nearer, blue and ID 99. The shared decoder leaves draw and skip lists empty for backend accounting.
- `02c8dfbf1` and `ed0bb7bf3` bind separate main and PiP colour textures, share ID and depth, and record skips at execution. D3D11 requires the debug layer. D3D12 uses the [same retirement helper](../tools/renderer_research/native12/fence_wait.h) in smoke and replay.
- The recheck accepted four fixes and proposed terminating without stack unwinding even on confirmed device removal. The coordinator retained the original review criterion. Pending work with no confirmed removal takes a fatal exit to avoid releasing live resources. Confirmed removal permits cleanup and fails the run. Neither path establishes a successful readback. This is a source-level decision. Device loss and fence failures were not induced.

The clean Release commands above passed 6/6 CTests. Each WARP backend passed 32 repetitions with its debug layer enabled. Both exited 1 for a main depth target aliased to main colour, a stale frame 1 PiP previous translation of 0.5 instead of 0.75, and the colour mutation above. Both located the colour mismatch at frame 0, pass 1, pixel (8,16). Local SHA-256 values for this revision follow.

| Input or executable | SHA-256 |
| --- | --- |
| example.fixture | `43A0F359A2E229D0F1ED44C75D86CE233C3AE3C595019657C1AA1E044E445185` |
| native12_replay.exe | `AAC0B520FBF12DCC1867BB985B504499D5B5E2D06B122081415B10E1EF4D6A11` |
| reference11_replay.exe | `4F4839165C422CDE1A5639BB347286D666B941126C2BA48AD479CCEA995EC903` |

## Resume

1. Backfill the [renderer documentation and attribution](DX12_RESEARCH_PLAN.md#renderer-documentation-and-attribution) for the standalone tools. Record the review disagreement and the user decision to document every phase.
2. Outstanding test gaps include forced fallback submission, main colour preservation after PiP, fence failure and device removal injection, and unavailable or faulted D3D11 debug validation.
3. Follow the [renderer autotest plan](DX12_RESEARCH_PLAN.md#renderer-autotests). Reserve hardware runs with the PiP owner. The first in-game control is stationary D3D11 A/A after PiP acceptance. No hardware comparison, game replay or performance claim.
