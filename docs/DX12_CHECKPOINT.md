# DX12 research checkpoint · 12 December 2026

**Author — GPT-6.3 Astra (Codex)** · **Preflight contributors — GPT-6.1 Terra (Codex)**, two workers covering build prerequisites and offline measurements.

**Handoff · 13 December 2026** — [Start here](renderer/HANDOFF.md) for the tested builds, local inputs, and remaining native gameplay work. [Phase 5 closed](#phase-5-production-decision) with R4 retained. Earlier entries record decisions as they stood at each checkpoint.

## Live progress

[Interactive dashboard](https://murzinio.github.io/ogsr-dx12-research/) · [DX12 progress tracker](DX12_PROGRESS.md) for phase status, evidence and next steps.

The [Phase 4B executable](renderer/phases/PHASE_4B.md#runnable-scene) renders a procedural yard directly on D3D12. Ordinary gameplay uses D3D11On12. A real level rendered natively remains undelivered.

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

At `07559bfd6` the [measurement guide](renderer/phases/PHASE_1A.md) maps the unresolved gap to source locations on the optimization revision. The eight GPU CSV SHA-256 prefixes matched the [published set](RENDERER_LONG_TERM_STRATEGY.md). Timestamp containment and an independent count of marker names agreed on 212,461 Render invocations. Of these, 147,342 main and 64,883 PiP invocations had all three markers. The other 236 main invocations lacked lights and occurred before the first PiP invocation in each trace. They are excluded from complete triples. This historical audit cannot identify the cause of the missing markers or pair views to benchmark frames.

**Audit implementation — GPT-6.1 Terra (Codex)** · **Verification — GPT-6.3 Astra (Codex)**

The [containment audit](../tools/renderer_research/trace_audit/README.md) at `4d776240e` passed all four unit tests and reproduced the independent results for all eight exports. No game or graphics execution was needed.

```powershell
$files = (Get-ChildItem 'E:/Gry/OGSR-GA/_appdata_/logs/pip_opt*20261212*_gpu.csv').FullName
if ($files.Count -ne 8) { throw 'Expected eight exports' }
python -B -m unittest discover -s tools/renderer_research/trace_audit -v &&
    python -B tools/renderer_research/trace_audit/audit.py @files
```

## Phase 1A timing distributions

**Analysis and verification — GPT-6.3 Astra (Codex)** · **Timing tool — GPT-6.1 Terra (Codex)**

At `25519aa94` add `--timings` to the audit command above. All seven CPU tests passed. A separate chronological scan agreed on counts, means, nearest-rank percentiles, aggregate gap shares and slow-view means for both views across all eight hash-checked exports. The [control breakdown](renderer/phases/PHASE_1A.md#slow-pip-views-in-the-historical-control) also reproduces the means independently using the PiP wrappers.

The slowest 405 PiP Render invocations averaged 0.807 ms more than the full control population. Lights grew by 0.268 ms and the gap grew by 0.223 ms. Keep both in the next capture. PiP visual acceptance was pending at the optimization checkpoint on `d023920df` with local harness work. No live control or instrumentation overhead measurement ran. Phase 1A remains at one of four milestones.

## Phase 1A interval validation

**Implementation — GPT-6.1 Terra (Codex)** · **Independent verification — GPT-6.3 Astra (Codex)**

The [offline validator](../tools/renderer_research/timing/README.md) at `5167622aa` passed eight tests. The historical audit, recorder and probe suites passed another 17. The example reports 60 ticks outside the named Render children and 160 ticks inside the gap outside its named children. A leaf has no children, so all of its duration appears in its own unresolved field. Exclude leaves when adding uncovered time across levels. See [decision 0005](renderer/decisions/0005-timing.md).

Two independent checks exercised the API.

- Enumerate every pair of child intervals with four endpoints in 0 through 7 inside a parent [1,6). Exactly 35 of 4,096 cases satisfied `1 <= a < b <= c < d <= 6`. The validator accepted exactly those cases. Uncovered ticks agreed with set subtraction in every accepted case.
- Sort the eight audited exports by start, placing Render first at equal starts. Use each complete Render with its G-buffer, gap, lights and combine intervals. Assign synthetic sequential frame keys, treat nanoseconds as ticks at 1 GHz and reverse observation order within batches of 512. All 212,225 durations, gap lengths and outer residuals matched direct endpoint arithmetic. The outer residual sums the intervals before G-buffer, from lights end to combine start and after combine. Across all views it totaled 15,680,536,128 ns. The 236 incomplete views remain excluded.

This checks arithmetic and matching with [synthetic metadata](renderer/phases/PHASE_1A.md#offline-interval-validation). Real query health, scheduling and attribution still need a live capture. The PiP checkpoint still lists visual acceptance as pending. No new milestone was earned.

## Phase 1A view overlap

**Implementation — GPT-6.1 Terra (Codex)** · **Verification and capture design — GPT-6.3 Astra (Codex)**

All 31 offline Python tests passed, including six for overlap. The [overlap analyzer](../tools/renderer_research/overlap/README.md) compares explicitly paired submissions. [Decision 0006](renderer/decisions/0006-overlap.md) explains the two counts. The [capture guide](renderer/phases/PHASE_1A.md#pairing-main-and-pip-submissions) maps identity, LOD choice and draw emission to the historical R4 source.

For the independent control, generate all lists of length zero through three over five records. Start with an eligible (object, mesh, material) triple of (1,1,1). Add three variants changing one field at a time to 2, then a fallback with the original triple. For each of the 156 × 156 list pairs, remove one matching PiP occurrence per eligible main draw. Count each common eligible object once and check unmatched draws and fallbacks separately. All 24,336 cases agreed with the analyzer.

This measures synthetic accounting only. Real overlap, pre-LOD candidate counts, copy volume and the cost of preparing shared objects remain unknown. The PiP optimization checkpoint still lists visual acceptance as pending. The next milestone requires the live control.

## Provisional live R4 capture

The owner authorized isolated hooks and stationary runs while PiP visual acceptance remains pending. The [instrumentation branch](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/7b50906f0a731dc5aee72a90d91f85c291dc6811/docs/R4_CAPTURE.md) pins the build inputs, replay and hashes. The game and GPU were released after both launches. The active optimization checkout and installs remain separate.

- The [query window](renderer/phases/PHASE_1A.md#provisional-r4-smoke-run) reconciled 256 paired frames, 768 main depth copies and 256 PiP skips. All six benchmark segments completed after that window.
- The [draw replay](renderer/phases/PHASE_1A.md#live-opaque-draw-capture) reconciled all 1,508 priority-zero calls. Of 215 eligible PiP draws, 214 matched main draws. Fallbacks covered 629 calls across both views. Both captures were in warm-up.
- At `e2808a8bc` the serial Release research suite passed 31/31. Engine tests passed 131/131 at `bdf8450cd`. The WARP adapter harness passed 4/4. The [contributors](renderer/CONTRIBUTORS.md) record worker and coordinator roles.

This advances capture coverage to 2/4 profiling milestones and 10/32 overall. No performance comparison or R5 game build is available.

## Counted stationary profiling campaign

The [provisional branch](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/233646087/docs/R4_CAPTURE.md) completed 36 serial game launches in the disposable install. The game and GPU are released. The original PiP checkout and its installs were left untouched.

- [Frame alignment](renderer/phases/PHASE_1A.md#stationary-alignment-on-provisional-r4) now binds captures to actual counted play frames 314–569. The draw sample had 1,505 calls, 629 fallbacks and 212 matches among 213 eligible PiP draws.
- [Five control blocks](renderer/phases/PHASE_1A.md#repeated-control-experiment) showed substantial launch variation. Median PiP sun draw-task wait was 0.447 ms. Swap-chain wait and Present were measured separately.
- [Five GPU pairs](renderer/phases/PHASE_1A.md#gpu-gap-breakdown) located 96.64% of the PiP gap in the sun interval by median share. Extra timestamps and logging coincided with a median +0.042 ms frame difference. The cause of the elapsed interval remains open.
- Release verification passed 131/131 engine tests, 19/19 CPU recorder tests, 6/6 WARP adapter cases and 31/31 research CTests, including 33 timing tests. The build retained C4756 warnings in physics code. See [contributors](renderer/CONTRIBUTORS.md) and [frame ownership](renderer/decisions/0008-stationary.md).

The dashboard stays at 10/32, with 1A at 2/4. The unaccepted PiP baseline and missing queue evidence preclude closing the remaining milestones. There is no runnable R5 game yet. Phase 4B remains mandatory.

## Sun recording and presentation

**11/32 milestones (34%), Phase 1A 3/4.** This closes the critical-path investigation for the provisional stationary workload. Baseline qualification and independent Phase 1A review remain open. No R5 game is runnable yet.

The [instrumentation branch](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/da8a2d365/docs/R4_CAPTURE.md#sun-workers-and-cascade-playback) is at `da8a2d365`. Research includes the [ETW tools](../tools/renderer_research/etw/README.md), [paired analyzer](../tools/renderer_research/timing/SUN_PAIRS.md) and [contributor record](renderer/CONTRIBUTORS.md). The disposable install completed 36 further serial launches. These comprised one ETW pilot on the prior build, two combined traces, eleven profiling launches, two dispatch checks and twenty paired launches. Game and GPU released. The optimization worktree and active installs were left untouched.

- Both traces matched all 1,536 cascade command-list lifetimes. Scheduler coverage depends on a common GPU clock and cannot assign engine activity to a process. Do not equate elapsed GPU intervals with shader time.
- [Five paired CPU captures](renderer/phases/PHASE_1A.md#draw-dispatch-and-presentation) showed a median +0.5134 ms in combined sun synchronization and −0.4818 ms in swap-chain wait when recording inline. The separate alignment-only comparison changed sign across pairs. No renderer speedup follows.
- [Decision 0009](renderer/decisions/0009-sun-dispatch.md) keeps asynchronous recording and selects the static opaque family and its shadow casters for investigation after qualification.
- Release verification passed 131/131 engine tests, the standalone CPU sun test, 8/8 WARP adapter cases and 32/32 research CTests. Existing physics C4756 and harness C4996 warnings remain.

## Phase 1A stationary control

**12/32 milestones (38%).** The owner approved `d023920df` for the renderer baseline on 12 December. This pins the committed optimization tree and excludes subsequent working edits. The [accepted baseline](renderer/phases/PHASE_1A.md#accepted-stationary-baseline) and [dispatch repeat](renderer/phases/PHASE_1A.md#dispatch-replication) are recorded at `34ec39996`. The [instrumented build](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/da8a2d365/docs/R4_CAPTURE.md) uses code at `6adaf6860`.

The isolated clean Release x64 build and all 32 research CTests passed. All 56 serial launches validated, including six warmups. A second calculation from the raw CSVs matched the overhead reporter for all 30 measured launches. Raw QPC intervals confirm the shift between sun synchronization and swap-chain wait in all five CPU pairs. The disposable profile and executable were restored and their hashes verified. Game and GPU released. The optimization checkout and active installs were left untouched.

- The median paired mean difference with dormant hooks was +0.0105 ms. Clean repeats ranged from −0.0556 to +0.0677 ms. Detailed observers changed some tails and query-only launches varied substantially. Keep clean timing separate from diagnostic captures.
- Moving sun recording inline added 0.5040 ms to combined sun synchronization and reduced swap-chain wait by 0.4809 ms across the median paired differences. Aligned mean frame time changed by −0.0009 ms. Retain asynchronous recording.
- These results qualify one stationary D3D11 workload. GPU execution versus stalls, visual parity, motion and other adapters remain open. No R5 speedup or playable build is claimed. The first runnable R5 game remains mandatory in Phase 4B.

**[Independent review](renderer/phases/PHASE_1A.md#independent-phase-1a-review)** — Claude Opus 5.5 passed Phase 1A for the ordered D3D11 control only. The 400-frame recheck confirmed window sensitivity. Exclude p99 from this decision. Repeat the draw census across multiple frames in at least three launches before optimization selection. Carry GPU occupancy and stall attribution forward.

## Phase 2 frame snapshots

12 December 2026 · Phase 2 milestone 1 of 4 · overall 13 of 32. [Run guide and limitations](renderer/phases/PHASE_2.md) · [nine launch manifests and results](renderer/evidence/2026-12-12-phase2.csv).

Merged approved baseline `d023920df` into research at `8b70fb06b`. GPT-6.1 Terra ported the immediate ledger, implemented the deferred caster and snapshot paths and wrote the validators. GPT-6.3 Astra coordinated, integrated, verified and documented. Keep the timing harness on its separate branch.

- Release x64 builds, the standalone caster CPU harness, 32/32 research CTests and 131/131 engine tests passed. Existing engine compiler warnings remain. All nine serial disposable GA launches validated and the executable and profile were restored. The active PiP checkout was untouched.
- `f64465a62` sampled three opaque frames. `86e83b111` added actual deferred sun playback. `02bbe3245` retained frame-local resources and matrices. Rechecked all three snapshot logs with `13dd495bc` including deliberate missing records. The captures reconcile 21,224 scoped submissions across three launches.
- This qualifies the first static family capture only. Ordered replay, image and motion parity, content variants and timing are open. Request the independent Phase 2 review at the full gate.

## Phase 2 ordered issue

12 December 2026 · Phase 2 milestone 2 of 4 · overall 14 of 32. [Run guide](renderer/phases/PHASE_2.md#ordered-issue-control) · [seven manifests and hashes](renderer/evidence/2026-12-12-ordered.csv) · [decision 0010](renderer/decisions/0010-live-issue.md).

- GPT-6.1 Terra implemented live issue and readback through `32347e706` and offline checks through `33e6587ac`. GPT-6.3 Astra coordinated, built Release x64, ran the disposable install and verified the captures. All 131 engine tests and 32 research CTests passed. Existing engine compiler warnings remain.
- Four legacy and three ordered launches reconciled within their own selected frames. The three ordered runs issued 12,426 static packets and 8,804 fallback calls. All seven passed offline selection reconstruction. The game executable and profile were restored and verified by hash.
- This milestone covers synchronous packet replay under R4's existing selections and history. The shared candidate table is offline only. The repeated legacy launch at play frame 314 changed view matrices, draw counts and all 14 attachment hashes. The L/R comparisons also differ. No image, speedup or DX12 game claim.

## Phase 2 intermediate outputs

12 December 2026 · Phase 2 milestone 3 of 4 · overall 15 of 32. [Run guide](renderer/phases/PHASE_2.md#same-frame-intermediate-comparison) · [same-frame runs](renderer/evidence/2026-12-12-twin.csv) · [shader and formula variants](renderer/evidence/2026-12-12-variants.csv) · [decision 0011](renderer/decisions/0011-same-frame.md).

- GPT-6.1 Terra implemented mirrored draws, comparison and lens diagnostics through `b519d0340`, offline lens checks in `922dd698d`, the independent shader and marker check in `354b8a964` and CTest registration in `2889b4c5b`. GPT-6.3 Astra coordinated, built both x64 Release executables, staged the experiments, validated the output and documented the decision. The dashboard description merge at `d4fdbd269` changed documentation only.
- Twelve positive launches matched 168 intermediate attachments, including packed depth/stencil, main velocity and all six cascade depths per frame. The negative control changed eight depth attachments and was rejected. The controls covered the upstream flat shader on GA geometry, an independent replacement, scales 1 and 0.65 and tight and forced formula bounds. The measured cases are listed individually in the evidence tables. No vanilla level geometry claim.
- Engine tests passed 131/131, focused Python tests 39/39 and serial research CTests 33/33. The engine build retained existing warnings. The two disposable trees passed content checks. Executable and profile restoration were verified by hash, as was restoration of the staged shader. Game readbacks used the normal Release device without a live debug-layer qualification.

## Phase 2 D3D11 control

12 December 2026 · Phase 2 milestone 4 of 4 · overall 16 of 32. [Comparison](renderer/phases/PHASE_2.md#three-issue-paths-and-final-colour) · [Decision 0012](renderer/decisions/0012-output-boundaries.md) · [First series](renderer/evidence/2026-12-12-final.csv) · [Reconstruction series](renderer/evidence/2026-12-12-rebind.csv) · [Review](renderer/phases/PHASE_2.md#independent-phase-2-review).

- GPT-6.1 Terra implemented live output comparison, binding reuse, transition checks and packet reconstruction. GPT-6.3 Astra integrated, built, ran the disposable GA install and checked the evidence. Claude Opus 5.5 reviewed the control and its limitations. The [contributor log](renderer/CONTRIBUTORS.md) and [retrospective](renderer/phases/RETROSPECTIVE.md) capture how review changed the experiment.
- Release x64 `f66ce15a6` passed six same-frame controls. The deliberate final clear failed on all 3,686,400 pixels. Zoom traces at both scales briefly returned to formula bounds during settle. The selected frames were tight. The final mirror checks the common output pass, with one shared upstream history.
- Release x64 `740e9f3bd` passed eight runs, including four that deliberately unbound geometry and shader state before restoring it. Compact replay omitted 4,192 of 16,397 additional setter groups. This measures replay work relative to unconditional reconstruction. There is no demonstrated gain over R4.
- The coordinator rechecked 15 archives and verified executable and profile restoration. Engine tests passed 131/131, research CTests 33/33 and the final overlap suite 45/45. Existing compiler warnings remain. The live game used Release without debug-layer qualification. No DX12 game executable is available yet.

## Phase 3 offscreen replay

12 December 2026 · Phase 3 milestone 1 of 4 · overall 17 of 32 (53%). [Results](renderer/phases/PHASE_3.md#validation-results) · [Decision 0013](renderer/decisions/0013-frozen-motion.md) · [Evidence](renderer/evidence/2026-12-12-frozen.csv) · [Contributors](renderer/CONTRIBUTORS.md#phase-3--one-opaque-submission).

- GPT-6.1 Terra implemented the capture, detached replay tools, diagnostics and tests. GPT-6.3 Astra coordinated, measured actual texture footprints, validated the output and recorded the limits. The independent Phase 3 review is due at the end of the phase.
- Producers `8a0cc05c7` and `6d28c77c2` captured five real GA submissions on the disposable install. Both executables and profiles were restored by hash after their series. The shared test lock serialized game, hardware and WARP runs. The accepted baseline remains `d023920df`.
- At `c026ae01d` the detached D3D11 reference matched exactly. D3D12 lighting matched exactly. On two fresh opaque captures, only main velocity differed, by at most 0.000077 pixel. Strict comparison failed and the separate stationary rule passed. Both skip and wrong-history controls failed as required. Engine tests passed 131/131 and Release research CTests passed 36/36. Existing engine compiler warnings remain.
- The opaque sample is one depth-writing leaf. The lighting resolve is one complete fullscreen pass using captured inputs from another launch. No connected frame, full G-buffer, new shadow playback, moving temporal validation, performance result or playable R5 build yet.

## Phase 3 connected replay

12 December 2026 · Phase 3 milestone 2 of 4 · overall 18 of 32 (56%).
[Results](renderer/phases/PHASE_3.md#ordered-pip-and-connected-output) · [Archive identities](renderer/evidence/2026-12-12-continuity.csv) · [Continuity](renderer/decisions/0014-draw-continuity.md) · [Colour and velocity](renderer/decisions/0015-linked-colour.md).

- GPT-6.1 Terra implemented the renderer, tools and diagnostics. GPT-6.3 Astra defined the tests, ran the disposable captures, checked results and documented the decisions. The independent phase review is still due at the end of Phase 3.
- Real PiP draws 7 and 8 matched exactly on both APIs using retained attachments. The main pair passed with the stationary D3D12 velocity rule. Reversal, fallback and visible skip controls were rejected. A separate pair changed no pixels on its second draw and could not qualify sensitivity.
- Producer `6674fe592` and replay `17a211c91` connected the actual PiP tonemap texture to the main lens at t5. At offset 192 both passed the separate numerical test and rejected poison and skip. At 319 both failed the same blue component at (1301, 728). Dump comparison at `a5cabe5a9` found 18 half steps against the game and at most three steps between detached devices. Preserve this failure.
- Moving frames 1022–1023 passed the recorded history and velocity checks. Both used the previous main projection. Strict D3D12 main velocity remains nonidentical. The shader fix `d23fb9bea` resolved the base GS linkage error for the live permutation. No visible contribution was detected on that draw. The SKIN_NONE offline compile issue remains open.
- Release x64 engine tests passed 131/131. Research CTest passed 36/36 at the numerical policy revision. The game, profile and shader were restored. Each independent test now reacquires the shared mutex, with large content hashes outside. There is no full-scene timing, playable R5 build or independent temporal reconstruction yet.

## Phase 3 repeated replay

12 December 2026 · Phase 3 has 3 of 4 milestones · overall 19 of 32 (59%).
The reporting milestone finished before the image validation milestone.

- [Six hardware launches](renderer/phases/PHASE_3.md#memory-and-pipeline-creation-report) each retired 64 submissions. Post-release DXGI memory was constant within each launch. Private usage fluctuated. First and repeat PSO creation costs cover process startup with the driver cache intact. These are short, serial tests.
- [Same-device controls](renderer/phases/PHASE_3.md#same-device-lens-investigation) isolated a 288-pixel difference when recreating only the PS on frame 1147. All four live controls matched. Individual t5–t9 replacements matched. Two new linked launches exceeded the original colour limit in both detached APIs. Keep decision 0015 unchanged.
- [Moving geometry](renderer/phases/PHASE_3.md#moving-across-lens-bounds) passed at natural zoom-out and a controlled reverse switch. History mutations failed. The brief natural zoom-in switch was not captured in consecutive selected frames.
- The [manifest](renderer/evidence/2026-12-12-probes.csv) records 30 archive hashes. Release builds succeeded, 25 CPU CTests passed, and the final duplicate validator suite passed within 67 overlap tests. The disposable executable and profile were restored and the game lock released.
- The [standalone dashboard](https://murzinio.github.io/ogsr-dx12-research/) is published with the [checkpoint instructions](DX12_RESEARCH_PLAN.md#branch-and-integration-rules). The former Vulkan subpage redirects there.

## Phase 3 image validation

12 December 2026 · Phase 3 has 4 of 4 scoped milestones · overall 20 of 32 (62.5%).

- [Decision and review](renderer/phases/PHASE_3.md#phase-3-review-and-decision) allow Phase 4 opaque selection. Claude Opus 5.5 reviewed the earlier evidence. The coordinator verified the follow-up tests. The lighting resolve covers the Phase 3 lighting alternative. Shadow replay remains required before combined measurement.
- [Coverage ledger](renderer/evidence/2026-12-12-coverage.csv) records the positive sequences and 44 detected omissions. Main had eight consecutive visible draws. PiP had two separate ranges of seven. The original eight-draw PiP proposal exceeded the longest visible run at all three surveyed offsets.
- [Precision results](renderer/phases/PHASE_3.md#additional-precision-captures-and-gpu-validation) include three held-out linked launches, shared depth and a natural transition to the formula lens. The formula consumer passed within one half step on D3D12 and exactly on D3D11. The original shader still fails. Use the same overlay in every arm.
- Release engine tests passed 131/131, CPU research CTests 25/25 and overlap tests 72/72. D3D12 GPU validation reported no errors on the selected ranges and formula lens, including faults. Local archives remain in E:/Build under r4-p3- followed by the series column. The disposable game executable, profile and shaders were restored. The temporary replay was removed and the shared GPU lock released.

## Phase 4 opaque visibility

12 December 2026 · Phase 4 has 1 of 4 milestones · overall 21 of 32 (65.625%).

- [Results](renderer/phases/PHASE_4.md#results) and [input hashes](renderer/evidence/2026-12-12-visibility.csv) freeze three independent stationary launches at offsets 64, 192 and 319. Muse Spark 1.3 implemented the static box capture and eight-corner reference. GPT-6.3 Astra integrated the exporter, ran the captures and checked the packed input using support points.
- The Release engine build at d09e35240 passed. MSBuild warned about the isolated output path and existing constant overflows. The actual executable hash is in the ledger. CPU research CTests passed 25/25, including 92 overlap tests. The disposable install content hash matched before and after the series, the executable and profile were restored and each game run released the shared lock.
- Both CPU methods agreed on 3,986 tests. Keep PiP static slot 4 on the control path pending a direct omission test. The main and PiP masks do not replace portal, lens or occlusion decisions. No GPU culling or performance claim yet.

## Phase 4 compute culling

13 December 2026 · Phase 4 has 2 of 4 milestones · overall 22 of 32 (68.75%).

- [Results](renderer/phases/PHASE_4.md#d3d11-compute-culling) and [hashes](renderer/evidence/2026-12-13-compute.csv) cover three frozen inputs, synthetic planes and swapped cameras. Both hardware series matched byte for byte on masks and debug logs. The RTX 3090 D3D11 debug layer was clean. Each test released its own GPU lock. No game launch was needed.
- Hardware output lives in E:/Build/r5-p4-compute-bf01e3b92. The earlier series is in E:/Build/r5-p4-compute-759df1b96. Use the [runner and contract](../tools/renderer_research/visibility/README.md) to reproduce them. Release CPU research CTests passed 26/26 and overlap tests passed 96/96.
- All 3,986 real decisions and 66 bin streams agreed. Offline routing preserved all 4,514 original opaque slots. PiP static slot 4 remains on the control path in each frame. GPU draw execution and timing are still untested.

## Phase 4 counted indirect execution

13 December 2026 · Phase 4 has 3 of 4 milestones · overall 23 of 32.

[Hardware results](renderer/phases/PHASE_4.md#counted-d3d12-indirect-draws)
and [hashes](renderer/evidence/2026-12-13-indirect.csv) cover the ID
diagnostic at 9819205e6. Hardware validation of frozen materials remains
separate. No GPU-driven performance result qualifies yet.

## Phase 4 decision

13 December 2026 · 23 of 32 milestones.

[Independent review](renderer/phases/PHASE_4.md#independent-review) accepted ordered integration. All 27 CPU research tests passed. The [22 range checks](renderer/evidence/2026-12-13-ranges.csv), [six shadow launches](renderer/evidence/2026-12-13-caster.csv) and [32 pressure launches](renderer/evidence/2026-12-13-pressure.csv) support a negative selection decision. The comparison milestone stays open. Do not equate repeated R4 submissions with native scene capacity.

## Phase 4B scene selection

13 December 2026 · 24 of 32 milestones.

[Decision 0019](renderer/decisions/0019-scene.md) selects the complete rail yard for the in-engine graphics comparison. The first GA level estimate is 28–53 engineer-weeks before wider product support. [Device contract](renderer/phases/PHASE_4B.md#device-and-frame-contract).

## Phase 4B native presentation

13 December 2026 · 25 of 32 milestones.

Engine 1cf20ac09 selected R4 and R5 on the same adapter. R5 retired 360 frames. The first revised sky missed exact comparison by one code value in 383, 173 and 639 channel samples. See [startup](renderer/phases/PHASE_4B.md#startup-verification).

## Phase 4B runnable scene

13 December 2026 · 26 of 32 milestones.

Engine 35ce756b9 passed three byte-exact RGBA8 checkpoints per pair in normal and debug modes. Both renderers completed 360 frames and two resets. A focus transfer exercised pause and recovery inside the process. Desktop switching is unverified. R5 reported 0 errors and 169 warnings. [Run and reproduce](renderer/phases/PHASE_4B.md#runnable-scene).

## Phase 4B paired measurements

13 December 2026 · 27 of 32 milestones.

Muse Wonder reproduced the 17 launches and image checks. All five p95 differences favoured R4, one outside A/A spread. The [yard](renderer/phases/PHASE_4B.md#native-yard-measurements) missed both targets. The native milestone is complete for this scene. The gameplay and production gates are separate.

## Phase 5 hardware audit

13 December 2026 · 28 of 32 milestones.

One NVIDIA adapter tested. Discrete Radeon and older hardware unverified. Four independent diagnostic launches produced [sampled memory bounds](renderer/phases/PHASE_5.md#memory-diagnostics). The pilot with a sampler failure was excluded. The runner now creates its output directory before launch and waits for the child even on exceptions.

## Phase 5 workloads

13 December 2026 · 29 of 32 milestones.

Completed two 23-launch TAA series on 35ce756b9 and a separate diagnostic pair on 784422bf8. Stationary p95 reached 19.4798 ms through 11On12 versus 7.7389 ms on R4. In motion, identical logged inputs did not guarantee the same PiP schedule. Keep the compatibility verdict separate from the direct yard and from a future native gameplay port. [Evidence](renderer/phases/PHASE_5.md) · [Estimate](renderer/phases/PRODUCTION_ESTIMATE.md).

## Phase 5 independent review

13 December 2026 · 30 of 32 milestones.

Muse Wonder 1.0 independently reran the paired analysis from both 23-launch archives at b44528bce and verified both 256-frame timeline reports. All 20 compatibility p95 differences exceeded their respective observed A/A magnitudes. Camera divergence limits interpretation. The reviewer supports deferring production. [Review and scope](renderer/phases/PHASE_5.md#independent-review).

## Phase 5 production decision

13 December 2026 · 31 of 32 milestones.

**Defer the production port. Keep R4 as default.** The [runnable native depot](renderer/phases/PHASE_4B.md#runnable-scene) missed the R4 p95 ceiling. Separate 11On12 gameplay measurements support no migration claim. The [independent review](renderer/phases/PHASE_5.md#independent-review) corroborated all four segments and two diagnostic timelines. All 237 offline Python tests passed. The [production decision](renderer/phases/PHASE_5.md#production-decision), [61–120 engineer-week estimate](renderer/phases/PRODUCTION_ESTIMATE.md), [retrospective](renderer/phases/RETROSPECTIVE.md) and [contributor record](renderer/CONTRIBUTORS.md) complete the handoff. The single unchecked milestone is the [combined density and quality comparison](renderer/phases/PHASE_4.md#independent-review).

## Resume

No scheduled work remains through Phase 5. Preserve the local 35ce756b9 executable and launcher. Start any newly authorized investigation with the [follow-up register](renderer/phases/RETROSPECTIVE.md#follow-up-register) and require a matched workload before ranking APIs.
