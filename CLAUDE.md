# CLAUDE.md — OGSR-Engine-Dlssg-Pip-scopes

Fork of the OGSR engine (S.T.A.L.K.E.R. Shadow of Chernobyl, C++/DX11), based on upstream OGSR main at commit `034e05a`, branch `pip-dlssg`. It adds:

1. true picture-in-picture 3D weapon scopes (second scene render through the scope lens, 3D eyecup, exit-pupil shadow);
2. NVIDIA DLSS Frame Generation via a D3D11 -> D3D12 bridge with a frame pacer.

## Project facts

- Solutions/projects: `Engine.sln`, engine code under `ogsr_engine/`, game resources under `Game/Resources_SoC_1.0006/gamedata/` (shaders `shaders/r3/3dss*`, `pip_*.h`, `scripts/s3dss.script`, `config/pip_scopes.ltx`).
- Build: VS 2022 (Community OK) with Desktop C++ workload, x64 + Release. Run `Update_Components.cmd` first (fetches pinned deps incl. the NVIDIA DLSS SDK into `3rd_party/Src/NVIDIA_DLSS`). Command line: `msbuild Engine.sln -m -nologo -v:m -p:Configuration=Release -p:Platform=x64 -nr:false` (see `build.bat`). When building from Git Bash, clear `NoDefaultCurrentDirectoryInExePath` first (as `build.bat` does) or shader compilation fails with error 9009. Never build in a cloud-synced folder (file locks break the build). `nvngx_dlss.dll` + `nvngx_dlssg.dll` must sit next to `bin_x64\xrEngine.exe` (copy from `3rd_party/Src/NVIDIA_DLSS/DLSS/lib/Windows_x86_64/rel/`).
- Do not modify `build.bat`, `build.log`, `mod/`, `bin_x64/`.
- Unit tests (no engine build, MSVC only): `tests\run_tests.cmd [filter]`; details in `docs/BUILDING_AND_TESTING.md` section 5. Pure logic shared with the engine lives in `ogsr_engine/Include/pip_dlssg_math.h` (std only); new testable logic goes there, with a test in `tests/`.

## R5 test installations

Owner direction, 15 December 2026. Applies to R5 DX12 and R5 Vulkan.

- Use the OGSR PiP Scopes fork alone for routine gameplay, rendering, regression and performance tests. Start a new game or load a compatible OGSR-only save.
- Use OGSR + Gunslinger Addon (GA) only when testing scopes, including PiP. Keep that installation, profile and saves separate.
- For the rest of DX12 N8 the owner allows wider use of the GA installation. The final N8 build must still pass on plain OGSR without GA files.
- Label results with the configuration. Match the R4 control to the same installation, settings and route. Keep historical GA captures labeled as GA. Establish an OGSR-only reference before comparing ordinary runs.

## R5 storage and handoff

Owner clarification, 20 December 2026. Include this in every worker brief, launcher and handoff. Use D:\BzExcluded\R5 or E:\BzExcluded\R5 for game builds, active installs and hot scratch. Put new runs in R5-Scratch/RENDERER/unique-run under that root (DX12 or Vulkan). Keep temp output there and clean it on exit. Never create loose files, folders or new aliases at drive roots. Reuse an existing verified short junction only for command length limits. Keep source, saves and records backed up outside exclusions. Check the actual output and temporary paths before launch. Never stage R5 data on C:.

Use separate cold archive folders under `V:\BzExcluded\R5-Archive\DX12` or `V:\BzExcluded\R5-Archive\Vulkan` for retained evidence. Verify SHA-256 hashes and replay paths from the archive before retiring staged copies. After each batch and before handoff, remove only your own unnecessary disposable files. Preserve shared or active files, unique evidence, controls, saves and live dependencies. Keep links outside guarded installs. Existing C: cleanup is coordinated separately.

## GPU capture tools

See the [graphics tools guide](docs/renderer/guides/GRAPHICS_TOOLS.md) for project checks, Tracy, Nsight, frame analysis and debugging. On the owner's PC, use RenderDoc for native R4 (D3D11) and Vulkan, and Microsoft PIX for R5 DX12, including translated D3D11On12 work. See `~/.t3/projects/t3-setup/lessons/gpu-capture-tools.md` for install paths. Include the relevant tools in worker briefs.

For parity issues, match the replay index and view across runs. Trace a differing pixel back through the lens, post and UI draws. Keep the R4 reference on native D3D11. Run captures and GPU replays separately under the T3 test mutex, keep captures private and confirm fixes with the usual uninstrumented acceptance runs.

GPU capture guidance by GPT-6.3 Astra (Codex).

## Native DX12 delivery

The [architecture and decisions](docs/renderer/native/NATIVE_ARCHITECTURE.md) map the runtime paths, ownership, model contributions and validation tools. Use the [N2 geometry notes](docs/renderer/native/N2_GEOMETRY.md) to reproduce the first offscreen indexed draws. Check the [current tracker](docs/DX12_NATIVE_PROGRESS.md) before treating a diagnostic milestone as gameplay coverage.

