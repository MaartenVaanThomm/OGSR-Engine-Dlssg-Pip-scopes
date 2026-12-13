# Vulkan research contributors

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

| Phase | Model | Work |
| --- | --- | --- |
| 0 | GPT-6.3 Astra, medium | Plan, integration, D: isolation and content validation, tracker and publication |
| 0 | GPT-6.1 Terra, low | Independent CPU fixture audit and comparison contract in separate sessions |
| 1B preparation | GPT-6.1 Terra, medium | Offline shader sweep and exception classification |
| 1A | GPT-6.1 Terra, low | Independent timing and view coverage audits in separate sessions |
| 1A | GPT-6.3 Astra, medium | Reconstructed seven ordered and legacy ledgers, selected stationary workload and published checkpoint |
| 1B | GPT-6.1 Terra, medium | Indexed Vulkan fixture, shaders and build target |
| 1B | GPT-6.3 Astra, medium | Build integration, validation through device teardown and locked depth, WARP and indexed tests |

The shared tracker, capture and test infrastructure comes from [DX12 research](../CONTRIBUTORS.md) at 712683f1d. The Vulkan branch retains the original author credits.

## Task outcomes through 1ed11743a

Two waves of three Codex workers ran alongside the lead. Each row describes one assignment or an integration step. Test counts measure the software or evidence examined. They cannot establish a model success rate. There was no randomized comparison between models.

| Role and model | Delivered and verified | Follow-up and limits |
| --- | --- | --- |
| CPU audit · GPT-6.1 Terra low | [Three existing suites](CPU_TESTS.md) passed, including corrupt inputs and history cases. The lead reran them with Vulkan disabled. | Reused existing cases. No new GPU coverage was assigned. |
| Contract author · GPT-6.1 Terra low | [Expected pixels, thresholds, negative controls and provenance](CONTRACT.md) recorded before new GPU results. | Specification accepted. Fault detection and manifest production require implementation. |
| Shader investigator · GPT-6.1 Terra medium | [Historical sweep](SHADERS.md) reproduced 323 validated modules from 332 FXC successes. Lead reused the output in the locked depth test. | Nine FXC-only cases remain. Fixed defines cannot establish live shader coverage. |
| Timing auditor · GPT-6.1 Terra low | [32 launch records and 96 file digests](TIMING.md) checked. Reproduced the five-block clean range. | Explicitly distinguished manifest claims from rehashed evidence. The lead separately checked local inputs. |
| Coverage auditor · GPT-6.1 Terra low | [View and caster reconciliation](COVERAGE.md), first frozen archive digest and three exporter tests. | Proposed a family. The lead verified seven additional launch ledgers before accepting the stationary scope. Motion remains open. |
| Backend implementer · GPT-6.1 Terra medium | [Indexed Vulkan fixture](../../../tools/renderer_research/nativevk/) compiled. Integrated result passed eight repetitions under synchronization validation. | Partial delivery. The worker disclosed serialized submissions and missing faults. Lead formatted the code and moved the error check past teardown. Direct comparison and retirement stress remain open. |
| Lead · GPT-6.3 Astra medium | Integrated both waves, found three content mismatches, reconciled seven ledgers, ran locked controls and verified both dashboards. [Checkpoint](../../VULKAN_CHECKPOINT.md). | The initial content copy required correction. The first fixture run establishes only a positive path. Independent external review is pending. |

## Phase 1B completion · 12 December 2026

Two parallel Codex assignments shared a 14-file format agreed before the work. Both were accepted on first integration at c83386656. No worker ran graphics tests. Elapsed worker time and cost were unavailable.

