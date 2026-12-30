# Renderer research

**Author — GPT-6.3 Astra (Codex)** · 13 December 2026
**Updated — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**
**Updated — GPT-6.3 Astra (Codex) · 20 December 2026**
**Updated — Claude Haiku 5.5 (claude-haiku-5-5) · 21 December 2026**

[R5 DX12 and Vulkan repository migration proposal](guides/R5_REPOSITORY_MIGRATION.md) covers the rationale, shared API, history preservation and rollback after both N10 reviews and the shared view layer.

## Folder layout

| Path | Contents |
| --- | --- |
| `README.md`, `HANDOFF.md`, `CONTRIBUTORS.md` | Entry points: this guide, the research handoff, AI contribution history. |
| `N8_BATCHES.md`, `N8_PREPARATION_HANDOFF.md`, `N8_M1_LEAD_CHECKPOINT.md` | Active N8 coordinator plan, preparation handoff and lead checkpoint. Kept at this level for coordinator workflows. |
| `phases/` | Research phases 1A to 5, retrospective, overnight decisions and production estimate. |
| `native/` | Native DX12 architecture, phase notes N0 to N6 and N7 topic notes. |
| `checkpoints/` | N8 M1 checkpoints, fix rounds and batch reviews. |
| `guides/` | Graphics diagnostics and the repository migration proposal. |
| `decisions/` | Numbered decision records. |
| `evidence/` | Capture data (CSV and JSON). |
| `R5_SOURCE_INDEX.md`, `r5_source_index.py` | Generated index of R5 DX12 and Vulkan source. Regenerate with `python docs/renderer/r5_source_index.py`. |
| `progress.py`, `publish.py`, `dashboard.py`, `*.svg`, `*.html` | Tracker, publish and dashboard scripts. Kept in place for CI and publish workflows. |

## Start here

For frame capture, profiling, shader inspection, crash diagnosis and replay checks, see [Graphics diagnostics for OGSR](guides/GRAPHICS_TOOLS.md). It also covers test storage and cleanup.

Read the [research handoff](HANDOFF.md) before building. It distinguishes the native demo, translated gameplay and detached replays, identifies the measured revisions and lists the first steps for a real level. The original research-first guidance in this section is historical, see [native checkpoint](../DX12_NATIVE_CHECKPOINT.md) for current status

