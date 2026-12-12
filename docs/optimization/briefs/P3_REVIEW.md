# Phase 3 review brief

Review the uncommitted working tree (`git diff` plus untracked `tests/test_pip_opt_*.cpp`) on branch `pip-scope-optimization` of `E:\Programming Projects\OGSR-Engine-Dlssg-Pip-scopes`. Read `CLAUDE.md`, `docs/optimization/briefs/COMMON.md` (the rules every change had to follow) and the item briefs `docs/optimization/briefs/P3_0*.md`. Read-only: do not edit, build or commit.

Seven optimizations of the picture-in-picture scope pass, each behind a cvar `r_3dss_pip_opt_<name>` (default 1):

| # | Cvar | Main files |
|---|---|---|
| 1 | `lens_bounds` | `r2_R_calculate.cpp`, `PipEyecup.h`, `SkeletonX.cpp`, `pip_dlssg_math.h` |
| 2 | `light_faces` | `r2_R_lights.cpp`, `pip_dlssg_math.h` |
| 3 | `combine_direct` | `r4_rendertarget_phase_combine.cpp` |
| 4 | `skip_dead` | `r4_rendertarget_phase_combine.cpp`, `r4_R_render.cpp` |
| 5 | `mrt_trim` | `r4_rendertarget_phase_scene.cpp`, `r4_R_render.cpp`, `r4_rendertarget_phase_combine.cpp` |
| 6 | `details_cull` | `DetailManager.*`, `dx10DetailManager_VS.cpp` |
| 7 | `sun_frustum` | `render_phase_sun.cpp`, `r4.h`, `r2_R_calculate.cpp` |

The engine builds (Release) and 63 unit tests pass. Report only real defects, ranked by severity, each with `path:line`, a concrete failure scenario, and a suggested fix. Check in particular:

1. **Cvar 0 = old behavior**, per item. Any statement that changed or moved even at 0.
2. **Main view untouched**: no change leaks into the main pass or into state the main pass reads later in the frame (render targets, `ViewBase`, `Device` matrices, detail lists, light state, sun cascades, PiP sun sharing with `share_sun 1`).
3. **Visible change in the scope image** with the cvar at 1 (all are meant to be invisible):
   - #1: does the padded rect cover every pixel the lens shaders (`Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss*`, `pip_*.h`) read? Previous-frame lens data: is the continuity gate enough for recoil / sway / flicks? Thread safety of `PipLensPrevDisc()`.
   - #2: is the face bound truly conservative for the `du_sphere_part` volume and for the PiP frustum planes' convention?
   - #3: the fast path tonemaps the full frame with the scissor off: confirm identical pixels, and judge whether that costs more than the removed copies now that #1 makes the scissor small.
   - #7: narrower rays can shift `lightXZshift` (cascade placement): visible shadow change or shimmer? Is caster extrusion toward the sun kept?
4. Thread safety and ordering (render thread vs worker threads: details `UpdateVisibleM` async, MT sun cascades).
5. Concurrent-edit damage in shared files (`xrRender_console.cpp/.h`, `pip_dlssg_math.h`, `.github/PIP_DLSSG.md`): duplicates, lost lines, broken tables.

End with a short table: item, verdict (ok / fix needed / risky-keep-default-0), one-line reason.
