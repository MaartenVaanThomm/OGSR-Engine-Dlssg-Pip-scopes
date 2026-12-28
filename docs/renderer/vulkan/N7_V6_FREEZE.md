# N7 V6 freeze list

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026. Binaries and tests from `D:\VKN7\V6d\freeze-cand-94d8060e8\FREEZE_INPUTS.md` (Claude Sonnet 5.6, coordinator and worker D).

**Status: partial freeze.** Source `vulkan-n7-v6-d` at `94d8060e8`; the pins are in `tools/vulkan_research/v6_r4_limits.json` (status still `draft`). No game or GPU run was made for this list.

## Binaries (`D:\VKN7\V6d\freeze-cand-94d8060e8`; offscreen in `V6d\off-frozen-v6d4`)

| File | SHA-256 | Limits key |
|---|---|---|
| `xrEngine.exe` | `4a90b6399eb90037ba180696fbcbe87dc147b984c8bb5425675e4b0542f644a0` | `release_exe_sha256` |
| `xrEngine.pdb` | `3c1a8ab75ba5689f7f4632be06c57b1900d6cfa79384dac4ae177f2028ad004b` | |
| `renderer_r5_vk.dll` | `09905b685f045c95461591f4e2af779ea79572bbc7df4045391b31445f9845fb` | `release_module_sha256` |
| `renderer_r5_vk_planted.dll` | `3a89db3eb307960c06b517301c28850735084c33705867fb618b78f9823c940a` | `test_module_sha256` |
| `n7_offscreen.exe` | `1e057d83947a84d01c8a064553afce0d13558645d48ccde6b7e65efe6460b0d6` | |
| `n7_module_frames.exe` | `ecf30bf1c98c3b731b0d69186d41e417a4e95ce7eb0d285e12fd6c67b2446f9b` | |

`v6_freeze.py pins` accepted the three binaries (no fault names in the release DLL, fault-from switch in the test DLL).

## Inputs and launchers

Scripts and ltx were generated the way the launchers generate them, into `D:\VKN7\V6\freeze\inputs`; the vanilla install is `D:\V6P`.

| Input | SHA-256 |
|---|---|
| save `all.sav` | `0efb22eb6d401180b503e19435d2a99e568544844c112e9b8fb5b3df9fcf96dd` |
| `v4.ltx` (all views) | `8d7e560f9e71740d28ae15d0a2fb078babf9037aa673d4549e886a77db23b7ec` |
| sunless ltx (all views) | `44277e794b7b82850df3bec4f46bec18becbc3bf542add5c93d5dfb22163c6ed` |
| `day` script | `71d680096abbd8c097e76871d60c7ba4425f20e1c9f16a34ae5d6b7368b1ec75` |
| `night` script | `9402cd7050c4b36d907a89d8461e15b7a3a9b80d9b75291a4d9eaa2ab739c021` |
| `sun` script | `8e96dc72dfb8cf3ca09709ae7f745e695f93fafbc63e835aff4864d59bb3dd17` |
| `pond` script | `24572535688139e43c629ffdf9c608903aa75eda63fa62548885fc79f8b0b409` |
| `shots` script | `71d680096abbd8c097e76871d60c7ba4425f20e1c9f16a34ae5d6b7368b1ec75` |
| `day` Val script | `40f04b840235df1d5688226434ffed5c6d86f43121a5d9766d08e7c7f6603dcc` |
| `lamp` script | `93222d7f854150151e8d98d26870c6316cc64efd52e1ea16cf06f0730e728852` |
| `pond` `level.geom` (extracted to `D:\VKN7\V6\freeze\level`, the file to pass as `--level`) | `c01ebced3338398e7d67198383f341376c2af113c55b9bd5eef0f8a0a912fa93` |
| `Run-V6.ps1` | `df284082d65e9d59f17a7a1232c136ad27900d8e8f7ff5d4701d754b12b5d00d` |
| `Run-V6Val.ps1` | `48a486f98317ab474fc142cad4a273f709ce4fb4dca73ee2102b81d2c8606d68` |

`day` and `shots` have the same script (same position, direction and time); their replays differ.

The launchers and `Make-V6Preview.ps1` now default to the limits and `check_run.py` in `D:\VKN7\V6d\src` (before: `V6k\src`); changed before the launcher hashes were taken, backups `*.bak-prefreeze`. `Test-V6Free.ps1` passes.

Changed 2026-12-27: all view scripts and the Val script were regenerated and re-pinned. Both night R4 runs (`D:\VKN7\V6\scout\night-r4-a`, `night-r4-noemissive`) died with `attempt to call global 'n7place_step' (a nil value)`: the hook was appended inside a comment the engine's lexer does not close. `make_view_script.py` now puts the unchanged hook at the start of the script. Checked by loading each script in the engine's LuaJIT (the appended version fails the same check). `check_run.py` also changed: a V6 view run needs exactly one `N7PLACE applied` line. Launchers, binaries and scorer limits are otherwise unchanged.

