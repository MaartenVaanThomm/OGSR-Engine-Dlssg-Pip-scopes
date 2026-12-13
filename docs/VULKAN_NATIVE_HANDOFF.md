# Native Vulkan Cordon handoff

**Author — GPT-6.3 Astra (Codex, high reasoning)** · 13 December 2026

[Agent prompt](VULKAN_NATIVE_PROMPT.md) · [Latest checkpoint](VULKAN_NATIVE_CHECKPOINT.md) · [Implementation plan](VULKAN_REAL_LEVELS_PLAN.md) · [Checklist](VULKAN_NATIVE_PROGRESS.md) · [Dashboard](https://murzinio.github.io/ogsr-vulkan-research/#native)

## Start check

Use PowerShell 7. The folder name is historical. The implementation branch is `vulkan-native`. Keep the main PiP checkout and DX12 worktrees untouched.

```powershell
Set-Location -LiteralPath 'E:/Programming Projects/OGSR-vulkan-research'
git rev-parse --show-toplevel
git status --short --branch
git remote -v
git fetch origin vulkan-native dx12-native-level
git rev-list --left-right --count HEAD...origin/vulkan-native
git log -1 --oneline origin/dx12-native-level
git show origin/dx12-native-level:docs/DX12_NATIVE_CHECKPOINT.md
```

Check for local edits and divergence. Preserve unrelated work. Read [CLAUDE.md](../CLAUDE.md), the last [Vulkan checkpoint](VULKAN_NATIVE_CHECKPOINT.md), the [plan](VULKAN_REAL_LEVELS_PLAN.md) and the [checklist](VULKAN_NATIVE_PROGRESS.md). Refresh the actual DX12 state on first start. The snapshot in the planning checkpoint will age.

**Wait for a reviewed DX12 N3** unless the owner explicitly changes the sequence. Find its tested SHA, review result and live geometry evidence. If it is still pending, report the latest verified DX12 milestone and stop. Leave the Vulkan tracker unchanged. Once the dependency is met and the owner starts the work, pin that SHA and record it in N0.1. On later resumes use the pinned revision and latest Vulkan checkpoint.

## What to reuse

The [DX12 agreement](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/docs/DX12_NATIVE_PLAN.md#shared-engine-work) calls for reusable CPU data and tests. Inspect the changes from `20bf821d9` to the reviewed SHA before importing any code. The following paths are on the DX12 branch.

| Candidate | Use |
| --- | --- |
| [Input manifest](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/docs/renderer/evidence/2026-12-13-n0-inputs.json) | Match the R4 revision, build, save, settings, content, adapter and shader inputs against local files. |
| [Route tools](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/route) | Inspect the replay, Cordon profile, portal 39 fixture, validator and CPU tests. Confirm any later changes to simulation timing. |
| [Route results](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/dx12-native-level/docs/renderer/evidence/2026-12-13-n0-route.json) | Keep the early drifting pairs as negative controls. Use the reviewed repeatability evidence for comparison design. |
| DX12 N2 and N3 | Identify the tested geometry reader, material IDs, CPU selection and per-view submission records from their checkpoints. Port only the relevant commits and prerequisites. |

N0.1 begins with the identity comparison. Record missing or changed inputs explicitly. Run the imported offline tests and requalify the R4 route on the Vulkan branch before claiming N0. The Vulkan checklist has its own phase numbering, evidence and reviews.

## Local setup and limits

- The [research handoff](VULKAN_HANDOFF.md) covers dependencies, yard launchers, build commands and the private GA install at `D:/Gry/OGSR-GA-vulkan-research`. Preserve the save, profile and historical captures. Use a fresh disposable build tree, for example `D:/Build/OGSR-vulkan-native`, away from the recorded research binaries. Never run the dependency reset in a working checkout.
- Only the yard currently presents a complete generated scene. R4 displays Cordon and the Vulkan twin runs selected offscreen draws. The [scene inventory](renderer/vulkan/SCENE.md), [integration report](renderer/vulkan/INTEGRATION.md) and [audit](renderer/vulkan/AUDIT.md) explain the missing work. The [research checklist](VULKAN_PROGRESS.md) is live again on this branch. Check the [five remaining criteria](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) at each milestone. Score both checklists independently.
- Read the [T3 mutex procedure](VULKAN_REAL_LEVELS_PLAN.md#t3-test-mutex) and local lock README. Use one acquisition per game, GPU, WARP, benchmark or focus run through all child exits and cleanup. The two yard launchers acquire the lock internally. Keep CPU work outside.
- Follow the [milestone and phase rules](VULKAN_REAL_LEVELS_PLAN.md#milestones-and-phase-reviews). Push and verify each milestone, then continue. Review every completed four-milestone phase with fresh Gemini 4 Neon Medium. Resolve blockers and push a separate reviewed phase checkpoint. Ask the owner to compact and pause.
- Publish only through [the native Vulkan procedure](VULKAN_REAL_LEVELS_PLAN.md#updating-the-tracker). The old research publisher would overwrite the native view. Keep the DX12 site read-only.

## Persistent native renderer documentation

**GPT-6.3 Astra (Codex)** · Keep the [engineering record](renderer/vulkan/NATIVE.md) current at each milestone. Record architecture and ownership, invariants, tradeoffs, rejected alternatives, faults and fixes, source SHAs, model names and roles, reproduction commands, evidence, uncertainty and next steps. Keep original credits and link the phase review and its dispositions. Retain failed controls. Keep private assets, logs and raw captures out of Git.
