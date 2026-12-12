# Phase 3 fix round 10: tighter projection envelope (from the round 9 bench)

Read `docs/optimization/briefs/P3_FIX8.md`, `P3_FIX9.md` and the round 8-9 entries in `docs/optimization/CHECKPOINT.md`. Base: round 9 commit (HEAD). Only worker in the checkout. 99 tests pass at the start; keep `tests\run_tests.cmd` green. Small, targeted change; no refactors.

Rule: when a bound cannot be proven, use the formula path for that frame. Never shrink the rect below a proven bound.

## Bench of round 9 (`pip_run_opt_20261210_183254`)

PiP cost 1.81 ms (noise 0.06) vs 1.36 ms in round 6. The tight path still runs (reason Tight 8057 / 8119, fallback 0.0076, PSO fit `unstable 0`), but the mean rect grew from 0.272 x 0.416 to 0.352 x 0.559 (about 1.7x the area).

## L1. Sphere envelope inflates a flat lens

`r2_R_calculate.cpp:506`, `PipLensProjectSphere` (`pip_dlssg_math.h:183`): the drawn glass is bounded by a sphere of radius `s * eMax`, and the corner box adds `±radius * |row_w|` to `w`. The GA PSO lens is planar (fit log: `rms 0.0000, max 0.0000`) and faces the camera, so the depth extent is near zero, yet the envelope divides by `w - radius*|row_w|`.

Fix: replace the sphere with a slab = in-plane disc of radius `s * eMax` (plane spanned by `axisU`, `axisV`) plus an off-plane half-thickness `t` along the lens normal. Use the same corner-box argument (N/w monotonic while w > 0), with per-row support:
`e_row = rDisc * sqrt((row·û)^2 + (row·v̂)^2) + t * |row·n|`, where `û, v̂, n` are an orthonormal basis of the lens plane (from `axisU`/`axisV`; degenerate or non-finite -> formula).
- `t` is computed at fit time in `SkeletonX.cpp` from the data the CPU GS replication already has: the maximum |distance from the lens plane through the disc center| over all PiP-sampling vertices, before and after expansion (passthrough and expanded), plus the eyecup center offset along the normal if the eyecup override moves the center. Convert to HUD-world units with the same `PipStretchBoundGershgorin` stretch as the radius (round 9). Store it on the disc next to `expMul`.
- Near plane: still `w - ew <= kPipLensNearW` -> `NearPlane` (formula).
- Any non-finite value or a missing `t` (old fit, incomplete traversal) -> keep the current sphere envelope or the formula; never a smaller bound.
- Tests in `pip_dlssg_math.h` / `tests/`: a face-on planar disc gives the flat-disc projection (no depth inflation); a tilted disc and a disc with thickness contain sampled 3D points of the slab (random points, all inside the rect); degenerate axes -> false.

Expected effect: the rect returns close to round 6 times the GS expansion factor.

## Build, bench, report

The GPU is free: the bench may run. Release `-t:Rebuild`, Tracy `-t:Rebuild` (`CONFIGURATION_GA=ReleaseTracyProfiler`), copy to `bin_x64\xrEngine.pipopt.exe`; build logs in `%TEMP%`. Bench (about 3 min): `pwsh -NoProfile -File tools/run_scope_bench.ps1 -Install 'E:\Gry\OGSR-GA' -Exe opt -TracyDir "$LOCALAPPDATA\Programs\Tracy-0.11.2"`.

Plot export: `tracy-csvexport -u -p <trace>` writes every zone event as well (168 GB for one bench). Never write it to disk unfiltered: pipe it through `grep -a "^pip_lens"` into a small file in `%TEMP%`.

Report: PiP cost (round 6: 1.36 ms, round 9: 1.81 ms), noise, `pip_lens_bounds_fallback`, mean `pip_lens_bounds_w/h`, reason histogram, the PSO fit log line (now with `t`), shader errors in the game log. Restore every `r_3dss_pip_opt_*` in `E:\Gry\OGSR-GA\_appdata_\user_ogsr.ltx` to 1 if changed. No commit. Do not end your turn before the report is written; run long exports in the foreground.
