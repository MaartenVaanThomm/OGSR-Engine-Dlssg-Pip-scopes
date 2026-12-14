# N7 M1 animated surface calibration gate

**GLM 5.3 Flash (Z.ai, T3 Code) · 14 December 2026; threshold correction by Muse Spark 1.3 (T3 Code harness)**

Offline CPU-only verifier for the sampled animated surface stream
(`LEVELMODEL`/`LEVELMODELGEOM`, plus `LEVELMODELCUT` in the cutout profile)
of the frozen N7 M1 animated surface gate (branch `dx12-native-level`; brief
ancestor `fb7b5519b`, cutout profile ancestor `b28915c6c`; the frozen contract
text is held outside the repository). Python 3.11 standard library + NumPy
only: no image files, no texture decoding, no D3D/DXGI/Vulkan calls and no
engine APIs. It reuses the frozen `LEVELIVE` row grammar of `materials.py`,
the `LEVELBRDF` row grammar of `direct.py`, the packed-word decoders of
`gbuffer.py` and the root/plane/receipt helpers of `deferred.py` without
editing them. Test fixtures are generated in the system temporary directory,
never in the repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/models.py `
  --log <native.log> --dump <textured animated live root> `
  --control <matched deferred neutral live root> `
  --frames 80,250,251,800,1775 --pip 250,251 --size 2560x1440 --output report.json

py -3.11 -B tools/renderer_research/level_lighting/models.py `
  --log <postcut.log> --control-log <prior_textured.log> --cutout `
  --dump <postcut live root> --control <prior textured uncut live root> `
  --frames 80,250,251,800,1775 --pip 250,251 --size 2560x1440 --output cutout.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_models.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. `--pip` is optional; every
`--pip` play must be a `--frames` play. `--control-log` is required with
`--cutout` and forbidden without it. Native dimensions are 1..16384 per axis
with at most 33554432 pixels. The default calibration runs before the animated
alpha checks: identity and exactness are the acceptance gate, and the
animated-pixel rules only interpret calibrated pairs. Other tools (`inputs`,
`direct`, `deferred.py --weather`, `gloss.py`, `materials.py`) run alongside
independently; nothing here relaxes them.

## Log rows

One decorated log carries, per view in order: the `LEVELIVE view` row (frozen
27-token grammar, `materials.py` property), exactly one `LEVELBRDF` row for
every sampled view, then the view's `LEVELMODEL` rows grouped rigid, skin,
hands in that order before the next view — with `--cutout`, that view's
`LEVELMODELCUT` rows follow its `LEVELMODEL` rows. `LEVELMODELGEOM` rows may
appear anywhere from preplay onward. Counts are canonical decimal, hashes
lowercase 16-hex, float words lowercase 8-hex; any `error` row on `LEVELBRDF`,
`LEVELMODEL`, `LEVELMODELGEOM` or `LEVELMODELCUT` fails the run.

| Row | Fields |
| --- | --- |
| `LEVELIVE view` | frozen 27-token grammar (see `materials.py`); sampled views must appear as the ordered `--frames` list with `pip` before `main` |
| `LEVELBRDF` | `dev view` + 8 lowercase hex8 words; exactly one per sampled view, before that view's model rows (word semantics stay `direct.py` property) |
| `LEVELMODELGEOM` | `hash16 rows repaired nonfinite`, all decimal counters unsigned |
| `LEVELMODEL` | `dev main\|pip rigid\|skin\|hands ordinal mode geomHash16` + 9 float-bit words (material, scale, parallax, positive XYZ, negative XYZ) + 6 texture hashes; absent images `0000000000000000` |
| `LEVELMODELCUT` | `dev pip\|main rigid\|skin ordinal threshold8`; cutout dump logs only — rejected in the default profile (`cut_row_in_default`) and in the control log (`cut_row_in_control`) |

