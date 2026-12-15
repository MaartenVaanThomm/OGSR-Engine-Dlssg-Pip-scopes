# Phase 7 GA pilot

Author — OpenAI GPT-6.3 Astra

## Decision rules fixed before candidate runs

Use one build and the same save, replay bytes, inventory, resolution and staged profile except for the seven switches. Run fresh launches. Keep all raw evidence. Use the existing Phase 6 screening thresholds unchanged. The same-mode repeats already show foliage, NPC and notification changes. Increasing thresholds to hide these would also hide defects. Flag any event for review and treat any unmatched tick as incomplete even if other repeats cover it. Explicitly list gaps within two ticks of a PiP transition. A clean comparison screens the sampled pixels only. Human visual acceptance remains separate.

- Use identical play IDs, equal segment and PiP state, position within 0.03 world units, direction within 0.0005 radians, zoom within 0.05, FOV within 0.01 and the existing background registration check. Never fit a spatial warp. Report partial walks by segment.
- At 640 × 360 use circular radii of 57 px for the continuity optic, 70 for the built-in and 75 for the indoor optic. These are approximate inner edges checked on reference stills. Use full-frame comparisons for the rectangular negative control. A mask score below 0.1 invalidates the reference or flags the candidate. A center offset above four pixels flags bounds.
- Flag mean absolute luma differences above 32 for the central patch and lens, 36 for the edge and 30 for housing and outside. Flag an 11 × 11 local mean above 110 anywhere. Also check for flat frames, freezes, unexpected PiP passes and transition changes. No automatic visual pass for a scene with unstable reference content.
- For timing, use exactly six pairs ordered AB, BA, AB, BA, AB, BA. Measure the original stationary 400-frame aimed replay without video. A is Off and B is On. For each statistic compute 100 × (B / A − 1) per pair and a two-sided 95% Student t interval across the six values. Use upper regression margins of 2% for mean frame time and 5% each for p95 and p99. Require the entire interval within each margin, report regression when the lower endpoint exceeds it, otherwise inconclusive. These are pilot engineering tolerances. No adaptive extensions or trimming. Report pooled FPS, the reciprocal of pooled mean frame time, since each run contributes equal frames. Do not apply the historical extra-cost budget to this aimed-only test.

## Inputs and repeatability

