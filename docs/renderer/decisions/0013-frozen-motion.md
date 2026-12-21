# 0013 · Separate geometry coverage from motion precision

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Phase 3

## Decision

Use the original R4 attachments before and after each selected draw as the oracle.
Only initialise GPU outputs from the before image. Recreate every resource on a new
device after the game exits. Keep the two archives separate. The main opaque draw
writes G-buffer geometry. The lighting draw consumes its own captured position,
colour, accumulator and two environment inputs. This tests the real shader and
state at each boundary without claiming that the first draw produced a complete
input to the second.

## Why motion needs a separate result

R4 writes [current minus previous projected position](../../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/shared/common.h)
to a two-component binary16 buffer. A change of one subnormal step changes a
byte comparison even when the resulting displacement is far smaller than a
pixel. In the [exploratory sample](../phases/PHASE_3.md#stationary-opaque-capture),
the largest difference was one such step. The mismatch count alone cannot
distinguish that case from a stale matrix.

Keep exact comparison as the default. The separate stationary experiment uses
the [predeclared rule](../phases/PHASE_3.md#stationary-velocity-policy-for-new-captures).
A finite error of 1/256 pixel is an engineering limit for this test. It is not
a perceptual threshold. Never cancel opposite signs or average away an outlier.
Use a maximum per component, report both RMS values, and check faults against
the same policy. If a deliberately wrong matrix passes, the test lacks
discriminating power. If the geometry changes, reject it independently.

## Remaining work

Capturing the first static submission says nothing about the order or coverage
of later static and dynamic draws. Moving frames require explicit history
continuity, and the PiP G-buffer lacks the main velocity attachment. Keep
those tests independent. A production path also needs reuse across passes,
frame retirement, memory bounds and a separate timing protocol. Per-draw
readbacks and repeated uploads would invalidate performance conclusions.
