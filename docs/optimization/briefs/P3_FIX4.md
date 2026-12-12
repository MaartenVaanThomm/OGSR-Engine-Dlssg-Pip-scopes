# Phase 3 fix round 4: `lens_bounds` tight path never runs in the bench

Read `docs/optimization/briefs/COMMON.md`, `P3_01_lens_bounds.md`, `P3_FIX2.md` and `P3_FIX3.md` (rounds 2-3, done; their gate is the base). You are the only worker in the checkout. Release + Tracy builds and 79 tests pass at the start; keep `tests\run_tests.cmd` green.

## Finding (phase 4 bench, coordinator)

Run `E:\Gry\OGSR-GA\_appdata_\logs\pip_run_opt_20261210_112912.json` (trace `pip_opt_20261210_112912.tracy`). PiP cost 3.09 ms vs baseline 3.39 ms (target <= 2.37 ms). Tracy plots over all 6866 PiP frames: `pip_lens_bounds_fallback` = 1 on every frame, `pip_aim_k` = 1.0 on 6859, `pip_lens_bounds_w/h` stuck at 0.68 / 0.95, `pip_light_faces_rejected` = 0. The bench holds a fixed camera, actor standing, AK-74 + PSO aimed (`pip_bench.cpp` holds the zoom). So `lens_bounds` (and with it `light_faces` rejection, `combine_direct`, `sun_frustum`) never act.

Candidate causes (unverified, find the real one):
1. Fix round 3 bone check (`player_hud.cpp`, end of `update`): an aimed-idle animation (breathing sway) moves weapon bones every frame, so `PipHudMotionExceeds` reports motion every frame.
2. `Weapon.cpp` `PipScope_UpdateFrame` (about 2550-2571): `aimed_idle` false (state not `eIdle`, `r < 0.999`), movement state/velocity, or crouch/accel tracking flagging motion while standing still.
3. `r2_R_calculate.cpp` `PipTryTightLensBounds`: `PipLensPrevDisc` returns nothing, the disc projects behind / across the near plane, `PipLensSteady` fails, or a later check in the function rejects.

## Task

1. **Diagnose.** Add Tracy plots (keep them; cheap, `TracyPlot` like the existing `pip_*` ones) that show which condition fails each frame: e.g. `pip_gate_aimed_idle`, `pip_gate_actor_motion`, `pip_gate_hud_motion` (round 3 check) with its `d_pos`/`d_rot`, `pip_gate_settled`, and in `PipTryTightLensBounds` a numeric reason code for the return path taken (`pip_lens_bounds_reason`). Build and run the bench yourself (commands below), export the plots, and report the numbers.
2. **Fix** the cause:
   - If it is small continuous motion (sway), add item #11 `r_3dss_pip_opt_lens_motion_pad` (default 1; 0 = round 3 behavior): instead of falling back on any motion, grow the tight rect by padding derived from the measured motion (projected to screen: about translation delta / lens distance * focal, plus the rotation part), with a safety factor of 2-3, and fall back to the formula only above a cap (weapon switch, big animation jump, fast flick). `combine_direct` must stay restricted to frames with no motion (it keeps previous-frame pixels outside the scissor); state what `sun_frustum` and `light_faces` do with the padded rect. Pure padding/cap helper in `pip_dlssg_math.h` + tests in `tests/test_pip_opt_lens_bounds.cpp`. Register the cvar in `xrRender_console.cpp` like the other `r_3dss_pip_opt_*`, document in `.github/PIP_DLSSG.md`.
   - If it is a bug in a gate (2 or 3), fix the bug; do not loosen a gate that guards real lens motion.
3. Re-run the bench with the fix and report: PiP cost, `pip_lens_bounds_fallback` mean, `pip_lens_bounds_w/h`, `pip_light_faces_rejected`.

## Build, bench, plots

- Build (Tracy config, incremental is fine; the last build was Tracy): from Git Bash `cmd //c "C:\Users\kpawe\AppData\Local\Temp\claude\cd8a05b65a961675\b3f29ad9-376b-4d25-9d01-a4d794abe473\scratchpad\b.bat" fix4 ReleaseTracyProfiler` (log `build_fix4.log` next to it; prints `exit 0` on success). Then copy `bin_x64\xrEngine.exe` to `bin_x64\xrEngine.pipopt.exe`.
- Bench (launches the game, about 3 min, do not touch the PC meanwhile): `pwsh -NoProfile -File tools/run_scope_bench.ps1 -Install 'E:\Gry\OGSR-GA' -Exe opt -TracyDir "$LOCALAPPDATA\Programs\Tracy-0.11.2"`. Cost is in the printed table (`opt cost` row, `mean_ms`).
- Plots: `"$LOCALAPPDATA/Programs/Tracy-0.11.2/tracy-csvexport.exe" -u -p -f pip_scope_pass <trace>.tracy > plots.csv` (columns `name,...,value`; plot rows have `value`). Write scratch files outside the repo.
- Before finishing, also do a Release (non-Tracy) build to confirm it compiles: same `b.bat` with `x -t:Rebuild`, then rebuild Tracy again with `ReleaseTracyProfiler -t:Rebuild` and recopy `xrEngine.pipopt.exe`, so the final exe is the Tracy build of the final tree.

## Files

`ogsr_engine/xrGame/player_hud.cpp/.h`, `ogsr_engine/xrGame/Weapon.cpp`, `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp`, `r4.h`, `r4_rendertarget_phase_combine.cpp` (gate only), `render_phase_sun.cpp` / `r2_R_lights.cpp` (only if the padded rect needs handling), `xrRender_console.cpp`, `pip_dlssg_math.h`, `tests/test_pip_opt_lens_bounds.cpp`, `.github/PIP_DLSSG.md`. Do not modify `build.bat`, `mod/`. No commit. Report: cause (with plot numbers), fix, files changed, bench before/after, new A/B risks.
