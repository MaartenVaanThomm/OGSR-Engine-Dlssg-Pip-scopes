# N7 M3 sun-control checker

**Author: MAI Code 2 (GitHub Copilot)**

`sun_control.py` is a CPU-only checker for the six play-250 native sun maps.
Each root must contain `f250/` and exactly the 24 named sun files: `raw`,
`issued`, `trees` and `models` for `pip` and `main`, cascades 0, 1 and 2.
Unrelated files are ignored. Roots, `f250`, and all checked files must be
real local paths, not links or aliases. Raw maps use the frozen
2048/2048/1024 edges and tight little-endian D24 uint32 words with a zero
high byte.

```powershell
py -3.11 -B tools/renderer_research/level_lighting/sun_control.py `
  --baseline <dumpRoot> --dump <candidateRoot> --output report.json
```

Without `--expect`, exit 0 and status `unchanged` require exact receipt and
depth equality. Any change exits 1 with status `failed`; the report still
contains changed pixel counts for every map and in `changed`.

Use one control selector to require a known negative:

```text
--expect static:pip:0:30
--expect tree:main:1:100
--expect model:main:0:1000
--expect matrix:pip:2:0
```

Static, tree and model selectors require one exact omitted receipt: an opaque
alternate static, a Branch tree batch, or a skinned model respectively. All
surviving receipts are byte-identical. The target depth may only become
deeper (including clear) and must have no nearer code. Clear transitions are
reported as `changed_clear` but are not required. `matrix` uses ordinal zero
only as an unused whole-slice selector, requires exact receipt identity and at
least one static receipt at any ordinal, changed depth with both directions,
and changed interior samples equal to the baseline pixel 16 texels to the
left.

The checker bounds and parses all three M2 binary receipt formats, rejects
truncated or malformed records, duplicate/out-of-order ordinals, foreign or
lost records, and requires a dense merged baseline sequence with at most
65536 combined records per map. Every baseline map must also contain a caster
and a nonclear depth pixel. It intentionally does not repeat all M2 metadata
checks.

Exit codes are 0 for a clean equality or detected expected control, 1 for any
data or control failure, and 2 for usage errors such as a malformed
`--expect`. JSON is written for exits 0 and 1.
