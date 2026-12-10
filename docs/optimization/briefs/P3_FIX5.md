# Phase 3 fix round 5 (from review 4, gpt-6.2-sol)

Read `docs/optimization/briefs/COMMON.md`, `P3_01_lens_bounds.md`, `P3_FIX3.md`, `P3_FIX4.md` (round 4, committed as `99a546fc0`; its diff is the base: `git show 99a546fc0`). You are the only worker in the checkout. Release + Tracy builds and 80 tests pass at the start; keep `tests\run_tests.cmd` green. Verify each finding before changing code. Shaders are in `Game/Resources_SoC_1.0006/gamedata/shaders/r3/`.

Rule for every fix: when a bound cannot be proven, fall back to the formula path for that frame. Never shrink the tight rect to make a case pass.

## G1. Bug: an eyecup registration discards the other lenses

`SkeletonX.cpp:1838`: a fresh eyecup registration returns its single disc before the generic set and its invalid flag are checked. A PSO/SUSAT HUD with a second PiP-sampling mesh goes tight without that mesh, and the "more than 4 meshes -> formula" fallback is bypassed. Fix: check freshness and validity of the whole set first; use the eyecup calibration only for the matching visual, inside the union; overflow or any invalid entry -> no disc.

## G2. Bug: screen-UV clamp before the res-scale mapping clips valid samples

`pip_dlssg_math.h:206`: the padded bounds are clamped to screen UV `[0,1]` before `resScale` is applied. At `rs = 0.35` a visible lens fragment at `u = 0.995` maps to RT `u = 0.67325`, a blur tap reaches `0.68225`, past the scissor edge `0.675`; Specter offsets can cross the same edge. Fix: clip the visible aperture in screen space, map to RT UV, then expand by the shader read footprint (blur taps `3dss_reticle.ps:114`, Specter offset `:824`, any other offset you find in the reticle shaders), then clamp to the RT; derive the cull bounds from that result. Add a test with the `rs = 0.35`, `u = 0.995` case.

## G3. Risk: the 0.5 x K radius assumes a planar, rigid lens mesh

`SkeletonX.cpp:930`: the generic GS (`3dss_reticle.gs:43`) scales each triangle around its own UV-derived center; a UV-degenerate triangle passes through at its original positions; the PS may use chromatic offsets (`3dss_reticle.ps:569`, `:893`). A nonplanar outlier, mixed bone weights or a degenerate triangle can put PiP-sampling fragments outside the CPU disc even with a small mesh-wide RMS. Fix: at fit time, validate the worst per-triangle residual (not RMS only) and that the mesh is rigid (single bone or all weights on bones that move together); if the footprint cannot be bounded, mark that mesh invalid (-> formula). Include the chromatic offset in the read footprint of G2 if it samples outside the disc.

## G4. Risk: the history tracks only the union's mean center

`r2_R_calculate.cpp:474`: a visibility-only change can expose another lens with unchanged bone matrices; opposite changes in two discs can leave the mean unchanged; a hidden disc can widen the rect for a frame. Fix: before going tight, require the same weapon and the same active lens set as the previous registration (e.g. a set signature: visual pointers + count) and compare per-disc projected extents frame to frame, not only the mean center. Any change -> formula for `kPipHudHoldFrames`. Reminder of the stakes: a rect that is too small exposes old pixels with `combine_direct`, drops sun casters with `sun_frustum`, and narrows the `light_faces` receiver volume.

## G5. Nit: Tracy plots at cvar 0

`Weapon.cpp:2572`: the three new weapon gate plots are sent every local actor update, also unzoomed and with `r_3dss_pip_opt_lens_bounds 0`. Gate them on the cvar (and zoom).

## G6. Nit: tests and reason codes

Split `NoDisc` into distinct reasons (no registration, invalid fit, overflow, set changed) and plot them via `pip_lens_bounds_reason`. Tests: the G2 res-scale edge case, eyecup + generic union (G1), overflow, set-change rejection (G4). The Specter range is `[4,5)` after truncation; padding `(3,4)` too is conservative and fine, but document it.

## Build and bench

Build, bench and plot commands as in `P3_FIX4.md` (build helper path, `run_scope_bench.ps1 -Exe opt`, `tracy-csvexport -u -p`). After the fixes: Release rebuild (`x -t:Rebuild`), then Tracy rebuild (`ReleaseTracyProfiler -t:Rebuild`), copy `bin_x64\xrEngine.exe` to `bin_x64\xrEngine.pipopt.exe`, run the bench once and report the PiP cost (round 4: 1.36 ms), `pip_lens_bounds_fallback` mean and the reason histogram. Restore every `r_3dss_pip_opt_*` in `E:\Gry\OGSR-GA\_appdata_\user_ogsr.ltx` to 1 if you change them.

## Files

`ogsr_engine/Layers/xrRender/SkeletonX.cpp`, `PipEyecup.h`, `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp`, `r4.h`, `ogsr_engine/xrGame/Weapon.cpp`, `pip_dlssg_math.h`, `tests/test_pip_opt_lens_bounds.cpp`, `.github/PIP_DLSSG.md` if a documented effect changes. Shaders: read only. No commit. Report per finding: fixed / not fixed (why), files, bench numbers, new A/B risks, test count.
