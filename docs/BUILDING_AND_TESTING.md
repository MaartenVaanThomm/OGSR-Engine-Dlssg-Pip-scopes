# Building and testing this fork

## 1. Building

Requirements (same as upstream OGSR, see the README build section):

- Visual Studio 2022 (or 2026) with the "Desktop development with C++" workload. The Community edition works — `build.bat` calls `C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat`.
- Git.

Steps:

1. Clone the repo **into a local, non-cloud-synced folder**. Never build inside a cloud-synced directory (OneDrive/Dropbox/...): the sync agent locks files mid-build and the build breaks with file-lock errors.
2. Run `Update_Components.cmd`. It clones the pinned third-party dependencies into `3rd_party\Src\`, including the NVIDIA DLSS SDK (`NVIDIA_DLSS/DLSS`, branch `v310.7.0` from github.com/NVIDIA/DLSS).
3. Open `Engine.sln` in VS, set platform **x64**, configuration **Release**, then Build -> Build solution.

Command-line equivalent (what `build.bat` does):

```bat
set NoDefaultCurrentDirectoryInExePath=
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
msbuild Engine.sln -m -nologo -v:m -p:Configuration=Release -p:Platform=x64 -nr:false
```

**Building from Git Bash**: Windows adds the current directory to `PATH` unless the `NoDefaultCurrentDirectoryInExePath` environment variable is set (even empty). `build.bat` clears it (`set NoDefaultCurrentDirectoryInExePath=`, build.bat line 2) for exactly this reason: with the current directory in `PATH`, the shader-compile step fails with error 9009 (the compiler executable is not found). From Git Bash, clear it before invoking msbuild:

```bash
export NoDefaultCurrentDirectoryInExePath=
msbuild Engine.sln -m -nologo -v:m -p:Configuration=Release -p:Platform=x64 -nr:false
```

The exe lands in `bin_x64\xrEngine.exe`.

## 2. Files the exe needs next to it

- `nvngx_dlss.dll` and **`nvngx_dlssg.dll`** — copy both from `3rd_party\Src\NVIDIA_DLSS\DLSS\lib\Windows_x86_64\rel\` (present after `Update_Components.cmd`). `bin_x64` in this checkout already ships `nvngx_dlss.dll` (plus `OpenAL32.dll`, `dbghelp.dll`); add `nvngx_dlssg.dll` if missing. Without `nvngx_dlssg.dll`, NGX init fails and the bridge falls back to the native D3D11 path.
- An NVIDIA GPU with DLSS Frame Generation support and a driver new enough for it; otherwise you get `!![DLSS-G] Frame Generation not available on current setup` / `GPU driver update required` in the log and the native path.
- Optional: ReShade (`ReShade64.dll` / addon API) next to the exe. When present, its effects run once per presented frame through the bridge.

## 3. Setting up a test install

1. Use a writable game folder with `bin_x64\xrEngine.exe` + the DLLs from section 2.
2. The repo does not ship `fsgame.ltx` — copy it from your S.T.A.L.K.E.R. SoC 1.0006 install next to the exe and make sure it points `$game_data$` at the gamedata folder and `$app_data_root$` at a writable folder (e.g. `<game>\_appdata_`). Put the fork's resources under it: `Game/Resources_SoC_1.0006/gamedata` contains `config/` (incl. `pip_scopes.ltx`), `scripts/s3dss.script`, `shaders/r3/3dss*` + `pip_*.h`, `shaders.xr`, etc.
3. After any shader change, delete `_appdata_\shaders_cache` (the shader cache under the appdata root), otherwise the old compiled shaders are reused.
4. Launch flags for a quick in-game test. `-start <cmd>` / `-load <cmd>` execute `<cmd>` as a console command at startup (`ogsr_engine/xr_3da/x_ray.cpp:213-221`; the `start` command itself is `CCC_Start`, `ogsr_engine/xr_3da/xr_ioc_cmd.cpp:491`, which parses `server(...) client(...)` and starts the game, x_ray.cpp:501-520):

   ```text
   xrEngine.exe -start server(all/single/alife/new) client(localhost)
   ```

   `-load <text>` executes `<text>` as a console command at startup too. For loading a save, the reliable form is `-start server(<save>/single/alife/load) client(localhost)`, placed last.

   `-ltx <file>` selects an alternative fsgame.ltx (`x_ray.cpp:111-114`). For DLSS-G: `-nodlssg` disables the bridge, `-forcedlssgbridge` keeps the D3D12 swap chain even without FG support, `-dx12dbg` enables the D3D12 debug layer.

## 4. What to check in the log

Log file: the usual X-Ray log in the appdata root (`$logs$`), e.g. `_appdata_\logs\xrEngine_*.log`.

DLSS-G bridge (`[DLSS-G Bridge]` / `[DLSS-G]` prefixes):

| Log line | Meaning |
| :--- | :--- |
| `* [DLSS-G Bridge] Disabled via -nodlssg switch` | bridge off, native D3D11 swap chain (dx11_dlssg_bridge.cpp:772) |
| `* [DLSS-G Bridge] v2 initialized: D3D11.4 <-> D3D12 interop, PRESENT + WORK queues, GPU LUID ...` | D3D12 device + queues + fences + pacer thread up (:911) |
| `* [DLSS-G Bridge] r_dlssg_fps=0 (auto): using N fps (~97% of refresh).` and `Display Refresh=... output target ... (base ...)` | auto target fps = ~97% of the monitor refresh; base rate is half (:266-270) |
| `* [DLSS-G Bridge] D3D12 SwapChain active (Tearing=.., Buffers=.., Format=.., DLSSG_Ready=..)` | bridge swap chain created (:1006) |
| `* [DLSS-G Bridge] Frame generation not supported on this GPU, using native D3D11 path.` | fallback to native D3D11 (:996) |
| `* [DLSS-G] NGX D3D12 initialized. Max generated frames per real frame: N` | NGX up; runtime modes above 2x are clamped (dlssg_ngx_wrapper.cpp:100) |
| `!![DLSS-G Bridge] ...` / `!![DLSS-G] ...` | init failures: missing ID3D11Device5/Context4, D3D12CreateDevice, LUID mismatch, queue/fence creation, NGX init/capabilities |
| `! [DLSS-G Bridge] Fence operation failed (ignored): ...` | a cross-queue fence Wait/Signal failed (logged once; dx11_dlssg_bridge.cpp:60-66) |
| `! [DLSS-G Bridge] DLSS-G feature creation failed (N in a row), next attempt in S s.` | NGX feature creation failed; exponential backoff 1..30 s (:2068) |
| `! [DLSS-G Bridge] FG slot %u still owned by the pacer after 250 ms, draining.` | slot contention, pacer drained (:2108) |
| `! [DLSS-G Bridge] ReShade ordering wait timed out after 150 ms (batch ...)` | ReShade mid-frame pass couldn't be ordered after the previous present (rate-limited 1/s, :1676) |
| `! [DLSS-G Bridge] DrainPendingPresents: pacer still busy after 1 s ...` then FATAL after 5 s | shutdown/resize drain stuck (:587, :598) — a FATAL here means a real pacer bug |
| `* [DLSS-G Bridge] Pacing log: <path>` | `r_dlssg_log 1` active (:348) |
| `--[ReShade]: Loaded compatibility addon` / `!![ReShade]: ... didn't load` | ReShade addon state (x_ray.cpp:237-239) |