All evidence is under `E:/Gry/OGSR-issue10/phase7`. Use the [reproduction commands](../../tools/immersion_test/README.md#phase-7-pilot) and the generated `cases` directory. Release x64 SHA-256 `9DE8E746F686675B65D4B9B78B3E30E934D72D3942A13EB362DB45359289E540`, GA test save `7BD26E8808CD0A81D2CE005F40715968FC89279173359CA079CEED5B1E471799`, resolved inventory `d28980c4b0fd1e308f2097d459d66a3369174d5ca6db4d64969fe6e299d7b288`. RTX 3090, Windows driver 32.0.16.1742, 2560 × 1440 DLAA, native D3D11 presentation with frame generation disabled. All scenes are on l01_escape. These results do not cover SWR or another map.

The pilot samples four identities across three physical areas. It is not a full cross-product. All 14 Phase 5 PiP representatives reported dynamic zoom. Use steady FOV on the built-in and indoor routes as fixed-magnification exercises. No fixed-only PiP behavior was established. The village negative control has a rectangular window and never requires a circular mask. The built-in has a larger circular lens with a different housing. A noncircular PiP lens remains unverified.

The game ran at a nominal 60 FPS for video. Desktop capture used NVENC CQ 17. The three historical pilot walks in `ref`, `repeat` and `holdout` used 90 fps. Everything else used 120 fps. Same-mode reports are in `aa`, `held` and `aa120`. Count a tick as flagged once even when it has several reasons. Exclusions and independent events can overlap. Never add them to infer passing frames.

| Off vs Off | Matched / total | Exclusions | Flagged ticks |
|---|---:|---|---:|
| Walk at 90, first repeat | 1283 / 1351 | 68 missing | 21 |
| Walk at 90, held-out repeat | 1295 / 1351 | 56 missing | 0 |
| Walk at 120 | 1199 / 1351 | 88 pose or state, 64 background | 253 |
| Ground-level village walk | 1147 / 1351 | 7 missing, 197 background | 19 |
| Variable FOV and interruptions | 2097 / 2101 | 4 missing | 418 |
| Interior | 950 / 951 | 1 missing | 781 |
| Second window | 945 / 951 | 6 missing | 40 |
| Built-in | 950 / 951 | 1 missing | 5 |
| Rectangular control | 951 / 951 | None | 14 |

**Interpretation.** The 90 fps walk recordings missed 27, 41 and 29 ticks respectively, including frames next to a transition. Both 120 fps reference walks captured every tick, but peak separation rose to 0.0345 world units. The lower camera at the village showed grass, brickwork and a fence. The montage `shadow-sequence.jpg` shows no convincing sharp shadow crossing. Its 0.0203 peak position difference passed the pose gate while near-field movement still broke correspondence. Keep the 0.03 limit. Use stationary sweeps for automated comparisons and review only eligible intervals of walking. The eight-second settle still left the NVIDIA notification fading in early frames, including built-in ticks 0–4. Retain the pixels. The second window uses 10.5 seconds and a shifted start at survey vertex 33154. Changing both means we cannot attribute improvement to settling alone.

Inspect `aa/interior` tick 426 for the NPC blocking different parts of the window, `aa/window` tick 562 for the moving arm, `aa/walk` tick 911 for foliage and `aa/range` tick 1577 for tree movement above the fence. The indoor lens flags fell from 516 to 40 between fixtures, but neither view is stable enough for pixel acceptance. A correct pose and stable frame IDs do not freeze the world. The screening thresholds remain sensitive to content changes and are unsuitable for declaring visual equivalence. Small changes in color, reticle position and temporal reconstruction still need native-resolution review.

## Optimized comparisons

Seven Off vs On reports are in `ab`. Use `ref120` for the two walking routes and `ref` for all others. The candidate runs used install B. These are individual screens. See `coverage.json` for the complete segment counts and excluded transition windows, and each report for the underlying timestamps, clips and metrics.

| Case | Matched / total | Exclusions | Flags by region |
|---|---:|---|---|
| Calibration walk | 1020 / 1351 | 7 missing, 236 pose or state, 88 background | 33 outside |
| Ground-level village walk | 1346 / 1351 | 5 missing | 56 central, 1 bounds |
| Variable FOV and interruptions | 2099 / 2101 | 2 missing | 114 outside |
| Interior | 396 / 951 | 1 missing, 554 pose or state | 201 outside, 190 lens, 158 central |
| Second window | 947 / 951 | 4 missing | 53 lens |
| Built-in | 947 / 951 | 4 missing | None |
| Rectangular control | 936 / 951 | 15 missing | 290 full-frame |

The calibration walk reached 0.057 world units of separation and the original interior reached 0.0935. Both lost the entire five-tick window around exit. The second window stayed in position. Tick 559 shows the NPC arm moving, similar to the same-mode result. The control had no PiP activation. Its candidate video gap reached 275 ms and the longest game present interval was 131 ms. Inspect tick 578 for changes above the rectangular window. A recording drop and a game stall are separate findings. The capture runs are unsuitable for performance measurement.

For the ground-level walk, the fitted housing center moved from (321,188) to (322,184) between recordings at tick 831. This narrowly exceeds four pixels. The difference strip shows a near-identical rim. Treat this as a possible tracking error. At tick 1039 the central difference is grass against lighter ground. The central mean difference was 34.44, above the 32 limit. The world-position difference there was only 0.0023 units. The label means a change inside a central patch, not proof that the reticle moved.

## Stationary timing

The unmodified save ran first in each independent timing process, without a teleport, inventory change or video. All 12 launches completed and produced 400 verified aimed passes each. See `timing/summary.json` for the six paired samples, mode order, per-run statistics and confidence intervals. The settings-off standard deviation of run means was 0.144 ms. No run was trimmed. The reference had one frame over 33.333 ms and the optimized runs had none. Tail estimates from only six launches per mode are noisy.

| Measure | Off | On | Mean paired change and 95% interval |
|---|---:|---:|---|
| Pooled FPS | 100.26 | 122.45 | +22.1% pooled |
| Mean frame time | 9.974 ms | 8.166 ms | −18.11% [−19.58%, −16.64%] |
| p95 | 11.019 ms | 9.008 ms | −18.20% [−20.86%, −15.54%] |
| p99 | 12.676 ms | 9.525 ms | −22.87% [−35.12%, −10.62%] |
| Median | 9.789 ms | 8.121 ms | Descriptive |
| 1% low FPS | 75.94 | 100.70 | Descriptive |
| PiP CPU time | 2.732 ms | 1.685 ms | Descriptive |

All three gated intervals stayed within budget on this fixture. The percentile, median and 1% low columns average the six per-run statistics per mode. Post-run NVIDIA snapshots showed 55–57 °C and 1980 MHz on driver 617.42. These samples were taken after game exit. There is no continuous GPU trace, separate GPU pass duration, unscoped baseline or evidence for other optics' performance here.

## Matrix sizing

The initial 21 recordings at 120 fps averaged 40.108 seconds and 273.883 MiB per run folder. The 12 timing folders averaged 18.917 seconds and 1.437 MiB. Durations use launch metadata through the original metadata file write. The initial 16 comparison folders averaged 71.56 MiB including clips. Exclude the diagnostic reverse pair from this estimate.

Assume one representative video route per case with two Off recordings and one On, two comparison folders and six independent timing pairs. That is about 347 seconds of game time and 982 MiB per case. Full retention, no retries. Allow extra time for the lock queue, offline analysis, startup outside the recorded interval, recovery and review. For example, at one minute per comparison add about 61 CPU wall hours for the 1,836-case schedule if serialized. Moving timing, new routes, extended controls, additional weather, profiler runs and new installations need separate estimates.

| GA schedule | Cases | Game launches | Game hours | Stored GiB |
|---|---:|---:|---:|---:|
| One representative per available ID × seven scenes | 161 | 2,415 | 15.5 | 154 |
| All 1,698 calibration pairings plus 23 representatives × six other scenes | 1,836 | 27,540 | 177 | 1,761 |
| Every pairing × seven scenes | 11,886 | 178,290 | 1,147 | 11,399 |

The second row includes the first. These are planning scenarios, not executed coverage. No aliases have been removed. The orphan still has no host. The original pilot left under 60 GiB free on E. Start with at most eight cases per batch, check free space before each launch and retain at least 20 GiB of headroom. Projected averages are not hard limits. Stop before the reserve, and arrange verified archival capacity before attempting full retention. Keep all failed runs and approved references. Do not silently overwrite evidence to continue.

## Reverse-order check and disposition

After the timed series, ran a second ground-level pair On first and Off second. See `recheckB`, `recheckA`, `reverse/shadow`, `all-coverage.json` and the five-recording comparison in `shadow-crosscheck.png`. There were 1,338 matches, seven missing ticks and six background exclusions. Tick 1204 at exit was absent from the valid set. The 35 flagged ticks included 29 outside, four bounds and two central changes. At tick 1039 grass also covered part of the central view in the final Off run. The two initial references showed bare ground there. The vegetation changes across launches. This evidence does not establish a renderer regression or rule one out. Keep the case for deterministic vegetation testing.

**Phase 7 disposition** — the stationary timing gate passed. No visual acceptance. Use 120 fps acquisition on this machine when available, preserve the gap and transition checks, and keep the original visual thresholds as review triggers. Before expanding, repeat a stationary setup with controlled vegetation and NPC state, verify a genuine sun/shade boundary, and qualify masks on new optics. Treat each unsupported shape as review-only. Split the work into resumable batches with a coverage ledger and verified storage before scheduling the wider matrix.
