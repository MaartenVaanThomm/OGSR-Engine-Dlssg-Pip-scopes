# CLAUDE.md — OGSR-Engine-Dlssg-Pip-scopes

## R5 storage on this PC

Use D:\BzExcluded\R5 or E:\BzExcluded\R5 for game builds, active installs and hot scratch. Put new runs in R5-Scratch/RENDERER/unique-run under that root (DX12 or Vulkan). Keep temp output there and clean it on exit. Never create loose files, folders or new aliases at drive roots. Reuse an existing verified short junction only for command length limits. Keep source, saves and records backed up outside exclusions. No C: staging. Archive cold evidence under V:\BzExcluded\R5-Archive\Vulkan and verify hashes and replay paths before retiring copies. Include these rules in worker briefs, launchers and handoffs.

## Project

Fork of the OGSR engine (S.T.A.L.K.E.R. Shadow of Chernobyl, C++/DX11), based on upstream OGSR main at commit `034e05a`, branch `pip-dlssg`. It adds:

1. true picture-in-picture 3D weapon scopes (second scene render through the scope lens, 3D eyecup, exit-pupil shadow);
2. NVIDIA DLSS Frame Generation via a D3D11 -> D3D12 bridge with a frame pacer.

## Project facts

- Solutions/projects: `Engine.sln`, engine code under `ogsr_engine/`, game resources under `Game/Resources_SoC_1.0006/gamedata/` (shaders `shaders/r3/3dss*`, `pip_*.h`, `scripts/s3dss.script`, `config/pip_scopes.ltx`).
- Build: VS 2022 (Community OK) with Desktop C++ workload, x64 + Release. Run `Update_Components.cmd` first (fetches pinned deps incl. the NVIDIA DLSS SDK into `3rd_party/Src/NVIDIA_DLSS`). Command line: `msbuild Engine.sln -m -nologo -v:m -p:Configuration=Release -p:Platform=x64 -nr:false` (see `build.bat`). When building from Git Bash, clear `NoDefaultCurrentDirectoryInExePath` first (as `build.bat` does) or shader compilation fails with error 9009. Never build in a cloud-synced folder (file locks break the build). `nvngx_dlss.dll` + `nvngx_dlssg.dll` must sit next to `bin_x64\xrEngine.exe` (copy from `3rd_party/Src/NVIDIA_DLSS/DLSS/lib/Windows_x86_64/rel/`).
- Do not modify `build.bat`, `build.log`, `mod/`, `bin_x64/`.
- Unit tests (no engine build, MSVC only): `tests\run_tests.cmd [filter]`; details in `docs/BUILDING_AND_TESTING.md` section 5. Pure logic shared with the engine lives in `ogsr_engine/Include/pip_dlssg_math.h` (std only); new testable logic goes there, with a test in `tests/`.

## Documentation

- On `vulkan-native`, start with the N7 [batch tracker](docs/renderer/vulkan/N7_BATCHES.md) and [batch plan](docs/renderer/vulkan/N7_PLAN.md). They hold the current state, team and approval rules, and win over older text for N7. Then read the [native handoff](docs/VULKAN_NATIVE_HANDOFF.md), [latest checkpoint](docs/VULKAN_NATIVE_CHECKPOINT.md), [Cordon plan](docs/VULKAN_REAL_LEVELS_PLAN.md) and [checklist](docs/VULKAN_NATIVE_PROGRESS.md). Check for reviewed DX12 N3 before starting Vulkan N0. Follow the [T3 mutex rules](docs/VULKAN_REAL_LEVELS_PLAN.md#t3-test-mutex) for every game, GPU, WARP, benchmark and focus test, including workers. Reconcile the [open research checks](docs/VULKAN_REAL_LEVELS_PLAN.md#research-evidence) independently at every milestone. Publish both live views from `vulkan-native` only. Checkpoint, commit, push and [verify the Vulkan site](docs/VULKAN_REAL_LEVELS_PLAN.md#updating-the-tracker) at every milestone without asking for compaction. After each major phase, require [independent Gemini 4 Neon Medium review](docs/VULKAN_REAL_LEVELS_PLAN.md#milestones-and-phase-reviews), resolve blockers, checkpoint the accepted phase, commit, push, verify, then ask for compaction and pause. For N7 the reviewer is GPT-6.3 Astra Medium instead (owner, 23 December 2026). Native guidance by GPT-6.3 Astra (Codex), N7 pointers by Claude Opus 5.6 (Claude Code).
- On `vulkan-research`, Phase 5 is closed. Start with the [handoff](docs/VULKAN_HANDOFF.md) and [checkpoint](docs/VULKAN_CHECKPOINT.md). Keep the original Escape workload separate from the procedural yard. Use the private D: install and the shared PowerShell 7 lock for every game, GPU and focus test through cleanup, including workers. Release between separate runs. Keep builds, analysis and retries outside. If research resumes, record decisions, contributors and independent reviews, checkpoint each milestone and publish only the Vulkan tracker. Vulkan note by GPT-6.3 Astra (Codex).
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

## Persistent native renderer documentation

**GPT-6.3 Astra (Codex)** · Keep the [engineering record](docs/renderer/vulkan/NATIVE.md) current at each milestone. Record architecture and ownership, invariants, tradeoffs, rejected alternatives, faults and fixes, source SHAs, model names and roles, reproduction commands, evidence, uncertainty and next steps. Keep original credits and link the phase review and its dispositions. Retain failed controls. Keep private assets, logs and raw captures out of Git.
