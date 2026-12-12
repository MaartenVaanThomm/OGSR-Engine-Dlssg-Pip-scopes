# Phase 3 fix round 1 (from the gpt-6.2-sol review)

Read `docs/optimization/briefs/COMMON.md` (rules still apply) and the item brief(s) for your items. The review findings are quoted below with `path:line`; verify each against the code before changing it. The engine builds and 63 tests pass at the start of this round; keep `tests\run_tests.cmd` green and update tests that encode a wrong expectation.

## Worker A (muse): items 1, 2, 7, in this order

### A1. `lens_bounds` (`r2_R_calculate.cpp` `PipTryTightLensBounds`, `pip_dlssg_math.h`, `tests/test_pip_opt_lens_bounds.cpp`)

1. **The tight path can never run.** `PipLensSteady` requires `prev.usedTight`, which starts false and is only set after a tight frame. Even if seeded, the history stops advancing after any fallback. Record every valid observation (center, zoom, res scale, frame) each frame **before** deciding, and let the steady test depend on the last valid observation, not on a previous tight frame. Add tests: startup (first frame falls back, second steady frame goes tight), consecutive frames, recovery after a fallback, zoom change.
2. **Horizontal cull tangent is wrong.** In X-Ray `Device.fASPECT` = height / width (verify in `_matrix.h:651` `build_projection` and `device.cpp`). `pipTanHalfX = pip_tan_y * Device.fASPECT` therefore gives ~32% of the true horizontal span at 16:9. Derive both cull tangents from the actual PiP projection used for the pass (same FOV, aspect and res scale as `Device.mProject` during the pass) and the padded rectangle expressed in PiP render-target UV. Fix the test that encodes the inverted aspect (`test_pip_opt_lens_bounds.cpp:21`). The cull must contain every pixel inside the scissor.
3. **The rectangle can miss current-frame samples.**
   - Radii come from the diagonal of a combined world-to-clip matrix (`H._11`, `H._22`), so camera rotation can shrink them. Project actual points (e.g. the lens disc's extreme points or a bounding set in the lens plane, or the disc's bounding sphere conservatively) with the full matrix.
   - Previous-frame data cannot see a new recoil displacement on the frame it occurs. Prefer current-frame lens geometry with the HUD transform. If that is not available before the PiP pass, the pad must cover the largest per-frame lens motion, or fall back whenever the weapon is not settled (recoil / sway / movement state in the HUD code).
   - Shader offsets: `3dss_reticle_pso.ps:1051` with `RT_SPECTER` shifts `scope_tc.x` by up to 0.20 before res scaling, beyond the 0.04 pad. Go through every lens shader mode (`Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss*`, `pip_*.h`) and bound its sample footprint; for any mode without a conservative bound you can compute, use the formula path.
   - The read of the previous disc uses the same mutex as registration: fine, keep it.

### A2. `light_faces` (`r2_R_lights.cpp:178`)

The face test uses the submission frustum `ViewBase`, but the pass shades the whole **scissor** rect, which can extend past `ViewBase` (e.g. `r_3dss_pip_res_scale 0.35` on the formula path; check `r2_R_calculate.cpp:566`). A face wholly outside `ViewBase` can still light a wall rasterized in that strip. Test faces against a frustum that covers the scissor rect plus the sampled margin (expose it from `RenderPipScopePass`, set only during the PiP pass), and skip the face cull when scissoring is off or that frustum is not available.

### A3. `sun_frustum` (`render_phase_sun.cpp:60, 163, 200`)

Narrower rays feed `compute_caster_model_fixed`, which computes `lightXZshift` and chains the next cascade's rays; that shift feeds the snapped shadow transform used for rendering and sampling, so switching between tight and fallback frames can move visible shadow edges. Keep the existing (full) rays for cascade fitting, chaining and snapping. Use the tight view only to add caster-culling planes extruded toward the sun (casters outside the tight view's sun-extruded volume are dropped). If that cannot be done without touching fitting, set the cvar default to 0 and say why.

## Worker B (glm): item 3 `combine_direct` (`r4_rendertarget_phase_combine.cpp:242, 262`)

The fast path tonemaps the full frame with the scissor off: (a) pixels outside the scissor change (old path: copies carried existing scratch pixels there), and (b) with item 1's tight scissor (~11% of the screen) it shades ~8.8x the tonemap pixels while saving two copies, so the net saving is unknown. Change the fast path to tonemap **with the scissor on** (same rect as the old tonemap) straight into `rt_Generic_combine_scope`, and draw the bullets into it, as before. Pixels outside the scissor then keep the previous PiP frame's content instead of stale scratch; that is acceptable only because the lens samples stay inside the padded rect (item 1). Document this in a comment and in your report. Everything else (gate conditions, fallback) stays.

## Worker C (glm): item 6 `details_cull` (`dx10DetailManager_VS.cpp:137`, `DetailManager_Decompress.cpp:253`)

Slot spheres are static, but `deffer_grass.vs:90` (and related grass vertex shaders) bend blades by wind and nearby actors, so a slot just outside a plane can draw blades across it. Find the maximum displacement the grass shaders can apply (wind amplitude constants, actor push radius / strength, any `r__detail_*` or weather values they read) and expand the slot sphere radius by a conservative bound of it in the PiP cull test only. If the displacement is unbounded or cannot be derived, use a generous fixed margin (state the value and why) or keep slots whose sphere is within that margin of any plane.

## Ownership

- A: `r2_R_calculate.cpp`, `r2_R_lights.cpp`, `render_phase_sun.cpp`, `r4.h`, `PipEyecup.h`, `SkeletonX.cpp`, HUD / weapon code if needed for current-frame lens data (read-mostly; report edits), `pip_dlssg_math.h`, `tests/test_pip_opt_lens_bounds.cpp`, `tests/test_pip_opt_light_faces.cpp`, `tests/test_pip_opt_sun_frustum.cpp`.
- B: `r4_rendertarget_phase_combine.cpp` only.
- C: `DetailManager*.cpp/.h`, `dx10DetailManager_VS.cpp` only (shaders read-only).

Shared files (`xrRender_console.*`, `.github/PIP_DLSSG.md`): only if a default or doc row changes; targeted edits per COMMON rule 4. No build, no commit. Report per finding: fixed / not fixed (why), and the new A/B risks.
