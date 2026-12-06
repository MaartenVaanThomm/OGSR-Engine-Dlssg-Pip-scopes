# Next Steps — PiP Scopes Profiling & SWR-Free Pack

Planning summary for two investigations into the PiP 3D-scope feature. Each investigation has its own full report; this document links them and gives the combined recommendation and an ordered action plan.

## Investigations

1. **Performance profiling for the scopes (Tracy)** — [TRACY_SCOPE_PROFILING.md](TRACY_SCOPE_PROFILING.md)
   Verdict: **yes, minimal** (3 CPU zones + 1 GPU zone + 2 plots, ~10 lines in `r2_R_calculate.cpp`, < 1 hr, no build-system changes).
2. **A scopes pack that does not depend on SWR** — [SCOPE_PACK_VANILLA_FEASIBILITY.md](SCOPE_PACK_VANILLA_FEASIBILITY.md)
   Verdict: **feasible, moderate** (engine/3dss layer is SWR-independent; only HUD/hand models + configs depend on SWR; ~2–3 days for a minimal demo, ~2–3 weeks for a full roster).

## Recommendation

Do the **Tracy zones first**. It is under an hour, carries zero risk to the shipping `Release` build (the macros compile out unless `CONFIGURATION_GA=ReleaseTracyProfiler`), and it produces the data needed to *quantify* the PiP pass cost. That measurement in turn informs how much the extra lens geometry in a vanilla pack matters.

Then treat the **SWR-free pack** as a real project, starting with a two-weapon demo (AK-74 + PSO, SVD + SUSAT) to validate the asset pipeline before committing to the full roster.

## Action Plan

1. **Add the Tracy zones/plots** to `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp` exactly as specified in [TRACY_SCOPE_PROFILING.md](TRACY_SCOPE_PROFILING.md) §Q2–Q3 (`pip_scope_pass`, `pip_inner_scene`, `pip_render`, `pip_res_scale`, `pip_aim_k`). No other files change.
2. **Verify profiling**: build with `CONFIGURATION_GA=ReleaseTracyProfiler`, connect the Tracy GUI, `tools/prepare_scope_test.ps1` → in-game `cfg_load pip_test`, aim the PSO, compare `r_3dss_pip 0` vs `1` and toggle `r_3dss_pip_res_scale`.
3. **Confirm no shipping-build impact**: the plain `Release` CI artifact is unchanged (macros compile out); `tests\run_tests.cmd` is unaffected (no engine code touched by tests).
4. **Scope-pack demo**: author vanilla combined-hands HUD models with a lens mesh + configs using `visual` (not `item_visual`), per [SCOPE_PACK_VANILLA_FEASIBILITY.md](SCOPE_PACK_VANILLA_FEASIBILITY.md) §3. Validate on the OGSR GA install with `tools/prepare_scope_test.ps1` + `cfg_load pip_test` + `tools/check_scope_test_log.ps1`.
5. **Decide on full roster** after the demo validates the pipeline (effort ~2–3 weeks part-time for ~15–20 weapons).

## Provenance

| Document | Investigation by |
|----------|------------------|
| [TRACY_SCOPE_PROFILING.md](TRACY_SCOPE_PROFILING.md) | Qwen4 35B-A3B Q4_K_M (llama.cpp, 130k), max reasoning |
| [SCOPE_PACK_VANILLA_FEASIBILITY.md](SCOPE_PACK_VANILLA_FEASIBILITY.md) | Nemotron 3 Ultra 550B A55B (free), max reasoning |
| This plan | ERNIE-5.5-Flash-Preview (free), coordinator |

---

*Plan and recommendation by: **ERNIE-5.5-Flash-Preview (free)** (`openrouter/baidu/ernie-5.5-flash-preview:free`), coordinator.*