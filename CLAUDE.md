# CLAUDE.md: branch `cop` (Call of Pripyat)

*Written by Claude Opus 5.6.*

OGSR engine for S.T.A.L.K.E.R. Call of Pripyat (C++/DX11), based on the upstream OGSR release [`3.616_CoP`](https://github.com/OGSR/OGSR-Engine/releases/tag/3.616_CoP), commit `e5c179865`. The other branches of this repository are for Shadow of Chernobyl (SoC); their default branch is `pip-dlssg`. The goal here is to bring over the picture-in-picture 3D scopes and NVIDIA DLSS Frame Generation from `pip-dlssg`. **Neither is ported yet**: check `git log` for what this branch has already changed.

## Rules

**The rules and workflows of this repository's default branch, `pip-dlssg`, come first.** They apply on `cop` too and win over anything in this file. Read the current versions before working, they are not copied here:

```
git fetch origin pip-dlssg
git show origin/pip-dlssg:CLAUDE.md
git show origin/pip-dlssg:docs/PR_TESTING.md
git show origin/pip-dlssg:docs/PR_BUILD_UPLOADS.md
git show origin/pip-dlssg:docs/TESTING_CI_BUILDS.md
```

Only for CoP, and only where they do not conflict with the above:

- `cop` is the main CoP branch. Start CoP branches from it and name them `cop-<topic>`. Never merge `cop` into an SoC branch.
- The base of a CoP pull request is `cop` in this repository. GitHub suggests `pip-dlssg` or the upstream OGSR repository instead, so set it by hand.
- The unit tests (`tests/`), the replay harness (`tools/immersion_test/`) and the test-install scripts are not ported to CoP yet. Where a rule needs them, say in the pull request that it could not be met.
- The repository is public: do not commit other people's mods, original game files, or anything whose author has not allowed publishing.
- If `push.yml` or `pr-build-drive.yml` changes on `pip-dlssg`, carry the change over to `cop`.

## Project facts

- Solution: `Engine.sln`; engine code in `ogsr_engine/`; the resources that OGSR ships in `Game/Resources_CoP_1.6.02/gamedata/`.
- Upstream CoP work is on the `main_cop_cs` branch and in the `*_CoP` tags of `https://github.com/OGSR/OGSR-Engine.git`; `main` there is SoC. Merge from upstream in its own pull request.
- Both games share history: `pip-dlssg` is based on upstream commit `034e05a79`, which is also an ancestor of `cop`. Changes can be merged or cherry-picked from it. Its resources are under `Game/Resources_SoC_1.0006/`, here they belong under `Game/Resources_CoP_1.6.02/`, and the two games differ in config and script layout.
- On `pip-dlssg`, `docs/ARCHITECTURE.md`, `docs/BRANCHES.md` and `CHANGELOG.md` describe how PiP and DLSS-G work and what has already been tried. Read them before porting.

## Building

GitHub builds the engine; nobody needs a local clone or Visual Studio. `.github/workflows/push.yml` ("Main Workflow") is the one of `pip-dlssg` without the unit-test job, changed to the CoP archive name and resource folder. It runs on every push and pull request and uploads two artifacts:

| Artifact | Use |
|---|---|
| `OGSR_Engine_COP_EDITION_x64_3.<run>_Release.7z` | playing and testing |
| `OGSR_Engine_COP_EDITION_x64_3.<run>_ReleaseTracyProfiler.7z` | profiling with Tracy only |

- `<run>` is the workflow run number, shared with the SoC builds, not an engine version. The archive holds `bin_x64\` and the repository's `gamedata\`.
- Download: Actions tab, the run, Artifacts at the bottom of the Summary page (needs a GitHub login; artifacts expire). Creating a GitHub release with a tag on a CoP branch builds the tag and attaches both archives to it permanently.
- If a change touches only C++ code, the tester needs only `bin_x64\` from the archive. If it touches `Game/`, list the changed files in the pull request: the test install has its own mods on top, and copying the whole `gamedata\` would overwrite them.
- Local build, if someone wants one: run `Update_Components.cmd`, then build `Engine.sln` as x64 Release in VS 2022.
