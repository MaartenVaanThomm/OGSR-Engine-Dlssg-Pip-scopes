# Testing CI builds

How to get the engine that CI built for a branch, commit, pull request or release, and how to test it on the two test installs: OGSR GA and SWR. To build it yourself instead, see [BUILDING_AND_TESTING.md](BUILDING_AND_TESTING.md). The test scenarios are in [SCOPE_TEST_PLAN.md](SCOPE_TEST_PLAN.md).

## 1. What CI builds

The workflow is `.github/workflows/push.yml` ("Main Workflow"). It runs on every push to any branch, on every pull request, on release creation and on manual dispatch. Each run has a `tests` job (unit tests) and a `build` job with two configurations, and each configuration uploads one artifact:

| Artifact | Use it for |
| :--- | :--- |
| `OGSR_Engine_SHOC_EDITION_x64_3.<run>_Release.7z` | Normal testing. |
| `OGSR_Engine_SHOC_EDITION_x64_3.<run>_ReleaseTracyProfiler.7z` | Profiling with the Tracy profiler only ([TRACY_SCOPE_PROFILING.md](TRACY_SCOPE_PROFILING.md)). |

`<run>` is the workflow run number, not a version. The archive holds the contents of `Game/Resources_SoC_1.0006`: `bin_x64\` (the exe, `nvngx_dlss.dll` and the other DLLs) and the fork's `gamedata\`.

`nvngx_dlssg.dll` is not in the archive; the build only copies `nvngx_dlss.dll` (`ogsr_engine/xr_3da/XR_3DA.vcxproj:111`). Without it the bridge falls back to the native D3D11 path, so you can't test frame generation. Everything else works. `prepare_scope_test.ps1` adds the DLL from a checkout where `Update_Components.cmd` has been run.

A push to a branch of this repo that has an open pull request starts two runs on the same commit, one for `push` and one for `pull_request`. Both build the same code; use either one.

## 2. Where to get the artifact

Downloading artifacts requires being signed in to GitHub, even for this public repo. Artifacts expire; GitHub's default retention is 90 days (this repo's setting is unverified). After that, build the commit yourself.

The workflow name is `Main Workflow`. With the GitHub CLI, run these commands from a checkout of the repo, or add `-R MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes` to each.

| What you want | Web | GitHub CLI |
| :--- | :--- | :--- |
| Latest build of a branch | Actions tab, Main Workflow, filter by branch, open the newest green run, Artifacts section at the bottom of the Summary page | `gh run list -w "Main Workflow" -b <branch> -L 5` |
| A specific commit | Commit page (or the branch's commit list), green check, Details, Summary | `gh run list -w "Main Workflow" -c <full sha>` |
| A pull request | PR page, Checks tab, Main Workflow, Summary | `gh pr view <number> --json headRefName,headRefOid`, then list runs by that branch or commit |
| A release | The release page's assets (attached by the `publish` job) | `gh release download <tag> -p "*_Release.7z"` |

Download the artifact of a run:

```powershell
gh run download <run id> -n OGSR_Engine_SHOC_EDITION_x64_3.<run>_Release.7z -D <folder>
```

Use a green run whose commit matches what you want to test. `gh run view <run id>` shows the commit.

## 3. Using the artifact with the test scripts

`tools/prepare_scope_test.ps1` and `tools/setup_swr_test.ps1` deploy `bin_x64\xrEngine.exe` and the shaders **from a repo checkout**, not from the archive. To test a CI build:

1. Check out the commit the run built: `git fetch origin` then `git switch --detach <sha>`. The shaders must come from the same commit as the exe.
2. Run `Update_Components.cmd` once if you want frame generation; it provides `nvngx_dlssg.dll`.
3. Extract only the archive's `bin_x64\` into the checkout's `bin_x64\`. Don't extract the archive's `gamedata\` over a game install: it would replace that install's own scripts and configs. The scripts copy only what the test needs.
4. Run the script for your install (sections 4 and 5).

`prepare_scope_test.ps1` may warn that `xrEngine.exe` is older than the engine sources. With a CI exe this is expected, because the checkout's files are newer than the build. Ignore it if the run's commit matches the checkout.

If you build the commit yourself instead, skip step 3.

What the archive's `gamedata\` is for: it is the repo's `Game/Resources_SoC_1.0006/gamedata`, the fork's files for a fresh install. For testing, only two parts matter:

- The scope shaders (`shaders\r3\3dss*`, `pip_*.h`) must come from the same commit as the exe; a mismatch can render wrong scope images. `prepare_scope_test.ps1` and `setup_swr_test.ps1` copy them from the checkout, and `tools/immersion_test/run_replay.ps1` warns when an install's copies differ ([PR_TESTING.md](PR_TESTING.md), rule 4).
- `config\pip_scopes.ltx` is needed only if the install has none. An existing one holds tuned per-weapon values, so `prepare_scope_test.ps1` leaves it alone.

The rest (scripts, other configs, textures) would replace a mod's own files, which is why step 3 says not to extract it over an install.

## 4. OGSR GA install

The main test install: OGSR Gunslinger Addon (GA) with GA's own dynamic-zoom scopes. GA forces `hud_crosshair_hard` on (`ogsr_engine/xrGame/console_commands.cpp:1567-1568`).

```powershell
pwsh tools\prepare_scope_test.ps1 -Install <GA folder> -Launch [-Save <save name>]
# in game: console -> cfg_load pip_test   (AK-74, PSO scope, ammo; god mode and unlimited ammo)
pwsh tools\check_scope_test_log.ps1 -Install <GA folder>   # after closing the game
```

Close the game first, because the running exe is locked. The script keeps the install's original exe as `xrEngine.orig.exe`, mirrors the repo shaders and clears the shader cache when they changed, sets the scope settings in `_appdata_\user_ogsr.ltx` (skip with `-KeepSettings`) and writes `_appdata_\pip_test.ltx`.

GA can't test fixed-zoom `s3dss.script` scopes, the eyecup and exit-pupil shadow (no `susat` or `3dss_pso` lens), or anything outside GA's weapon set; use the SWR install for those.

## 5. SWR install (no GA needed)

Vanilla SoC 1.0006 data, the fork, Stalker Weapon Reanimation 1.5 and the 3D scope pack from the [`scopes` release](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/scopes). It covers fixed-zoom `s3dss.script` scopes and the eyecup, but not GA's dynamic zoom.

Needs: a vanilla SoC 1.0006 install, 7-Zip, and `SWR_SoC_1.5.rar` downloaded in a browser from [ModDB](https://www.moddb.com/games/stalker/addons/stalker-weapon-reanimation-soc-ogsr) (ModDB blocks scripted downloads).

```powershell
pwsh tools\setup_swr_test.ps1 -Install <new folder> [-SocDir <vanilla SoC>] [-SwrArchive <rar>] -Launch
pwsh tools\check_scope_test_log.ps1 -Install <new folder>
```

The script builds the install, lists the weapons with 3D scopes and runs `prepare_scope_test.ps1` with them as the spawn list. Later runs only redeploy the exe and shaders, so re-run it after updating the checkout's `bin_x64`. Details are in [BUILDING_AND_TESTING.md](BUILDING_AND_TESTING.md) section 6.

Outside GA, `hud_crosshair_hard` is off by default. Turn it on in the console (`hud_crosshair_hard on`) to test anything about where hip-fire shots go with the hard crosshair.

## 6. Reporting

Report the run number or commit you tested, the install (GA or SWR) and the GPU, plus the newest log from `_appdata_\logs` and the output of `check_scope_test_log.ps1`. [SCOPE_TEST_PLAN.md](SCOPE_TEST_PLAN.md) lists what each scenario should show.
