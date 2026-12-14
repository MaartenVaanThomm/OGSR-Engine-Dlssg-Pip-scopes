# N7 M1 deferred PN tessellation gate

**GLM 5.3 Flash (Z.ai, T3 Code) · 14 December 2026**

Offline CPU-only verifier for the sampled PN tessellation stream
(`LEVELMODELPN`) that `Mode::BumpPN` / `DetailPN` / `HudPN` (6/7/9) draws log
after the N7 M1 deferred model work (branch `dx12-native-level`; shader
ancestor `1a3f3a32d`, binding words `3236073f7`, patch PSO ancestor
`702083117`). Each run compares one post-PN deferred cutout pair against the
matched pre-PN textured cutout pair of the same frames. Python 3.11 standard
library + NumPy only: no image files, no texture decoding, no D3D/DXGI/Vulkan
calls, no engine APIs and no shader reimplementation. It reuses the frozen
`LEVELIVE` row grammar of `materials.py`, the `LEVELBRDF` row grammar of
`direct.py`, the `LEVELLIGHTDATA` chunk grammar of `inputs.py`, and the
root/plane/receipt helpers of `models.py`/`deferred.py` without editing them.
Test fixtures are generated in the system temporary directory, never in the
repository.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/pn.py `
  --log <post_pn.log> --control-log <pre_pn.log> `
  --dump <post-PN cutout live root> --control <pre-PN cutout live root> `
  --frames 80,250,251,800,1775 --pip 250,251 --size 2560x1440 --output report.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_pn.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. `--pip` is optional;
every `--pip` play must be a `--frames` play. Both logs and both live roots
are always required. Other gates run alongside independently; nothing here
relaxes them.

## Log rows

One decorated log carries, per view in order: the `LEVELIVE view` row (frozen
27-token grammar, `materials.py` property), exactly one `LEVELBRDF` row for
every sampled view, the view's `LEVELMODEL` rows grouped rigid, skin, hands
in that order, the view's `LEVELMODELCUT` rows, the view's `LEVELHANDS` row
(main only, before the lighting receipt) and the view's ordered
`LEVELLIGHTDATA` chunks. The post-PN log adds the view's `LEVELMODELPN` rows
after its `LEVELMODELCUT` rows. `LEVELMODELGEOM` rows are accepted anywhere
but not accounted here. Any `error` row on a tracked marker fails the run.

| Row | Fields |
| --- | --- |
| `LEVELIVE view` | frozen 27-token grammar (see `materials.py`); sampled views must appear as the ordered `--frames` list with `pip` before `main` |
| `LEVELBRDF` | `dev view` + 8 lowercase hex8 words; exactly one per sampled view (word semantics stay `direct.py` property) |
| `LEVELMODELGEOM` | accepted, not accounted: declaration caps and use-before-declaration stay `models.py` property |
| `LEVELMODEL` | `dev view rigid|skin|hands ordinal mode geomHash16` + 9 float words + 6 texture hashes; dense ordinals per kind, kind groups in order, hands main only (row semantics stay `models.py` property) |
| `LEVELMODELCUT` | `dev view rigid|skin ordinal threshold8` (see `models.py`) |
| `LEVELHANDS` | `dev main selected history digest16 keyDigest16` + 16 float words; one per sampled main view, all header tokens validated |
| `LEVELLIGHTDATA` | `dev view wordOffset` + 1..16 lowercase hex8 words; dense offsets 0, 16, 32, ... building the 58 + 16 * count receipt, sampled views only |
| `LEVELMODELPN` | `dev view rigid|skin|hands ordinal lod8 factor8` + 16 float words; sampled views only, after the view's cut rows, rigid then skin then hands order, ordinals increasing within a kind, rejected in the control log (`pn_in_control`) |

## Cross-log identity

The sampled view headers (all fields), `LEVELBRDF` rows, `LEVELMODEL` rows
per kind, `LEVELMODELCUT` rows, `LEVELHANDS` rows and `LEVELLIGHTDATA` word
streams must be identical between the post-PN log and the pre-PN control log
(`control_view_header`, `control_brdf`, `control_model_rows`,
`control_cut_rows`, `control_hands_row`, `control_light_words`). Both logs
must sample exactly the `--frames` plays with `pip` before `main`
(`pair_view_sequence`).

## PN row physics

Every `LEVELMODELPN` row corresponds 1:1 and in order to a Mode 6/7/9
`LEVELMODEL` row of the same dev, view, kind and ordinal
(`pn_correspondence`, `pn_none`). Each row must carry finite float32 words
(`pn_nonfinite`), a lod within [0.09, 1] (`pn_lod_range`), the float32 factor
equation `clamp(ceil(lod^5 * 8), 1, 7)` evaluated in binary32 like
`level_model_surface::tessFactor` (`pn_factor`), and a perspective projection
with `[0] > 0`, `[5] > 0`, `[11] == 1`, `[14] < 0`, `[15] == 0`
(`pn_projection`). A rigid/skin row's 16 projection words must equal the
view's `LEVELLIGHTDATA` words 18:34 exactly (`pn_projection_mismatch`); a
hands row's projection applied to the zero-translation lighting view (receipt
words 2:18, translation row zeroed) must agree with the `LEVELHANDS` VP
within 1e-5 relative and 2e-6 absolute (`pn_hands_vp_mismatch`). Missing
receipt words or hands rows fail (`pn_light_missing`, `pn_hands_missing`).

## Pair checks

Byte-identical across the pair: `issued`, `trees`, `rigid`, `skin`,
`main.hands` receipts and, when present, `sky.raw`/`weather.raw`. The frame
and view folder inventories follow the exact `models.py` root grammar.

Every compared plane (`id.raw`, `depth.raw`, `albedo.raw`, `position.raw`,
`accum.raw`, `scene.raw`, `color.raw`) may change only where the prior or the
post id resolves to an actual PN draw of that view: tag `0x80000000` /
`0xc0000000` / `0xe0000000` plus a Mode 6/7/9 ordinal. Tagged ordinals
without a receipt draw are rejected in both planes
(`unresolved_animated_id`, `control_unresolved_animated_id`); per-kind model
row counts must equal the parsed receipt draw counts
(`model_count_mismatch`). Changes anywhere else fail
(`outside_mismatch_<plane>`).

Depth rules over the post plane: finite within [0, 1] (`depth_invalid`);
exactly the 1.0 word `3f800000` where the post id is background
(`depth_background`); at most 0.02 under a hands tag on main
(`depth_hands`); a newly uncovered non-PN pixel can not become nearer than
the pre-PN run (`depth_nearer`); a newly winning PN pixel can not become
farther (`depth_farther`).

Run evidence: PN pixels visible in the prior plane, PN pixels visible in the
post plane, an actual depth change and an actual scene change over the whole
run (`no_pn_prior_pixels`, `no_pn_new_pixels`, `no_depth_change`,
`no_scene_change`). The report carries per-view and total changed counts per
plane, the PN pixel counts and the receipt hashes.

## Verified run

`n7-pn3` against `n7-mc12` (2560x1440, frames 80,250,251,800,1775, pip
250,251) validates with 76 PN rows and matches the private oracle: id
changed 10508, depth 1026891, color 945054, scene 1018186, prior PN pixels
1019703, post PN pixels 1028806.

## Limits and upstream gates

This tool validates the logged PN rows, the cross-run identity of the sampled
stream, the pair calibration and the depth direction rules. It claims no
tessellation shader or raster parity: the PN HLSL itself is verified by the
engine-side compile and reflect tests (N7 M1 C), not here. Receipt grammar,
threshold pinning, geometry declaration caps, material codes and gloss bytes
stay with `models.py`; the lighting input stream decode stays with
`inputs.py`; BRDF word semantics stay with `direct.py`. A hands VP check with
1e-5/2e-6 tolerances is an approximate row identity, not an exactness proof;
the exact world projection equality is a word compare. No image files are
decoded and no textures are read.
