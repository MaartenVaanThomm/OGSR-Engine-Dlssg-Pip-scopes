# Item 1: `r_3dss_pip_opt_lens_bounds` (default 1)

Read `docs/optimization/briefs/COMMON.md` first. BOARD.md entries: R1 gemini-4-neon "3. `tight_lens_bounds`", R2 gpt-6.2-astra (its comments on tight_lens_bounds), R2 gemini-4-neon, R3 row 1.

## Problem

`RenderPipScopePass` (`r2_R_calculate.cpp:489-533`) sets the PiP scissor and the culling frustum (`ViewBase`) from a fixed formula: `base_hy = 0.17*ls + 0.13` (when `hud_fov > 1`), `sc_hy = base_hy*rs + 0.03`, `sc_hx = (base_hy*fASPECT + 0.06)*rs + 0.03`, cull `cull_tan_y = scope_tan * min(1, base_hy*2.2)`. At the test settings (`ls` 1.85, `rs` 1.0) that is a 94.9% x 68.0% scissor and ~98% of the PiP FOV: nearly no culling or pixel saving. The visible lens glass is far smaller.

## Change

When the cvar is 1, compute the scissor rectangle and the cull frustum from the **projected screen-space bounds of the scope lens** (the 3D lens / eyecup geometry of the current HUD weapon, projected with the HUD projection used to draw it), plus a safety pad, instead of the fixed formula.

- Find how the lens is drawn and where its geometry / transform is known (start from `docs/ARCHITECTURE.md` PiP section, the lens / eyecup code, `s3dss` shaders `Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss*` and `pip_*.h` for how the lens samples the PiP image, including UV offsets, distortion and reticle shifts).
- The bounds must cover every PiP pixel the lens shader can read (distortion, bezel reflection, reticle UV shift, exit-pupil offset). Add a pad (e.g. a few % of the screen plus the max UV offset the shader can apply). State the pad you chose and why.
- Prefer bounds from the current frame. If they are only available from the previous frame, add a pad for motion and fall back (below) on fast changes.
- **Fall back to the current formula** when: bounds are not available, the scope is raising/lowering (not fully aimed), the first zoomed frame, zoom/FOV changed since last frame, or the projected bounds are degenerate / off-screen. When in doubt, fall back.
- The cull frustum (`ViewBase`) must be derived from the same padded rectangle (convert the rectangle to tangents of the PiP projection) so culling and scissor stay consistent. Never make the cull frustum wider than today's.
- Put the pure math (rectangle from projected points, pad, clamp, rect -> frustum tangents, fallback decision from plain inputs) into `pip_dlssg_math.h` with a test `tests/test_pip_opt_lens_bounds.cpp`.

## Tracy

Plots `pip_lens_bounds_w` and `pip_lens_bounds_h` (scissor fraction of the screen, 0..1) and `pip_lens_bounds_fallback` (0/1).

## Ownership

`r2_R_calculate.cpp` (the scissor / frustum block), the lens / eyecup source files you need to read bounds from, `pip_dlssg_math.h`, the new test, plus the shared files per COMMON rule 4. Other workers are editing `r4_rendertarget_phase_combine.cpp`, `r4_rendertarget*.cpp`, `r4_R_render.cpp` G-buffer bind code and the detail manager (`ogsr_engine/Layers/xrRender/DetailManager*`) at the same time: do not touch them.

## Report extra

The pad value and the list of lens-shader effects it covers; the expected scissor fraction at the test settings (AK-74 + PSO, `ls` 1.85, `rs` 1.0) if you can estimate it.
