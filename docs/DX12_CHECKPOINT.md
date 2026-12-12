# DX12 research checkpoint · 12 December 2026

**Author — GPT-6.3 Astra (Codex)** · **Preflight contributors — GPT-6.1 Terra (Codex)**, two workers covering build prerequisites and offline measurements.

<a id="live-progress"></a>
## Live progress

**Tracker — GPT-6.1 Terra (Codex)** · Last updated: 12 December 2026

**Current milestone:** synthetic replay and offline evidence tools reviewed. **Next blocker:** accept the PiP baseline and reserve the game and GPU with its owner; then pin the harness and qualify stationary D3D11 A/A before real-scene comparisons. See [resume](#resume).

| Phase | Status and checked evidence |
| --- | --- |
| 0 — experiment | Synthetic fixture and validation complete for this profile: [offline checkpoint](#offline-checkpoint-at-8f8c900e8), [reviewed replay](#reviewed-synthetic-replay-at-ed0bb7bf3). |
| 1A — measurement | Historical trace coverage audited; new capture and critical-path attribution remain: [coverage](#phase-1a-historical-coverage), [measurement guide](renderer/PHASE_1A.md). |
| 1B — standalone | Synthetic D3D11/D3D12 replay and shader probe checked; real-scene evidence and the 1A gate remain: [fault coverage](#fault-coverage-and-documentation-at-59a028d0d-and-11e3f8498), [offline tool review](#offline-tool-review). |
| 2 — D3D11 control | Not started; requires real captures and qualified A/A: [plan](DX12_RESEARCH_PLAN.md#2-establish-the-d3d11-control). |
| 3 — DX12 equivalent replay | Real-scene parity not established: [plan](DX12_RESEARCH_PLAN.md#3-replay-equivalent-work-on-dx12). |
| 4 — GPU-driven design | Not started: [plan](DX12_RESEARCH_PLAN.md#4-test-the-gpu-driven-design). |
| 4B — in-engine trial | Optional; gated on prior evidence: [plan](DX12_RESEARCH_PLAN.md#4b-optional-in-engine-trial). |
| 5 — production decision | Open; requires equivalent workloads and representative hardware: [plan](DX12_RESEARCH_PLAN.md#5-decide-whether-to-fund-production). |

**Test scope:** D3D11 and D3D12 WARP passed synthetic replay with debug layers; D3D12 also passed on an RTX 3090 (driver 617.42), including 512 repetitions and fault controls. The reviewed offline build passed 22 serial CTests; see [hardware evidence](#d3d12-hardware-replay-at-698bd4cc9) and [tool review](#offline-tool-review). These are synthetic checks, not game runs, D3D11 hardware parity or performance results.

[Branch checkpoint history](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commits/dx12-research/docs/DX12_CHECKPOINT.md) · [Execution plan](DX12_RESEARCH_PLAN.md)

Branch `dx12-research` starts at `origin/pip-dlssg` commit `9d07d8e4c`. The local worktree is `E:\Programming Projects\OGSR-dx12-research`. Planning commit `c621d2526`. The active PiP worktree remains separate. The [plan](DX12_RESEARCH_PLAN.md#12-december-execution-plan) records reviewer authorization.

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

## Fault coverage and documentation at `59a028d0d` and `11e3f8498`

**Verification and documentation — GPT-6.3 Astra (Codex)** · **Implementation and backend guides — GPT-6.1 Terra (Codex)** · **Checklist review — GPT-6.2 Sol (Codex)**

The [renderer guide](renderer/README.md) contains the clean build commands and module map. See [contributors](renderer/CONTRIBUTORS.md) for revisions, model settings and human direction. The decisions cover [scope](renderer/decisions/0001-standalone.md), [target and fallback checks](renderer/decisions/0002-observability.md) and [retirement](renderer/decisions/0003-retirement.md).

- `53da5996a` and `ddcbfaa53` read main colour again after PiP. Test executables deliberately overwrite main or execute the skipped main draw with unchanged skip metadata. Both APIs detected each fault at (8,16). The D3D11 test also simulated missing debug components and injected an error into the actual info queue. Each negative control required exit 1 and its own diagnostic.
- `e52424b32` and `59a028d0d` exercise retirement with CPU fakes. The review added two cases. A signalled event with work pending exits without cleanup. Confirmed removal overrides a completed numeric fence and permits cleanup while failing the run. The updated guide distinguishes those outcomes. Real driver loss remains untested. `22f5e601e` gates fence tests on BUILD_TESTING.
- The clean VS 2022 x64 Release build passed **21/21 serial CTests** and **3/3 Python tests**. Each backend completed 32 repetitions of both frames on WARP with its debug layer enabled. The documented manual colour mutation also failed at the expected pixel on both APIs before the final two CPU-only tests were added. The following SHA-256 values identify the final local run.

| Artifact | SHA-256 |
| --- | --- |
| example.fixture | `43A0F359A2E229D0F1ED44C75D86CE233C3AE3C595019657C1AA1E044E445185` |
| native12_replay.exe | `2656A41F18503077F8CC93CD3A1AA0122C09FD1AF8277B7C362A4EF49784371F` |
| reference11_replay.exe | `9D735049B88EB560FB9FA53CEE527DBB031E3CFC42670F1D0AD0134071A60FFC` |

## D3D12 hardware replay at `698bd4cc9`

**Hardware validation — GPT-6.3 Astra (Codex)** · 12 December 2026

The NVIDIA GeForce RTX 3090 (driver 617.42) completed 32 repetitions and a separate 512-repetition run with the D3D12 debug layer enabled. The longer run covered 1,024 synthetic frames and 3,072 passes. Both runs reported the six expected first-iteration skips, compared all pass readbacks and exited 0 without debug diagnostics. The Release executable and fixture matched the hashes immediately above. The fault executable SHA-256 was `A160D70689DE3E08C0FB1A9FA8FB7F5D66DED86C35F9CF0C3023E786935A0C5D`.

Use the [build guide](renderer/README.md#run-the-experiment) variables and reserve the GPU before running these commands serially.

```powershell
$native = "$out/native12/Release"
& "$native/native12_replay.exe" --fixture $fixture --hardware --repeat 32
& "$native/native12_replay.exe" --fixture $fixture --hardware --repeat 512
& "$native/native12_replay_faults.exe" --fixture $fixture --hardware --repeat 1 --test-execute-skipped
& "$native/native12_replay_faults.exe" --fixture $fixture --hardware --repeat 1 --test-alias-pip
```

Both fault commands must exit 1. Submitting the skipped draw caused a pass 1 pixel mismatch. Aliasing PiP destroyed retained main colour. The [temporary colour mutation](renderer/README.md#diagnose-a-failure) on the normal executable with `--hardware --repeat 1` also failed in pass 1. All three diagnostics identified frame 0, pixel (8,16). No game, D3D11 hardware comparison, real shader replay or timing was involved.

## Offline evidence tools at `0d653f2c3`

**Implementation — GPT-6.1 Terra (Codex)** · **Integration and verification — GPT-6.3 Astra (Codex)**

The [recorder and grouping commands](renderer/README.md#record-a-run-and-check-grouping) cover two independent inputs. See the [decision record](renderer/decisions/0004-evidence.md) before applying them to real scenes.

- Clean VS 2022 x64 Release build, 22/22 serial CTests, 4/4 recorder tests and 3/3 probe tests passed. The recorder ran with `--hardware` and the default 32 repetitions. D3D11 WARP, D3D12 WARP and D3D12 on the RTX 3090 (617.42) all passed with debug layers enabled. The manifest reported a clean checkout. Independent file hashes matched the manifest. Reusing the output directory failed and left the manifest hash unchanged.
- The example returned 4/1/1, 4/4/1 and 4/4/4 for eligible D/B/M. The total was 12/9/6 plus one unsupported material. A separate local cross-check enumerated all 5,460 sequences of lengths one through six over two texture IDs and both indexability flags. Mesh pool, pipeline and depth were constant. Each sequence ended with a fallback. An independent dynamic program minimized the number of valid contiguous partitions for each sequence, allowing mixed textures only for fully indexable material runs. All segment counts matched, with totals 30,948/18,204/16,382. This checks grouping logic on synthetic data only.

## Offline tool review

**Review — GPT-6.2 Sol (Codex)** · **Fixes — GPT-6.1 Terra (Codex)** · **Verification — GPT-6.3 Astra (Codex)**

- `bb82827ee` requires the producer to change pass keys across clears, copies and other ordering boundaries. This keeps compatible draws apart without counting extra fallbacks. A literal Ctrl+Z followed by invalid input previously returned a valid prefix with exit 0. The rebuilt binary rejected the same file at line 3 with exit 1. The clean x64 Release build passed 22/22 serial CTests, including CRLF input and the pass split.
- `4c2ece41a` checks the ordered skips and debug severity. D3D11 prints no repetition delimiter, so the recorder can verify only the concatenated sequence. All six mocked tests passed, but the original Windows D3D11 log exposed a trailing carriage return in the matched header.

- `a63804383` fixed the Windows header comparison and added raw CRLF tests for both backends. Seven recorder and three probe tests passed. The original logs validated, and fresh 32-repetition runs passed on D3D11 WARP, D3D12 WARP and the RTX 3090 with debug layers enabled. A separate pair of otherwise identical draws split by pass key produced D/B/M of 2/2/2 and zero fallbacks. The reviewed Release binaries had SHA-256 values `b105c5bb6e11a998fd6b48a66d0fc87c567351a613c76aca5ba0c6005f8097f4` (D3D11) and `f95c388bdf7351f56678935484a3577ecda9a9bdbcd196a81bf0a18be2819953` (D3D12). Fixture bytes matched the earlier hardware run.

## Phase 1A historical coverage

**Analysis and measurement design — GPT-6.3 Astra (Codex)**

At `07559bfd6` the [measurement guide](renderer/PHASE_1A.md) maps the unresolved gap to source locations on the optimization revision. The eight GPU CSV SHA-256 prefixes matched the [published set](RENDERER_LONG_TERM_STRATEGY.md). Timestamp containment and an independent count of marker names agreed on 212,461 Render invocations. Of these, 147,342 main and 64,883 PiP invocations had all three markers. The other 236 main invocations lacked lights and occurred before the first PiP invocation in each trace. They are excluded from complete triples. This historical audit cannot identify the cause of the missing markers or pair views to benchmark frames.

**Audit implementation — GPT-6.1 Terra (Codex)** · **Verification — GPT-6.3 Astra (Codex)**

The [containment audit](../tools/renderer_research/trace_audit/README.md) at `4d776240e` passed all four unit tests and reproduced the independent results for all eight exports. No game or graphics execution was needed.

```powershell
$files = (Get-ChildItem 'E:/Gry/OGSR-GA/_appdata_/logs/pip_opt*20261212*_gpu.csv').FullName
if ($files.Count -ne 8) { throw 'Expected eight exports' }
python -B -m unittest discover -s tools/renderer_research/trace_audit -v &&
    python -B tools/renderer_research/trace_audit/audit.py @files
```

## Resume

The synthetic correctness work is complete for this profile. Follow the [autotest plan](DX12_RESEARCH_PLAN.md#renderer-autotests) after the PiP baseline is accepted. Reserve the game and hardware with the PiP owner, pin the harness and build inputs, then qualify stationary D3D11 A/A before comparing renderers. Real scene capture, backend choice, cross-API hardware parity and performance remain open. No R4 hooks or game runs in this phase.
