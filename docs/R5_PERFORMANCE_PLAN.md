# R5 performance plan: measure, review, then fix

**Author: Claude Opus 5.6 (claude-opus-5-6, Claude Code), Tech Lead · 29 December 2026, research added 31 December 2026**

The research behind the experiments is by GPT-6.3 Astra, Claude Opus 5.6 and Gemini 4 Neon. See [Research](#research).

**Status: planned, not started.** This is DX12 N9. It starts after the [migration](R5_MIGRATION_PLAN.md), which needs the owner's approval. Only the recording setup is prepared now. Vulkan follows the same method in its own performance phase, see [Vulkan](#vulkan-counterpart). Scope is Cordon.

## Goal

Lower frame times in R5 DX12 on Cordon and remove visible stutter, without changing the picture. R4 on the same PC is the reference. The owner sets the target after M1, when the measured gap is known.

## What is known

Test PC, 2560x1440, V-sync off unless noted. These are starting points, not a profile.

| Finding | Value | How sure |
|---|---|---|
| High and Extreme presets | median 10 to 12 ms per frame, R4 3.7 to 6.7 ms | Measured on build m1, 29 December |
| Slowest 1 % of frames, same runs | 28 to 39 ms, R4 14 to 24 ms | Measured |
| Staged fight, 25 minutes | average rises from about 70 to 175 ms per frame as bodies and weapons pile up | Measured |
| Stutter | one frame of 35 to 45 ms about every 0.6 s, in R4 too | Measured, cause unknown. The logs suggest about 592 ms, but don't prove a fixed interval |
| Gunslinger, hip and aimed | 25 and 35 ms per frame, of which GPU 17 and 23 ms; the CPU time is spread over many steps of collecting and recording draws | Indicative only, the parts didn't add up |
| Repeated mesh checks on models | took about half of the main thread on 26 December; removing them made a test route about 3.5 times faster (41 stack samples found it) | Fixed |
| Repeated mesh checks on rigid meshes | each selected mesh is still hashed five times per frame in DX12, and up to eight times in Vulkan | Counted in the source. The cost is not measured |
| Submitting the collected draws (`r_commit`) in two 25-minute fights | the logged slow frames alone spent 55.4 % and 51.8 % of the whole fight there | Measured. The logs can't say which part of it is slow |
| Graphics memory after the first Extreme | about 1.28 GB stays in use until restart | Measured |

Missing: a CPU and GPU split for plain OGSR on the current build.

## Research

Three models studied both renderers on 31 December: source, stored logs and two books, with no new game runs. The reports are in the DX12 checkout, `E:/Programming Projects/OGSR-dx12-native-level/docs/renderer/optimization/`: [summary](renderer/optimization/README.md), [DX12](renderer/optimization/DX12.md), [Vulkan](renderer/optimization/Vulkan.md). The base is commit `85f9275b6`; the book studies and later corrections are not committed yet.

**Every saving in them is a hypothesis.** The reports decide what gets measured and in which order, not what gets built.

## Order of work

**Decided by the owner on 29 December 2026: measure first, then review the code with the results.** A review without data produces a long list of plausible ideas for code that may cost almost nothing.

The work fills the four existing N9 milestones. A milestone can close with a negative result.

| Milestone | Content |
|---|---|
| Before M1 | Recording setup |
| [M1](#m1-pin-the-scenes-and-measure) | Pin the scenes, measure, find the cause of the stutter |
| Between M1 and M2 | [Review with the results](#review-with-the-results). The Tech Lead gets the ranked list before any fix starts |
| [M2](#m2-prove-parity-and-remove-repeated-cpu-work) | Prove parity, remove repeated CPU work |
| [M3](#m3-compare-ways-to-draw) | Compare ways to draw, starting from the repaired version |
| [M4](#m4-report-and-close) | Report, compare with R4, owner's playtest |

### Recording setup (prepared now)

Scripts and guide: `D:/R5Lead/n9-profiling`. Windows Performance Recorder samples every thread about 1,000 times a second and records waits, on the normal Release build and without scopes in the code. Installed on 30 December 2026. The first trial recording is still to do.

### M1: Pin the scenes and measure

Fix the save, route, time of day, settings and build for each scene, on Cordon only:

| Scene | What it answers |
|---|---|
| Quiet Cordon: standing still and walking through the village | Normal cost, and whether CPU or GPU limits it |
| Density: few or many objects, with few or many shadowed lights | Which of the two costs more. Use different objects, never the same draw repeated |
| Long fight, 25 minutes, once per renderer | Whether cost grows with the scene or with time |
| First use and return: a place seen for the first time, then again; the bunker; Default to Extreme and back | Hitches from loading, and memory that isn't given back |
| Scope on and off | Cost of the second view. The clean fork starts without PiP, so this runs only if it has a second view by then. Otherwise record it as not applicable |

1. Give every native GPU pass a name and a timer: a few dozen places. Off by default. Prove that the picture and frame time don't change when it's off.
2. Split `r_commit` into timed parts: checking, history, shadow checks, copying. Count meshes and bytes next to each part.
3. Give each frame one number and use it to line up CPU work, submission, GPU passes and the moment the picture appears. Log **all** frames. The old logger kept only those over 100 ms.
4. Record R4 and DX12 on the same routes, at Default and Extreme, V-sync off, no frame cap, three runs each. The long fight is the exception.
5. Take frame times from runs without the recorder. Use recordings only for shares and causes. Never time a run with a frozen clock when judging a cache.
6. **Profile the stutter on its own, on R4 and DX12.** Look at all intervals before searching for 592 ms. R4 has it too, so check the game, the PC and other programs before blaming the renderer.
7. Report per scene: whether the CPU or GPU limits the frame, the most expensive functions and passes, what threads wait for, and the difference to R4. The parts have to add up to the frame within 10 %; the rest is listed as unexplained.

### Review with the results

Gemini 4 Neon High and GPT-6.3 Astra High review separately, without seeing each other's report. Each gets the measurements, the code and R4's version, limited to the most expensive areas, and then checks the research ideas against the measurements.

For each idea they give: the code (`path:line`), which measurement it's based on, the expected saving in ms with the calculation, the risk to picture and stability, and the test that would prove or disprove it. They also answer the design questions a profile can't: which work can move to other threads, what can be kept from frame to frame, and what R4 avoids doing.

The DX12 lead compares both reports, checks the claims in the source and ranks the ideas by saving against risk. Ideas both found independently go first.

### M2: Prove parity and remove repeated CPU work

This comes before any GPU work. Otherwise a slow port gets mistaken for a limit of the old API.

1. Show that DX12 and R4 draw the same things in the pinned scenes: views, shadow casters, histories, fallbacks.
2. **First experiment: five mesh checks against one.** A test-only switch keeps the first hash and skips the four repeats. Drop the theory if this removes less than half of `r_commit` at the same workload, or if the saving doesn't grow with the bytes.
3. If it holds, check each unchanged mesh once and share the result. These must keep working: detection of changed or freed meshes, rejection of damaged data, motion history, and the match between the pose in the picture and in its shadow. The full check stays available as a switch.
4. Then the smaller repairs, by measured cost: repeated bone uploads per shadow view, comparing whole skinned meshes on every lookup, and the old shadow array that keeps about 1.28 GB.

### M3: Compare ways to draw

The control is the repaired version from M2, not today's build.

1. Count how many draws in a row could share one command. If most runs have one or two draws, stop here.
2. Compare in this order, one step at a time: repaired direct draws, a draw list written by the CPU, culling on the GPU, then draw counts set by the GPU. Start with solid objects in the **far** sun shadow: it's the only sun shadow map with enough draws on most frames.
3. Test shadow caching for lamps that don't move, but only after counting how often a lamp and its casters really repeat. **No exact caching of the sun shadow:** the sun moved on all 15,460 frame pairs checked.
4. Use more threads, separate queues or earlier submission only where a recording shows a wait that this would remove.

### M4: Report and close

Repeat the M1 runs, compare with R4 and the starting numbers, and let the owner play it. The report gives:

- median, p95 and the slowest frames, as paired differences, next to the spread between repeated runs;
- input delay, highest memory use and first-use hitches;
- picture checks for every accepted change;
- ideas that didn't help or stayed unclear, with their numbers, so nobody repeats them;
- **savings from repairing our own code separately from savings that need DX12 or Vulkan.** If a repair would help R4 too, say so before crediting the new API.

### Rules for every change

- One change at a time, measured before and after on the same route in at least three alternating pairs. Keep it only if the gain is larger than the difference between repeated runs.
- The picture gates and the debug layer have to pass as in N8. Run them apart from the timing runs.
- Every change can be switched off.
- Add Tracy scopes only where a frame-by-frame view is needed.
- After every few accepted changes, measure again, because the ranking shifts.

### Traps from the book studies

| Trap | Rule | Source |
|---|---|---|
| A test with the clock stopped makes sun shadow caching look useful | Let time run | [Sun shadows](renderer/optimization/DX12.md#sun-shadow-caching-fails-its-first-test) |
| An overflowing GPU draw list loses objects without an error | Limit the count, report the overflow, fall back to direct draws | [Culling, DX12](renderer/optimization/DX12.md#culling-on-the-gpu), [Vulkan](renderer/optimization/Vulkan.md#rules-for-gpu-culling) |
| The book's counter reset and depth culling code have errors | Use the corrected rules, never the printed code | [Rules for GPU culling](renderer/optimization/Vulkan.md#rules-for-gpu-culling) |
| Sharing one skeleton pose between draws with different bone counts | Upload the longest one and test both orders | [Poses](renderer/optimization/Vulkan.md#upload-each-pose-once) |
| Loading textures later shows a wrong first frame | Load early, but wait at first use | [Early reads](renderer/optimization/Vulkan.md#read-files-early-but-keep-the-first-frame) |
| Sorting lights by depth changes the result | Keep the original order | [Light masks](renderer/optimization/Vulkan.md#light-masks-keep-bitmasks-and-bound-each-face) |
| Advice from 2019 and 2023 is partly out of date | Check both correction lists first | [GPU Zen 2](renderer/optimization/DX12.md#corrections-and-dated-advice), [Vulkan book](renderer/optimization/Vulkan.md#corrections-to-the-book) |

## Vulkan counterpart

This is the Vulkan performance phase, **N10** in the Vulkan plan. It comes after the migration and Vulkan N8 and uses the same four milestones, scenes and rules. DX12 goes first, so shared CPU repairs reach Vulkan already tested. The differences:

| Milestone | Vulkan |
|---|---|
| M1 | Add GPU timers, which Vulkan doesn't have yet. Measure on a route that **passes** its checks: no timing claims from the three failed walks. Time the first loading of models and textures apart from normal frames. Log the number of live memory allocations next to the driver's limit |
| M2 | Up to eight mesh checks instead of five. First experiment: use the already checked frame plan instead of building it twice, which should remove one of the eight. Throw the plan away if the frame is skipped or anything changes. Then check each mesh once, as in DX12. Measure the check of newly loaded images separately |
| M3 | Same order. Also test: lamp shadow maps are cleared twice, so try one clear over the whole layer. For the full-size images, compare reusing one image against removing a copy. These are **alternatives**, so never add up their savings |
| M4 | Same report. Compare with R4 and with DX12 at the same workload |

The Vulkan track stays paused until the N7 playtest and the owner's approval of the migration. When N7 closes, the Vulkan lead links this section from N10 in the Vulkan plan and tracker.

## Evidence to keep

The logs, hashes and memory records of the two long fights (`z_long_m1`, `z_longx_m1` in `D:/BzExcluded/R5/m2r`) are the only source for the `r_commit` shares. `m2r` is being moved to `V:/BzExcluded/R5-Archive/DX12/D-20261231/m2r` on 31 December. Every file is compared by SHA-256 before the original is removed, and the old path stays as a link. File list with hashes: `D:/R5-Records/Offload-20261231b/D-m2r.sha256.csv`, written when that folder is done.

## Open

| Question | When |
|---|---|
| Frame rate target | Owner, after M1 |
| Low-level CPU counters (cache misses) need another tool, such as AMD uProf | Only if samples don't explain a hotspot |
