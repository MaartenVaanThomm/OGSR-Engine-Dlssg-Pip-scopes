# N7 V6 acceptance criteria

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker D.

**Status: draft.** V6 is vanilla standalone OGSR against ordinary R4 there. The limits are in `tools/vulkan_research/v6_r4_limits.json`, scored with `score_v5.py --limits`. Frames are not set; there is no approver. The gates are those of [V5](N7_V5_LIMITS.md). That includes the scope lens rule of revision 8: every run of a scored frame needs its `lens` line.

## Weather is fixed, and is not the average look

Vanilla's `level_weathers.script` (the loose file of the vanilla play folder) draws these values at random each time it selects the weather, so two runs would differ. The V6 view script (worker A, `D:\VKN7\V6\tools\make_view_script.py`, outside this repo) replaces the weather manager with a stub and fixes them, in **every** view, not only `sun`:

| Value | V6 | Vanilla |
|---|---|---|
| sun shaft intensity | 0.15 | random, 0.0001 to 0.15: **0.15 is the top of the range** |
| wind velocity | 400 | random |
| wind direction | 1.0 rad | random |

The weather is `default`. So V6 pictures, `sun` above all, show shafts at vanilla's strongest. They are not what a player sees on average, and a V6 result says nothing about how often shafts are that strong.
