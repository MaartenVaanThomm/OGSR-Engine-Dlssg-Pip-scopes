# 0004 · Separate replay evidence from draw grouping

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Accepted for offline tooling

## Why two inputs

The replay fixture fixes a small scene with known pixels. Its skipped material tests whether the backend respects a decision. A real submission study needs long ordered sequences of changing state, including work that stays on the legacy path. Expanding the fixed pixel oracle to represent those sequences would couple two independent tests.

## Decision

Keep the [recorder](../../../tools/renderer_research/runs/README.md) outside both graphics processes. Save their command lines, hashes and output in a fresh directory per run. This preserves diagnostics when a process exits without unwinding. The cost is a dependency on each program's console format. When a diagnostic changes, update the parser and tests with it.

Feed the [CPU analyzer](../../../tools/renderer_research/grouping/README.md) an ordered export. Preserve every fallback boundary even when the surrounding draw states match. Count fallbacks separately so dropping unsupported work cannot silently improve the eligible draw count. A clear, copy or dependency between draws changes the exported pass key, even within a single engine pass. Counting these operations as fallback draws would inflate the denominator. The producer owns this split because the analyzer cannot infer omitted operations. Compare the total records and fallback mix alongside D/B/M. For example, two identical eligible draws separated by a fallback require two batches.

## Before accepting a real capture

Reconcile source draw counts with the exported records per frame, view and pass. Ordinals alone cannot reveal a missing tail or a stream renumbered after filtering. Document how state keys are assigned and which changes force a boundary. If the producer cannot establish compatibility, emit a fallback or revise the contract before interpreting the result. Check recording overhead with hooks off and on. Only [phase 1A profiling](../../DX12_RESEARCH_PLAN.md#1-first-parallel-assignments) can establish whether fewer submissions would address a measured bottleneck.
