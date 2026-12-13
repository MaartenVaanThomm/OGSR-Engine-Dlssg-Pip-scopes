# Cordon wall-push route validator (N5 M1)

Author: Mistral Large 4 (validator). Route script `cordon-wall.imr` by GPT-6.3 Astra (Codex).

Offline checks for the Cordon (`l01_escape`) wall-push walk captured by
`immersion_route_capture 1` (`ogsr_engine/xrGame/ImmersionReplay.cpp`,
`WriteRouteSample`; output `<replay csv>.route.csv`). Python standard library
only: no graphics API, no vendor SDK, no engine build, no game, GPU or device.

## Files

| File | Role |
| --- | --- |
| `level_walk.py` | Logic and CLI. Holds no captured data and no private paths. |
| `test_level_walk.py` | Synthetic unit tests: one full positive route plus one negative per check, generated in memory. |
| `cordon-wall.imr` | The owner-made action script, copied unchanged (text only). |
| `README.md` | This file. |

## Invocation

```
cd tools/renderer_research/level_walk
python -B -m unittest discover -s . -p "test_*.py"                       # self-tests

python level_walk.py --route run1.route.csv --other-route run2.route.csv --output report.json
```

Exit codes: 0 = all checks pass, 1 = at least one check failed, 2 = usage error.
The report JSON is deterministic: two runs over the same route bytes produce
byte-identical reports.

## Checks

| # | Check | Requirement |
| --- | --- | --- |
| 1 | `flash_rows` | Exactly 10 leading flash rows, all with `play_frame=-1`. |
| 2 | `play_frames_order` | Non-flash rows are plays 0..2550, strictly in order. |
| 3 | `continuous_dev_no_cuts` | `dev_frame` increments by exactly 1 per row; no `cut` events. |
| 4 | `level` | Every row is `l01_escape`. |
| 5 | `finite_motion_rays` | All motion fields finite; a ray field is empty (= no hit within the cap) or finite. |
| 6 | `route_bytes_identical` | `--route` and `--other-route` are byte-identical. |
| 7 | `sector_transitions` | Sector 15 -> 4 at play 1769 -> 3 at play 1972, and no other changes. |
| 8 | `landmark_displacement` | > 20 m horizontal displacement between play 0 and play 1342. |
| 9 | `doorway_widths_1769` | At play 1769 both `ray_left` and `ray_right` are finite > 0 (doorway widths). |
| 10 | `push_forward_held` | Marker `seg:push` at play 1900; `state & 1` on every play 1900..2299. |
| 11 | `push_travel_then_stop` | > 5 m horizontal travel from play 1900 to 2125, then < 2 cm drift over 2125..2299. |
| 12 | `push_wall_ray` | Over 2125..2299: `ray_fwd` in [0.30, 0.40] m, < 2 cm horizontal drift, and `actor_z + ray_fwd * actor_dir_z` within 2 cm of the wall plane z = -128.31. |
| 13 | `retreat` | Marker `seg:retreat` at play 2340; `state & 2` on every play 2340..2469; > 3 m horizontal distance between play 2340 and play 2500. |

## Limitations

- The six rays are cast horizontally at actor origin + 0.9 m in y plus up/down
  (`ogsr_engine/xrGame/ImmersionReplay.cpp:706-709`); an empty ray field means no
  static hit within the cap, not a zero distance.
- The validator reads the recorded route CSV. It is evidence about the recorded
  motion and rays, not physics contact callbacks.
- The real engine log for the pilot run records the 10 `flash` frames and all
  `seg:*` markers, matching the CSV state/marker transitions.
