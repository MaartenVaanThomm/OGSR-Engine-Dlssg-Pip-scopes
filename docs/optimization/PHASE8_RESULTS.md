# Phase 8 · GA scope performance and visual review

OpenAI GPT-6.3 Astra · 13 December 2026

**Timing collection is complete. The tester reported playtesting on 14 December.** The exact build, coverage and outcome were not recorded. All 98 PiP cases met the mean and p95 frame-time limits. Eight PiP cases remain inconclusive at p99. Across the 98 cases the median FPS gain was **16.4%**. Individual gains ranged from 6.8% to 32.9%. No selected case met the statistical definition of a timing regression.

## What was measured

| Comparison | Baseline | Optimized |
|---|---:|---:|
| Phase 8 median aimed FPS across 98 PiP cases | 127.1 | 146.5 |
| Original fixed-camera aimed FPS | 101.7 | 120.3 |
| Original fixed-camera 1% low FPS | 75.5 | 84.9 |
| Original extra frame time for PiP | 3.389 ms | 1.493 ms |

The [fixed-camera benchmark](../SCOPE_OPTIMIZATION_RESULTS.md) subtracted PiP-disabled frame time from PiP-enabled frame time within each build. The saving was 1.896 ms (55.9%). PiP-disabled FPS also changed from 155.2 to 146.6 between builds. Phase 8 kept PiP active for these 98 cases and toggled the optimizations in one build. The median gain of 16.4% comes from paired case ratios, so dividing the two FPS medians gives a different value.

