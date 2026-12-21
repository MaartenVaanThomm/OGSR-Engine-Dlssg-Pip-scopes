# N8 preparation handoff for Muse Wonder

By GPT-6.3 Astra (Codex), 17 December 2026.
**Updated — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**

**Historical — P1–4 completed with limits.** See [preparation checkpoint](checkpoints/N8_PREPARATION_CHECKPOINT_WONDER.md) The original P1 read-only branch audit is complete. The owner continued in a new thread

## What you inherit

N7 passed independent review. The later interactive release fixed OGSR-only gameplay issues. The owner confirmed the default settings work. Its interactive recovery can skip draws, and a selected TAA setting does not establish a native temporal resolve. Neither counts as N8 acceptance. Keep R4 selectable and the default.

Read [CLAUDE.md](../../CLAUDE.md), the [latest checkpoint](../DX12_NATIVE_CHECKPOINT.md), [batch plan](N8_BATCHES.md), [N8 requirements](../DX12_NATIVE_PLAN.md#n8) and [four scored milestones](../DX12_NATIVE_PROGRESS.md#n8--first-native-level). The former N7 pause inside the older plan is historical. The checkpoint records the completed N7 review.

**Current status — GPT-6.1 Terra (Codex) · 21 December 2026:** [M1 accepted](native/N8_M1.md) for frozen OGSR-only and OGSR + GA scopes on `df79b3167`. N8 remains open at 33/36. M2 service removal and the coverage audit are next.

**Historical M1 validation status (18 December 2026):** M1 OPEN 32/36. v15 Batch 1 from `dx12-n7-interactive` e67c85aba + 44 files. Scope gate passes GA 250/251, final-image fails. Velocity EQUAL fixes sky leaks, hands/equipment fall back 4.6–6.8%. Moving rigid truth and palette-only skin proof OPEN. R4 default. See [lead checkpoint](N8_M1_LEAD_CHECKPOINT.md), [decision 0022](decisions/0022-n8-m1-decisions.md)

| Reference before this documentation commit | Meaning |
|---|---|
| `1be5fd2fc` | Remote `dx12-native-level`, reviewed N7 checkpoint. The reviewed engine was `567c564de`. |
| `f72ac24ee` | Local `dx12-native-level` adds the OGSR and GA test split. |
| `6b0fcbb13` | Remote `dx12-n7-interactive` and the local parent of this handoff. The Settings engine was `ec14c2163`. |

The handoff is a local documentation commit on `dx12-n7-interactive`. Recheck all tips. Compare the parent separately to reproduce the earlier 1 versus 30 commit counts. The local native branch's two changed files already matched the interactive parent. Check content before proposing any merge. Exclude the separate `dx12-n7-fix5-drive` distribution workflow. Leave the pre-existing untracked Python cache alone.

## P1 deliverable

From the existing `OGSR-dx12-native-level` worktree, use PowerShell 7. These checks do not update local refs.

```powershell
git status --short --branch
git worktree list
git ls-remote --heads origin dx12-native-level dx12-n7-interactive
git show -s --format="%H %s" HEAD dx12-native-level dx12-n7-interactive
git rev-list --left-right --count dx12-native-level...6b0fcbb13
git log --left-right --oneline dx12-native-level...dx12-n7-interactive
git diff --stat dx12-native-level dx12-n7-interactive
git diff dx12-native-level 6b0fcbb13 -- CLAUDE.md docs/DX12_NATIVE_PLAN.md
```

Return a short table of actual local and remote SHAs, one proposed integration base and the changes to preserve. Separate shared correctness fixes from interactive-only behaviour. Inspect the gates for terrain, settings, HUD/equipment, particles, material omissions and input. Cite source locations. Identify which strict failures still need real rendering work. If the refs moved, describe what changed before recommending a base.

Finish with a proposed P2 brief giving owned paths, build provenance, positive test, deliberate failure, evidence destination and stopping condition. Report uncertainties directly. Do not start P2 in the first response.

## After owner approval

* **P2 — Reproduce the N7 control.** Prove the optimized executable came from the agreed tree. Reconcile staged files, configuration, executable SHA-256 and the binary actually loaded. Run the CPU suite and a short equipped OGSR replay. Earlier Settings evidence includes 931 passing CPU tests and 144 matching files. The [private rejection control](native/N7_OGSR_BUNKER.md#interactive-recovery-from-rejected-draws) stopped strict replay at frame 112 without `N7OMIT`. Reproduce the distinction on the candidate. A clean process exit alone proves little.
* **P3 — Freeze paired inputs.** Follow the [installation split](native/N7_INSTALLATIONS.md). Use OGSR alone for ordinary Cordon tests and a separate OGSR + GA fixture only for scopes and PiP. Repeat R4 first for each profile. Pin save, settings, route, jitter, exposure, dimensions and sampling. Skip the intro movie for automation and distinguish the normal initial black transition from loss of world presents. Preserve existing tolerances.
* **P4 — Account for remaining work.** Start from the [historical ledger](native/N7_EFFECTS.md#accounting-for-the-n0-calls) and [service inventory](native/N0_CORDON.md#service-ownership). Build separate render and service inventories for the new controls. Include background work, UI, reset and teardown. Prove a missing row fails validation. Report dependencies and the recommended first M1 brief. Stop at preparation unless the owner extends scope.

Wonder owns integration, evidence and hardware operation. Workers own bounded implementation and repairs once authorized. Use one writer per shared interface and an independent checker. Preserve the [test mutex](../DX12_NATIVE_PLAN.md#t3-test-mutex) and [checkpoint cadence](../DX12_NATIVE_PLAN.md#checkpoint-cadence). No preparation batch changes the score.

Keep operator paths private. Store bulk outputs under `V:\BzExcluded\R5-Archive\DX12\<run>`. Verify SHA-256 and replay paths before removing staging. Keep links out of guarded game installs. Share reusable findings with Vulkan through the renderer board within the owner's existing coordination approval. N9 performance work and HDR display output remain separate.