Geometry declaration accounting: every `LEVELMODELGEOM` row counts against
the caps — equal hashes do not deduplicate declarations for the declaration
count, the row counters or the 256 MiB byte total. A hash may be re-declared
(level reload): the `rows` count must repeat, while `repaired`/`nonfinite`
may differ even when the sanitized output is identical; a re-declaration with
a different `rows` count fails. A binding's declaration must precede its use
in the log — a `LEVELMODEL` row whose geometry hash has no prior declaration
fails even if a declaration appears later. Caps, tracked with O(1) bounded
counters: at most 4096 declarations and 256 MiB cumulative at 32 B/row, with
1..1048576 rows per declaration and `0 <= nonfinite <= repaired <= rows`.
Declarations hold the FULL replica rows; the receipt's `vertices` field is
the LOD subset and must stay at or below the declared rows of the binding's
geometry. Identical row counts across distinct hashes are allowed.

Sampled `LEVELMODEL` groups: dense ordinals from 0 within each kind, no
duplicates, no extras, kind groups in rigid, skin, hands order (no
regression), hands rows on main only. The per-kind row counts must equal the
parsed receipt draw counts, including draws with no visible pixels.

`LEVELMODELCUT` rows (cutout dump logs) follow the producer grammar exactly:
`dev`/`ordinal` canonical decimal, `pip|main`, kind `rigid|skin` (Aref cannot
appear on hands, so the grammar has no hands kind), `threshold8` the IEEE
float32 bit pattern of the harvested alpha-test threshold. They must sit
inside their view block after that view's `LEVELMODEL` rows (a `LEVELMODEL`
row after a cut row, or a cut row before any model row, fails), be bound to
the current sampled view, and appear on sampled plays only. The threshold
word is pinned: it must be the float32 bit pattern of 0.78431
(`3f48c88a`, from the live `ps_r_alphatest_threshold` in `profile-taa.ltx`;
`cut_threshold` otherwise). The nearby 200/255 word `3f48c8c9` is rejected.
The cut rows of a sampled view must be exactly
that view's Mode::Aref `LEVELMODEL` rows — same (kind, ordinal) pairs, dense
in the original rigid then skin order (`cut_correspondence` otherwise), so
every cut row is tightly bound to one recorded mode-2 source identity and no
row exists for any other mode.

## Per-binding rules

One `level_model_surface::validateBinding` per row against its receipt draw:
known mode with the exact hands pairing (hands rows carry only Hud/HudPN
modes 8, 9; rigid/skin never do), material finite in [0, 4/3], all six
hemisphere weights finite >= 0, scale finite > 0 on DetailClassic/DetailPN
and exactly 0 elsewhere, parallax finite in [0, 0.5] on
Classic/DetailClassic and exactly 0 elsewhere, a known nonzero geometry hash
whose declared rows cover the draw's vertices, and exactly the first
`stageCount(mode)` texture slots nonzero (Flat/Aref 1, Bump/BumpPN/Hud/HudPN
2, Classic 3, DetailPN 5, DetailClassic 6) with the rest zero. Image hashes
are evidence only: no image files are read and no decoding or source parity
is claimed.

## Receipts

Byte-identical across the pair and parsed exactly: `.rigid` fixed 46
little-endian uint32 words per draw (ordinal, object, lifetime, modelLo/Hi,
child, bone, meshLo/Hi, first, count, vertices, history, generation,
world[16], previous[16]); `.skin` and main `.hands` 47 + 24 * boneCount
words per draw in the `level_skin.h` layout (ordinal .. generation, world[16],
previous[16], palette and previous palette as float bits). Checks: exact
size (no truncation, no partial palette), dense 0-based ordinals, field
bounds (vertices 1..65536, influences 1..4, bones 1..128, triangle-list
counts, history 0/1) and finite float words. `.issued`/`.trees` stay opaque
byte-identical receipts.

## Roots

Both roots hold exactly the `f<play>` folders for `--frames` (no more, no
less, no symlinked entries); each sampled folder holds exactly the deferred
file set (`id`, `depth`, `color`, `issued`, `trees`, `rigid`, `skin`,
`position`, `albedo`, `accum`, `scene`, `main.hands` on main only) plus, when
present, `sky.raw`/`weather.raw` on every view of both roots. Byte-identical
across the pair: `issued`, `trees`, `rigid`, `skin`, `main.hands`, `id.raw`,
`depth.raw` and, when present, `sky.raw`/`weather.raw`.

