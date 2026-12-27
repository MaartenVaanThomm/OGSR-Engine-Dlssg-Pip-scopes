# N7 V6 run list

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026. Built from worker A's scripts notes (`D:\VKN7\V6\V6_SCRIPTS.md`) and worker D's scripts. **Revised after the outside review.** No V6 comparison run has been made. Criteria: [N7_V6_LIMITS.md](N7_V6_LIMITS.md).

`$B` is the V6 frozen build's folder. Scripts are in `D:\VKN7\V6`, the play folder is `D:\V6P`, the monitor DELA252. One GPU run at a time, under the shared test lock; no capture run starts with less than 40 GB free on D:.

## Before the freeze

| # | Step | Done when |
|---|---|---|
| 1 | Merge the V5-approved criteria and scorer (revision 11), `vulkan-n7-v6-d` and `vulkan-n7-v6-shared-fault` (`51e367722`) into one V6 build; add the `hudparts` and `fault pass` log lines and the `-r4_no_emissive` switch ([criteria](N7_V6_LIMITS.md), "Lines every run must log") | CPU tests and offscreen suite pass |
| 2 | Outside review of the diff against C5, then fixes | |
| 3 | Freeze run A, then **the torch 1200 pair for S06/S07** (below) | `43b8e278e` kept or dropped |
| 4 | Freeze the exe and modules: `v6_freeze.py pins --exe $B\xrEngine.exe --release $B\renderer_r5_vk.dll --test $B\renderer_r5_vk_planted.dll` | hashes and scorer digest written into the limits |
| 5 | Delta review of the criteria and this list | lead's signature |

## Runs, in the signing order

| # | Run | Command or script | Passes when |
|---|---|---|---|
| 1 | Scouting: `r4-a` with candidate frames (at least 4) per view; add `r4-sunless`, `r4-nograss`, `r4-noemissive` only for the census | `Run-V6.ps1 -Exe $B\xrEngine.exe -Stage r4 -Only r4-a -Frames '900,950,1000,1100'` | positions, campfire, weapon texture names, night sun disc, emissive surfaces recorded |
| 2 | Census and selection | `census_r4.py --viewpoint <v> --r4-a <run> [--noemissive <run>] --frames <list> [--must <f>]` | exit 0; sizes and choice recorded |
| 3 | The lead signs frames, split and sizes | | |
| 4 | Trim, run the tests, commit; fill the pins | `trim_v6_replays.py --views D:\VKN7\V6\views --write` | |
| 5 | Final R4 references, five views and Val: `r4-a`, `r4-b`, `r4-sunless`, `r4-nograss`; `r4-noemissive` for the view that gates `self_lit` | `Run-V6.ps1 -Stage r4`, `D:\VKN7\V6d\Run-V6Val.ps1` | |
| 6 | `vk` of every view and Val; colour not opened | `Run-V6.ps1 -Stage vk -Only vk ...` | launcher accepts |
| 7 | R4 check of every view and Val | `score_v5.py --limits v6_r4_limits.json ... --r4-only` (Val: add `--val`) | exit 0 |
| 8 | Vulkan: `vk-b`, shared control and fault run | `Run-V6.ps1 -Stage vk -Module ... -TestModule ...` | `score_v5.py --limits v6_r4_limits.json` |
| 9 | PM comparison | `score_v5.py --limits v6_r4_limits.json --viewpoint day --val ...` | `comparison passed, no control or fault run` |
| 10 | Highlight range on `sun` | `highlight_check.py --r4 v6\sun-r4-a --vk v6\sun-vk` | exit 0 |
| 11 | Kinds zero in all views | `v6_freeze.py not-covered <five reports>` | listed in the result |
| 12 | V3 set on the old install (`D:\V3J`, fixture weather script) | `Run-V6V3.ps1 -Exe $B\xrEngine.exe -Module $B\renderer_r5_vk.dll` | `score_v3_r4.py` |
| 13 | Option tests (worker B), `v6-options-0-restart` first, then `a`, `b1`, `b2` | `D:\VKN7\V6opt\jobs\v6-options-<part>.ps1 -Bin <frozen bin> -Expected <freeze hash list>` | criteria, "Option tests" |
| 14 | Owner play session (worker B): a route with a result per action. Its "do not change" and "ends the session" lists are filled from the B2 `check.txt` before the owner gets it | `D:\VKN7\V6\v6session.md` | criteria, "Owner session" |
| 15 | Preview video, R4 beside Vulkan; after step 7 of its views | `Make-V6Preview.ps1` | outside the pass rules; no frame rates quoted |

## Torch 1200 pair for S06/S07

Decides whether `43b8e278e` (model normals, tangents and binormals packed to bytes as R4 does) and the tangent patch on top of it stay. Not a V6 gate. **Runs before the V6 freeze, right after freeze run A.**

| Build | Source |
|---|---|
| With | the branch head including the tangent patch |
| Base | the same source without both commits |

Both: same build settings and command line, the V5 `torch` view, `vk`, scored against one R4 `torch` dump (C5's `torch-r4-a`, if a new R4 run of the base exe is byte-identical to it).

| Count at frame 1200, `encoded` stage, the scorer's bad-pixel rule | C5 |
|---|---|
| in the box x 1790-1859, y 415-524 | 268 |
| whole frame | 723 |

Keep the commits only if the box count of "with" is 134 or less **and** its whole-frame count is not above the base's. Else drop both.

## Open

| Item | Who |
|---|---|
| `hudparts`, `fault pass` and `-r4_no_emissive`: one code branch from the `v6-d` head with `vulkan-n7-v6-shared-fault` merged | worker C, when the coordinator says |
| `self_lit`: view and minimum after scouting; camera spot if no planned frame shows one | worker A scouting, lead signs |
| Grass-off fix from DX12 | waiting for their lead's acceptance |
