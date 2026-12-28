# N7 V6 freeze list

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 28 December 2026. Replaces the partial freeze of `94d8060e8` (same author, 27 December 2026). Offscreen run and build tests by worker D; animation checks by worker B (all Claude Sonnet 5.6 unless their files say otherwise).

**Status: not signable yet. Scouting has to be repeated on these binaries before anything is signed**, and the limits file still pins the old binaries (see "Does not match"). `v6_r4_limits.json` is `draft`. No game or GPU run was made to write this list.

## Source

Build head `928e23e9e` on `vulkan-n7-v6-d`. The later commits (to `e7ad37476`) change docs and Python tools only; no binary input changed.

| Changed since `928e23e9e` (`tools/vulkan_research/`) |
|---|
| `check_run.py`, `score_v5.py`, `v6_freeze.py`, `v6_r4_limits.json` |
| `test_score_v6_rules.py`, `test_trim_v6_replays.py`, `test_v6_limits.py` |

## Binaries

| File (`D:\VKN7\V6d\...`) | SHA-256 |
|---|---|
| `cand-928e23e9e\xrEngine.exe` | `0a9c0b54f426250db69790729a65187ed27ea5f905affa88c38f9a1d3e431a51` |
| `cand-928e23e9e\xrEngine.pdb` | `79be024ade46b0dbca0e9b55a442cba46ffc42b94c64a98d792dfe125896fbd2` |
| `cand-928e23e9e\renderer_r5_vk.dll` | `c887865ca01aca59a65c1418dcbd14c90ed3f6c2b50018f41fdb13b3f8e40b6b` |
| `cand-928e23e9e\renderer_r5_vk_planted.dll` | `b51eb17d6ce64a937080ca1393ab5699004180c202bb24b5faa43909fa8089ee` |
| `off-cand-928e23e9e\n7_offscreen.exe` | `3d1111c57bd5e205e41b5cc38dca06763d46de82bf2378d10f4fe7bd154ab43e` |
| `off-cand-928e23e9e\n7_module_frames.exe` | `a89f589c21db483b216ef918e82e7116fa0e2c8ed2b587acb0a6c255d1b0635e` |

`v6_freeze.py pins` was not rerun on these binaries.

## Run inputs, as they are now

| Input | SHA-256 | Check |
|---|---|---|
| `V6\Run-V6.ps1` | `4f6f3bc46da5add29c0eaff23b0c9ec14e8a2f235e716a7999076430feb44d1d` | equals the limits pin |
| `V6d\Run-V6Val.ps1` | `52156b8a66fcb0595d72d9691d431e69fb134f8bc57b20c9df834811aae9d915` | equals the limits pin |
| `V6\lamp\Run-V6Lamp.ps1` (lamp spot search only) | `5fbe0259a4becdf4a8e4cfdce58216a01983eaf6c094c8b19c6bd6db7a22d6ea` | equals `expected.sha256`; not pinned in the limits |
| `V6\tools\make_view_script.py` | `c5b1192123fe2b3984886238c113551f35b9b74fef4ef92b9cf65fa2f209aa6b` | |
| `v6_r4_limits.json` | `6cc2c50c42e918f60d7dbeea7da202e9757da8043b91e0f8394c0a5470b4003a` | |
| `check_run.py` | `c15da097fa90a2d7b0f7622bb5d1d7e3cec7c12f576ad7ba865a7732aec593f4` | |
| replay `views\day.imr`, `views\lamp.imr` | `9285e0e648e73294438fb304a08589a48698468cb1bb331b5fe249ef0a02437a` | `imr_sha256` still empty (untrimmed) |
| replay `views\night.imr` | `03f0ea2eef5184aa788860203697af1686155621d1f012a362db76cc5533a082` | same |
| replay `views\shots.imr` | `a00741794c91a43e34dbdcdc1633bcd44510fdfa1218c19ff0c9676a39106fdd` | same |
| replay `views\sun.imr` | `8810ca1666a54692ea8873c403f17b3247778babcb5d8eaf8f1ca57b524d1c44` | same |
| save `all.sav` | `0efb22eb6d401180b503e19435d2a99e568544844c112e9b8fb5b3df9fcf96dd` | limits pin and `expected.sha256` |
| `v4.ltx` | `8d7e560f9e71740d28ae15d0a2fb078babf9037aa673d4549e886a77db23b7ec` | limits pin |
| sunless ltx | `44277e794b7b82850df3bec4f46bec18becbc3bf542add5c93d5dfb22163c6ed` | limits pin |
| `day` and `shots` script | `71d680096abbd8c097e76871d60c7ba4425f20e1c9f16a34ae5d6b7368b1ec75` | regenerated, equals the pin |
| `night` script | `9402cd7050c4b36d907a89d8461e15b7a3a9b80d9b75291a4d9eaa2ab739c021` | regenerated, equals the pin |
| `sun` script | `8e96dc72dfb8cf3ca09709ae7f745e695f93fafbc63e835aff4864d59bb3dd17` | regenerated, equals the pin |
| `lamp` script | `93222d7f854150151e8d98d26870c6316cc64efd52e1ea16cf06f0730e728852` | regenerated, equals the pin |
| Val script | `40f04b840235df1d5688226434ffed5c6d86f43121a5d9766d08e7c7f6603dcc` | regenerated, equals the pin |