## Animated pixels and calibration

Animated pixels are the pixels carrying a rigid/skin/hands id tag
(`0x80000000` / `0xc0000000` / `0xe0000000`, hands main only) whose ordinal
resolves to an actual receipt draw of that view; the id plane is byte-identical
across the pair, so the tags are trustworthy on both sides. Every animated id
ordinal reference must resolve. The compared planes `albedo.raw`,
`position.raw`, `accum.raw`, `scene.raw` and `color.raw` must stay exactly
equal (every byte) outside the animated pixels — any change at a static or
background pixel fails, including alpha-only differences. Inside animated
pixels the planes may differ; over the run the animation must be visible:
at least one animated pixel changes albedo RGB, at least one animated pixel
changes display RGB, and each of rigid, skin and hands needs at least one
visible pixel as its witness. Material evidence per animated pixel: the
position alpha material code (widen the half to float32, bits 21..24 plus
the sign bit as bit 4) must equal `trunc(float32(material) * 23.25) & 31` of
the pixel's binding, and Flat/Aref animated pixels carry gloss byte 2 in the
albedo alpha; other modes' alphas are counted, not gated.

Failure codes: `dir_missing`, `dir_not_regular`, `frame_dir_missing`,
`control_frame_missing`, `extra_frame`, `control_extra_frame`, `missing_file`,
`extra_file`, `symlink_raw`, `raw_stat_error`, `raw_size_mismatch`,
`raw_oversize`, `raw_read_error`, `path_outside_dir`, `receipt_oversize`,
`receipt_byte_mismatch`, `receipt_truncated`, `receipt_ordinal`,
`receipt_bounds`, `receipt_nonfinite`, `pair_byte_mismatch`,
`outside_mismatch_albedo`, `outside_mismatch_position`,
`outside_mismatch_accum`, `outside_mismatch_scene`, `outside_mismatch_color`,
`log_unreadable`, `line_oversize`, `line_malformed`, `marker_error`,
`view_duplicate`, `view_order`, `pair_view_sequence`, `row_out_of_order`,
`brdf_key_mismatch`, `brdf_unsampled`, `brdf_duplicate`, `brdf_missing`,
`model_key_mismatch`, `model_unsampled`, `model_before_brdf`,
`model_hands_in_pip`, `model_kind_order`, `model_ordinal`,
`model_geom_unknown`, `model_oversize`, `model_count_mismatch`, `model_mode`,
`model_kind_mode`, `model_material`, `model_hemisphere`, `model_scale`,
`model_parallax`, `model_geom_rows`, `model_slots`, `geom_rows_range`,
`geom_counts_order`, `geom_conflict`, `geom_declarations_exceeded`,
`geom_budget`, `size_mismatch`, `unresolved_animated_id`, `hands_tag_in_pip`,
`material_code_mismatch`, `flat_gloss_byte`, `no_animated_change`,
`no_display_change`, `no_rigid_witness`, `no_skin_witness`,
`no_hands_witness`, `cut_row_in_default`, `cut_row_in_control`,
`cut_key_mismatch`, `cut_unsampled`, `cut_before_model`, `model_after_cut`,
`cut_threshold`, `cut_correspondence`, `cut_oversize`,
`control_view_sequence`, `control_view_mismatch`, `control_model_rows`,
`control_unresolved_animated_id`, `control_hands_tag_in_pip`,
`cut_foreign_pixel`, `retained_depth_change`, `cut_depth_shallower`,
`cut_depth_invalid`, `cut_background_depth`, `no_cutout_change`.

## Cutout profile (`--cutout --control-log`)

`--cutout` validates the deferred alpha-test run instead. `--dump` is the
postcut root, `--control` the prior textured uncut root of the same frames
and `--control-log` that prior run's log; `--control-log` is required with
`--cutout` and forbidden without it (exit code 2). There is no tolerance and
no fabricated control input anywhere in this profile.

