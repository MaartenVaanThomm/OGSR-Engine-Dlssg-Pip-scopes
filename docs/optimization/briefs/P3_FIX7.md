# Phase 3 fix round 7 (from re-check 6, gpt-6.2-sol)

Read `docs/optimization/briefs/COMMON.md`, `P3_01_lens_bounds.md`, `P3_FIX6.md`, `P3_RECHECK6.md` and the round 6 entry in `docs/optimization/CHECKPOINT.md`. Base: round 6 commit (HEAD). You are the only worker in the checkout. Release + Tracy builds and 89 tests pass at the start; keep `tests\run_tests.cmd` green. Verify each finding before changing code. Shaders in `Game/Resources_SoC_1.0006/gamedata/shaders/r3/` may be edited.

Rule: when a bound cannot be proven, use the formula path for that frame. Never shrink the tight rect to make a case pass. The clamp must be a no-op whenever the tight path did not run.

## H1. Bug: anisotropic sampler reads past the clamp

All 23 clamped reads use `smp_base` (anisotropic, wrap; `Blender_Recorder_R3.cpp:155`), so taps can land outside the clamped UV and read stale pixels under `combine_direct`. Fix: a dedicated linear, clamp-addressed sampler at mip 0 (`SampleLevel(..., 0)`) for clamped PiP reads; keep the existing sampler and call when the clamp is inactive (see H2) so the old look is unchanged.

## H2. Bug: the clamp runs when the tight path did not

Legacy 3DSS (non-PiP) lenses use the same pixel shaders (`3dss.s:55`); a skipped PiP pass leaves the previous rect in the global (`r2_R_calculate.cpp:631`, `:735`); at cvar 0 and on formula frames the clamp still pulls edge taps inward by half a texel. Fix: publish an "active" flag with the rect (e.g. `rect.z < rect.x` means off, or a separate component); set it only on frames where a completed tight PiP pass feeds this frame's lens draw; reset it at the start of every frame and whenever PiP is skipped. Shader: `pip_sample_uv` and the sampler choice (H1) branch on it, so cvar 0, formula frames and legacy lenses sample exactly as before round 6. No CPU inset work at cvar 0.

## H3. Bug: the rect is in source-RT space but the lens may read a resized copy

With DLSS/FSR render scaling or `r_3dss_scale_factor > 1`, the mismatch path resolves `rt_Generic_0` into the scope texture with a linear filter (`r4_rendertarget_phase_combine.cpp:292`, `temporal_resolve.ps:8`); destination texels near the boundary mix fresh and stale source pixels. And `r_3dss_pip_scissor 0` publishes a nominal scissor that was never applied (`r2_R_calculate.cpp:397`). Fix: publish the rect in the space the lens actually samples, inset by the resolve filter footprint (one source texel mapped to destination UV), or clamp source reads in the resolve; if neither can be proven for a path, the tight path is off on it (clamp inactive, `combine_direct` off). With `r_3dss_pip_scissor 0`, the tight path is off. Report which path the GA bench uses (same-size or resolve) and the settings that select each.

## H4. Risk: one-frame visibility lag

A lens revealed this frame can draw while PiP still used the previous set (`r2_R_calculate.cpp:525`, `r4_rendertarget_phase_combine.cpp:373`). Investigate whether a visibility change can be detected before the PiP pass (e.g. from the HUD / weapon state that drives mesh visibility) and force formula + hold on that frame. If not feasible at reasonable cost, report why and leave it for the human A/B list; with H2 the clamp is active only on tight frames, so say what the lens shows in that case.

## H5. Risk: GS bezel / thin-triangle expansion not bounded by the 0.04 pad

The generic GS expands by up to ~13% (`3dss_reticle.gs:43`), SUSAT by `0.25 / K` (`3dss_reticle_susat.gs:54`); thin triangles extrapolate their UV center with a small determinant. Fix: at fit time, replicate the GS expansion on the CPU for the triangles that reach the PiP-sampling branch (not the opaque rim, which returns before the scene read; cite the line) and take the disc radius from the expanded positions; if a triangle's expansion is unstable (determinant below a threshold) or unbounded, mark the mesh invalid (-> formula). Test the expansion math in `pip_dlssg_math.h`.

## H6. Risk: negative chroma power

`PipLensChromaPadRt` returns 0 for negative power while the shader produces a reversed nonzero offset (`pip_dlssg_math.h:134`, `3dss_reticle.ps:135`). Bound `abs(2 * power + zoomMul)` for finite powers; non-finite -> formula. Add a test.

## Build, bench, deploy

As in `P3_FIX6.md`: deploy shaders with `tools\prepare_scope_test.ps1` behavior (shaders mirrored, `shaders_cache` cleared), Release `-t:Rebuild`, Tracy `-t:Rebuild`, copy to `bin_x64\xrEngine.pipopt.exe`, one bench, report PiP cost (round 6: 1.36 ms), noise, `pip_lens_bounds_fallback`, mean `pip_lens_bounds_w/h`, reason histogram, shader log check. Keep build logs out of the repo (write them to `%TEMP%`). Restore every `r_3dss_pip_opt_*` in `E:\Gry\OGSR-GA\_appdata_\user_ogsr.ltx` to 1.

No commit. Report per item (H1-H6): done / not done (why), files, bench numbers, new A/B risks, test count. Do not end your turn before the report is written; run long exports in the foreground.
