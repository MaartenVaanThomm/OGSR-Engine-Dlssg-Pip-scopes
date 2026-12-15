# Item 7: `r_3dss_pip_opt_sun_frustum` (default 1)

Read `docs/optimization/briefs/COMMON.md` first. BOARD.md entries: R2 gemini-4-neon "New ideas" (`pip_sun_tight_frustum`), R3 row 7. Item 1 (`r_3dss_pip_opt_lens_bounds`, in the working tree, `r2_R_calculate.cpp` `PipTryTightLensBounds`) now makes the PiP cull frustum (`ViewBase`) tight; build on it, do not change it.

## Claim to verify first

With `r_3dss_pip_share_sun 0`, the PiP sun cascades build their caster-culling volume from `Device.mInvFullTransform` (`ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp:52`) during the PiP pass, i.e. the full PiP projection (whole screen at the PiP FOV), not the tight PiP cull frustum. Verify what transform is current there during the PiP pass and how the cascade frustum / caster set is built from it. **If the claim is false**, change nothing and report with `path:line`.

## Change (if the claim holds)

When the cvar is 1, in the PiP pass with `share_sun 0`, build the cascade **caster-culling** volume from the tight PiP view: the inverse of a projection restricted to the same rect / tangents that item 1 uses for `ViewBase` (expose those values from `RenderPipScopePass` to the sun code via `CRender` members, set only during the PiP pass). Only use them when item 1's tight path was taken this frame; otherwise today's behavior.

- Do **not** change the cascade split distances, cascade projection/texel snapping or the receiver side, unless it is required for correctness; the goal is fewer casters, not different shadow maps for visible receivers. If culling casters requires shrinking the cascade light-space bounds too, state that and the visual risk (shadow texel density changes, shimmering).
- A caster outside the tight view frustum can still shadow a visible receiver: the caster volume must be extruded toward the sun (as the existing code does for the full frustum). Keep that.
- Main pass and `share_sun 1` unchanged.
- Pure math, if any, into `pip_dlssg_math.h` with `tests/test_pip_opt_sun_frustum.cpp`.

## Tracy

Plot `pip_sun_casters` (casters / visuals submitted per PiP cascade, or total) if a cheap count exists.

## Ownership

`render_phase_sun.cpp`, the sun-cascade code it calls (`r4_R_sun*.cpp`, `sun*.cpp/.h` in `xrRenderPC_R4` / `xrRender` as needed), read-only use of `r2_R_calculate.cpp` except adding the member writes next to item 1's tight rect, `r4.h` / `r2.h` for the members, `pip_dlssg_math.h`, the new test, plus the shared files per COMMON rule 4. Another worker is editing `r2_R_lights.cpp` and `light*.cpp`; another `r4_rendertarget*.cpp`, `r4_rendertarget_phase_combine.cpp`, `r4_R_render.cpp`: do not touch those.

## Report extra

Which matrix feeds caster culling vs cascade fitting, and why visible-receiver shadows are unchanged.
