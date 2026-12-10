# Item 2: `r_3dss_pip_opt_light_faces` (default 1)

Read `docs/optimization/briefs/COMMON.md` first. BOARD.md entries: R1 gpt-6.2-astra `cull_light_faces`, R1 gemini-4-neon "1. `light_cull`" (face part only), both R2 entries, R3 row 2. Item 1 (`r_3dss_pip_opt_lens_bounds`) is already in the working tree and makes the PiP `ViewBase` tight; build on it, do not change it.

## Problem

Shadowed point lights render up to 6 cube-face shadow maps each. In the PiP pass, the light is accepted if its sphere touches the PiP frustum, but most of its faces can lie entirely outside the narrow PiP view. Baseline: PiP lights cost 1.15 ms CPU / 1.24 GPU, 2-2.5x the main pass.

## Change

When the cvar is 1, in the PiP pass only, before shadow-map atlas packing / face rendering (`ogsr_engine/Layers/xrRenderPC_R4/r2_R_lights.cpp`, `render_lights_shadowed*`, point-light face loop; also `light.cpp` / `light_smapvis*` / `light_vis*` as needed), skip a point-light face whose lit volume is entirely outside the PiP `ViewBase`.

- The lit volume of a face must be the **exact** region that face's shadow map is used for: the intersection of the light sphere with the face's 90-degree frustum (the `du_sphere_part` geometry the light pass draws). Use a conservative bound of that region (e.g. the face-frustum/sphere corner points, or the face pyramid truncated at the range) tested against `ViewBase` planes; never reject a face that may shade a visible pixel.
- A skipped face must not be sampled later. Check how the accumulation shader picks a face (cube direction) and whether the face's atlas slot / matrix is still required: if the shader can sample a skipped face for a visible pixel, the test is wrong. Also make sure the skipped face's stale shadow data from an earlier frame / the main pass cannot be read.
- Main view, spot lights and unshadowed lights unchanged.
- Pure geometry (face volume points from light position/range/face index, conservative plane test from plain floats) goes into `pip_dlssg_math.h` with `tests/test_pip_opt_light_faces.cpp`.

## Tracy

Plots for the PiP pass: `pip_light_faces_in`, `pip_light_faces_rejected`, `pip_light_faces_drawn` (per frame).

## Ownership

`r2_R_lights.cpp`, `light*.cpp/.h` in `xrRenderPC_R4` / `xrRender` as needed, `pip_dlssg_math.h`, the new test, plus the shared files per COMMON rule 4. Do not touch `r2_R_calculate.cpp` beyond reading.

## Report extra

How a face is selected in the light shader and why a rejected face is never sampled for a visible PiP pixel.
