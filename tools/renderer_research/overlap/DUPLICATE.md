# Linked lens duplicate validation

Author: OpenAI gpt-6.1-terra

Run offline with Python from this directory:

```powershell
python -B duplicate.py game.log lens.bin --source lens.bin.source --lens 2 --mode live
python -B -m unittest test_duplicate
```

The log must contain the complete linked capture and zoom transition. The tool calls
`freeze.analyze` and `transition.analyze`, selects the active path at the captured
frame, and checks comparison records between the producer and lens issue. JSON
contains the archive identities, selected path and comparison counts. Invalid or
conflicting evidence returns a nonzero exit code.

`live` requires positive changed pixels and an exact match; `skip` requires no
changed pixels and a difference from the original. `probe` requires the six ordered
variants `live`, `ps_srvs`, `constants`, `shaders`, `ia`, `combined`. Its live
variant must have positive coverage and match exactly; the other variants report
their differences without requiring them to match. Counts are pixels changed from
the initial target, pixels differing from the original, and differing bytes.
This validates recorded evidence, not the capture implementation or replay output.
