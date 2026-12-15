# Phase 3 fix round 8 (from re-check 7, gpt-6.2-sol)

Read `docs/optimization/briefs/COMMON.md`, `P3_FIX7.md`, `P3_RECHECK7.md` and the round 6-7 entries in `docs/optimization/CHECKPOINT.md`. Base: round 7 commit (HEAD). You are the only worker in the checkout. Release + Tracy builds and 91 tests pass at the start; keep `tests\run_tests.cmd` green. Verify each finding before changing code.

**The GPU is reserved by the user: do not launch the game or run the bench.** Code, tests and builds only.

Rule: when a bound cannot be proven, use the formula path for that frame. Never shrink the tight rect to make a case pass.

## J1. Bug: eyecup center vs `gsE`, and flat-ring projection

`SkeletonX.cpp:2095`: the eyecup override moves the disc center to the calibration center but reuses `gsE`, measured from the generic fit center. Fix: recompute the expanded extent around the calibration center, or add the center distance to the radius. `r2_R_calculate.cpp:500`: the projection uses a flat ring although `gsE + S*gsD` bounds a 3D radius; an expanded vertex nearer the camera can project outside the ring. Fix: project a conservative 3D envelope (e.g. the bounding sphere / box corners of the expanded radius, near side included); if it crosses the near plane -> formula (`NearPlane` reason). Test the envelope math in `pip_dlssg_math.h`.

## J2. Risk: one bad triangle rejects the whole fit

`SkeletonX.cpp:846`, `:1085`: a single triangle with center weight > 4 rejects the whole cached fit, even if it only draws opaque rim (which returns before the PiP read; cite the PS line), and the rejection also applies at `K <= 1.001` where the GS passes vertices through. Fix: skip triangles that cannot reach the PiP-sampling branch if that can be decided per triangle from data the CPU has (otherwise keep them, conservatively); cache the passthrough bound and the expanded bound separately so `K <= 1.001` uses the passthrough one. Log the fit result (accepted / rejected, which triangle class) once per fit so the bench can confirm the GA PSO is accepted.

## J3. Risk: clamp rect published before the scope target is written

`r2_R_calculate.cpp:758`, `r4_R_render.cpp:285`: the rect is published before `Render()`, and readiness is set unconditionally afterwards. Fix: publish the rect and readiness only after the scope target has actually been written this frame (after the copy / direct combine that feeds the lens); any early return in between leaves the sentinel (clamp off) and PiP not ready.

## J4. H4 (one-frame visibility lag): no change

Stays on the human A/B list. Do not work on it.

## Build and report

Release `-t:Rebuild`, Tracy `-t:Rebuild` (`CONFIGURATION_GA=ReleaseTracyProfiler`), copy to `bin_x64\xrEngine.pipopt.exe`; logs in `%TEMP%`. Update `.github/PIP_DLSSG.md` only if a documented effect changes. No commit, no game launch. Report per item (J1-J3): done / not done (why), files, tests (count), new A/B risks, and what the bench must check. Do not end your turn before the report is written.
