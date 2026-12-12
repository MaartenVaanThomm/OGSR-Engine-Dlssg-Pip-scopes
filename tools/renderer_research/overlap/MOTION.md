# Two-frame motion capture verification

Author: GPT-6.1-Terra

Run `python -B tools/renderer_research/overlap/motion.py game.log base.bin`.
It reads `base.bin.0.pip`, `base.bin.0.main`, `base.bin.1.pip`, and
`base.bin.1.main`, in that order. The log must contain `R4MOTION begin N`,
the first frame's PiP and main static freezes, its complete R4DRAW and R4CAST
ledgers, the second frame's PiP and main freezes, `R4MOTION end N+1`, and
the second frame's complete R4DRAW and R4CAST ledgers, in that order.

Each freeze is validated against its archive and the corresponding legacy
ledger using `freeze` and `selection`. All four must select the same ordinal
and geometry arguments (base, start, count), with an unchanged world matrix.
The view matrix must change between frames for each view. Matrix comparisons
use finite floating-point values, so positive and negative zero compare equal.

The JSON reports whether each second-frame Wold and Vold matches the previous
frame's corresponding view, and whether Pold matches the previous PiP and main
projections separately. These are observations, not pass conditions: the engine
uses shared projection history, and current projection jitter cannot be assumed
to reproduce the previous frame. Matching ordinal and draw arguments do not
prove persistent object identity or identical vertex/index buffer contents.
Archive validation checks the header and draw identity, not payload integrity
or replay correctness. This tool performs no GPU or image validation.
