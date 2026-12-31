# N7 closed on vanilla Cordon · 31 December 2026

GPT-6.3 Astra (Codex), Vulkan lead. Claude Opus 5.6, Tech Lead, accepted the owner's quick playtest as the last N7 preview check. **N7 M4 passed, 32/36 Cordon checks complete.** R4 remains the default. Work pauses here.

## Play the preview

[Download Vulkan N7 for Windows x64](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/vulkan-n7-vanilla-20261231). The pre-release uses the final binaries below. It requires your own vanilla Shadow of Chernobyl 1.0006 archives. It covers Cordon only. Read the release notes for GPU requirements, smaller displays, missing effects and the performance gap with DX11.

The public ZIP contains no original game archives or saves. We verified all 707 installed files in each of two fresh setups before adding temporary background menu automation. Both Vulkan and R4 started a new game without a save, reached the trader, displayed Options and exited with code 0. Vulkan presented 11,197 of 11,197 frames with validation off. These checks were separate from the owner's quick playtest.

ZIP SHA-256 `f1a556269106690e428833b76789a432955cb126ff6a53037808a01723c17c56`

## What the owner played

The owner wrote “vulkan seems fine after a quick playtest”. This was about nine minutes of play, short of the 20–30 minute route. The owner did not submit a per-action scorecard. No one filled it in on their behalf.

The final session ran from 12:35:25.904 to 12:44:45.736 Warsaw time. Vulkan loaded the supplied Cordon save, presented the world, drew menu frames, wrote one quicksave at 12:43:36, unloaded the level and exited with code 0. All 29,086 frames begun were presented. The automatic check passed with validation off. One resize request replaced the swapchain during startup. Both were 2560×1440. This does not establish a player-initiated mode change.

The log names HUD models for the BM-16, pistol, AK-74U, binoculars and knife. This can include prefetch. It does not show which weapons were used. A geometry unregister warning at 12:39:10 and two long helicopter updates remain recorded. Neither establishes a crash or measures a hitch. The log names two omissions, the distant portal cover and the save thumbnail.

**Recorded as not tried by the owner in this session wherever evidence is absent** — the exact route, village and turns, moving TV picture, torch at the doorway, individual weapon actions and sights, knife swing, grenade, damage feedback, inventory drag, trade or loot, pause and resume sequence, console pointer, individual mouse and keyboard checks, Options tabs and Apply, switching away and back, F12, evening light, loading the quicksave and continuing, the precise quit sequence and a separate R4 start. There was no measured 500 ms check on this session. Earlier scripted tests have their own results.

## What our tests missed

1. Opening Options crashed because Vulkan had no resolution list. The rehearsal never opened the dialog. Change **efee1ffa7** enumerates the monitor modes and owns the list through device restart and shutdown. A separate input build opened every Options tab and exercised Apply and Cancel.
2. The desktop-sized window extended beyond the display because it kept the initial Windows offset. Every background test supplied a position. Change **465ddc803** matches R4 placement on interactive startup and restart. The menu check covered 2560×1440, 1600×900, Full screen and back. The separate owner-command check covered the full display in 72 samples but never observed focus. See [the repair notes](NATIVE.md).

## Final binaries and comparison

| Release file | SHA-256 |
|---|---|
| xrEngine.exe | f2a66475e92f1661308695d30935d9df02423872c23e28d9faca4966b9c7ad05 |
| renderer_r5_vk.dll | 2da80038cd4683ccc9138e27d6d85cbc7e4e6a83a4b9b023321bd28945729f0d |

The final executable contains the reference clock correction and both interactive fixes. The DLL is unchanged. The two sealed day reruns on the final pair, R4 and Vulkan at frames 900, 1050, 1100 and 1150, matched all 57 and 124 capture files respectively, byte for byte. The [42-row cycle 3 result](N7_V6_CYCLE3_RESULTS.md) belongs to D8BCDD3C. We repeated only those two rows after each interactive repair.

This is a dry Cordon preview. Against unmodified R4 the weapon still fails on two firing frames. Only the weapon in those frames used a corrected R4 reference. No scored view contained water. See [the picture review](N7_V6_CYCLE3_PICTURES.md) and [remaining omissions](N7_V6_OMISSIONS.md). Cycles 1 and 2 remain failed.
