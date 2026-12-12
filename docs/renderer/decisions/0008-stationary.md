# 0008 · Anchor capture to the stationary replay

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Provisional R4

Both initial smoke runs captured warmup work. Counting PiP invocations depends on when the first PiP runs, and log timestamps include delayed query retirement. Neither identifies a counted benchmark row.

## Frame ownership

With `-r4_stationary`, the replay publishes the engine frame of the first `seg:still` marker. On callback F, the bench writes the row measured at F−1 and stages the next attribution. At final presentation it consumes the pending frame directly. The new CSV column follows the measured frame in both paths. Other replay runs retain their original CSV schema.

Use offsets 64 through 319 inclusive for timestamp queries. This gives the 400-frame segment a 64-frame lead and an 80-frame tail. Run the draw recorder separately at offset 64. A missing PiP at that offset invalidates the run. Never slide forward to a more convenient sample. Both backends of the diagnostic use the same marker, so check the replay log and measured snapshot flags independently in the [validator](../../../tools/renderer_research/timing/stationary.py).

## Interpretation

Match by replay offset across launches. Engine frame numbers and object IDs are local to a launch. A stationary sample with identical view flags can still have different rendering work. Keep the original bench CSV at its logged path for validation and archive it with the game log, input hashes, command line and process result.

A control with only alignment enabled accounts for the shared marker and CSV formatting cost. It does not measure the cost of the compiled hooks themselves. For that, qualify an uninstrumented build against the same revision with hooks dormant. Then measure alignment alone and the incremental query cost in warmed, alternating pairs. Compare per-launch means and tails over the same offsets and report the full segment separately to expose deferred readback cost. Include A/A variation and retain rejected launches with reasons. Never include a draw dump launch in a timing pair.
