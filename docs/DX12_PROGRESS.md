# DX12 research progress

**GPT-6.1 Terra and GPT-6.3 Astra (Codex)** · Updated 12 December 2026

**Phase 1A is waiting for PiP baseline acceptance.** The standalone DX12 renderer passes the synthetic tests. There is no playable DX12 game build yet.

Once the PiP owner confirms availability, reserve the game and GPU, pin the harness and run the [stationary D3D11 A/A control](DX12_CHECKPOINT.md#resume) to measure repeatability.

| Phase | Status and checked evidence |
| --- | --- |
| 0 — experiment | Synthetic fixture and validation complete for this profile: [offline checkpoint](DX12_CHECKPOINT.md#offline-checkpoint-at-8f8c900e8), [reviewed replay](DX12_CHECKPOINT.md#reviewed-synthetic-replay-at-ed0bb7bf3). |
| 1A — measurement | Historical trace coverage audited; new capture and critical-path attribution remain: [coverage](DX12_CHECKPOINT.md#phase-1a-historical-coverage), [measurement guide](renderer/PHASE_1A.md). |
| 1B — standalone | Synthetic D3D11/D3D12 replay and shader probe checked; real-scene evidence and the 1A gate remain: [fault coverage](DX12_CHECKPOINT.md#fault-coverage-and-documentation-at-59a028d0d-and-11e3f8498), [offline tool review](DX12_CHECKPOINT.md#offline-tool-review). |
| 2 — D3D11 control | Not started; requires real captures and qualified A/A: [plan](DX12_RESEARCH_PLAN.md#2-establish-the-d3d11-control). |
| 3 — DX12 equivalent replay | Real-scene parity not established: [plan](DX12_RESEARCH_PLAN.md#3-replay-equivalent-work-on-dx12). |
| 4 — GPU-driven design | Not started: [plan](DX12_RESEARCH_PLAN.md#4-test-the-gpu-driven-design). |
| 4B — in-engine trial | Optional; gated on prior evidence: [plan](DX12_RESEARCH_PLAN.md#4b-optional-in-engine-trial). |
| 5 — production decision | Open; requires equivalent workloads and representative hardware: [plan](DX12_RESEARCH_PLAN.md#5-decide-whether-to-fund-production). |

**Test scope:** D3D11 and D3D12 WARP passed synthetic replay with debug layers; D3D12 also passed on an RTX 3090 (driver 617.42), including 512 repetitions and fault controls. The reviewed offline build passed 22 serial CTests; see [hardware evidence](DX12_CHECKPOINT.md#d3d12-hardware-replay-at-698bd4cc9) and [tool review](DX12_CHECKPOINT.md#offline-tool-review). These are synthetic checks, not game runs, D3D11 hardware parity or performance results.

[Detailed checkpoint](DX12_CHECKPOINT.md) · [Checkpoint history](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commits/dx12-research/docs/DX12_CHECKPOINT.md) · [Execution plan](DX12_RESEARCH_PLAN.md)