Pacing CSV: set `r_dlssg_log 1`, then read `$logs$\dlssg_pacing.csv` — columns `batch,slot,interp,frame_start_ms,eval_done_ms,work_ms,period_ms,interp_target_ms,interp_call_ms,interp_ret_ms,real_target_ms,real_call_ms,real_ret_ms,reshade_wait_ms,queue_len` (times in ms relative to log start; dx11_dlssg_bridge.cpp:333-355, :539-545). Use it to verify the 2x cadence: `real_target` should advance by ~`period_ms`, with `interp_target` halfway between.

PiP scopes (`[PiP eyecup]`, `[PiP cfg]`, `[PiP log]`, `[PiP droga]` prefixes, from SkeletonX.cpp / Weapon.cpp / HudItem.cpp):

- `* [PiP eyecup] <model>: soczewka R=... muszla: ...` — lens calibration succeeded (center/axis/radius, eyecup rim/ring/tube).
- `! [PiP eyecup] <model>: nie udalo sie dopasowac soczewki 3DSS` / `nie znaleziono muszli wokol soczewki` / `nie znaleziono podmeshu korpusu lunety` — eyecup calibration failed (check lens UVs, lens texture name must contain `susat`/`3dss_pso`).
- `* [PiP cfg] ...` — `r_3dss_pip_cfg_info` / `_save` / `_reload` output (current `lens_scale`, `body`, `z_offset`).
- `[PiP log] ...` — `r_3dss_pip_pupil_log 1`: the exit-pupil shadow frame by frame after an aim-in and after shots (columns in [PIP_DLSSG.md](../.github/PIP_DLSSG.md#exit-pupil-shadow)).
- `[PiP droga] ...` — `g_pip_aim_path_log 1`: the weapon's way to the eye frame by frame for 1.2 s from the aim click (columns in [PIP_DLSSG.md](../.github/PIP_DLSSG.md#immersionmotion)).

Sanity check for PiP in game: `g_3d_scopes 1`, `r_3dss_pip 1`, raise a 3D-scope weapon to the eye — the lens should show a real magnified scene render, the scope body stays 3D, and mouse sensitivity drops via `r_3dss_pip_zoom_sens`.

## 5. Unit tests

Pure logic is tested without the engine, D3D or any third-party package. The only requirement is MSVC (any VS 2022 with the C++ x64 tools).

```bat
tests\run_tests.cmd              rem build + run everything
tests\run_tests.cmd DlssgPacing  rem only tests whose "Suite.Name" contains the filter
```

The script finds `cl.exe` through `vswhere` if it is not on `PATH`, builds `tests\*.cpp` into `tests\_build\tests.exe` (`/W4 /WX`) and runs it. Exit code = number of failed tests. CI runs the same script as the `tests` job in `.github/workflows/push.yml`, in parallel with the engine build.

| Suite | Covers | Code under test |
| :--- | :--- | :--- |
| `DlssgPacing` | auto output fps (~97% of refresh, truncated), 30-360 clamp, rendered-frame period (2 / fps) in QPC ticks | `AutoOutputFps`, `ResolveOutputFps`, `RenderedFramePeriodQpc` |
| `PipFov` | scope view FOV = true optical zoom (`atan(tan(fov/2) / zoom)`), clamp to [2, base FOV] | `FovFromOpticalZoom`, `ClampScopeFov` |
| `PipCfgStrings`, `PipCfgValidator`, `PipCfgShipped` | `pip_scopes.ltx` string helpers, a strict validator (unknown keys, ranges, duplicates), and the shipped `pip_scopes.ltx` itself | `ToLowerAscii`, `TrimLtx`, `tests/pip_cfg_check.h` |
| `ShotAxis` | scope axis: shortest-arc turn, screen and PiP UV offsets, PiP half-FOV | `RotateByArc`, `ScopeAxisOffsets`, `PipHalfTan` |
| `PupilTube` | exit-pupil tube: centred field, shift uncovering the far side, edge curve, fully dark shift, field radius from the eye distance | `TubeFieldRadius`, `TubeDarkness`, `TubeCoverage`, `TubeShiftFullDark` |
| `Kick`, `PipKick`, `PipAimIn`, `AimApproach` | shot kick impulse peaking at the requested size (critical and springy, which swings past rest), repeatable per-shot variation and its spread with motion and stance, recoil scale limits, aim-in lateral/depth factors, aim-in approach error (still: from below; moving: from the side, slower settle; lead/lag) | `SpringImpulseForPeak`, `HashUnit`, `ShotKickPeaks`, `PipKickRecoilScale`, `PipAimInFactors`, `AimApproachError`, `MotionLevel` |

How it works:

- The code under test lives in [ogsr_engine/Include/pip_dlssg_math.h](../ogsr_engine/Include/pip_dlssg_math.h), standard library only. The engine includes the same header (`dx11_dlssg_bridge.cpp`, `Weapon.cpp`), so the tests exercise the production code, not a copy. Keep that header free of engine/Windows includes, otherwise `tests\run_tests.cmd` stops compiling.
- `tests\mini_test.h` is a ~100-line framework (`TEST`, `CHECK`, `CHECK_EQ`, `CHECK_NEAR`); add a `tests\test_*.cpp` file and it is picked up automatically.
- `PipCfgValidator` is intentionally stricter than the engine, which silently clamps out-of-range values (`Weapon.cpp`, `pip_cfg_load`). The engine's `CInifile` parser itself is not tested.

Not covered (needs a GPU / the game): the frame pacer thread, fences and D3D12 interop, the PiP render passes and shaders, the per-frame pupil update in `SkeletonX.cpp` (`pec_update_view`; its tube math is covered by `PupilTube`). Candidate for the next extraction into the same header: the NGX retry backoff.

## 6. Human scope test

For checking the rendered scope image and the bridge by hand, in a real install (pass `-Install <game folder>` or set `$env:OGSR_TEST_INSTALL`; it needs scope models, which vanilla SoC has none of):

```powershell
pwsh tools\prepare_scope_test.ps1 -Launch [-Save <name>]   # deploy exe + shaders, force the scope settings, write the test kit
# in game: console -> cfg_load pip_test
pwsh tools\check_scope_test_log.ps1                        # after closing the game: scan the log for known problem lines
```

The scenarios, expected results and what to report are in [SCOPE_TEST_PLAN.md](SCOPE_TEST_PLAN.md).

To test a build from CI (a branch, commit, pull request or release) instead of your own, see [TESTING_CI_BUILDS.md](TESTING_CI_BUILDS.md).

Second install, SWR (Stalker Weapon Reanimation 1.5): different weapon models, HUD hands and animations than GA, on vanilla SoC data, with fixed-zoom `s3dss.script` scopes instead of GA's dynamic zoom. SWR itself has 2D scopes only; the 3D lenses come from a separate scope pack, `scopes_swr.zip` in the [`scopes` release](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/scopes) (HUD models with lens meshes, weapon configs with `3dss_enabled` and `3d_*` keys, SWR's `unique_items.ltx` with the unique weapons' scope keys, vanilla `bind_stalker.script` plus the `s3dss.update()` and `swr_hud_fov` calls). The setup downloads it. The same release has `scopes_swr_zrp.zip`, the original pack for SWR on ZRP 1.09 (its `bind_stalker.script` and `unique_items.ltx` need ZRP); the setup does not use it. Download `SWR_SoC_1.5.rar` in a browser from [ModDB](https://www.moddb.com/games/stalker/addons/stalker-weapon-reanimation-soc-ogsr) (it blocks scripted downloads), then:

```powershell
pwsh tools\setup_swr_test.ps1 [-Install <game folder>] [-SocDir <vanilla SoC>] [-SwrArchive <rar>] [-LensPack <zip|folder|URL>] [-NoLensPack] [-Launch]
pwsh tools\check_scope_test_log.ps1 -Install <game folder>
```

It builds the install from vanilla SoC 1.0006 `gamedata.db*` (hard links on the same drive), the repo's gamedata and DLLs, SWR's gamedata and the scope pack on top; then lists the weapons with `3dss_enabled = true` and runs `prepare_scope_test.ps1` with the base weapons (without the `_m1`/`_arena`/`_coll`/`_luckygun` variant suffixes), their scopes and ammo as the spawn list, and `-NoBackup` (the install has no older exe for the A/B rows). Missing inputs are looked up (`$env:OGSR_SOC_DIR`, Steam/GOG paths, `Downloads\SWR*`, `$env:OGSR_SWR_LENS_PACK`) or asked for. The pack download is cached in `%LOCALAPPDATA%\OGSR-scope-test` and fetched again when the release asset's size changes. Re-runs only redeploy, except that a pack not applied yet is added to an existing install; `-Force` rebuilds. SWR's own `bin_x64` and `Optional Features`, and Explorer's `desktop.ini`/`Thumbs.db`, are skipped. The pack must not depend on ZRP or other mods (no `_z`, `dbglog`, `_custom_items.ltx`): the install has only vanilla, SWR and the fork. It does need SWR 1.5: its weapon HUDs use SWR's separated hands (`[actor_hud*]` in SWR's `actor.ltx`, `wpn_hand_*.ogf`); on vanilla SoC without SWR the game crashes in `player_hud.cpp:118` when the first weapon is drawn. Verified 2026-12-06 with the rebased pack: a new game loads (`all.sav` written) and runs with the bridge active and no script errors; the only problem line is a missing `terrain_escape_puddles_mask` texture. The PiP image itself is unverified there until a human runs [SCOPE_TEST_PLAN.md](SCOPE_TEST_PLAN.md).

## 7. In-game replay autotests

`tools\immersion_test\` replays scripted mouse and key input in a running game, records a per-frame CSV of the ImmersionMotion springs and a desktop video, and compares two builds (A/B). It needs a real install and an NVIDIA GPU, so it runs locally, not in CI.

- Usage, parameters and requirements: [tools/immersion_test/README.md](../tools/immersion_test/README.md).
- Script format, console commands, log lines and CSV columns: [tools/immersion_test/CONTRACT.md](../tools/immersion_test/CONTRACT.md).
- Use a separate install per branch, with that branch's shaders and `pip_scopes.ltx`; see the warning in the README.
- When a pull request needs these tests: [PR_TESTING.md](PR_TESTING.md).
