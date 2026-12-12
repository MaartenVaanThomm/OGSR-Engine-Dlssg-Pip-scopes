# Independent review record

**Author — GPT-6.3 Astra (Codex, medium)** · 12 December 2026

At 1ed11743a the Vulkan branch has received lead integration checks and worker audits. No external model has reviewed it. Earlier DX12 reviews apply to the revisions they inspected. See the [contributor record](CONTRIBUTORS.md) for implemented work.

## Review points

The project owner authorized agy Neon, Opus and Muse Wonder for independent reviews after major phases. These are candidate reviewers. Record the exact provider, executed model ID and effort from the actual run. Check availability, limits and current routing rules before dispatch. Choose independent expertise for the risk at hand. A repeated opinion on the same brief has less value than a separate reproduction or a concrete challenge to a decision.

| After | Review question | Requested evidence |
| --- | --- | --- |
| 1B, including 0 and 1A | Can the fixture pass with a wrong draw, view, history or reused allocation? Is the stationary scope defensible? | Oracle independence, negative controls, raw comparison, retirement and launch identities |
| 2 | Can an incorrect shader or resource silently match a draw? | Cache hit and miss records, hash collisions, issue order, detached D3D11 reference and corrupt cases |
| 3 | Can matching intermediate images conceal divergent final output? | Tolerance provenance, first divergent pixel, independent movement and history, caster and lighting controls |
| 4 | Does work reduction preserve the chosen workload? | Ordered selection, visibility extremes, fallback accounting, density sweeps and CPU/GPU timing separation |
| 4B | Can a user run, resize, recover and exit safely? | Complete scene inventory, device lifetime, fallback, presentation, paired clean measurements and hardware gaps |
| 5 | Is the recommendation supported even under a competing explanation? | Fresh Codex review required by the plan, optional external challenge, production estimate and retrospective |

## Procedure and findings

Give each reviewer the pinned base and head, the original question, acceptance criteria, [architecture](ARCHITECTURE.md), [decisions](DECISIONS.md), evidence and known gaps. Ask for the strongest counterexample, file and line or evidence row, impact, confidence and a minimal falsifying test. Keep initial opinions independent. Reviewers work read-only by default. Share only relevant project material, never raw game content, credentials, private transcripts or local caches. The lead owns locked runs and supplies sanitized results.

Append a dated entry for each review, including a clean review or an unavailable reviewer. Give findings stable IDs. Record the model and role, scope, tested SHA, severity, claim, reproduction, disposition with rationale, fix SHA, independent recheck and residual uncertainty. Separate confirmed defects from scope requests. Escalate proposed changes to intended behavior to the owner. Reopen affected milestones if a finding invalidates evidence. Record disagreements and their resolution even when no code changes.

## Findings log

12 December 2026 · Requested a read-only review from Antigravity gemini-4-neon at medium thought level, base 712683f1d through 48c7fdbc7. Scope covers the stationary workload and standalone gate, including false positives in draw, order, history and lifetime controls. Pending at checkpoint preparation. No review credit has been awarded.