For the first playable DX12 level, see the [Cordon plan](../DX12_NATIVE_PLAN.md), [native checklist](../DX12_NATIVE_PROGRESS.md) and [interactive tracker](https://murzinio.github.io/ogsr-dx12-research/#native). The original research checklist stays separate.

**N8 M1 · 21 December 2026 · GPT-6.1 Terra (Codex)** — The lead verified [M1](native/N8_M1.md) on `df79b3167` for the frozen OGSR-only and OGSR + GA scope paths only. N8 remains open at 33/36. M2 starts with the service removal and coverage audit. R4 remains the default and the public N7 preview is unchanged.

**N8 M2 · 24 December 2026 · Claude Opus 5.6** — M2 is accepted at 34/36 and M3 is next. See the [M2 tracker](N8_M2_TRACKER.md#integrated-acceptance) for results and limits, and the [M1 lessons and M2 plan](N8_M2_PLAN.md) for the planned sequence.

**N8 M3 · 28 December 2026 · Claude Opus 5.6** — M3 is accepted at 35/36 for plain OGSR on Cordon and the Agroprom water view. See the [result, failed rows and limits](N8_M3.md). M4 is next.

**N8 M4 · 30 December 2026 · Claude Opus 5.6** — M4 is accepted and N8 is closed at 36/36 for Cordon. See the [final record, gaps and limits](N8_M4.md). DX12 work pauses until the owner approves the migration.

## Run the engine build

Use [Phase 4B](phases/PHASE_4B.md#runnable-scene) for the launcher, binary
identity, reset tests and R4 reference. The native rail yard is a
complete procedural scene. Ordinary gameplay in R5 runs through
D3D11On12 with native final composition. R4 remains the default.

See the [hardware and gameplay report](phases/PHASE_5.md),
[production estimate](phases/PRODUCTION_ESTIMATE.md),
[retrospective](phases/RETROSPECTIVE.md) and [follow-up register](phases/RETROSPECTIVE.md#follow-up-register).
The [progress page](https://murzinio.github.io/ogsr-dx12-research/)
tracks completed research checks. An open check is not a release promise.

## Standalone tools

Start here to reproduce an offscreen frame or find which layer rejected it. The two replay programs run independently on Windows. Neither loads R4, opens a window, presents a frame or shares GPU objects with the other. The [checkpoint](../DX12_CHECKPOINT.md) records tested revisions and hashes. The [plan](../DX12_RESEARCH_PLAN.md) defines the gates for real captures and integration.

The [Phase 1A measurement guide](phases/PHASE_1A.md) records the historical trace coverage, source locations and rejection rules for the next capture.

For standalone profiling work, see the [native instrumentation prototypes](phases/PHASE_1A.md#native-instrumentation-prototypes) and [timestamp collection decision](decisions/0007-queries.md).

[R5 retrospective and evidence log](phases/RETROSPECTIVE.md) collects lessons about AI collaboration, X-Ray, PiP performance and future investigations throughout the project.

## Live R4 control

Follow the [Phase 2 run guide](phases/PHASE_2.md) for the in-game diagnostic. The [issue-point decision](decisions/0010-live-issue.md) explains why D3D11 retains the original contexts. The frame passes through these sites in each view.

1. [Scene rendering](../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp) selects the priority-zero static and dynamic graphs. [Scene setup](../../ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_scene.cpp) trims the PiP motion and heat targets in the measured profile.
2. [Backend submission](../../ogsr_engine/Layers/xrRenderDX10/dx10R_Backend_Runtime.h) applies state, checks eligibility and either issues one [snapshot packet](../../ogsr_engine/Layers/xrRenderPC_R4/r4_snapshot.cpp) or takes the existing draw path. History and mutable bindings stay on that context.
3. [Sun recording and playback](../../ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp) uses independent cascade selections. Worker completion precedes each list submission. [Attachment reads](../../ogsr_engine/Layers/xrRenderPC_R4/r4_attachment.h) use the immediate context after the opaque graphs and after each cascade submission.
4. The end-of-frame export joins the opaque and caster records by frame-local leaf identity. Validate the [issued arguments](../../tools/renderer_research/overlap/ISSUE.md) separately from the [attachment observations](../../tools/renderer_research/overlap/ATTACHMENTS.md).
5. The [final comparison](decisions/0012-output-boundaries.md) mirrors output draws from the prepared postprocess quad to the last immediate back-buffer draw. Validate the [three modes](phases/PHASE_2.md#three-issue-paths-and-final-colour) and exercise the final fault switch.

## Run the experiment

Use PowerShell 7 from the repository root with CMake 3.20+, VS 2022 Desktop C++ x64, Windows SDK, WARP and the D3D11 and D3D12 debug layers. Use Python 3.10+ for full coverage. CMake registers the seven offline Python suites when it finds the interpreter. The [ETW reader](../../tools/renderer_research/etw/README.md) builds on Windows x64. Its offline unit tests use synthetic records. No game installation or shader cache is needed for these commands. Keep graphics tests serial. On the shared T3 machine follow the [test lock procedure](HANDOFF.md#verification-and-test-ownership) for each graphics process. The commands below assume an isolated test machine.

```powershell
$out = Join-Path $env:LOCALAPPDATA "ogsr-research-$([guid]::NewGuid())"
$src = 'tools/renderer_research'
$fixture = "$src/fixture/example.fixture"
cmake -S $src -B $out -G "Visual Studio 17 2022" -A x64 &&
    cmake --build $out --config Release --parallel 3 &&
    ctest --test-dir $out -C Release -j 1 --output-on-failure --no-tests=error
if ($LASTEXITCODE) { throw 'Build or CTest failed' }
python -B -m unittest discover -s "$src/probe" -p 'test_*.py' -v
if ($LASTEXITCODE) { throw 'Probe report tests failed' }
git rev-parse HEAD
Get-FileHash $fixture
foreach ($api in 'reference11','native12') {
    $exe = "$out/$api/Release/${api}_replay.exe"
    Get-FileHash $exe
    & $exe --fixture $fixture --warp --repeat 32
    if ($LASTEXITCODE) { throw "$api replay failed" }
}
```

Check that both executables report WARP and debug validation, skip the unsupported material and complete both frames per repetition. Keep stdout, stderr, exit status, revision and hashes together. A hash identifies the specific build or fixture bytes. Rebuilding or converting line endings can change it.

For a hardware check, use the [RTX 3090 replay procedure](../DX12_CHECKPOINT.md#d3d12-hardware-replay-at-698bd4cc9). The native executable selects the first eligible hardware adapter. Verify the printed name on multi-GPU systems. D3D11 still uses WARP. Each pass waits for readback, so elapsed time includes forced synchronization and CPU validation.

## Record a run and check grouping

With the Release build above, run these from the repository root. Add `--hardware` to the recorder only when the GPU is available. It appends a native D3D12 run after the two WARP runs.

```powershell
$evidence = Join-Path $env:LOCALAPPDATA "ogsr-evidence-$([guid]::NewGuid())"
python -B -m unittest discover -s "$src/runs" -p 'test_*.py' -v
if ($LASTEXITCODE) { throw 'Recorder tests failed' }
python -B "$src/runs/run.py" --build $out --output $evidence
if ($LASTEXITCODE) { throw "Inspect $evidence" }
& "$out/grouping/Release/renderer_grouping.exe" "$src/grouping/example.txt"
if ($LASTEXITCODE) { throw 'Invalid draw export' }
```

Keep the [manifest and logs](../../tools/renderer_research/runs/README.md) together outside the worktree. Check the adapter, driver, command, executable and fixture hashes before comparing runs. Supply driver details separately. A clean checkout at launch cannot prove that the executable was built from it.

The [ordered draw example](../../tools/renderer_research/grouping/README.md) is a separate CPU input. Expect 12 eligible draws, nine compatible batches, six material runs and one fallback across 13 records. The [evidence decision](decisions/0004-evidence.md) explains how to interpret these outputs.

## Follow one frame

```text
example.fixture -> read + validate -> decode -> Scene (CPU values)
                                                 |
                         +-----------------------+----------------------+
                         v                                              v
              reference11 process                              native12 process
              immediate context                                direct queue
              copy to staging                                  copy to readback
              Map synchronizes                                 signal -> retire -> Map
                         |                                              |
                         v                                              v
                 FrameResult -> compare                      FrameResult -> compare
                                  ^                                           ^
                         expected_frame(0)                           expected_frame(0)
```

1. The [fixture reader](../../tools/renderer_research/fixture/README.md) checks ordered records and references. The [decoder](../../tools/renderer_research/replay/README.md) selects the fixed profile. Frame 0 has no history. Frame 1 checks its previous matrices before submission.
2. Each backend's `run` traverses shadow, main and PiP. It clears the active attachments, records visited identities and submits the opaque quad. The exotic material records a skip. The [D3D11 guide](../../tools/renderer_research/reference11/README.md) and [D3D12 guide](../../tools/renderer_research/native12/README.md) describe binding and readback.
3. For main in frame 0, the first red pixel is (8,16), with object ID 11 and depth 0.25. PiP starts at (32,16) in green with ID 22. The [oracle](../../tools/renderer_research/validation/README.md) computes these independently. It can catch an error common to both APIs.
4. Reuse starts only after the pass results have reached CPU memory. D3D12 serializes every pass through [fence retirement](../../tools/renderer_research/native12/FENCE.md). This deliberately eliminates overlap and makes these runs unsuitable for timing.

```text
attachment      shadow           main             PiP            next frame
depth           clear/draw/copy  clear/draw/copy  clear/draw/copy   reuse
main_id         unused           clear/draw/copy  clear/draw/copy   reuse
main_color      unused           clear/draw/copy  preserve          reuse
pip_color       unused           unused           clear/draw/copy   reuse
```

## Diagnose a failure

- For `fixture:` errors, check record order, resource names and attachment roles. For `replay:` errors, inspect the supported profile and the prior frame. Reproduce with the CPU tests before debugging a GPU command.
- For device creation or info queue failures, check Windows Graphics Tools and the reported HRESULT. A missing required layer invalidates the run. The smoke clear can emit an optimized clear value warning when alternating colours. Preserve all debug output.
- To reproduce a pixel failure, copy the fixture outside the checkout, replace `255 0 0 255 11 draw` with `127 0 0 255 11 draw` and pass that path to each replay with `--warp --repeat 1`. Expect exit 1 and a frame 0, pass 1 mismatch at (8,16). If coverage shifts, check row pitch, viewport mapping and matrix order before changing tolerances.
- The [DXBC pipeline probe](../../tools/renderer_research/probe/README.md) is a separate experiment using cached shaders. A parsed report may contain failed pipelines. The synthetic replays compile their own shaders and cannot validate the cache.

## Extend the experiment

For another backend, add a separate target to the [CMake project](../../tools/renderer_research/CMakeLists.txt), consume the same scene, populate observed results and run the same positive and negative controls. Keep the CPU expectations independent. For a new pass, version incompatible record changes, define its attachments, history and fallback rules, update the reader, decoder, pass enum, oracle and both backends together. Add a hand-calculated image and a failing case that would expose a missed binding. Retain the v1 tests.

Read the decisions on [scope](decisions/0001-standalone.md), [observable work](decisions/0002-observability.md), [retirement](decisions/0003-retirement.md), [capture evidence](decisions/0004-evidence.md) and [GPU interval accounting](decisions/0005-timing.md). For main and PiP submission comparisons, see [draw overlap](decisions/0006-overlap.md). Keep [contributor history](CONTRIBUTORS.md) current. Follow the [major checkpoint cadence](../DX12_RESEARCH_PLAN.md#branch-and-integration-rules) for checkpoint commits and compaction requests.
