# N7 V6 run list

**Cycle 2 update, 31 December 2026.** GPT-6.3 Astra (Codex). See the [pre-freeze evidence and hook hashes](N7_V6_CYCLE2_INPUTS.md). The [execution rulings](N7_V6_LIMITS.md#cycle-2-execution-rulings-31-december-2026) take precedence over the original schedule below. Use the cycle 2 frozen launchers and output roots. The original paths refer to cycle 1.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026. Built from worker A's scripts notes (`D:\VKN7\V6\V6_SCRIPTS.md`) and worker D's scripts. **Revised after the outside review.** No V6 comparison run has been made. Criteria: [N7_V6_LIMITS.md](N7_V6_LIMITS.md). The `r4-fixed` notes in steps 4, 6 and 8 were added by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker E, 28 December 2026.

`$B` is the V6 frozen build's folder. Scripts are in `D:\VKN7\V6`, the play folder is `D:\V6P`, the monitor DELA252. One GPU run at a time, under the shared test lock; no capture run starts with less than 40 GB free on D:.

## Before the freeze

| # | Step | Done when |
|---|---|---|
| 1 | Merge the V5-approved criteria and scorer (revision 11), `vulkan-n7-v6-d` and `vulkan-n7-v6-shared-fault` (`51e367722`) into one V6 build; add the `hudparts` and `fault pass` log lines and the `-r4_no_emissive` switch ([criteria](N7_V6_LIMITS.md), "Lines every run must log") | CPU tests and offscreen suite pass |
| 2 | Outside review of the diff against C5, then fixes | |
| 3 | Freeze run A, then **the torch 1200 pair for S06/S07** (below) | `43b8e278e` kept or dropped |
| 4 | Freeze the exe and modules: `v6_freeze.py pins --exe $B\xrEngine.exe --release $B\renderer_r5_vk.dll --test $B\renderer_r5_vk_scoring.dll` | hashes and scorer digest written into the limits. The engine refuses `renderer_r5_vk_planted.dll`, so `-TestModule` is the scoring DLL too |
| 4b | One smoke fault run with the frozen exe and scoring DLL: `day`, `fault-blend_linear` | the game starts, the log has its `collect fault` lines and no `R5VK refused` |
| 5 | Delta review of the criteria and this list | lead's signature |

## Runs, in the signing order

| # | Run | Command or script | Passes when |
|---|---|---|---|
| 1 | Commit `candidates` per view | the limits file | before any scouting run |
| 2 | Scouting: `r4-a`, `r4-sunless`, `r4-nograss` (and `r4-noemissive`) at the candidate plays | `Run-V6.ps1 -Exe $B\xrEngine.exe -Stage r4 -Only r4-a,r4-sunless,r4-nograss,r4-noemissive -Frames '<candidates>'` | positions, `night` `effects` size (at least 40,000 on two frames), weapon texture names, night sun disc, emissive surfaces recorded |
| 2b | Note the observed events (recoil, NPC) with their play numbers as `must_plays` | the limits file | committed before the census |
| 3 | Census | `census_r4.py --viewpoint <v> --r4-a <run> --sunless <run> --nograss <run> [--noemissive <run>] --out census\<v>.json` | exit 0; report committed beside the limits |
| 4 | Trim, run the tests, commit; then hash and fill the pins | `trim_v6_replays.py --views D:\VKN7\V6\views --write`; `v6_freeze.py pins ... --launcher Run-V6.ps1 --launcher Run-V6Val.ps1 --launcher V6R4Fixed.ps1` | |
| 5 | The lead signs | | |
| 6 | Final R4 references, five views and Val; measure empty draw entries | `Run-V6.ps1 -Stage r4` (for `shots` it includes `r4-fixed`); `Run-V6Val.ps1 -Stage r4 -Viewpoints day` | launcher accepts |
| 7 | `vk` of every view and Val; colour not opened | `Run-V6.ps1 -Stage vk -Only vk ...`; `Run-V6Val.ps1 -Stage vk -Viewpoints day -Only vk ...` | launcher accepts |
| 8 | Blind check, all six | `score_v5.py --limits v6_r4_limits.json ... --r4-only --out blind\<v>.json` (`shots`: add `--r4-fixed`, here and in step 10; Val: add `--val`) | exit 0, all six |
| 9 | Highlight repeat on `lamp` | `highlight_check.py --side repeat --report blind\lamp.json --out blind\highlight.json` | exit 0 |
| 9b | The blind record | `v6_freeze.py blind <six blind reports> --highlight blind\highlight.json --out D:\VKN7\V6\blind.json` (`v6_freeze.py check --blind` repeats the validation) | exit 0 |
| 10 | Vulkan: `vk-b`, shared control and fault run | `Run-V6.ps1 -Stage vk -Module ... -TestModule ...`; `score_v5.py --limits v6_r4_limits.json ... --blind D:\VKN7\V6\blind.json --out <v>.json` | `gate_passed` |
| 11 | PM comparison | `Run-V6Val.ps1 -Stage vk -Viewpoints day -Only vk-b ...`; `score_v5.py --limits v6_r4_limits.json --viewpoint day --val ... --blind D:\VKN7\V6\blind.json --out val.json` | `comparison passed, no control or fault run` |
| 12 | Highlight Vulkan on `lamp` | `highlight_check.py --side vulkan --report lamp.json --out highlight.json` | exit 0 |
| 13 | Result | `v6_freeze.py summary <five view reports> val.json --blind D:\VKN7\V6\blind.json --highlight highlight.json` | `passed` |
| 13b | **Required before signing the result** | The lead looks at every scored frame of all views and Val: R4, Vulkan, difference (`v6_pictures.py --blind D:\VKN7\V6\blind.json --out D:\VKN7\V6\pictures`) | signed |
| 14 | V3 set on the old install (`D:\V3J`, fixture weather script) | `Run-V6V3.ps1 -Exe $B\xrEngine.exe -Module $B\renderer_r5_vk.dll` | `score_v3_r4.py` |
| 15 | Option tests (worker B), `v6-options-0-restart` first, then `a`, `b1`, `b2`, `g`, then `v6-owner-rehearsal` | `D:\VKN7\V6opt\jobs\v6-options-<part>.ps1 -Bin <frozen bin> -Expected <freeze hash list>` | criteria, "Option tests" |
| 16 | Owner play session (worker B): a route with a result per action. Its "do not change" and "ends the session" lists are filled from the B2 `check.txt` before the owner gets it | `D:\VKN7\V6\v6session.md` | criteria, "Owner session" |
| 17 | Preview video, R4 beside Vulkan; only after step 9b | `Make-V6Preview.ps1` (refuses without `blind.json`) | outside the pass rules; no frame rates quoted |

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
| `hudparts`, `fault pass`: the Vulkan lines not yet seen in a game run | first `vk` runs |
| `self_lit`: view and minimum after scouting; camera spot if no planned frame shows one | worker A scouting, lead signs |
| Grass-off fix from DX12 | waiting for their lead's acceptance |
