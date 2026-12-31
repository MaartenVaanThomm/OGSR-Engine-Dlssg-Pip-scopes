# N7 V6 cycle 2 results, 31 December 2026

**Failed.** All 42 runs were captured and sealed. All six blind comparisons and the R4 highlight repeat passed before Vulkan colour was opened. The full scorer refused the summary. Day and night failed byte repeatability and their planted faults receive no credit. Shots failed the tile limit even with the signed weapon correction. No limits changed and no capture was replaced.

## Official comparison

Each row aggregates four presented frames at 2560×1440, or 14,745,600 pixels. The percentage is descriptive. The individual frame, class, tile, repeat and control checks still decide the result.

| View | Pixels above tolerance | Percent | Result |
|---|---:|---:|---|
| Day | 366 | 0.00248% | Picture checks passed. Repeat and unplanted control failed. No blend fault credit. |
| Night | 453 | 0.00307% | Picture checks passed. Repeat and unplanted control failed. No particle fault credit. |
| Sun | 461 | 0.00313% | Passed |
| Shots | 24,921 | 0.16901% | Repeat matched. Failed at 995 and 1005. |
| Lamp | 14,651 | 0.09936% | Passed |
| AS Val | 564 | 0.00382% | Comparison passed. No separate control or fault was scheduled. |

The shots failure at 995 includes one regular and two shifted or edge tiles with more than half the presented pixels bad. At 1005 the remaining failure is one shifted or edge tile at the toned stage. Against R4 as shipped, the weapon alone exceeds its 2% presented limit at both 995 (2.27245%) and 1005 (3.14472%). The corrected reference applies only to the weapon on these frames. The no-particles control detected 101,450 and 100,829 newly bad pixels against both references. The full highlight check passed. The separate visual report covers all 24 comparisons and both shots references.

Evidence lives under `freeze-c2/full` and `freeze-c2/pictures` under the local Vulkan evidence root n7-1231. The detached step 5 checkout stayed clean at `42ea14b84fee925f22629b610b2d24291de019d2`. After order 42 all 28 pins and 719 game files matched. The AS Val prefetch caches written at exit after orders 32 and 42 matched each other. Every run started with the same pinned template.

## Shared state investigation

The earlier R4 pairs matched on 56 raw planes per view. At the first logged difference, the rigid digest already differs during preroll by device frame 136 for day and 134 for night. These are visible-draw observations, so the actual divergence can be earlier. The night samples differ on facial bones 16 and 17 of NPCs 102 and 156. The day samples include changed root positions and off-camera NPCs.

Three unscored runs on the untouched R4 executable reproduced the later outcome. Night agrees with the Vulkan repeat at all 63 pixels where the Vulkan depth samples differ, day at four of five. In shots the new R4 depth matches Vulkan at 38,674 of 38,896 changed pixels at 995 and 9,255 of 9,322 at 1005. The residuals of 1, 222 and 67 need an explicit check with aligned poses. These are depth counts, separate from the presented colour results. See `day-diag/fresh.txt`.

Two more diagnostic builds were kept separate from the original pair. R4 and Vulkan naturally differed on 91 of 197 logged vision query orders, with equal candidate sets. A controlled comparison using the same diagnostic R4 executable reversed the pointer comparator, changing 150 query orders. At simulation time 10480 NPC 149 saw 102 only in the reversed run. All 15 sound and 37 head events were unchanged. All 56 planes matched the normal-order run and the later unmodified R4 capture. See `day-diag/natural.txt`, `reverse.txt` and `control-planes.txt`. This demonstrates order-dependent vision samples. The [controlled clock experiment](N7_V6_CLOCK.md) subsequently reproduced both outcomes. The failed scores stand.

## Player build

The seven V3 runs used the original pair with `-immersion_reference`. The R4-only check, full revision 2 score and wind check passed. Row 6 exited 0 but Windows initially held its executable open. A separate lock lease restored the original install and the inventory check passed before row 7. The record remains in `v3-live/fifo-v3-01`.

The first rehearsal failed on a semicolon attribution line. The separate owner kit moves only that line out of the config and supplies a new config pin. All settings are unchanged. The original validator passed Vulkan, R4 and Vulkan in order, and all prior logs stayed intact. The original executable and DLL were verified after the diagnostics, with hashes beginning `6893A4E0` and `2DA80038`. The 28 non-reference commands and seven V3 commands are listed in `receipts/reference-usage.json`.

The local owner kit includes the updated route in `owner-kit/v6session.md`. The manual playtest remains open. The rehearsals do not establish the absence of hitches over 500 ms.

Recorded by GPT-6.3 Astra (Codex), Vulkan N7 lead.
