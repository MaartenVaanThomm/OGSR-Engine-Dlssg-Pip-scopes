# Phase 3 fix round 6 (from re-check 5, gpt-6.2-sol; approach approved by the user)

Read `docs/optimization/briefs/COMMON.md`, `P3_01_lens_bounds.md`, `P3_FIX4.md`, `P3_FIX5.md`, `P3_RECHECK5.md` and the "Fix round 5 and re-check 5" section of `docs/optimization/CHECKPOINT.md`. Base: `ba378ed61` (round 5, committed). You are the only worker in the checkout. Release + Tracy builds and 86 tests pass at the start; keep `tests\run_tests.cmd` green. Verify each finding before changing code. Shaders are in `Game/Resources_SoC_1.0006/gamedata/shaders/r3/`; this round may edit them.

## Approach change: clamp in the shader, not proof on the CPU

Each review finds another shader read path the CPU footprint misses (chroma, thermal snap, thick-glass / tube Jacobian taps, GS extrapolation). Instead:

1. **S1. Clamp every PiP sample to the valid rect.** Pass the RT-UV rect that was actually rendered this frame (the tight scissor rect in RT UV, or the full PiP rect on formula frames and at `r_3dss_pip_opt_lens_bounds 0`) to the lens shaders as one constant. Add one helper (e.g. `pip_sample_uv(uv)` in a shared `pip_*.h`) that clamps a PiP RT UV to that rect, inset by half a texel so bilinear taps never read outside. Route every read of the PiP texture in `3dss_reticle.ps`, `3dss_pso.ps`, `3dss_susat.ps`, `infrared.h` and any other shader that samples the PiP target through it (grep for the PiP texture name; list every call site in your report). At cvar 0 or on formula frames the rect is the full PiP rect, so output must be identical to before.
2. **S2. Shrink the CPU footprint to where the lens is drawn plus a small margin.** The CPU rect now only has to cover the pixels the lens draws and the reads that are cheap to bound exactly: keep the blur and Specter pads; replace the chroma pad with the shader's real maximum offset (re-check 5: ~0.0023 RT UV at power 0.02 / 60 deg, derived from the same formula and inputs as `3dss_reticle.ps`, including the power-0 FOV term at `:135`). Do not add pads for thermal snap or Jacobian taps: the clamp covers them. Visual rule: the clamp may change pixels only where a sample would have left the rect; keep the margin wide enough that this happens only in rare cases (fast motion already falls back to the formula), and report which effects can still hit the clamp in steady aimed play.
3. **S3. Mod shaders.** A mod reticle shader without the helper still relies on the CPU rect. Document this in `.github/PIP_DLSSG.md` (modding notes): custom shaders that sample the PiP target must use the helper. Do not add runtime detection.

## Remaining re-check 5 findings

- **R1. Bug:** G3 rigidity check compares rows 0..2 only and misses bone translation (`SkeletonX.cpp:940`). Compare the full transform (rotation and translation) relative to the reference bone.
- **R2. Bug:** fresh eyecup with no matching generic disc is dropped silently (`SkeletonX.cpp:1904`). Unmatched eyecup -> invalid set -> formula path, with its own reason code.
- **R3. Risk:** order swap in the lens set restarts the hold; match discs by identity (visual pointer), not index, in the set signature and the per-disc extent comparison. One-frame visibility lag: confirm whether the clamp (S1) makes it harmless; if not, fall back to formula on the frame the set changes (it already should; verify).
- **R4. Risk:** GS extrapolation on thin triangles: with S1 the reads are clamped; but a lens fragment drawn outside the CPU rect would now show clamped edge pixels instead of stale ones, so the drawn lens area must still stay inside the rect. Check whether GS extrapolation can push drawn fragments past the registered disc; if it can, bound it (fit-time check on the expanded triangles, or invalid -> formula). Report the conclusion with line citations.
- **R5. Nit:** weapon-key store not gated at cvar 0 (`Weapon.cpp:2519`).
- **R6. Nit:** G1 and overflow tests bypass registration; add tests that go through the registration path (pure logic in `pip_dlssg_math.h` if needed). Add tests for the clamp-rect helper math (full rect at cvar 0, half-texel inset) and the new chroma bound.

## Deployment

Shader changes need the install updated. Check that `tools\prepare_scope_test.ps1` (and `tools\setup_swr_test.ps1`) copy the changed shaders into the install; if they don't, report it rather than editing those tools. Deploy the changed shaders to `E:\Gry\OGSR-GA` the same way the tool does before the bench, and confirm the shader cache is rebuilt (delete the compiled shader cache for the changed shaders if the engine caches them; report what you did).

## Build and bench

Build, bench and plot commands as in `P3_FIX4.md` (build helper path, `run_scope_bench.ps1 -Exe opt`, `tracy-csvexport -u -p`). After the fixes: Release rebuild (`x -t:Rebuild`), then Tracy rebuild (`ReleaseTracyProfiler -t:Rebuild`), copy `bin_x64\xrEngine.exe` to `bin_x64\xrEngine.pipopt.exe`, run the bench once and report the PiP cost (round 4: 1.36 ms, round 5: 1.83 ms), `pip_lens_bounds_fallback` mean, mean `pip_lens_bounds_w/h` and the reason histogram. Check the game log for shader compile errors. Restore every `r_3dss_pip_opt_*` in `E:\Gry\OGSR-GA\_appdata_\user_ogsr.ltx` to 1 if you change them.

## Files

`ogsr_engine/Layers/xrRender/SkeletonX.cpp`, `PipEyecup.h`, `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp` (and wherever the PiP lens shader constants are set), `r4.h`, `ogsr_engine/xrGame/Weapon.cpp`, `pip_dlssg_math.h`, the lens shaders and shared `pip_*.h` headers, `tests/test_pip_opt_lens_bounds.cpp`, `.github/PIP_DLSSG.md`. Do not touch `build.bat`, `build.log`, `mod/`, `bin_x64/` (except the exe copy above). No commit. Report per item (S1-S3, R1-R6): done / not done (why), files, every PiP-sample call site routed through the helper, bench numbers, new A/B risks, test count.