On `dx12-native-level`, read the [latest native checkpoint](docs/DX12_NATIVE_CHECKPOINT.md), [handoff](docs/renderer/HANDOFF.md), [native plan](docs/DX12_NATIVE_PLAN.md#integration-order) and [checklist](docs/DX12_NATIVE_PROGRESS.md). Wait for owner approval before starting implementation or dispatching workers. Follow the [worker assignments](docs/DX12_NATIVE_PLAN.md#parallel-work) and [phase review procedure](docs/DX12_NATIVE_PLAN.md#phase-reviews). N0, N1 and subsequent N numbers are phases. Each checkbox is a milestone. Require an independent review after every phase. Use Claude Opus at Medium for N7 and Gemini 4 Neon at Medium for other phases. Use the [T3 test mutex](docs/DX12_NATIVE_PLAN.md#t3-test-mutex) for every game, GPU and focus test, including worker runs.

Follow the [native checkpoint cadence](docs/DX12_NATIVE_PLAN.md#checkpoint-cadence). After each milestone, checkpoint, commit, push and continue without requesting compaction. After each reviewed phase, checkpoint, commit, push, ask the owner to compact and pause. Native delivery guidance by GPT-6.3 Astra (Codex).

**N8 M1 · 21 December 2026 · GPT-6.1 Terra (Codex)** — The lead verified [M1](docs/renderer/native/N8_M1.md) on `df79b3167` for the frozen OGSR-only and OGSR + GA scope paths only. N8 remains open at 33/36. M2 starts with the service removal and coverage audit. R4 remains the default and the public N7 preview is unchanged.

**N8 M2 · 24 December 2026 · Claude Opus 5.6** — [M2](docs/renderer/N8_M2_TRACKER.md#integrated-acceptance) is accepted: native D3D12 from launch to exit for the frozen profiles, 34/36. Current work is on branch `dx12-n7-interactive`. Read the [limits](docs/renderer/N8_M2_TRACKER.md#m2-limits) before calling anything complete.

**N8 M3 · 28 December 2026 · Claude Opus 5.6** — [M3](docs/renderer/N8_M3.md) is accepted for plain OGSR on Cordon and the Agroprom water view, 35/36. The owner's playtest and Alt+Tab checks are still required on the final N8 build. Read its failed rows and limits before calling anything complete.

**N8 M4 · 30 December 2026 · Claude Opus 5.6** — [M4](docs/renderer/N8_M4.md) is accepted and N8 is closed at 36/36 for Cordon. **DX12 work is paused:** no migration, new repository or N9 work before the owner approves it. Read the gaps and limits before calling anything complete.

## Documentation

- On `dx12-research`, read the [R5 handoff](docs/renderer/HANDOFF.md) first. The native rail yard and D3D11On12 gameplay experiments are separate. A real level on native D3D12 remains open. Handoff by GPT-6.3 Astra (Codex).

- On `dx12-research`, checkpoint and ask for compaction only after a major phase or a verified milestone advances the tracker. Continue through routine changes, tests and reviews without pausing. Refresh [Live progress](docs/DX12_PROGRESS.md) in the same commit as every [checkpoint](docs/DX12_CHECKPOINT.md). Update the date, evidence, milestone checkboxes and next dependency. Regenerate and commit `docs/renderer/progress.svg` with `python docs/renderer/progress.py`, then push and verify the tracker on GitHub as described in the [research plan](docs/DX12_RESEARCH_PLAN.md#branch-and-integration-rules).

- `.github/README.md` — fork box at the top (keep it accurate), then the untouched upstream OGSR README below it.
- `.github/PIP_DLSSG.md` — user-facing console commands, config keys, modding notes.
- `docs/ARCHITECTURE.md` — developer guide to the fork internals (DLSS-G bridge, PiP render path, eyecup/pupil, ImmersionMotion rules, file map), with `path:line` citations.
- `docs/MODDING.md` — step-by-step: adding PiP to a weapon.
- `docs/BUILDING_AND_TESTING.md` — build, test install, autostart flags, log lines.
- `docs/SCOPE_TEST_PLAN.md` — human in-game test scenarios; prepared with `tools\prepare_scope_test.ps1` (OGSR GA install) or `tools\setup_swr_test.ps1` (SWR install), checked with `tools\check_scope_test_log.ps1`.
- `docs/PR_TESTING.md` — what a pull request that changes in-game behaviour must test and report (spec, in-game replay A/B, clean install, human check).
- `tools/immersion_test/` — in-game replay autotests (`README.md`, `CONTRACT.md`); one install per branch with that branch's gamedata.

## Conventions

- Docs in English, plain and concise; tables for commands/config keys; no marketing language.
- Every AI-generated document must include a visible author byline naming the exact model that wrote it. Credit each contributing model on jointly authored documents and preserve existing author credits when revising them. A commit trailer alone does not count as a signature.
- Code comments are partly Polish/Russian — translate, don't quote.
- Verify console command names, defaults and ranges in `ogsr_engine/Layers/xrRender/xrRender_console.cpp` before documenting them; cite sources as `path:line`. If a fact cannot be verified from code or existing docs, write "unverified".
- Don't duplicate what `.github/PIP_DLSSG.md` already covers; link to it.

**Author — NVIDIA Nemotron 3 Ultra (OpenRouter, openrouter/nvidia/nemotron-3-ultra-550b-a55b:free) · 18 December 2026**
