# 2F draw coverage

**Author — Claude Sonnet 5.6**

Maps every `R4PASS` scope of an R4 control run onto the draws a native run issued, both ways. Python standard library only.

```text
python -B tools/renderer_research/coverage/coverage.py --r4 <r4 game.log> --run <native run dir> [--plays 5,...] [--table]
python -B -m unittest discover -s tools/renderer_research/coverage
```

The R4 log needs `-r4_pass_inventory`, `-r4_attach_dump_frames`, `-level_materials -level_surface -level_foliage` (for `LEVELISSUE` and `LEVELTREEISSUE`). The native directory holds `game.log` and `l/f<play>` from a `-level_fx -level_grade_present` run of the same route.

| `map.json` section | Rule |
|---|---|
| `counts` | R4 draws equal native draws exactly |
| `passes` | A fullscreen R4 pass needs its native output dumps, not blank |
| `nonzero` | Counts cannot match by construction; presence only, reason stated. Not proof that no draw is missing |
| `exclusions` | Named, with the reason |
| `zero` | Scopes with no draws on the route; a draw, or the scope vanishing, fails |
| `receipts_*` | Every non-image file in a sample directory needs an entry |

Any `R5HISTFAULT` row fails the run.

Frozen OGSR route (both control arguments are required; without `--control-dump` the posed streams fail):

```text
coverage.py --r4 <p2-r4 game.log> --run D:/m2r/<run> --control D:/m2r/ff5/game.log --control-dump D:/m2r/ff5/l
```

Frozen GA route:

```text
coverage.py --r4 D:/m2r/gg1/game.log --run D:/m2r/<run> --plays 80,250,251,800,1775 --overlay map_ga.json --control D:/m2r/gg3/game.log --control-dump D:/m2r/gg3/l
```

`-level_flare_omit` suppresses the native sun gradient draw: the checker must report it and `main.pre_pp.raw` must differ from the normal run.

## Views, identity and overlays

The `main` and `pip` views are reconciled separately. Ordered identity (static, trees, rigid, skin, hands) is compared with the `*ISSUE` rows of `--control` (default: the `--r4` log); an R4 control for them needs `-level_live_control -level_opaque_control` and the matching stream switches. `--no-identity` skips it and is never a full pass.

`--overlay map_ga.json` states, for the GA scope route, the two main-view R4 draws the native path does not issue (scope lens surface and reticle distortion element) and one legitimately blank output. The counts must differ by exactly the stated number.

Where a rigid, skin or hands digest differs, `--control-dump <control l/>` compares pose-free draw identities: every control draw must be issued natively, in order. Such plays print `NOTE`. Native runs need `-pbt`, or the post-pass output files are not written.