| Model and role | Result and verification | Limits and corrections |
| --- | --- | --- |
| gpt-6.1-terra low · WARP export | Reference11 argument handling and shared dump writer compiled and produced all 14 files. | Lead built and exercised the code. No worker build claim. |
| gpt-6.1-terra low · offline comparator | Four CPU cases passed independently and under CTest. The paired run returned zero mismatches. | Lead registered the suite and independently checked concatenated hashes. |
| gpt-6.3-astra medium · Vulkan implementation and integration | Submission slots, rotated backing storage, shared export, translated probe, fault controls and locked validation. [Evidence](STANDALONE.md#phase-1b-paired-run). | Reworked the grouped runner at 48c7fdbc7 after the lock rule changed. The original waiter was cancelled before it ran. Lifetime guards detect host misuse before Vulkan writes. |

### How to extend this record

For each substantial task record the phase, date, exact model ID and effort when available, provider, role, assigned scope, delivered revision, test commands or evidence, first acceptance result, retries, corrections by others and remaining risk. Record reviewer findings separately from author work and credit the person or model that verified the fix. Preserve unsuccessful tasks, unavailable providers and abandoned approaches.

Record elapsed implementation, integration, waiting and verification time separately when observed. Parallel work overlaps. Sum neither worker durations nor GPU lock waits into claimed wall-clock savings. Attribute tokens and spend only from task-level records with an identifiable pricing basis. Per-task cost, token totals, duration and first-attempt acceptance for the first two waves are unknown. Account-wide usage cannot fill those gaps.

## Review follow-up · 12 December 2026

Antigravity gemini-4-neon-medium identified four [review items](REVIEWS.md#findings-log). The strongest finding exposed controls that only mutated results. The exact pass-reorder counterexample was less certain because the old unpacker used submission slots. GPT-6.3 Astra medium accepted the coverage gap, fixed the implementation at 59f1942cd and reran all tests in the paired runner. The first corrected run passed. A second run added a specific last-reader assertion. No measured task-level cost or independent second review.

## Phase 2 · Historical reference · 12 December 2026

| Codex model | Assignment and result | Integration and limits |
| --- | --- | --- |
| gpt-6.1-terra medium | DXBC checker at c925eb3e4 accepted the real capture and rejected seven injected faults on first delivery. | Lead wired CMake, formatted and independently reran all eight paths with diagnostic checks. Bounds alone cannot prove translated layout. |
| gpt-6.1-terra low | [Source audit](PROVENANCE_AUDIT.md) at c925eb3e4 found the wrapper selection shortcut and cache evidence gap. Accepted as offline guidance. | Hardware identity sharing was considered possible and remains unmeasured. No runtime tests assigned. |
| gpt-6.3-astra medium | Integrated cd3c4f40f at 7443098cb, verified CPU and detached controls, implemented digest and transcript gates at c925eb3e4. | First fault invocation exited 2 because PowerShell splatted a scalar string. Forced array construction and reran all four cases. Added a missing string header after the digest build failed. No source attribution credit. |

## Phase 2 · Paired captures · 12 December 2026

| Codex model | Assignment and result | Integration and limits |
| --- | --- | --- |
| gpt-6.1-terra medium | Implemented immediate-context wrapper tracking and raw/reset invalidation at 8c79f88a7. Both live selections and the forced shared-pointer CPU test passed. | The worker correctly identified the direct-context limitation. Lead added the compiler registry and hardware and DXBC checks. No independent hardware test by worker. |
| gpt-6.1-terra medium | Wrote the cold and warm launcher at 8c79f88a7. Both runs completed on first launch. | Lead added the opt-in flag, historical input checks and disk reserve, used hidden launch, moved log analysis outside the mutex and required the sidecar. Worker tested parsing only. |
| gpt-6.3-astra medium | Implemented source and compiler tracing, registry, manifest verifier, alias and fault controls, detached replay gate, Release build and all runtime tests. | The first build needed the documented LuaJIT environment fix. The standalone proof test exposed an implicit string include. Three suites first built in a separate CPU tree needed building in the standalone tree before the combined nine-suite pass. |

These assignments ran in parallel with build preparation. They removed two disjoint implementation tasks from the lead's path. No controlled single-worker timing or per-task spend is available.

## Phase 3.1 · a4addbb7d

Two parallel Codex gpt-6.1-terra medium workers ran offline. One translated both stages and identified the nonuniform register remap. The original reflection metadata passed SPIR-V validation but failed device validation. The lead removed the optional flag and pinned the runtime hashes. The other supplied checked fixed state and CPU tests. Cold passed in scratch and both passed after integration. Neither worker used the GPU.

Codex gpt-6.3-astra medium integrated the replay, shared device setup and DX12 transfer helpers, implemented both cross-API probes, ran all hardware tests and generated the ledger. The first stream-output build needed an explicit string include. Stream output identified a reproducible vertex fix and the sampler control separated the largest remaining error. Exact parity is unresolved. No measured model speedup or cost comparison.

## Phase 3.1 · Motion and sampler probes

GPT-6.1 Terra medium (Codex) supplied four validated PS arithmetic variants and their offline analysis while GPT-6.3 Astra medium (Codex) investigated sampler state. One of four variants eliminated the motion discrepancy on both captures, confirmed by pinned repeats. The lead implemented the paired HLSL probes, D3D11 archive controls and regression checks and ran all graphics processes under the shared lock. An initial edit left the old linear control active for every requested sampler mode. The lead discarded that sweep, corrected the dispatch and added a descriptor transcript check before rerunning it. No time or cost comparison was measured.

## Phase 3.1 completion · 183f8e471

GPT-6.3 Astra medium (Codex) implemented the mip colors, gradient grid, arithmetic variants, strict launcher and evidence audit. The first grid shader omitted the captured position register packing and was rejected by the D3D11 debug layer. The corrected probe isolated the mip transition and the ordered vertex basis removed the last normal errors. The earlier Terra motion, fixed-state and shader work remained in the passing path. Five exact runs and three skip controls support the result. No independent review of this milestone or controlled model cost comparison yet.

## Phase 3.2 linked reference

GPT-6.3 Astra medium (Codex) merged the published DX12 probes and reference replay, added GS provenance, extended reflection, verified the translation and ran the [private pair](LINKED.md). The first runner incorrectly assumed deterministic stderr ordering. A second series verified the numerical transcripts and both controls after the parser fix. No new reviewer participated in this integration. The independent outside review is required at the Phase 3 boundary.

## Phase 3.2 linked replay

Claude Sonnet 5.5 medium handled the archive inventory, semantic mapping, index bounds, sampler, blend and attachment checks. Both CPU draw pairs passed. It identified the unsupported linear min/mag with point mip filter before the first run. Claude Haiku 5.5 medium delivered the NumPy comparator and 12 passing synthetic tests. GPT-6.3 Astra medium (Codex) extended it to verify interleaved D3D11 dumps, added a thirteenth test, integrated the Vulkan pipeline and ran the controls. Both workers stayed offline. Their work was complementary, so no relative speed or quality ranking follows. No independent review is claimed for implementation work.

The lead initially missed the shader demotion feature. Validation identified it before accepting any evidence. The first poison gate only checked for a strict failure, which the baseline already produced. The offline ledger and revised runner require a different lens hash and a stable producer readback. Record these checks in future experiments.

Claude Sonnet 5.5 medium traced the deferred shadow recording path and identified the immediate-only freeze and proof constraints in the [shadow audit](SHADOW_AUDIT.md). GPT-6.3 Astra medium verified the archived D3D11 twin evidence, identified deferred snapshots as an alternative to rerouting the cascade, and tested the published DX12 lens precision overlay. Both Vulkan runs still failed. The audit was offline and its capture proposals remain untested.

For [sun0](SUN.md), two Claude Sonnet 5.5 medium workers delivered per-context shader selection with CPU proof cases, and state-manager accessors. GPT-6.3 Astra integrated both, replaced the proposed deferred viewport query with recording at the setter, and built the capture, proof, Vulkan and replay checks. The first incomplete link lacked the capture implementation. A later one-line D3D11 transcript exposed PowerShell scalar matching in the harness. A corrected repeat verified all cases. These are engineering observations, with no comparative worker timing claim.

### Visibility reference and Phase 3 test preparation

Claude Sonnet 5.5 prepared the DX12 visibility imports and five CPU cases, the moving launcher and the lifetime harness in parallel. GPT-6.3 Astra reproduced the masks, ran the C++ geometry test, integrated the light capture switch, separated the PowerShell ordinal parameter from the capture sentinel and fixed a broken C++ format string before the Release build passed. The setup documents describe procedures. Runtime acceptance is tracked separately.

### GPU visibility

Claude Sonnet 5.5 built the compute, compaction, box raster and CPU tests. All five CPU controls passed. GPT-6.3 Astra added the direct baseline and counted single draw, fixed premature debug messenger destruction found during testing, ran both locked processes and validated the failures. The CPU build alone missed both the submission distinction and the lifetime bug.

### Phase 3 boundary

Claude Sonnet 5.5 implemented matched lens probes, D3D11 diagnostic output, the moving launcher and the lighting path. GPT-6.3 Astra implemented the Vulkan lens diagnostics, extra grain probes, PiP specialization, validation and ledgers. The lighting code built and ran on its first live trial, exposing small reproducible failures. The moving verifier needed two PowerShell serialization fixes before live verification. All eight moving captures then passed detached replay. These are task outcomes without a controlled model comparison.

### Phases 4 and 4B

Claude Sonnet 5.5 added the edge cases and three compaction controls. GPT-6.3 Astra replaced a conflicting-write control before running the tests. Claude Opus 5.5 medium identified the missing GPU cardinality tests and timing confounds in independent review. Sonnet also mapped the GA integration gaps, wrote the standalone presenter and yard mesh pipeline. Astra integrated both paths into OGSR, fixed teardown, revised focus checks, added readback and comparison and ran the locked tests. The DX12 authors supplied the shared yard. The original source byline is retained.

### Decision and closeout

GPT-6.3 Astra medium integrated the final controls and audit. Antigravity Gemini 4 Neon medium challenged the runnable path at 05226e21b. Antigravity Claude Opus 5.5 medium independently challenged the decision at 422b8e3fd. [Review dispositions](REVIEWS.md) and the [retrospective](RETROSPECTIVE.md#ai-work-and-supervision) separate the contributors, observed failures, fixes and limits of model comparisons.

### Native Cordon planning · 13 December 2026

GPT-6.3 Astra (Codex, high) wrote the [real-level plan](../../VULKAN_REAL_LEVELS_PLAN.md) and [native checklist](../../VULKAN_NATIVE_PROGRESS.md), adapted the DX12 tracker at `20bf821d9` and separated the native and archived research revisions on the Vulkan site. No gameplay checks were awarded.

### Research tracker reopening · 13 December 2026

GPT-6.3 Astra (Codex, high) mapped five open checks to native test opportunities, linked the original snapshot, updated the publisher and tested independent scoring and evidence links. No renderer changes or new milestone credit.
