# R5 research handoff

**GPT-6.3 Astra (Codex) · 13 December 2026** · Research closeout `019601d70` · [Dashboard](https://murzinio.github.io/ogsr-dx12-research/)
**Updated — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**

The following research closeout describes the earlier prototypes. See the [native checkpoint](../DX12_NATIVE_CHECKPOINT.md) for the current delivery state.

**N8 M1 · 21 December 2026 · GPT-6.3 Astra (Codex)** — [Round 4](N8_M1_LEAD_CHECKPOINT.md) on `dx12-n7-interactive` passes all eight scored frames. Occlusion and replay drift remain open. R4 stays the default. M1 remains at 32/36 pending owner approval for follow-up. See [v15 decisions](decisions/0022-n8-m1-decisions.md) for the earlier design.

| What you can run | Rendering path | What the evidence supports |
| --- | --- | --- |
| [Rail yard demo](phases/PHASE_4B.md#runnable-scene) | Engine loop, generated mesh, direct D3D12 draw and presentation. Startup still initializes D3D11On12. | Three back-buffer samples matched the D3D11 control in normal and debug runs. No level loader, actor, PiP or gameplay UI. |
| [Gameplay](phases/PHASE_5.md#stationary-gameplay) with `-r5` alone | R4 commands translated by D3D11On12, followed by native composition and presentation | Slower p95 in every tested segment on the RTX 3090 with matched TAA. Native gameplay performance remains unknown. |
| [Detached draw replay](phases/PHASE_3.md) and [indirect tests](phases/PHASE_4.md) | Selected archived game inputs rendered outside the game | Useful for checking individual bindings, images and draw order. No complete gameplay frame or combined timing. |

The [31/32 score](../DX12_PROGRESS.md) preserves the original research checklist. The coordinator used the smaller-scene exception in [decision 0019](decisions/0019-scene.md) for all four 4B checks. The user expected a real game scene. Treat native level delivery as an open requirement alongside the [unchecked density comparison](phases/PHASE_4.md#independent-review). Repeating identical submissions on R4 did not establish the density limit of a native port.

## Builds and evidence

Use branch `dx12-research` in `E:/Programming Projects/OGSR-dx12-research`. Check `git status -sb` before editing. The neighbouring PiP checkout is independent. The approved R4 baseline is `d023920df`. Earlier profiling hooks live on `dx12-r4-instrumentation` at `da8a2d365`.

- The measured yard and gameplay binary came from `35ce756b9eab94d6c4a4c0bd942e416ed3a153df`. Its local path is `E:/Build/r5-release-35ce756b9/xrEngine.exe` and SHA-256 is `2df2fff22244fa0935f642ad694035cedea6cdd5e139b5aa6dcb1909fdd32c12`.
- On the original machine, `pwsh -File E:/Build/r5-release-35ce756b9/Start-R5.ps1` starts the yard. Escape exits. Add `-Renderer r4` for the reference or `-SelfTest` for a bounded run. The wrapper checks the binary and uses the disposable install at `E:/Gry/OGSR-R4-smoke-1797084300128`.
- For another checkout, follow the [build prerequisites](../../CLAUDE.md#project-facts), [yard instructions](phases/PHASE_4B.md#runnable-scene) and [gameplay runner guide](../../tools/renderer_research/timing/RUN_R5.md). Record the executable’s actual source revision and digest. The [timeline pair](phases/PHASE_5.md#engine-timelines) used a separate diagnostic build at `784422bf8`.
- Git contains [compact evidence](evidence/), scripts and hashes. The wrapper, binaries, game files, save and raw runs are local. Matching private inputs are required to reproduce the original scene. Never overwrite an archive to rerun a test.

## Verification and test ownership

Run from the research root in PowerShell 7 with Python 3.10+. The first block works without game files or GPU access.

```powershell
python -B docs/renderer/progress.py --check
if ($LASTEXITCODE) { throw 'Stale chart' }
python -B docs/renderer/publish.py
if ($LASTEXITCODE) { throw 'Dashboard failed to render' }
foreach ($suite in 'timing','probe','runs','overlap','override','trace_audit','etw') {
    python -B -m unittest discover -s "tools/renderer_research/$suite" -q
    if ($LASTEXITCODE) { throw "Failed suite $suite" }
}
```

To recheck the archived runs on this machine without launching the game, use the following commands. Require exit zero and `qualified: true` for each report.

```powershell
$t = 'tools/renderer_research/timing'
python -B "$t/yard.py" E:/Build/r5-yard-bench
python -B "$t/r5_pairs.py" E:/Build/r5-game-still --matched-taa
foreach ($segment in 'off','zoom','walk') {
    python -B "$t/r5_pairs.py" E:/Build/r5-game-motion --matched-taa --segment $segment
}
```

For future authorized game, GPU or focus tests on this machine, use the shared AgentMutex PowerShell 7 lock at `$HOME/agent-mutex/Invoke-AgentMutex.ps1`. The yard launcher and series runners already acquire it. Do not nest locks. For direct tests check for competing processes inside the lock and hold it only through one active test, child exit and cleanup. Release between launches. Keep builds, offline analysis and retry delays outside. Keep timed-out lock requests pending and retry with bounded waits. Use only a disposable install and verify profile, executable and shader restoration after failures.

## First real level

The [Cordon plan](../DX12_NATIVE_PLAN.md) and [native tracker](../DX12_NATIVE_PROGRESS.md) now expand this proposal. [Open the live checklist](https://murzinio.github.io/ogsr-dx12-research/#native). Only N0–N8 count toward level delivery.

Suggested sequence if native work resumes. This is a proposed acceptance plan, with no change to the completed experiments.

1. Pin an existing level, save, camera route, profile and shader set. Record R4 images, draw order, fallback counts and view histories. Verify repeatability on R4 before comparing APIs.
2. Start at the [level loader](../../ogsr_engine/Layers/xrRenderPC_R4/r4_loader.cpp) and [scene traversal](../../ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp). Feed actual level buffers, materials and camera transforms to a native D3D12 opaque pass. Check geometry, colour and depth against R4. Label this first slice partial.
3. Account for the remaining visible and off-screen work, including animated objects, foliage, all shadow casters, lighting, transparency, PiP, temporal effects and UI. Report any translated or missing draws. Require an interactive level, working camera, resize, desktop Alt+Tab and clean shutdown before claiming native gameplay.
4. Reopen the density test with distinct objects, matched main and PiP views, all casters, histories and fallbacks. Separate quality diagnostics from timing. Apply the [production criteria](phases/PHASE_5.md#production-decision) before recommending a rollout.

For planning, read the [estimate](phases/PRODUCTION_ESTIMATE.md), [retrospective](phases/RETROSPECTIVE.md), [review and contribution history](CONTRIBUTORS.md) and [overnight decisions](phases/OVERNIGHT.md). The [checkpoint](../DX12_CHECKPOINT.md) is chronological. Its early instructions describe past work.