The [sampling plan](EXPANDED_TEST_PLAN.md#phase-8-selection) selects one host for each of 14 PiP identities and nine negative controls across seven scenes on l01_escape. The 1,675 other inventory combinations were outside this sample. The unpaired wpn_scope remains unavailable. The measurements cover this GA installation and graphics configuration only. Stationary timing does not establish walking performance or image quality.

The [pilot](PHASE7_PILOT.md) describes the setup. The matrix used Release x64 build SHA-256 `9de8e746f686675b65d4b9b78b3e30e934d72d3942a13eb362db45359289e540`, 2560 × 1440, DLAA, no frame generation, and the same test save in disposable A and B installations. The seven optimization switches changed together. Neither the scope's incremental cost nor the contribution of any individual switch can be inferred from this comparison.

Each case used six independent Off/On pairs alternating AB and BA, 100 counted stationary frames per launch, without video capture. The 161 cases account for 1,932 timing launches. FPS per mode is 1,000 divided by mean frame time in milliseconds. The gain column takes the median of individual case gains. The two FPS columns show separate medians.

| Scene | Median Off FPS | Median On FPS | Median gain | PiP cases meeting all limits |
|---|---:|---:|---:|---:|
| Calibration | 113.7 | 137.1 | +21.3% | 13/14 |
| Interior | 127.1 | 153.6 | +21.0% | 12/14 |
| Village | 133.5 | 153.3 | +14.8% | 14/14 |
| Shade | 130.5 | 150.1 | +14.8% | 13/14 |
| Vista | 154.9 | 178.0 | +13.9% | 12/14 |
| Rain | 89.2 | 108.7 | +21.7% | 12/14 |
| Night | 106.9 | 127.4 | +18.9% | 14/14 |

## Uncertainty and outliers

The paired 95% Student t intervals use six launch pairs as observations. The upper endpoint must be at most +2% for mean frame time and +5% for p95 and p99. A lower endpoint above the margin classifies a regression. Intervals spanning the margin remain inconclusive. These are individual case checks. They do not give a simultaneous 95% guarantee across the matrix.

| Group | Mean within | p95 within | p99 within | All within | Inconclusive on one or more |
|---|---:|---:|---:|---:|---:|
| PiP | 98/98 | 98/98 | 90/98 | 90 | 8 |
| Negative control | 52/63 | 49/63 | 19/63 | 17 | 46 |

The eight inconclusive PiP p99 results are PO4x34 in calibration and interior, PU in interior, Night in shade, PSO and SUSAT Night in vista, and PSO2 and SUSAT in rain. With only 100 counted frames, one or two slow frames can dominate the tail. Prioritize longer windows for these cases and noisy controls. Retain the current samples.

Negative controls had a median FPS change of +0.1%. The largest apparent control improvement (+26.3%, interior wpn_addon_scope) includes an Off launch averaging 16.08 ms with five frames over 33.33 ms. The other five Off launches averaged 5.17–5.53 ms each. This outlier remains in the results. It provides no evidence of a PiP benefit on that control.

## Evidence and operator review

The local evidence root is `V:/OGSR-issue10/phase8`. Open `representative.html` for the individual intervals, plots, flagged clips and clean samples. The original matrix index includes inventory aliases and omits the capture-free group. Use [the representative runner instructions](../../tools/immersion_test/README.md#representative-phase-8-runs) for verification and targeted replay. Follow the [acceptance checklist](EXPANDED_TEST_PLAN.md#human-acceptance) before sign-off.

## Visual findings

All 21 selected cases have Off/Off and Off/On comparisons. The clips cover stationary camera sweeps. Walking remains subject to [the pilot limitations](PHASE7_PILOT.md). The analyzer uses reduced grayscale frames. It can miss small or color-only defects. A missing frame, different pose or uncertain mask remains a coverage gap even when matched frames show no flags.

- **Interior PSO requires a controlled repeat.** The original comparison excluded 550 ticks for pose or state. Comparing the second Off capture with the same On capture matched only 399/951 ticks. A fresh pair under the lock matched 389/951. Five frames were missing and the position difference crossed tolerance at tick 394, invalidating 557 ticks and reaching 0.094 game units. At ticks 310, 350 and 380 a nearby NPC crosses the window at different times and the view through the lens differs. Drift alone cannot explain the earlier image differences. Repeat with the NPC path controlled or an unoccupied window before attributing this to the renderer. The original crowded view should remain a separate stress case. See `V:/OGSR-issue10/phase8-retries/interior__wpn_addon_scope_pso__wpn_ak74/fresh01/ab`.
- **Night PSO needs a motion check.** The later Off/On pair removed the activation mismatch. It matched 950/951 ticks. The low-light comparison flagged 38 ticks, including apparent freezes on both sides. Inspect original color frames and motion before judging the result.
- **Vista PSO needs mask review.** Bounds flags occurred in both Off/Off and Off/On. For Detector, 666 Off/On flags were outside the lens. Bush placement varied even between baseline runs. Do not waive these flags automatically.
- **Nine calibration cases had brighter older references.** At tick 250 the later Off and On recordings differed by at most 1.28 grayscale levels in whole-frame mean. With the later Off baseline, Kashtan, Leupold, Night, PSO2, PU and SUSAT had zero flags. PSO2 matched all 951 ticks. The others had one to four missing ticks. PGO7, PO4x34 and SUSAT Night had only outside-region flags. PO4x34 also excluded one weak reference fit. No new threshold was used. The cause of the brightness change is unknown. All original comparisons remain available beside the later ones.

## Verification

The offline check reproduced all 161 FPS values and timing classifications from sealed cases. The full manifest, both saves, both profiles and the executable matched after the final retry. All 22 supplemental comparisons, 11 later-baseline comparisons and the fresh interior pair passed evidence hash checks. All 699 dashboard links resolved. The Python suite passed 58 tests. No game or capture process from this run remained active.

A 14 December check of the archived launch metadata found no fork-command warnings in the 1,932 timing runs or the 63 primary video launches. This checks the runner's install and log criteria. It does not certify third-party shader packs or resolve the visual exceptions above. An inconclusive interval is neither a measured regression nor a performance pass.

## PR 14 review follow-up · 14 December 2026

Gemini 4 Neon (medium) identified possible cross-mesh cache hits. OpenAI GPT-6.3 Astra changed the lens and eyecup caches to use a per-instance mesh ID that resets on load, copy and parent setup. The lens key also includes the texture-selected shader variant. The original issue was found by inspection. These tests do not force allocator address reuse.

The Release x64 build and 132 C++ tests, 128 PowerShell checks and 58 Python tests passed. The fixture launcher and executable changed, so start a fresh matrix for new runs. Use the original build and harness at `04fb3040c` to check the archived matrix.

### Isolated sun culling check

The GA test used the same RTX 3090 at 2560×1440 with DLAA, frame generation off and no video capture. The two daytime cases were vista/SUSAT and village/PSO2. Each fresh launch started with the other six optimizations enabled and `r_3dss_pip_share_sun 0`. After 250 zoom ticks, alternate only `r_3dss_pip_opt_sun_frustum` in Off/On/On/Off or On/Off/Off/On order. Wait 60 ticks before each 300-frame segment and 20 after it. Exit zoom and re-enter once after timing. Use the replay CSV to check the seven settings against each counted bench frame. Aggregate the two segments per setting within each launch before computing paired differences.

All eight launches passed the strict install check. Each logged one successful lens fit with the expected shader across two zoom entries. All 9,600 counted frames were aimed, ran PiP and matched the expected settings. Four launches per scene balanced the two orders. The save and profile hashes were unchanged. This was a telemetry smoke test without pixel comparison.

| Metric | Sun off | Sun on | Paired mean change, on minus off (95% t interval, 8 launches) |
|---|---:|---:|---:|
| Pooled aimed FPS | 159.4 | 162.7 | |
| Total frame time | 6.275 ms | 6.147 ms | −0.128 ms [−0.390, +0.133] |
| Whole PiP CPU time | 1.283 ms | 1.255 ms | −0.028 ms [−0.108, +0.053] |

Keep the default enabled. Both intervals include zero. The first launch had unusually high frame times and remains in the table. Omitting it as a sensitivity check gives −0.022 ms total and less than 0.001 ms difference in PiP CPU time. Neither estimate establishes a reliable speedup or slowdown. The replay measures the whole PiP CPU pass. Attributing the historical Tracy `pip_rr_sun` increase still requires a zone trace.

Local evidence is in `V:/OGSR-issue10/pr14-neon` with the launch script, scenarios, logs, paired CSVs and offline checker. Release executable SHA-256 `068C2BE7A3FE2D68BE41DFDDC7F120CB7C8D8B58221400DD5A05A7B4B15C3501`.
