# Phase 3 fix round 9 (from re-check 8, gpt-6.2-sol): two radius fixes

Read `docs/optimization/briefs/P3_FIX8.md` and `P3_RECHECK8.md`. Base: round 8 commit (HEAD). Only worker in the checkout. 96 tests pass at the start; keep `tests\run_tests.cmd` green. Verify each finding before changing code. **Do not launch the game or run the bench (GPU reserved).** Small, targeted change; no refactors.

## K1. Bind-space radius compared with a HUD-world radius

`SkeletonX.cpp:1210`, `:2125`: `gsE`, `gsD` and `passR` are in bind space but are compared with / added to HUD-world quantities (radius, eyecup center offset). A bone scale above 1 (also along the lens normal) puts drawn glass outside the sphere. Fix: convert the complete mesh radius to HUD-world units using an upper bound on the bone transform's maximum stretch (e.g. the largest column length of the 3x3 part, or the Frobenius norm as a safe bound), then add the center offset. Non-finite or degenerate transform -> formula.

## K2. Expanded bound omits passthrough triangles

`SkeletonX.cpp:819`, `:869`, `:2138`, `pip_dlssg_math.h:562`: a non-body triangle with a near-zero UV determinant is passed through unchanged by the GS even at `K > 1.001`, but contributes only to `passR`. Fix: expanded radius = `max(passR, gsE + S * gsD)`, then the eyecup center offset on top. Track whether `passR` covered the complete index stream; an early traversal failure -> invalid fit (formula) at every scale.

## Tests, build, report

Tests for both (scaled transform widens the radius; passthrough triangle bounds the expanded radius; incomplete traversal -> invalid). Release `-t:Rebuild`, Tracy `-t:Rebuild` (`CONFIGURATION_GA=ReleaseTracyProfiler`), copy to `bin_x64\xrEngine.pipopt.exe`; logs in `%TEMP%`. No commit. Report: done / not done per item, files, test count. Do not end your turn before the report is written.