Cross-log pairing: the control log is parsed under the same rules (any
failure invalidates the run, including `LEVELMODELCUT` rows, which cannot
exist in a log recorded before the cut). Every sampled `LEVELIVE` header of
the dump log needs its control counterpart with the same dev, play and view
in the same order (`control_view_sequence`, `control_view_mismatch`), and
every sampled `LEVELMODEL` group must be byte-identical to its counterpart
(`control_model_rows`) — the bindings and geometry identities are unchanged
by the cut. `LEVELBRDF`/`LEVELMODELGEOM`/`LEVELIVE` payloads are not
cross-pinned: live state may differ between the two captures.

Receipts stay untouched by the cut: `issued`, `trees`, `rigid`, `skin`,
`main.hands` remain byte-identical across the pair and are parsed exactly as
in the default profile, from both roots.

Id/depth legality: the postcut id plane may leave its prior value only where
the prior id resolves to a rigid/skin receipt draw whose recorded binding
mode is 2 (`cut_foreign_pixel` otherwise; hands can never qualify). Pixels
that keep their id keep bit-exact hardware depth (`retained_depth_change`).
At changed pixels the new depth must be finite within [0, 1]
(`cut_depth_invalid`), never shallower than the prior depth
(`cut_depth_shallower`), and exactly the bit pattern of 1.0 wherever the new
id is background (`cut_background_depth`). Every id on both planes must
resolve to an actual receipt draw (`unresolved_animated_id` /
`control_unresolved_animated_id`, `hands_tag_in_pip` /
`control_hands_tag_in_pip`).

Changed-only-from-Aref exactness: `albedo.raw`, `position.raw`, `accum.raw`,
`scene.raw` and `color.raw` must stay byte-equal to the prior run at every
pixel that did not change id — including static, sky and background pixels —
and `sky.raw`/`weather.raw` stay byte-identical across the pair. The run must
actually cut: at least one id pixel changes over the run
(`no_cutout_change`). The report carries per-view changed-pixel counts, new
id classes of the changed pixels (background/static/rigid/skin/hands) and
the albedo/display change counts over the changed pixels.

Opaque alpha evidence stays strict on the postcut planes: every surviving
and newly revealed animated pixel (all three kinds, resolved against the
receipts) must carry its binding's material code in the position alpha and
Flat/Aref pixels gloss byte 2, so revealed animated ids are validated like
any other pixel. The default profile's run gates (changed albedo RGB, changed
display, per-kind witnesses) belong to the prior textured run and are not
re-run here.

## Report

`status`, `failures`, `warnings`, `parity_claimed: false`, `ancestor` of the
base brief, `cutout_ancestor` of the cutout profile brief, `mode`
(`dump_against_matched_neutral_control`, or
`cutout_against_prior_textured_control` with `--cutout`, which also records
`control_log` in `inputs`), per-view evidence
(receipt identity with sizes and SHA-256, per-kind receipt draw counts and
model row counts, mode histograms, distinct geometry/texture hashes, animated
pixel counts, unresolved/mismatch counters, outside-mismatch counters,
visible-mode counts, display-change counts, and with `--cutout` the
changed-pixel counts, new id classes, depth-rule counters and
`control_`-prefixed prior-plane counters), per-run totals (animated and
changed pixels, witnesses, cut pixels, declaration accounting, distinct
hashes) plus the enforced `limits` and a bounded sorted sample of the
distinct hashes.

## Limits

The byte agreement proves the logged bindings and the pair calibration, not
image correctness: no texture decoding, no UV sampling check, no lighting
correctness claim, no per-light behaviour and no source parity. Receipt
palettes are bounds-checked only (finite words, counts); `LEVELBRDF` word
semantics stay `direct.py` property; `LEVELLIGHT`/`LEVELLIGHTDATA`,
`LEVELGBMAT`/`LEVELGBGLOSS` and the `LEVELTEX` inventory belong to the other
validators. The cutout profile proves the logged threshold word against its
pinned value and the depth/id/alpha-test response of the postcut capture; it
does not re-derive the alphaRef from any texture and does not validate the
prior run's own gates — its byte identity to the postcut receipts and logs is
the acceptance. The report states `parity_claimed: false`.
