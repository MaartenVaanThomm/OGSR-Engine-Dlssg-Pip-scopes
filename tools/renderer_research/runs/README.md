# Standalone correctness run recorder

**Author — GPT-6.1 Terra (Codex)** · 12 December 2026

Run from PowerShell 7 after building the renderer research CMake project in Release. Use a new output directory outside the checkout; it must not already exist. The build layout is the multi-configuration layout documented in [renderer research](../../../docs/renderer/README.md).

```powershell
python -B tools/renderer_research/runs/run.py --build C:\path\to\build --output C:\path\to\new-run
python -B -m unittest discover -s tools/renderer_research/runs -p 'test_*.py' -v
```

The default is 32 repetitions of D3D11 WARP followed by D3D12 WARP, serially. `--hardware` adds D3D12 hardware last; `--repeat N` accepts 1–10000 and `--timeout N` sets seconds per process (default 300). The process exits nonzero on any failed run or output error. No game or GPU work is performed by the Python unit tests.

`manifest.json` version 1 records the Git revision and whether the checkout was dirty, fixture and executable SHA-256 hashes, exact command arrays, reported adapter and mode, debug status, repetition count, exit code, log filenames and individual and overall results. A timeout has a null exit code and preserves any captured output. Missing inputs and process errors are failures. Logs and manifest are created exclusively, and an existing output directory is refused. Keep all files together. Git status is sampled after the output directory is created, so place outputs outside the checkout to avoid counting them as untracked changes.

Validation follows `reference11/replay.cpp` and `native12/replay.cpp`: it requires their respective adapter/debug header, the correct success line, and the six expected frame/pass unsupported-material skips. D3D11 prints those six on every repetition; D3D12 prints them only on the first. Adapter mode is the program's reported mode, not independent hardware identification. Debug warnings are retained; reported errors and failures invalidate the run. The parser intentionally fails closed if output formats change. This runs the positive synthetic fixture only; CTest fault-injection coverage is separate. WARP establishes software correctness, not performance or hardware compatibility. This recorder does not run CTest, record drivers, prevent other GPU use, or verify binaries match the recorded source revision.

The stdout header, skips and success must occur in that exact order, with no extra lines. D3D11 has no observable repetition delimiter: the expected repeated sequence can be checked, but the parser cannot prove which iteration produced an identical skip. Stderr accepts only the replay's single-line D3D11 debug warnings or D3D12 severity 2 warnings; other diagnostics, including compiler output or multiline warnings, fail closed. D3D12 severities 0 and 1 and D3D11 debug errors fail even if the process exits successfully.
