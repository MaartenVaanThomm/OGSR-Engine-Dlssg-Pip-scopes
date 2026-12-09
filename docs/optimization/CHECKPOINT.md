# PiP scope optimization: checkpoint

Plan: [../SCOPE_OPTIMIZATION_PLAN.md](../SCOPE_OPTIMIZATION_PLAN.md). A fresh session reads the plan, then this file.

## Status (2026-12-09)

- Phase: **phase 0 in progress** (user go-ahead given 2026-12-09).
- Git: branch `pip-scope-optimization` created from `pip-scope-profiling` (`2ebce1b11`); plan + this file committed there.
- No agents launched. `orchestrator_capabilities` already called in the planning thread; call it again in a new session before the first `delegate_task`.

## Decisions (user-confirmed)

| Topic | Decision | Reason |
|---|---|---|
| Test save | `test` in the GA install (`E:\Gry\OGSR-GA`, AK-74 + PSO attached) | user confirmed |
| Tracy tools | `tracy-capture.exe` / `tracy-csvexport.exe` from `%LOCALAPPDATA%\Temp\opencode\tracy-protocol72\build72-{capture,csvexport}\Release` (protocol 72); GUI in `%LOCALAPPDATA%\Programs\Tracy-0.11.2`. Phase 0 copies the two tools next to the GUI; scripts take `-TracyDir` / `$env:OGSR_TRACY_DIR` | Temp can be cleaned; the `build-*` (non-72) folders are another protocol; no machine paths in tracked files |
| Holding aim | `pip_bench` keeps the weapon zoomed via a dev cvar | user approved |
| Brainstorm timing | after the phase 1 baseline capture | models should argue about measured numbers |
| Human A/B | two launches: `xrEngine.pipbase.exe` vs `xrEngine.pipopt.exe`, both with the harness + zones; each runs the interleaved PiP off/on bench | user asked for "start without and with optimizations" |
| Coordinator | Claude Opus 5.5 medium (this role); writes briefs, runs `msbuild` + `tests\run_tests.cmd` gate, synthesizes; does not edit engine code, review fixes go to workers | LESSONS rule for coordinator + cheap workers |
| Brainstorm models | `codex`/`gpt-6.2-astra` medium + `antigravity`/`gemini-4-neon` medium; no Claude brainstormer | coordinator's view enters at synthesis; two families enough |
| P0a/P0c/P0d, docs | `acpRegistry_mistral_vibe`/`mistral-large-4-0`, `thinking: low` | specified tasks with gates |
| P0b (bench command, forced zoom) | `mistral-large-4-0`, `thinking: high` | riskiest P0 task (weapon state in `xrGame`, GA zooms via its own script) |
| P3 shared-state optimizations | `muse`/`muse-spark-1.3`, `reasoningEffort: high` (pass explicitly), fallback `qwen4-max(openai)` high | cross-pass invariants |
| P3 simple optimizations | `acpRegistry_glm_agent`/`glm-5.3-flash` (Z.ai, not Mistral-hosted), `thought_level: high` (pass explicitly), fallback `acpRegistry_qwen_tokenplan`/`qwen3.8-max(openai)` medium | user: GLM goes through Z.ai; fallback on another provider |
| P0 step-up | Mistral Large -> Copilot `mai-code-2` medium -> `muse-spark-1.3` high | spreads load off Mistral Vibe |
| Review | `codex`/`gpt-6.2-sol` medium, fix re-checks low; focus checklist + `COVERED:` line | different family from coordinator |
| Excluded | Gemini CLI (out of quota); Claude/Codex/Gemini as implementation workers | user |
| Checkpoints | after each phase: update this file, commit with the phase, ask the user to `/compact` or `/clear` | save tokens |

## Usage snapshot (AI Meter, 2026-12-09 10:26)

Claude 3% of 5 h / 40% of week; OpenAI 28% week; Antigravity Gemini 10% of 5 h / 48% week; Muse 1% of 5 h / 16% week; Mistral Vibe 25% month; Qwen 10% month; Copilot ~0% month; Grok 32% week; Z.ai 96% week at 10:26; user reported it reset later that day, so Z.ai GLM is used without fallback in phase 3. Re-check before each phase. Routing table observed 2026-12-07 (current month, OK).

## Next step: phase 0

1. Create branch `pip-scope-optimization`, commit the plan + this checkpoint.
2. Re-check AI Meter; call `orchestrator_capabilities`.
3. Write briefs and launch P0a (stats + tests), P0b (bench command), P0c (Tracy sub-zones), P0d (scripts + Tracy tool copy) with the models above, file ownership as in the plan's "Rules for the run". P0a and P0b share the bench feature: run P0a first or give P0b the P0a header API in its brief.
4. Gate: coordinator builds `Release` and `ReleaseTracyProfiler` (`CONFIGURATION_GA=ReleaseTracyProfiler`), runs `tests\run_tests.cmd`.
5. Review the P0 diff with `gpt-6.2-sol`; fixes via workers.
6. Build the baseline exe as `xrEngine.pipbase.exe`; update this checkpoint; hand phase 1 (baseline capture) to the user.

## Open questions

None.