Reference scorer digest (`score_v5.digest()`, untrimmed tree): `4c21226d0ae779f654a7ba59390ce23e10642bd1e1bb3b90f4394e8d161cae51`. `scorer_sha256` stays empty until the replays are trimmed. The ltx and save values were not regenerated; recent run records show the same `v4.ltx` and save.

## Does not match

| Where | Holds | Now |
|---|---|---|
| limits `release_exe_sha256` | `4a90b639...` (94d8060e8) | `0a9c0b54...` |
| limits `release_module_sha256` | `09905b68...` | `c887865c...` |
| limits `test_module_sha256` | `3a89db3e...` | `b51eb17d...` |
| `expected.sha256` `V6\Run-V6.ps1` | `166c155f...` | `4f6f3bc4...` |
| `expected.sha256` `make_view_script.py` | `44b76d19...` | `c5b11921...` |
| `expected.sha256` `V6d\src\...\check_run.py` | `adcad8cc...` | `c15da097...` |
| `expected.sha256` `V6d\src\bin_x64\xrEngine.exe` | `f9bf538c...` | `0a9c0b54...` (the 928e23e9e build output) |
| `expected.sha256` | no entry for `cand-928e23e9e`, `off-cand-928e23e9e`, `Run-V6Val.ps1` or the limits file; still lists `views\pond.imr` (view removed) | |

`expected.sha256` is `D:\VKN7\o\dispatch\expected.sha256`, read by `preflight.ps1`. Neither it nor the limits file was changed here.

## Tests

- CPU tests (`V6d\tests.log`): 1608 run, 0 failed. Python tool tests at the build (`V6d\pytests.log`): 768 run, OK, 9 skipped. The scorer test modules after the later tool changes (commit `2e9ef610c`): 184 run, OK.
- Offscreen (`V6d\offscreen6.log`): 41/41 passes, validation errors=0 warnings=0 (loader=3, the Galaxy overlay layer-name warnings).

## Animation checks (on these binaries)

| Check | Result | Files (`D:\VKN7\V6\...`) |
|---|---|---|
| `.seq` embers (`D:\V6P`) | no failure line | `seqcheck\runs\seq_check.json` |
| `.seq` water (`D:\V5Q`, `test.sav`) | matches R4 at the same play (worst bad share 0.01%) and moves by shader time; the water `.seq` item was dropped by the lead | same |
| overall `seqcheck` report | **FAIL**, only on the water run's 16 MB caster-image re-upload (16777216 bytes after first use); N8 item, the rule is unchanged | `seqcheck\check.second.log` |
| first `seqcheck` report | FAIL with two more lines (no sequence line for embers or water); the checker's sequence rules were then changed | `seqcheck\check.log`, `check.first-FAIL.log`, `runs\seq_check.first-FAIL.*`, `seq_check.first-FAIL.py` |
| TV `.seq` on a model, `trader_tv_0000` | **PASS**: 54608 screen px; same play at most 0.004% bad; the other plays 50-63% (presented) | `tvcheck\runs\tv_check.json`, `check.log` |
| first TV spot `esc_physic_object_0012` | failed spot: it is the broken TV model, with no animated screen; run kept | `tvcheck\runs\tv-r4-a.failed-spot-esc_0012` |

## Not pinned yet

| Item | Why | When |
|---|---|---|
| binary pins in the limits | still the 94d8060e8 values | before scouting on the new binaries; then `v6_freeze.py pins` |
| trimmed replays, `imr_sha256` | `trim_v6_replays.py` needs each view's signed frames | after scouting and the census |
| `scorer_sha256` | trimming rewrites `check_run.py`, which the digest covers | after the trim |
| `census_file`, `census_sha256`, `frames`, `fault_from`, `must_plays`, class minimums | scouting decides them | census, then the lead signs |
| `r4_empty_entries`, `val_r4_empty_entries` | measured on the final R4 references | after signing |

Untrimmed replays in `D:\VKN7\V6\views` are what scouting runs. If a launcher or a scorer file changes later, its pin here is void. Earlier scouting (`V6\scout2`, on `4a90b639`) and the lamp spot runs (on `4a023411`) are not references for these binaries.

## First scouting run

- The new exe's `thunderbolt=` log line is to be read from the first scouting run.
- On the same R4 log: `N7PLACE at update=100` shows `item=wpn_ak74` and both `N7ENV` rows show shafts 0.15.

## Offscreen digests: V5 C5 rerun (C5\off\c5b.log, 36 passes) vs V6 (V6d\offscreen6.log, 41 passes)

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

Also new in V6 since the 94d8060e8 freeze: seq_textures ce4502a37b78d121. The 40 older digests in offscreen6.log equal those of offscreen4.log.
