# Review: phase 3 fix round 4 (`lens_bounds` registration for all 3DSS lenses)

Read-only review of the uncommitted diff (`git diff` on branch `pip-scope-optimization`; ignore `docs/optimization/CHECKPOINT.md` and `RESEARCH_ROUND_PLAN.md`). Context: `docs/optimization/briefs/COMMON.md`, `P3_01_lens_bounds.md`, `P3_FIX3.md`, `P3_FIX4.md` (the brief this round answered).

The worker found that only `susat` / `3dss_pso` eyecup lenses registered a lens disc, so on GA's AK-74 + PSO (`crosshair\crosshair_pso1sn`, generic `3dss_reticle` shader) the tight path never ran. Fix: every 3DSS lens registers (radius 0.5 x lens scale), up to 4 lens meshes are unioned, the Specter 0.20 X pad applies only for the Specter reticle type (`s3ds_param_3.y`). Bench: PiP cost 3.09 -> 1.36 ms; tight rect 0.265 x 0.408 of the screen.

Focus checklist (answer each):
- Does the registered disc bound everything the lens shaders actually sample or draw, for every 3DSS lens type (generic `3dss_reticle`, `3dss_pso` eyecup, SUSAT, Specter, thermal, `r_3dss_pip_res_scale` < 1, parallax / eye-relief shifts in `pip_optics_config.h` and the reticle shaders)? Cite shader lines.
- Radius 0.5 x lens scale: is that the drawn extent for meshes whose UVs or geometry differ from the eyecup case? What happens with a lens mesh whose vertices exceed that radius?
- Multi-mesh union (up to 4): registration lifetime per frame, stale entries from a previous weapon or a hidden mesh, behavior with more than 4 lens meshes.
- Specter detection via `s3ds_param_3.y`: same value and threshold as the shader? Any scope that needed the old unconditional pad?
- Interaction with fix round 3 (motion check) and with `combine_direct`, `sun_frustum`, `light_faces` now that the tight path runs on common scopes.
- Cvar 0 (`r_3dss_pip_opt_lens_bounds 0`) identical to before (no new per-frame work beyond registration, or registration only when on)?
- New Tracy plots: cost, and no work when Tracy is off.
- Tests: does the new test cover the pad helper / reason codes meaningfully?

Report findings as: severity (bug / risk / nit), `path:line`, failure scenario, suggested fix. End with a `COVERED:` line listing the checklist items you verified. No edits, no build, no commit.
