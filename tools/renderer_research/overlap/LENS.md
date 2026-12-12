# PiP lens capture validation

Author: GPT-6.1 Terra.

Run `python -B tools/renderer_research/overlap/lens.py game.log --scale 1.0` or `--scale 0.65` on a twin capture. `--mode ordered` is the default; use `--mode legacy` for a legacy capture. The log must pass the corresponding [attachment and issue validation](ATTACHMENTS.md). The selected frame must contain exactly one `R4LENS` record. Its frame and render dimensions must match the PiP attachment, its requested scale must match the argument, and its effective scale, rectangle and culling tangents must be valid and finite. The effective scale may be lower than requested when the PiP field of view is capped.

Optionally pass `--trace trace.log` to validate a complete transition trace and compare its selected frame with `R4LENS`: path, scissor flag, dimensions, rectangle and both scales must agree (scales within 0.00001). The trace must include a zoom-in and subsequent zoom-exit.

The JSON result reports the effective and requested scales, bounds path (`tight` or `formula`), scissor flag, render dimensions, rectangle and x/y culling tangents. Formula fallback and disabled scissoring are accepted and reported; tight bounds require scissoring. Errors go to stderr with a nonzero exit and no JSON. These records describe selected bounds, not visual equivalence.
