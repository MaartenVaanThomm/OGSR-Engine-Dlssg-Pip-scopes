# N7 V3: G-buffer criteria, revision 2

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

**Status: revision 2, decided by the Vulkan lead (24 December 2026) after seeing the failed revision 1 score and the good `vk_wind` numbers. It is a criterion changed after the result, not one fixed in advance.** Code: `tools/vulkan_research/score_v3_r4.py`; limits: `v3_r4_limits.json`, unchanged.

## Revision 1 result: FAILED

The scored set on the final build (`b5bed2cd0`) gated Vulkan against still R4 (`-r4_still_wind`). The R4-only gate passed; the full score failed, and it stays recorded as failed (`D:/VKN7/Final/scores/v3-*`). The build's Vulkan draws wind.

| Bad pixels, frame 250 | trees | unlit | opaque |
|---|---|---|---|
| Vulkan against still R4 (gated in revision 1) | 84.26 % | 2.74 % | 6.90 % |
| Vulkan against wind R4 (seen before this revision) | 0.019 % | 0.049 % | 0.010 % |
| Limit | 3 % | 1 % | 1 % |

Frame 80: trees 86.11 % against still R4, 0 % against wind R4 (36 tree pixels). The planted fault gave -0.842 on the Vulkan side (needs +0.02).

## Revision 2

| Item | Rule | Change |
|---|---|---|
| Reference | ordinary R4 with wind, run `wind-a` | was still R4 |
| Gated comparison | Vulkan against `wind-a`: opaque and unlit 1 %, trees 3 %, every gated frame; minimum class sizes | reference only |
| R4 repeat | `wind-a` against `wind-b` at most 0.001, and `still-a` against `still-b` at most 0.001 | wind repeat added |
| Planted fault, Vulkan | against still R4 the tree ratio must be at least 0.02 higher than against wind R4 | turned round |
| Planted fault, R4 | wind R4 against still R4 at least 0.02 worse on trees than the still repeat | none |
| Wind values | the Vulkan log and both wind logs show the same values on every gated frame; a run without them, or a wind run with `-r4_still_wind`, is refused | new |
| Classes | from the still and sunless R4 runs and the Vulkan tree object IDs | none |
| `check_v3_wind.py`, grass check | as before | none |

No revision 1 run is rescored as a pass. Revision 2 needs new runs `wind-a`, `wind-b` and `vk` from the same build; `still-a`, `still-b`, `sunless` and `grass` of the failed set are reused.
