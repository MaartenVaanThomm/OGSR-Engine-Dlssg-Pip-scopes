# PiP scope optimization: checkpoint

Plan: [../SCOPE_OPTIMIZATION_PLAN.md](../SCOPE_OPTIMIZATION_PLAN.md). Phase 0 contract: [P0_SPEC.md](P0_SPEC.md) (its "Revision 1" section wins over the text above it). Baseline numbers: [../SCOPE_PROFILING_REPORT.md](../SCOPE_PROFILING_REPORT.md), section "Fixed-camera baseline (phase 1)". A fresh session reads the plan, then this file.

## Status (2026-12-10, ~01:20)

- **Phase 0 and phase 1 done.** **Phase 2 (brainstorm) is next**, waiting for the user's go-ahead after a compact.
- Branch `pip-scope-optimization`. Commits: `33bc22322` plan; `595774975` phase 0; `2892d9b38` `-start` launch fix; `9f760a2b9` compare-script CSV fix; `766fd44fe` bench screenshot-frame fix; phase 1 docs = the commit that adds this version of the file.
- Baseline exe: `bin_x64\xrEngine.pipbase.exe` = build of `766fd44fe`, ReleaseTracyProfiler, SHA-256 prefix `ba97f50a3d704050` (`bin_x64` is gitignored; local only). `bin_x64\xrEngine.exe` is the same build. The phase-0 exe (`c3aff832...`) is superseded: it counted screenshot frames.
- Gate at `766fd44fe`: 44 tests pass; ReleaseTracyProfiler built (exit 0, `pip_rr_*` zones present). Release config not rebuilt for this small non-Tracy change; build it at the next gate.

## Baseline (run `pip_run_base_20261210_011316.json`, GA install logs)

| | Avg FPS | 1% low | Frame mean |
|---|---:|---:|---:|
| PiP off | 155.2 | 126.9 | 6.44 ms |
| PiP on | 101.7 | 75.5 | 9.83 ms |
| **Cost** | | | **3.39 ms** (noise 0.15 ms) |

Target confirmed in the plan: cost <= 2.37 ms (-30%). Tracy: `pip_scope_pass` 2.99 ms CPU, `pip_render` 3.76 ms GPU. Biggest lead: PiP lighting 1.15 ms CPU / 1.24 ms GPU, 2-2.5x the main pass (shadow-map generation 0.88 vs 0.41 ms CPU). PiP G-buffer CPU about equals the main pass (1.17 vs 1.09 ms). Absolute FPS drifts ~8% between launches; cost drifts ~0.15 ms; compare costs.

## Phase 1 lessons

- `-load <save>` crashes at startup (upstream: `load` runs `ai()` -> `luabind::open` before the renderer sets luabind's allocator). Use `-start server(<save>/single/alife/load) client(localhost)`. Debugged with `cdb` (Windows SDK, `C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe`); the game log is buffered and loses the last ~40 s on a hard crash, WER has no stack.
- The save restores camera yaw/pitch (`Actor_Network.cpp:143`): the view is set by re-saving `test`. The user re-saved it aimed at a Cordon village NPC.
- `tracy-csvexport` does not quote zone names; template names contain commas.
- The coordinator ran the bench itself (`run_scope_bench.ps1`, ~2.5 min); the user only has to keep hands off.

## Decisions (user-confirmed, unchanged)

| Topic | Decision |
|---|---|
| Test save | `test` in `E:\Gry\OGSR-GA` (AK-74 + PSO, village view) |
| Tracy tools | CLI in `%LOCALAPPDATA%\Programs\Tracy-0.11.2`; scripts use `$env:OGSR_TRACY_DIR` |
| Brainstorm (phase 2) | `codex`/`gpt-6.2-astra` medium + `antigravity`/`gemini-4-neon` medium; board `docs/optimization/BOARD.md`, rounds per plan |
| P3 workers | shared-state: `muse`/`muse-spark-1.3` high; simple: `acpRegistry_glm_agent`/`glm-5.3-flash` (Z.ai) `thought_level: high` (used for the screenshot fix: passed first try) |
| Review | `codex`/`gpt-6.2-sol` medium, re-checks low |
| Coordinator | does not edit engine code (tools/docs one-liners OK); checkpoints + compact after each phase |

## Next step: phase 2 (agents)

1. Check AI Meter usage (Codex/OpenAI, Antigravity).
2. Write the brainstorm brief in `docs/optimization/BOARD.md`: goal and target, the baseline + Tracy tables above, the three findings in the report, constraints (one cvar per optimization, default-on only with no visible change, plan section "Phase 2"), and the round format from the plan.
3. Run the two-model board, then rank the backlog; checkpoint; ask to compact before phase 3.

## Open questions

None.
