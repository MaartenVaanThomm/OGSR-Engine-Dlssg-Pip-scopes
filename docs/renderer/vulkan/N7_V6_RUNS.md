# N7 V6 run list

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026. Built from worker A's scripts notes (`D:\VKN7\V6\V6_SCRIPTS.md`) and worker D's scripts. **Final draft for outside review.** No V6 comparison run has been made. Criteria: [N7_V6_LIMITS.md](N7_V6_LIMITS.md).

`$B` is the V6 frozen build's folder. Scripts are in `D:\VKN7\V6`, the play folder is `D:\V6P`, the monitor DELA252. One GPU run at a time, under the shared test lock; no capture run starts with less than 40 GB free on D:.

## Before the first Vulkan run

| # | Step | Done when |
|---|---|---|
| 1 | Merge the V5-approved criteria and scorer (revision 11, `check_validation.py`) and `vulkan-n7-v6-d` into one V6 build | CPU tests and offscreen suite pass |
| 2 | Outside review of the diff against C5, then fixes, then freeze the exe and module | hashes written into the limits |
| 3 | Outside review of the criteria and this list | lead's signature |
| 4 | R4 scouting: `Run-V6.ps1 -Exe $B\xrEngine.exe -Stage r4 -Frames '900,1100'` per view | positions, campfire and weapon confirmed; night sun disc recorded |
| 5 | Sign frames, class minimums, fault sizes | before any Vulkan colour is read |
| 6 | `python -B tools/vulkan_research/trim_v6_replays.py --views D:\VKN7\V6\views --write`, run the tests, commit | replays end at last scored play + 30 |

## Runs

| # | Run | Command or script | Passes when |
|---|---|---|---|
| 1 | V3 set on the old install (`D:\V3J`, fixture weather script) | `Run-V6V3.ps1 -Exe $B\xrEngine.exe -Module $B\renderer_r5_vk.dll` | `score_v3_r4.py` |
| 2 | R4 references, five views: `r4-a`, `r4-b`, `r4-sunless`, `r4-nograss` | `Run-V6.ps1 -Stage r4` | scorer `--r4-only` |
| 3 | Vulkan, five views: `vk`, `vk-b`, shared control and fault run, further faults of the view | `Run-V6.ps1 -Stage vk -Module ... -TestModule ...` | `score_v5.py --limits v6_r4_limits.json` |
| 4 | Highlight range on `sun` | `highlight_check.py --r4 v6\sun-r4-a --vk v6\sun-vk --frames <signed>` | exit 0 |
| 5 | PM weapon comparison (AS Val) | `D:\VKN7\V6d\Run-V6Val.ps1` | criteria, "PM weapon comparison" (lead to set) |
| 6 | Option tests | `D:\VKN7\V6opt\Run-V6Options.ps1 -Part B2`; filter change and grass cases by hand or added entries | criteria, "Option tests" |
| 7 | Preview video, R4 beside Vulkan | `Make-V6Preview.ps1` | for the owner; no frame rates quoted |
| 8 | Owner play session | `D:\VKN7\V6\v6session.md` | owner |

## Torch 1200 pair for S06/S07

Decides whether `43b8e278e` (model normals, tangents and binormals packed to bytes as R4 does) stays. Not a V6 gate.

| Build | Source |
|---|---|
| With | `43b8e278e` |
| Base | `db92f34c8`, its parent: the same source without that commit, nothing else different |

Both: same build settings and command line, the V5 `torch` view, frames 800 and 1200, `vk`, scored against one R4 `torch` dump (C5's `torch-r4-a`, if a new R4 run of the base exe is byte-identical to it). Keep the commit only if the highlight cluster on the scope at frame 1200 shrinks. The cluster's pixel box and the count used must be written here before either run.

## Open

| Item | Who |
|---|---|
| PM comparison: views, blocking or not | lead |
| Scope highlight cluster box for the torch pair | lead or coordinator |
| Shorter replays (only still stretches removed; exposure within 0.002 and equal particle counts, else keep) | proposal, lead decides before frames change |
| `-vk_validation` off on `vk-b` | draft, lead decides |
| Grass-off fix from DX12 | waiting for their lead's acceptance |
