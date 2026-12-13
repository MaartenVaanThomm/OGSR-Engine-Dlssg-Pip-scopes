# Native Vulkan checkpoints

**Author — GPT-6.3 Astra (Codex, high reasoning)** · 13 December 2026

[Handoff](VULKAN_NATIVE_HANDOFF.md) · [Plan and review rules](VULKAN_REAL_LEVELS_PLAN.md#milestones-and-phase-reviews) · [Checklist](VULKAN_NATIVE_PROGRESS.md) · [Live tracker](https://murzinio.github.io/ogsr-vulkan-research/#native)

Keep entries in chronological order. Resume from the last entry. Each milestone gets a checkpoint, commit and push. A reviewed phase gets a separate checkpoint, commit, push and compaction request.

## Entry format

- Date, author and model, phase, milestone number or phase review, status and counts.
- Base and tested revisions, imported DX12 SHAs, relevant files, choices and constraints. Identify the tested tree or binary digest if the checkpoint travels in the same commit.
- Commands, inputs, positive and negative results, compact evidence links, failed cases and untested scope. Keep private captures local.
- For a phase review, include the Neon Medium verdict, reviewed SHA, findings and resolutions, rechecks and residual risks.
- Exact next action, prerequisites, blockers and any local state needed after compaction. Report the resulting push SHA and Pages verification in the thread.

## 13 December 2026 · Before Vulkan N0

**GPT-6.3 Astra (Codex, high reasoning)** · Waiting for reviewed DX12 N3. Native delivery **0/36**, follow-up **0/8**. No Vulkan phase has started. No phase review or compaction is due for planning.

- **Branch.** `vulkan-native` on `origin`, based on research handoff `3508937b6`. The two-view tracker was introduced at `c918f5d0a`. The planning changes build on `4d76b8626`, which added live refresh. Preserve the archived 27/32 research result and keep R4 as default.
- **DX12 snapshot.** The [pushed checkpoint at fc50163f8](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/fc50163f878fd42a638969e1e123b78b174603b7/docs/DX12_NATIVE_CHECKPOINT.md) records N0.2. Four R4 runs crossed Cordon portal 39 from sector 15 to 4. The ordinary pair diverged by up to 25.71 mm in camera position. Instrumented runs crossed one frame apart and differed in submission order. These runs support route discovery only. They cannot establish image tolerances.
- **Decisions.** Reuse reviewed CPU-side work by source revision and validate it here. Keep Vulkan submission and presentation independent. Read the [mutex rules](VULKAN_REAL_LEVELS_PLAN.md#t3-test-mutex) before any test. Use a fresh independent Neon Medium review after all four milestones of each phase.
- **Verification scope.** PowerShell snippets parsed successfully. Document targets and anchors resolved locally. Chart validation and the dashboard dry run passed with 19 phases and unchanged scores. No engine build, game, GPU run, worker dispatch or DX12 code import for this checkpoint.
- **Resume.** Follow the [start check](VULKAN_NATIVE_HANDOFF.md#start-check). Once DX12 N3 is reviewed and Vulkan work is requested, pin the accepted revision and start Vulkan N0.1 by reconciling the R4 input manifest with the private Vulkan install. Record mismatches before rebuilding or testing.

## 13 December 2026 · Before N0 · Research tracking reopened

**GPT-6.3 Astra (Codex, high reasoning)** · Base `76b8ecba8`. Native **0/36**, follow-up **0/8**, research **27/32**. This changes tracking only. [Offline publisher tests](VULKAN_CHECKPOINT.md) verified independent scores and evidence checks. No build, import, game, GPU test or phase review.

The owner reopened the [five research checks](VULKAN_REAL_LEVELS_PLAN.md#research-evidence) on this branch. Check them during delivery and preserve the original snapshot. The DX12 start condition is unchanged. Follow the [start check](VULKAN_NATIVE_HANDOFF.md#start-check). After accepted DX12 N3, pin the tested revision and begin N0.1 with the R4 input comparison.
