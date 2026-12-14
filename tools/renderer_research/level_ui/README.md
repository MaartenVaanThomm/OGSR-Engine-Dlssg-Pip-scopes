# Offline `-level_ui` capture verifier (N6 M4 worker E)

Author: Mistral Vibe (mistral-large-4-0-1, T3 Code).

Strictly offline validator for the opt-in `-level_ui` diagnostic captures. Python 3.11
standard library plus numpy only: no graphics API, no vendor SDK, no engine build, no
game, GPU or device. Reads one engine log and one `-level_ui_dir` dump root; holds no
captured data and no private paths.

## Files

| File | Role |
| --- | --- |
| `level_ui.py` | Logic and CLI. |
| `test_level_ui.py` | Synthetic unit tests: positives (valid foreground after shadow, movie first in menu, same-frame either order of `LEVELIVE present` vs `LEVELUI`) and negatives (rehashed wrong order, wrong-alpha mutation, orphan/missing/mismatched refs, error rows, inventory drift), all generated in memory. |
| `README.md` | This file. |

## Log rows

Written by the H tap after each verified collected frame, single spaces, canonical
unsigned decimals, lowercase 16 hex digests, bools 0/1:

```
LEVELUI <dev> <game|menu> <width> <height> <draws> <digest16> <issued> <issuedDigest16> <sample>
LEVELUIREF <dev> <issued> <issuedDigest16>
LEVELUI error <token> ...        (always fails the run)
```

Rows may appear bare or behind the engine log's anchored decoration
(`[dd.mm.yy hh:mm:ss.mmm] [tid] `), which is stripped before parsing. `LEVELIVE present
<dev>` rows are world evidence only; every other log line is noise. A `LEVELUIREF` row
must immediately follow its sampled `LEVELUI` row within the filtered marker rows, and
the order of `LEVELIVE present` relative to `LEVELUI` within the same frame may be
either way. `--frames` is the sampled list only: the log may hold many other non-sampled
`LEVELUI` rows, and all of them are validated (grammar, strict increasing unique positive
u32 devs, bounds, `draws == issued <= 4096`). The `--frames` list must be exactly the rows
with `sample=1`, and `issued`/`issuedDigest16` must match between a sample's two rows.
Every game row needs a `LEVELIVE present` for the same device frame (a previous frame is
not accepted), and a `LEVELIVE present` must not coexist with a menu row for that dev;
menu frames carry no world.

## Dump layout

The `-level_ui_dir` root holds one `d<dev>` directory per selected frame containing only
`draws.bin`, `before.raw`, `after.raw` and, for samples, `reference.raw`, plus a common
`images/` subdirectory with one `<hash16>.rgba` per distinct image hash used in samples.
`draws.bin` is the B receipt: LE words, one record per draw with a 14-word header
(ordinal, role, shadow, clip l t r b, name FNV64 lo hi, image width height, image hash
lo hi, vertex count) followed by 5 bit-exact words per vertex (x, y, color, u, v).
Roles are explicit: 1 Artwork, 2 Glyph, 3 Inverse, 4 Reticle, 5 Movie, 6 TintedGlyph
(stock `dxFontRender` with `ps=stub_default`, i.e. texture times tint). TintedGlyph is a
font role, never ordinary Artwork; any role outside 1..6 is rejected.

## Invocation

```
cd tools/renderer_research/level_ui
py -3.11 -B -m unittest discover -s . -p "test_*.py"          # self-tests

py -3.11 -B level_ui.py --log run.log --dump <dump root> --frames 100,101 \
    --size 2560x1440 --output report.json [--require-menu]
```

Exit codes: 0 = all checks pass, 1 = at least one check failed, 2 = usage error (bad
arguments, or an input that cannot be loaded). The report JSON is deterministic.

## Checks

- `log.marker_grammar`, `log.no_error_rows`: strict grammar of the LEVELUI namespace,
  decoration handling, no `LEVELUI error` rows, no unknown/orphan markers.
- `log.frame_order`, `log.row_bounds`, `log.sample_list`: one LEVELUI row per collected
  frame, devs strictly increasing unique positive u32; every row within size/draw
  bounds with `draws == issued <= 4096`; `sample=1` exactly on the requested `--frames`
  list (non-sampled rows are expected and validated).
- `log.ref_pairing`: refs only on samples, consecutive within filtered rows, issued
  counts/digests matching, no duplicates/orphans.
- `log.size`: every row reports the requested `WxH`.
- `log.gameplay_world`: every game row tied to a same-device `LEVELIVE present` (either
  order within the frame); no `LEVELIVE present` coexists with a menu row; menu rows
  require no world.
- `dump.inventory`: exact directory/file set, missing/extra files fail; all reads are
  size-capped before decoding, total image reads capped at 512 MiB and cumulative
  before+after+reference reads at 2 GiB per invocation.
- `frame.<dev>.receipt`: receipt parses exactly (bounds, roles, shadow rules, clip
  clamps, vertex-count rules, finite xyuv), draw count matches the row, and the
  recomputed FNV-1a over the receipt bytes equals the row's `digest16` (an empty
  receipt digests to the FNV offset basis `cbf29ce484222325`). Font roles are
  Glyph/Inverse/TintedGlyph (2/3/6): each needs a multiple of 6 vertices and may carry a
  shadow. Content honesty: artwork in game frames (role 6 does not count as Artwork);
  every font shadow immediately followed by a matching same-role foreground (logical
  name hash and image hash equal, foreground vertices >= shadow) with at least one
  adjacent pair per frame, so swapped, cross-role or displaced pairs are rejected even
  in multi-pair frames while standalone foregrounds stay valid; movie first plus
  artwork and text in menu frames under `--require-menu`.
- `frame.<dev>.pixels` (samples): `before` and `after` alpha 255 on every pixel (the
  after check holds even if reference and after were mutated identically), menu
  `before` opaque black, `before != after`, `after == reference` byte exact;
  per-sample changed-pixel counts and SHA-256 of all artifacts are retained in the
  report.
- `dump.images`: every referenced `images/<hash16>.rgba` exists, is byte-exact
  `width*height*4` RGBA, and its FNV-1a64 (computed once per distinct hash) equals the
  draw's image hash.
- `log.honest_gameplay`: reticle in at least one sampled gameplay frame, a mandatory
  clipped draw in sampled gameplay, menu sample present under `--require-menu`.

Reordering and wrong-alpha mutations are caught independently of native/reference
agreement: the structural adjacent shadow/foreground and movie-first evidence is
required even when the log digest was recomputed over the wrong order, and the
full-alpha-255 `before`/`after` comparison separates an all-opaque capture from an
alpha mutation.

## Limitations

- The verifier reads the recorded log rows and dump artifacts; it is evidence about the
  captured UI stream, not a GPU pixel comparison. Actual blend correctness on real runs
  is the coordinator's independent CPU reconstruction, out of scope here.
- FNV-1a over large real images is pure Python and linear in bytes; it is acceptable per
  the task but is the slowest step on full-size captures.
- External logs and dumps are not committed.
