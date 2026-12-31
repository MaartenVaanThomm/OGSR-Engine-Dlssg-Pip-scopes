# N7 V6 cycle 2 · visual inspection

**Visual inspection accepted by GPT-6.3 Astra (Codex), Vulkan lead, 31 December 2026.** This signs the inspection of the 24 selected presented frames. The full scorer and the owner's interactive session have separate decisions.

The six blind reports passed, as did the repeat check on the lamp. The verifier confirmed blind record SHA-256 `7e6ba8f192c15d8a54e3b642a03e8c0b45efdf1cf2e24ee70b36de1c21567d94` before the first colour panel was generated. The SHA-256 of `pictures.json` is `e81f598a9d623aec4cfc1236b8eb8a2de4412bca106288a2fa55f30ba2d8d9a6`. It identifies all 24 full-size PNGs. I checked each digest, inspected every R4, Vulkan and amplified difference panel side by side, and checked the largest differences again at native resolution. Magenta marks individual pixels outside tolerance.

| View | Frames | Pixels outside tolerance at presented, in frame order | Inspection |
|---|---|---|---|
| Day | 900, 1050, 1100, 1150 | 109, 95, 87, 75 | The passing character at 900, then the open lane, buildings, tank and AK-74 agree. |
| Day with AS Val | 900, 1050, 1100, 1150 | 133, 128, 168, 135 | The weapon, sights, hands and changing pose are present in both. |
| Night | 800, 850, 900, 1100 | 94, 108, 124, 127 | Fire, sparks, characters, ground lighting and the appearance and removal of the dialogue agree. |
| Sun | 950, 1000, 1050, 1100 | 94, 128, 137, 102 | The solar disc, tree boundaries, shafts and haze match visually. |
| Shots | 800, 900, 995, 1005 | 306, 312, 18542, 5761 | Both firings show the flash and ejected case. The largest remaining difference follows the moving character at the right edge. The sleeve, hand and silhouette are present on both sides. |
| Lamp | 800, 850, 900, 950 | 3668, 3695, 3677, 3611 | The glowing lamp and room lighting agree. Vulkan lights the front sight and nearby metal more warmly than R4. These pixels count against the ordinary R4 reference. |

For shots 995 and 1005 I also inspected both R4 versions, Vulkan and all three difference panels. Against R4 as shipped, 29,963 and 21,488 pixels respectively exceeded tolerance. The bright patch in the weapon difference disappears with the corrected reference. Only weapon pixels on those two frames use that reference. The right-edge character remains in the deciding difference. No missing world element or visibly broken object was apparent in these 24 comparisons. This inspection covers dry Cordon at the selected instants only.