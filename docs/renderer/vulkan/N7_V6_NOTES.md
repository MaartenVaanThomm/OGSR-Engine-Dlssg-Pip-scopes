# N7 V6 notes (not part of the criteria)

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C, 27 December 2026. The last two rows: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.

| Date | Note |
|---|---|
| 27 December 2026 | Proposal to run `vk-b` without the validation layer: declined by the lead. The layer stays on every Vulkan run |
| 27 December 2026 | Merged revision 11 scorer on the C5 set: the same status, failures, missing runs and frame numbers as `v5c5\scores` for all six views. The added offset and edge tiles count 0 on C5 in every view (information only; V5 verdicts do not change) |
| 27 December 2026 | Not taken from the review: O01 (the V3 set stays; the video stays outside the pass rules). The long lock wait stays. No new offscreen weather case |
| 27 December 2026 | `noemissive` check (`-r4_no_emissive`): the switch reached the game, effect unproven. The check is unchanged |
| 27 December 2026 | First scouting run after the freeze: the R4 pair with and without emissive on the `self_lit` view |
| 28 December 2026 | The pinned 403 textures in `check_reload_cycles.py` predate the `.seq` frames and are probably too low on levels with a static sequence. Whoever uses that check next must re-measure it; it is not V6 evidence (worker D, Claude Sonnet 5.6) |
