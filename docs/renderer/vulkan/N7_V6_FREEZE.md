# N7 V6 freeze list

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 28 December 2026. Replaces the partial freeze of `94d8060e8` (same author, 27 December 2026). Offscreen run and build tests by worker D; animation checks by worker B (all Claude Sonnet 5.6 unless their files say otherwise).

**Status: step 4 signed on 28 December 2026 by the Vulkan lead, Claude Opus 5.6 (Claude Code).** Scouting was repeated on these binaries; `v6_r4_limits.json` is `approved`. The table below lists the draft's hash from before signing. No game or GPU run was made to write this list.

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

`v6_freeze.py pins` accepted `xrEngine.exe` and both DLLs (no fault names in the release DLL, fault-from switch in the test DLL); the limits file pins these three.

## Run inputs, as they are now (step 3, 28 December 2026)

| Input | SHA-256 |
|---|---|
| `v6_r4_limits.json` (`draft`) | `101c4acface82a6c0181cea54fa398a0b9ad45ee945393c3922316cb7acc9a91` |
| scorer digest, trimmed tree | `8ff67e3d2ebc8c1cf2f2221ca792ef4b29f3928f9f9bb2a92b22fd68804ba47c` |
| `check_run.py` | `49f45ead89c99d043e8c59bd1f50ae61ea12b85a65a3e0efb921b50a7d55a5ce` |
| `V6\Run-V6.ps1` | `052ace7e97652610a943e25c2e7eaffac6aeb37c5de1f2322293cca1ac4f8694` |
| `V6d\Run-V6Val.ps1` | `dc86078666c1a998e90e374e5000b8f2f5d2a36cd0576bf08a1f7bf05f3e5d83` |
| `V6\tools\make_view_script.py` | `6fbdc8be93e8e7dbf108c75a5eb444bed838aabe353d4043c74ea071399810b4` |
| replay `views\\day.imr` (trimmed) | `8714b451eb46813bf42e9918a0824aba58511658eff6cb5c282d7daf32a51a58` |
| replay `views\\night.imr` (trimmed) | `3355cda5992164f583e35067eaf8cc963c49e82813fb99d0c020d42cc0e6da64` |
| replay `views\\sun.imr` (trimmed) | `a57b337c59013d47d2902452eab2a470532140ef4bfe7706c49208c620d39d92` |
| replay `views\\shots.imr` (trimmed) | `027656f5a3dd5b3a0f98fa14a14e51054b624b15fa76182c71d71a149b10d341` |
| replay `views\\lamp.imr` (trimmed) | `84518195994ea35b2d8bc46798de2b66aff0bb3cade91392af5ccdddbfccb84a` |
| script `day` | `71d680096abbd8c097e76871d60c7ba4425f20e1c9f16a34ae5d6b7368b1ec75` |
| script `night` | `9402cd7050c4b36d907a89d8461e15b7a3a9b80d9b75291a4d9eaa2ab739c021` |
| script `sun` | `e3801b13b77c45a201007893b62fdfd5838975b9f239858b1951c1f969f5f7fc` |
| script `shots` | `71d680096abbd8c097e76871d60c7ba4425f20e1c9f16a34ae5d6b7368b1ec75` |
| script `lamp` | `93222d7f854150151e8d98d26870c6316cc64efd52e1ea16cf06f0730e728852` |
| Val script | `40f04b840235df1d5688226434ffed5c6d86f43121a5d9766d08e7c7f6603dcc` |
| census `v6_census/day.json` (LF) | `22850f2c080b3d4354d3f6417e34f7355ca335e254219938eea33f85a6b268f1` |
| census `v6_census/night.json` (LF) | `4ec261e3f05eee6b69748664c8c5249d2a91ec3a0cd36c25f20356571c5c1263` |
| census `v6_census/sun.json` (LF) | `714f19ecdee0cebb223e9b39ca1ccb2440f85f5ac4e2887669847c2bddda399e` |
| census `v6_census/shots.json` (LF) | `659c54501a07461ad52c0f184dc574ede0a96f7069ea57f74072077c43124523` |
| census `v6_census/lamp.json` (LF) | `771c6bea3021927cbf727816fbd25ae0b54e17a4193f9199eaf1116b54e3a5a3` |
| save `all.sav` | `0efb22eb6d401180b503e19435d2a99e568544844c112e9b8fb5b3df9fcf96dd` |
| `v4.ltx` | `8d7e560f9e71740d28ae15d0a2fb078babf9037aa673d4549e886a77db23b7ec` |
| sunless ltx | `44277e794b7b82850df3bec4f46bec18becbc3bf542add5c93d5dfb22163c6ed` |

The binary, launcher and scorer pins in the limits are those of this list.

## Does not match

`D:\VKN7\o\dispatch\expected.sha256` (the coordinator updates it) predates this step: the limits file, `check_run.py`, `make_view_script.py`, the replays, both launchers, `Make-V6Preview.ps1` (`a229d7c9605dd5d2cd1081d97f4c63ab0079517187f5f6391ad3a11374905f4d`), the changed scorer files and the new `v6_seal.py` (`6c39b22995753f5ce6f04ce3f3cc200989eff51c0c936d629b10a3afffcb9053`) have changed.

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
| `status`, `approver` | the lead signs | step 4 |
| `r4_empty_entries`, `val_r4_empty_entries` | measured on the final R4 references | after signing |

If a launcher, a scorer file or a replay changes, its pin here is void.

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
