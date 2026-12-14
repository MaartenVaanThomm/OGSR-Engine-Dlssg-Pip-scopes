# N7 M1 animated surface calibration gate

**GLM 5.3 Flash (Z.ai, T3 Code) · 14 December 2026**

Offline CPU-only verifier for the sampled animated surface stream
(`LEVELMODEL`/`LEVELMODELGEOM`) of the frozen N7 M1 animated surface gate
(branch `dx12-native-level`, brief ancestor `fb7b5519b`; the frozen contract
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

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_models.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. `--pip` is optional; every
`--pip` play must be a `--frames` play. Native dimensions are 1..16384 per axis
with at most 33554432 pixels. The default calibration runs before the animated
alpha checks: identity and exactness are the acceptance gate, and the
animated-pixel rules only interpret calibrated pairs. Other tools (`inputs`,
`direct`, `deferred.py --weather`, `gloss.py`, `materials.py`) run alongside
independently; nothing here relaxes them.

## Log rows

One decorated log carries, per view in order: the `LEVELIVE view` row (frozen
27-token grammar, `materials.py` property), exactly one `LEVELBRDF` row for
every sampled view, then the view's `LEVELMODEL` rows grouped rigid, skin,
hands in that order before the next view. `LEVELMODELGEOM` rows may appear
anywhere from preplay onward. Counts are canonical decimal, hashes lowercase
16-hex, float words lowercase 8-hex; any `error` row on `LEVELBRDF`,
`LEVELMODEL` or `LEVELMODELGEOM` fails the run.

| Row | Fields |
| --- | --- |
| `LEVELIVE view` | frozen 27-token grammar (see `materials.py`); sampled views must appear as the ordered `--frames` list with `pip` before `main` |
| `LEVELBRDF` | `dev view` + 8 lowercase hex8 words; exactly one per sampled view, before that view's model rows (word semantics stay `direct.py` property) |
| `LEVELMODELGEOM` | `hash16 rows repaired nonfinite`, all decimal counters unsigned |
| `LEVELMODEL` | `dev main\|pip rigid\|skin\|hands ordinal mode geomHash16` + 9 float-bit words (material, scale, parallax, positive XYZ, negative XYZ) + 6 texture hashes; absent images `0000000000000000` |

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
`no_hands_witness`.

## Report

`status`, `failures`, `warnings`, `parity_claimed: false`, per-view evidence
(receipt identity with sizes and SHA-256, per-kind receipt draw counts and
model row counts, mode histograms, distinct geometry/texture hashes, animated
pixel counts, unresolved/mismatch counters, outside-mismatch counters,
visible-mode counts, display-change counts), per-run totals (animated and
changed pixels, witnesses, declaration accounting, distinct hashes) plus the
enforced `limits` and a bounded sorted sample of the distinct hashes.

## Limits

The byte agreement proves the logged bindings and the pair calibration, not
image correctness: no texture decoding, no UV sampling check, no lighting
correctness claim, no per-light behaviour and no source parity. Receipt
palettes are bounds-checked only (finite words, counts); `LEVELBRDF` word
semantics stay `direct.py` property; `LEVELLIGHT`/`LEVELLIGHTDATA`,
`LEVELGBMAT`/`LEVELGBGLOSS` and the `LEVELTEX` inventory belong to the other
validators. The report states `parity_claimed: false`.
