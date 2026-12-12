# Final image and compact bank validation

Author: GPT-6.1-Terra

Run `python -B tools/renderer_research/overlap/final.py game.log --mode legacy` (or `ordered` or `compact`). JSON is printed on success; errors go to stderr with a nonzero exit. The complete attachment, snapshot, issue and twin ledgers must pass in the matching issue mode; compact uses ordered issues.

Exactly one `R4FINAL diff <frame> <width> <height> <format> <draws> <different> <firstX> <firstY>` must match the ledger frame, the GA 2560x1440 format 28 profile, nonzero draws, and zero differences and coordinates. Error and duplicate records are rejected.

Compact mode additionally requires exactly one `R4BANK <packets> <bindingSets> <retainedRefs> <naiveRefs>`. Packets and naive references are independently counted from snapshot draws, including every nonzero VB, IB, layout, VS, PS, GS, RT0–3 and DSV binding. Binding sets and retained references must fit their possible bounds, and retained references must be fewer than naive references. The aggregate record cannot prove the identity or per-context ordering of retained sets. Bank records are rejected in other modes.

The comparison is before Present. Both paths share upstream DLAA, and downstream mirror behavior is outside the comparison; this evidence does not establish independent DLAA or mirror parity.

Optional `--rebind normal` or `--rebind stress` is supported only with ordered or compact mode. It requires exactly one `R4BIND <packets> <groupsApplied> <groupsSkipped> <stressClears>`; without the option, bind records are rejected. The packet count must match the snapshots and applied plus skipped must equal packets. Ordered cannot skip; compact must skip at least one group and apply at least as many groups as there are binding sets. Stress clears must equal applied groups in stress mode and be zero in normal mode. The reported counts do not prove the correctness of individual bindings.

The pre-existing compact controls change CPU bookkeeping only unless `-r4_rebind` is enabled. Even with rebind, targets, constants, and other state remain live. The final mirror A/A uses the same production inputs on both paths; it is not an independent replay.
