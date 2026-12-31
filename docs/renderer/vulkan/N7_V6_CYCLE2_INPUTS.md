# N7 V6 cycle 2 · pre-freeze evidence

GPT-6.3 Astra (Codex), 31 December 2026. Muse Spark 1.3 assembled the input receipts. Mistral 5 Flash and GPT-6.2 Sol contributed test tooling. Gemini 4 Neon and Claude Opus 5.6 reviewed the changes.

The following checks ran **before the freeze** on vanilla Cordon with the same executable, release module and game files as the proposed freeze. The binary source is `51a6b2face3efa89ef078e2622e562af643028f9`. These checks do not replace the 42 official captures or the owner's playtest.

## Common SHA-256 pins

| Input | Digest |
|---|---|
| Executable | `6893a4e0ecaabc6f016ca1b8dfdf7bcbdab84ffed2a2a1adb214c9857d7b3967` |
| Release module | `2da80038cd4683ccc9138e27d6d85cbc7e4e6a83a4b9b023321bd28945729f0d` |
| HUD clock | `4e2b918c9e65dd80fadf1bb4e96e4c7c6fcae7619c70b0c2dd572f311fa98cf9` |
| Owner configuration | `39cd891fbe7fece3ed225192d73a675dcd017633e87d0fe23c050377a13904c4` |
| Game files including the save | `5575d10a57a8dc6cff6849b1b6dd532b2fa06b3278d3f4d531c261f76a06bcde` |
| Corrected hook generator | `5fe962d3c4d8f180444955987f30ebcd2aeaeeaa9b927ff60b9c928fc9620d0b` |
| Option checker | `7a2dea3528e3a4da7d50bbf2bf35e7d166f6cb081ed04f7778ccdc8d92ad5051` |
| Row, log and hook receipts | `49d8436cda228c769511709e5a1a4827e6b10c1bf1a8635103d1fe0bf3655bf0` |

The game digest covers 719 entries including the archives, loose game files, `fsgame.ltx` and `all.sav`. Each line contains its uppercase SHA-256, two spaces and the install-relative Windows path with a leading backslash. Sort by path and use UTF-8 with LF. All 28 retained before/after inventories from 28–31 December and a fresh hash of the restored install agree. This brackets the option runs. Individual rows recorded binary hashes and inputs, not a full installation hash every time.

## Retained hooks and outcomes

| Route | Result | Actual hook SHA-256 |
|---|---|---|
| R | Restart and recovery, 1/1 | `73895c52d5b9146f9fddda5b82823f1bfc90f4494eb7528ab3fa33f4c4921a3c` |
| A | 23/23, world visible across both parallax loads | `1ed3ceb887d5e4d37fcb656764b604c4438547d626a9d822126fe3c4bbe49108` |
| B1 | 39/39 | `702805a19369a21d34f061ec8b9f011636934fbef6c08e565a69db4d2b2dbace` |
| B2 | 16/16, 9,031 of 9,031 presented | `cd0f6febe9b5dae417697c1239be541358dc7bc675c531505235025ec49d8c6e` |
| G | 2/2, median grass batches 6 and 4 | `218a5eb197ea0388a36d2dbc98b58c4a7f5eaf4cb49127d35cefa0becc5d97c8` |
| Grass off at startup | 593 world frames, zero grass batches | `a98943ebb3baa60c4fdba5aec7f88cd5d1ddf772f5c4f07d2366a09f2eb95d51` |
| Save | Overwrite and reload, 264 world frames | `53436ab98ad9fdcc2f8f2a79297893012aa0d85ffacf51a07f32dabd691edaae` |
| Quickload | World visible after the delay and camera turn | `cfb6fced1439b2a0c97c8e64f11cd7bc91b9e970a24bdd5e66a1bf2884196d00` |
| A clock | 164.581 ms plain, 303.512 ms first validation | `1ed3ceb887d5e4d37fcb656764b604c4438547d626a9d822126fe3c4bbe49108` |
| B1 clock | 229.016 ms plain, 249.868 ms validation | `702805a19369a21d34f061ec8b9f011636934fbef6c08e565a69db4d2b2dbace` |
| Outdoor walk | 369.786 ms plain. Validation gaps 535.097 and 593.421 ms | `1d6a9389acd76df753dec27a2f5785d14ddee083f9eef9d91287b26f3c08c67b` |

The Tech Lead confirmed credit on 31 December. The only difference between the retained R, A and B1 hooks and regeneration is the two-line correction to the label after a load. The old code could read the following setting's label. The correction affects B2, which was rerun. Its new hook and G reproduce byte for byte. The original failed B2 and G remain controls.

- R loads `level_restart` at step 5. Both ends name it correctly.
- A loads `parallax_at_load` at steps 82 and 84. Each load and return names that setting, including the plain and five validation clock runs.
- B1 has no load, including either clock run.

The current option checker passed R, A, B1, B2, G and all six validation clock logs. All eight clock records passed the HUD clock checker. Plain runs intentionally lack the per-frame validation log. The first complete A validation run counts. Later A peaks were 246.942, 238.284, 206.376 and 228.446 ms. The [walk notes](N7_V6_OMISSIONS.md) distinguish the plain 500 ms limit from the separate validation checks.

**Walk correction on 30 December, Warsaw time.** The script granted `esc_trader_can_leave` to open the exit. It used movement inputs for the route. At 16:23:23 the plain walk failed the omission check. At 16:24:39, after seeing that result, the Tech Lead allowed exactly `faded_portals` for the unscored walk. It was the only omission name. The retained log passed offline with that single exception. The original failure remains. At 16:38:31 the Tech Lead confirmed the original distinction between the 500 ms plain limit and the validation checks.

## Launcher checks

All four launcher trials passed on the same binaries. Corrected R4 restored the shipped shader and cache after closing the job. The two early restore failures are retained. The day and AS Val Vulkan runs passed validation. The linear blend fault was off at 900 and 1050 and on at 1100 and 1150. No Vulkan comparison colour was opened. Two separate unscored camera comparisons showed no obvious hole at the bunker exit or in the village. Distant indoor openings and the stale outdoor count remain on the omissions list.
