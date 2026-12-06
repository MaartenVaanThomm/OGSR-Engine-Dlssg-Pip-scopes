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
4. Launch flags for a quick in-game test. `-start <cmd>` / `-load <cmd>` execute `<cmd>` as a console command at startup (`ogsr_engine/xr_3da/x_ray.cpp:211-219`; the `start` command itself is `CCC_Start`, `ogsr_engine/xr_3da/xr_ioc_cmd.cpp:492`, which parses `server(...) client(...)` and starts the game, x_ray.cpp:501-520):

   ```text
   xrEngine.exe -start server(all/single/alife/new) client(localhost)
   ```

   `-load <text>` executes `<text>` as a console command at startup too (e.g. loading a save).

   `-ltx <file>` selects an alternative fsgame.ltx (`x_ray.cpp:109-112`). For DLSS-G: `-nodlssg` disables the bridge, `-forcedlssgbridge` keeps the D3D12 swap chain even without FG support, `-dx12dbg` enables the D3D12 debug layer.

## 4. What to check in the log

Log file: the usual X-Ray log in the appdata root (`$logs$`), e.g. `_appdata_\logs\xrEngine_*.log`.

DLSS-G bridge (`[DLSS-G Bridge]` / `[DLSS-G]` prefixes):

| Log line | Meaning |
| :--- | :--- |
| `* [DLSS-G Bridge] Disabled via -nodlssg switch` | bridge off, native D3D11 swap chain (dx11_dlssg_bridge.cpp:777) |
| `* [DLSS-G Bridge] v2 initialized: D3D11.4 <-> D3D12 interop, PRESENT + WORK queues, GPU LUID ...` | D3D12 device + queues + fences + pacer thread up (:916) |
| `* [DLSS-G Bridge] r_dlssg_fps=0 (auto): using N fps (~97% of refresh).` and `Display Refresh=... output target ... (base ...)` | auto target fps = ~97% of the monitor refresh; base rate is half (:267-271) |
| `* [DLSS-G Bridge] D3D12 SwapChain active (Tearing=.., Buffers=.., Format=.., DLSSG_Ready=..)` | bridge swap chain created (:1011) |
| `* [DLSS-G Bridge] Frame generation not supported on this GPU, using native D3D11 path.` | fallback to native D3D11 (:1001) |
| `* [DLSS-G] NGX D3D12 initialized. Max generated frames per real frame: N` | NGX up; runtime modes above 2x are clamped (dlssg_ngx_wrapper.cpp:100) |
| `!![DLSS-G Bridge] ...` / `!![DLSS-G] ...` | init failures: missing ID3D11Device5/Context4, D3D12CreateDevice, LUID mismatch, queue/fence creation, NGX init/capabilities |
| `! [DLSS-G Bridge] Fence operation failed (ignored): ...` | a cross-queue fence Wait/Signal failed (logged once; dx11_dlssg_bridge.cpp:59-66) |
| `! [DLSS-G Bridge] DLSS-G feature creation failed (N in a row), next attempt in S s.` | NGX feature creation failed; exponential backoff 1..30 s (:2073) |
| `! [DLSS-G Bridge] FG slot %u still owned by the pacer after 250 ms, draining.` | slot contention, pacer drained (:2113) |
| `! [DLSS-G Bridge] ReShade ordering wait timed out after 150 ms (batch ...)` | ReShade mid-frame pass couldn't be ordered after the previous present (rate-limited 1/s, :1681) |
| `! [DLSS-G Bridge] DrainPendingPresents: pacer still busy after 1 s ...` then FATAL after 5 s | shutdown/resize drain stuck (:590, :604) — a FATAL here means a real pacer bug |
| `* [DLSS-G Bridge] Pacing log: <path>` | `r_dlssg_log 1` active (:353) |
| `--[ReShade]: Loaded compatibility addon` / `!![ReShade]: ... didn't load` | ReShade addon state (x_ray.cpp:237-239) |

Pacing CSV: set `r_dlssg_log 1`, then read `$logs$\dlssg_pacing.csv` — columns `batch,slot,interp,frame_start_ms,eval_done_ms,work_ms,period_ms,interp_target_ms,interp_call_ms,interp_ret_ms,real_target_ms,real_call_ms,real_ret_ms,reshade_wait_ms,queue_len` (times in ms relative to log start; dx11_dlssg_bridge.cpp:338-360, :545-560). Use it to verify the 2x cadence: `real_target` should advance by ~`period_ms`, with `interp_target` halfway between.

PiP scopes (`[PiP eyecup]`, `[PiP cfg]` prefixes, from SkeletonX.cpp / Weapon.cpp):

- `* [PiP eyecup] <model>: soczewka R=... muszla: ...` — lens calibration succeeded (center/axis/radius, eyecup rim/ring/tube).
- `! [PiP eyecup] <model>: nie udalo sie dopasowac soczewki 3DSS` / `nie znaleziono muszli wokol soczewki` / `nie znaleziono podmeshu korpusu lunety` — eyecup calibration failed (check lens UVs, lens texture name must contain `susat`/`3dss_pso`).
- `* [PiP cfg] ...` — `r_3dss_pip_cfg_info` / `_save` / `_reload` output (current `lens_scale`, `body`, `z_offset`).

Sanity check for PiP in game: `g_3d_scopes 1`, `r_3dss_pip 1`, raise a 3D-scope weapon to the eye — the lens should show a real magnified scene render, the scope body stays 3D, and mouse sensitivity drops via `r_3dss_pip_zoom_sens`.
