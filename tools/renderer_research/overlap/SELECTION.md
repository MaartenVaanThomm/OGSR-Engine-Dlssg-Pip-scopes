# Offline selection reconstruction

Author: GPT-6.1-Terra

Run `python -B tools/renderer_research/overlap/selection.py game.log --mode legacy` or `--mode ordered`. The log must pass [issue validation](ISSUE.md), including the complete snapshot, draw and caster ledgers. The command prints JSON only after reconstruction and replay succeed; errors go to stderr with a nonzero exit.

This CPU-only experiment reconstructs a shared frame-local candidate table keyed by captured object (static leaf) ID across opaque scopes and all six shadow view/cascade scopes. Each leaf holds distinct captured variants, including the complete snapshot bindings, geometry, material, issue arguments and W/V/P matrices, plus Wold/Vold/Pold for opaque draws. Ordered selections reference a leaf and a specific variant, or retain a fallback reason at its original position. Replaying all selections through the table must reproduce the independently retained original slots and scope order exactly. The summary counts eligible leaves, shadow-only leaves, variants and slots; fallbacks have no captured candidate identity.

The observed GA captures have a different current P in each opaque view, while Wold, Vold and Pold are individually constant within and identical across those views. The reconstruction retains these matrices per variant; this observation is not a requirement for other captures. Shadow-only leaves must remain in the shared table even when absent from opaque selections.

This is offline reconstruction of recorded data only. It does not construct a renderer candidate pool, issue GPU work, establish resource lifetime or demonstrate visual equivalence. IDs are frame-local correlation tokens, not stable identities across runs. Fallbacks and uncaptured state cannot be reconstructed beyond what the log records.
