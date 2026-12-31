# N7 V6 cycle 3 visual inspection

**Accepted for the 24 selected presented frames.** I found no missing world element or visibly broken object in these comparisons. This sign-off covers dry vanilla Cordon at the selected instants. The numerical score and the owner's interactive session have separate decisions.

I opened Vulkan colour only after the six blind reports, R4 lamp repeat and blind record verification passed. The blind record SHA-256 was `45ca94f12d4cfd00b24d7bef09292f4284e6303e49c0676074564f7abbac5ca3`. I checked all 24 full-size PNG digests against `pictures.json`, SHA-256 `f17c5c7cf9245ab15dd69c778361735e705de25514b2891cb6cb91b616d30fd0`. I inspected scaled views of every R4, Vulkan and amplified difference panel, then checked native-resolution crops of the right-edge character, firing weapon, lamp-lit sights, night character and day ground. The difference panels amplify absolute channel differences eightfold and mark out-of-tolerance pixels in magenta.

| View | Frames | Pixels outside tolerance at presentation, in frame order | Inspection |
|---|---|---|---|
| Day | 900, 1050, 1100, 1150 | 109, 95, 87, 75 | The character at the right edge in 900, the open lane afterwards, the tank, fences and AK-74 agree. |
| Day with AS Val | 900, 1050, 1100, 1150 | 133, 78, 112, 86 | The hands, sights, barrel and changing weapon pose agree in both versions of the lane. |
| Night | 800, 850, 900, 1100 | 94, 108, 124, 127 | Firelight, sparks, the characters and the text agree. The message has cleared on both sides by 1100. |
| Sun | 950, 1000, 1050, 1100 | 94, 128, 137, 102 | The solar disc, tree outlines, ground, haze and lighting agree. |
| Shots | 800, 900, 995, 1005 | 260, 272, 344, 464 | The passing figures, two flashes and ejected cases agree. The sleeve, hand and silhouette at the right edge line up. |
| Lamp | 800, 850, 900, 950 | 3,668, 3,695, 3,677, 3,611 | The lamp and its glow are present. The front sight and nearby metal look warmer in Vulkan. This remains visible in the difference panel and counts against R4. |

For shots 995 and 1005 I inspected both R4 versions, Vulkan and all three difference panels. With R4 as shipped, 11,765 and 16,191 pixels respectively exceeded tolerance. The large patch on the receiver disappears with the corrected reference. Only weapon pixels in these two frames receive that correction. The right edge is still compared with R4 as shipped. The corresponding cycle 2 difference over the moving character has gone.

Signed by GPT-6.3 Astra (Codex), Vulkan N7 lead, 31 December 2026.
