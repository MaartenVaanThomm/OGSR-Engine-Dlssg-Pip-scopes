# Phase 3 worker brief: common rules

Repo: `E:\Programming Projects\OGSR-Engine-Dlssg-Pip-scopes`, branch `pip-scope-optimization`. Read `CLAUDE.md` first, then `docs/optimization/BOARD.md` sections "Brief" and "R3 - coordinator synthesis", then the R1/R2 entries your item brief names.

Goal: cut the cost of the picture-in-picture (PiP) 3D scope pass (`CRender::RenderPipScopePass`, `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp`) with **no visible change** for default-on items.

## Rules

1. **One cvar per item:** `r_3dss_pip_opt_<name>`, type `CCC_Integer` range 0..1 unless your brief says otherwise.
   - Variable `int ps_r_3dss_pip_opt_<name>{<default>};` in `ogsr_engine/Layers/xrRender/xrRender_console.cpp` next to the other `ps_r_3dss_pip_*` variables (around line 97).
   - `CMD4(CCC_Integer, "r_3dss_pip_opt_<name>", &ps_r_3dss_pip_opt_<name>, 0, 1);` next to the other `r_3dss_pip_*` commands (around line 1014).
   - `extern int ps_r_3dss_pip_opt_<name>;` in `ogsr_engine/Layers/xrRender/xrRender_console.h` next to line 33.
2. **With the cvar at 0, behavior must be byte-for-byte what it is today.** Gate every change on the cvar; read it once per frame/pass where practical.
3. **Only affect the PiP pass** (`m_bRenderingPipScope` / `RImplementation.IsRenderingPipScope()`), never the main view.
4. **Shared files are edited by other workers at the same time** (`xrRender_console.cpp`, `xrRender_console.h`, `.github/PIP_DLSSG.md`, `pip_dlssg_math.h`, `tests/`). In those files: make small targeted insertions only, re-read the file right before each edit, never rewrite or reformat a whole file, and never revert lines you did not write. Touch no other file outside your brief's ownership list without stating why in your report.
5. **Pure logic** (math, bounds, decisions with no engine types) goes into `ogsr_engine/Include/pip_dlssg_math.h` (std only), with a test in a new file `tests/test_pip_opt_<name>.cpp` (see `tests/test_pip_fov.cpp` and `tests/mini_test.h` for style). You may run `tests\run_tests.cmd` (MSVC only, no engine build). If your item has no pure logic, say so; no test is needed then.
6. **Tracy:** add the zone/plot your brief names, using the helpers in `ogsr_engine/Layers/xrRenderPC_R4/pip_tracy_zones.h` (or `TracyPlot` under `#ifdef TRACY_ENABLE` if no helper fits).
7. **Docs:** add one row per cvar to the console-command table in `.github/PIP_DLSSG.md` (name, default, range, one-line effect). Mark it "optimization; 0 = old behavior".
8. **Do not build the engine** (no `msbuild`); the coordinator builds. Do not commit. Do not touch `build.bat`, `build.log`, `mod/`, `bin_x64/`, the DLSS-G bridge, or shaders unless your brief says so.
9. Code style: match the surrounding code; English comments, short.

## Report (your final message)

- Files changed with a one-line reason each.
- How the change is gated and why cvar 0 is identical to today.
- Any assumption you could not verify in code ("unverified: ...").
- Risks the visual A/B test should look at.
