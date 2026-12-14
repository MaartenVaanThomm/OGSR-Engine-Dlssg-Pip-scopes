# N7 M1 direct-lighting regression gate

**Muse Code (Muse Spark, T3 Code) · 14 December 2026**

Offline CPU-only replay of the deferred direct-lighting accumulation for the
frozen [N7 M1 contract](../../../../ogsr_engine/Include/level_lighting.h)
(branch `dx12-native-level` ancestor `214816fd4`; the private
`n7-direct71.py` / `n7-direct-oracle.py` / `n7-direct-compare.py` are held
outside the repository). Python 3.11 standard library + NumPy: no D3D/DXGI/
Vulkan calls and no engine APIs. It complements `inputs.py`, which owns the
lighting log rows (reused here for the receipt decode, validation and
FNV-1a64 digest), and `deferred.py`, which owns the deferred planes; this
tool owns the per-pixel direct replay and reads both. Test fixtures are
generated in the system temporary directory, never in the repository.

Direct-light model after GPT-6.3 Astra (Codex) `n7_direct71.py`
(`light`/`model`, including the GGX PI cancellation), generalized to the
logged response and sun: the prediction uses the ACTUAL `LEVELBRDF`
response.xyzw and sun RGB words, never hardcoded constants.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/direct.py `
  --log <native.log> --dump <native-deferred-live-root> `
  --frames 80,250,251 --pip 250,251 --size 2560x1440 --output report.json

py -3.11 -B -m unittest discover -s tools/renderer_research/level_lighting -p "test_direct.py"
```

Exit code `0` valid, `1` invalid, `2` bad arguments. The JSON report is
written for every analysed pair. `--pip` is optional; when absent, no `pip`
views are expected. Pip precedes main within a play, mirroring
`deferred.py` and the `inputs.py` pip-pending rule. Native dimensions are
1..16384 per axis with at most 33554432 pixels.

## Rows

One `LEVELLIGHT` summary follows every accepted `LEVELIVE view`; sampled
plays also carry the receipt as ordered `LEVELLIGHTDATA` chunks (exactly
`58 + 16 × count` little-endian u32 words, 16 words per chunk with only the
last chunk shorter). Each sampled view closes with exactly one `LEVELBRDF`
row carrying 8 lowercase hex8 words: response.xyzw then sun RGB + zero w.
Counts are canonical decimal uint32, digests lowercase 16-hex FNV-1a64.

| Row | Fields |
| --- | --- |
| `LEVELIVE view` | `dev play main\|pip sector generation width height draws digest16 16×hex8 VP` |
| `LEVELLIGHT` | `dev main\|pip point spot shadowed digest16` |
| `LEVELLIGHTDATA` | `dev main\|pip wordOffset 1..16×8hex` |
| `LEVELBRDF` | `dev main\|pip 8×8hex response then sun` |

`LEVELBRDF` validates fail-closed through an independent port of the frozen
`validateDirect`: sampled views must carry an active record (all-zero is
rejected as inactive); active requires finite words, response x, y, w in
`[0, 1]`, response z in `[0, 10]`, sun xyz finite nonnegative and sun w
exactly 0.

## Checks

- **Grammar**: canonical decimals, lowercase hex, exact token counts, 1..16
  data words, row length cap. Explicit `error` rows fail.
- **Placement**: sampled `(play, view)` rows appear in exactly the expected
  order, each once; one `LEVELLIGHT` summary per sampled view, contiguous
  `LEVELLIGHTDATA` chunks from offset 0, then exactly one `LEVELBRDF`
  before the next view. Summaries exist on unsampled views too and are
  accepted; data or BRDF rows outside a sampled view fail.
- **Receipt**: FNV-1a64 over the word bytes equals the summary digest;
  point/spot/shadowed counts equal the decoded group counts and the receipt
  count; the receipt passes the `inputs.py` validator (affine view,
  perspective projection, unit active sun direction, per-light kind/shadow/
  lod/range/`invRange2` formula, ordered groups).
- **Dump**: exact `f<play>` folder set; per sampled view exactly the four
  tight planes `id`/`position`/`albedo`/`accum` at `pixels × 4/8/4/8`
  bytes; regular non-link files resolving inside their folder; `LEVELIVE`
  dimensions equal `--size`.
- **Replay**: at the sampled foreground pixels (union of
  `flatnonzero(id)[::67]` and `flatnonzero(id >= 0x80000000)[::31]`) the
  float64 sun-plus-local BRDF replay — view-space P from the actual width
  and height, half-decoded g-buffer, GGX/Burley with the logged response,
  flora SSS with the logged sun, point/spot/OmniFace gates — is compared
  per channel against the `accum` RGB as logged, unrounded, with no
  tolerance tuning. Finite values everywhere, `accum` alpha exactly 0, and
  the maximum absolute channel difference must stay at or below 0.001.
- **Coverage**: at least one foreground pixel across the run.

Failure codes: `log_unreadable`, `line_oversize`, `line_malformed`,
`marker_error`, `summary_key_mismatch`, `light_duplicate`,
`data_before_summary`, `data_out_of_order`, `data_key_mismatch`,
`data_offset`, `data_oversize`, `light_count_exceeds_limit`,
`unexpected_data`, `unexpected_brdf`, `brdf_duplicate`,
`brdf_key_mismatch`, `brdf_out_of_order`, `sampled_order`, `missing_light`,
`missing_data`, `digest_mismatch`, `light_count_mismatch`,
`receipt_invalid`, `brdf_missing`, `direct_inactive`, `direct_invalid`,
`dir_missing`, `dir_not_regular`, `frame_dir_missing`, `extra_frame`,
`missing_file`, `symlink_raw`, `raw_stat_error`, `raw_size_mismatch`,
`raw_read_error`, `path_outside_dir`, `view_size_mismatch`,
`nonfinite_position`, `nonfinite_accum`, `accum_alpha_nonzero`,
`nonfinite_predicted`, `direct_mismatch`, `no_foreground`.

## Report

`status`, `failures`, `warnings`, per-view `samples`, `foreground`,
`over_001`/`over_01` counts, `max_abs`, first failure (flat index, x, y,
diff, actual and predicted RGB), byte sizes, and run `totals` with the
aggregate counts and maximum. All floats are rounded for display only; the
0.001 comparison always runs on the original unrounded prediction.

## Limits

Replays only the direct-lighting accumulation from the logged receipt and
`LEVELBRDF` response/sun; ambient, fog resolve, display transfer and the
receipts of the other gates are out of scope. Matching accumulation proves
no per-light shadowing, submitted counts or R4 image parity, and the report
states `parity_claimed: false`.