Changed 2026-12-28: the `lamp` view was added (criteria, "The `lamp` view"); `Run-V6.ps1` takes it and its pin changed; the scorer tools changed. The binaries in the table above are the earlier freeze; the next freeze replaces them.

## Not pinned yet

| Item | Why | When |
|---|---|---|
| trimmed replays, `imr_sha256` | `trim_v6_replays.py` needs each view's signed frames and refuses (`day has no frames yet`) | after scouting and the census |
| `scorer_sha256` | trimming rewrites `check_run.py`, which the digest covers. Digest of the untrimmed tree, for reference only: `c752f811cfe29c68b33cf95bdb131507fda1b94a9bedccbd102e1a95efa6028f` | after the trim |
| `census_file`, `census_sha256`, `frames`, `fault_from`, `must_plays`, class minimums | scouting decides them | census, then the lead signs |
| `r4_empty_entries`, `val_r4_empty_entries` | measured on the final R4 references | after signing |

Untrimmed replays in `D:\VKN7\V6\views` are what scouting runs. If a launcher or a scorer file changes later, its pin here is void.

## Tests

- CPU tests on `94d8060e8`: 1597 run, 0 failed. Python tool tests on the merged tree: 760 run, OK, 9 skipped.
- off-v6d4 (run on `5a067fc70`, not rerun: no offscreen or DLL source differs): 40/40 pass, 0 validation errors.
- Compiled difference from `5a067fc70`: only `r4_attachment_dump.h` (`xrEngine.exe` only).
- With the pins filled in: `test_v6_limits` and `test_trim_v6_replays`, 9 tests, OK.

## First scouting run

- The new exe's `thunderbolt=` log line is to be read from the first scouting run (the format string is in the exe).
- On the same R4 log: `N7PLACE at update=100` shows `item=wpn_ak74` and both `N7ENV` rows show shafts 0.15.

## Offscreen digests: V5 C5 rerun (C5\off\c5b.log, 36 passes) vs off-v6d4 (V6d\offscreen4.log, 40 passes)

Equal (35):

| Pass | Digest |
|---|---|
| bgrx8 | 62f1e6963c3c237f |
| collimator | 62852d79f7681574 |
| cube_upload | 36d9ecdfcc4ed794 |
| display_bloom | 54f03293b2e17138 |
| display_blur | 4279f967c1c672b1 |
| display_chain | 4b980b91850eeae4 |
| display_combine | 847be2ebd3db2ef3 |
| display_shafts | 81280390bc6e1836 |
| display_sprite | abb9a29fa1f7147a |
| distortion | 09444bedf1a31cc5 |
| emissive | af205f4bfd3920a9 |
| emissive_hud | dcf3a2d484f4a941 |
| emissive_tip | 2c87ff014d6cf6c5 |
| encode | 5c86998297a7c325 |
| equipment | bb52a33b5ac95f1c |
| exposure | 49c4335f02aff135 |
| forward | ccaf2fb567566825 |
| glass | 1ab8638e366fb160 |
| grass | 0602ec87826b3dc3 |
| grass_distant | 0bdfa556cc8c39ec |
| helpers | eac7625a16df9325 |
| interleave | f8984c493bdaedf9 |
| local_lights | f65ff94874a85521 |
| local_shadows | eb503430d0ad52d1 |
| particle_state | 7a07a71a443ec425 |
| particle_uv | 26e12621eb35d7f9 |
| particles | 90e1f45be6989f25 |
| phase_pp | a4220d849d2bd7f5 |
| second_order | 3450c848c93bf7f2 |
| sun_accum | a5406c4cb8aaeee3 |
| sun_chain | 0525e20a78289a77 |
| sun_shadow | 00fad1d70ed70796 |
| transparent_hud | 381b728959abed25 |
| upload | a6c5d418de31d331 |
| wallmarks | ec0155ad0717528d |

Differs (1):

| Pass | V5 | V6 | Reason |
|---|---|---|---|
| sun_disc | 6076448ac0fdd725 | e902327ca5c8e149 | The pass changed after the C5 offscreen run, in c8e705bf1 (C5-08/09): four-colour disc, off-centre transform, added moon cases and fault_moon_sun_blend. All cases pass with 0 wrong pixels and the faults are detected. |

New in V6, no V5 digest (4): emissive_skin2 6046b4cb0ef7f51d, equipment_hud abda76ab07336023, resolve_emissive 0782629cefb26325, weather_mips b7a4940b3594d2a5.
