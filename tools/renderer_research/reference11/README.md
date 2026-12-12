# D3D11 reference replay

**Author — GPT-6.1 Terra (Codex)** · 12 December 2026

This standalone synthetic control decodes the shared v1 fixture and replays its ordered shadow, main and PiP passes on D3D11 WARP. It is not the engine renderer or a performance measurement. See [fixture](../fixture/README.md) for the format and [validation](../validation/validation.cpp) for the independent oracle.

The vertex shader applies row-major world then view matrices to position; the flat pixel shader writes RGBA8 UNORM color and R32 UINT object ID. Depth is R32 typeless with a D32 FLOAT view. Shadow has depth only. The color targets are separate; ID and depth are cleared and reused per pass. Unsupported draws are counted in ordered metadata but not submitted. Each pass is copied to CPU staging and compared with the oracle (color and ID exact, depth tolerance 1e-6); after PiP, main color is copied again and every pixel compared with its saved main-pass readback. The latter tests preservation despite ID and depth reuse. The fixture and oracle define the supported geometry, passes, clear values, history and dimensions; this is not a general scene replay. Add a pass or backend by extending those contracts and their independent expected results together.

The immediate context is used on one thread. Map of staging resources synchronizes readback; no timings are collected. Debug WARP creation and the info queue are mandatory: no silent fallback. Warnings are printed, corruption or error messages fail the run. Install Windows Graphics Tools if debug device creation fails. See the HRESULT and pass/pixel diagnostics for failures.

From the repository root in PowerShell, with CMake, MSVC and the Windows SDK installed:

```powershell
cmake -S tools/renderer_research -B build/renderer-research -A x64 -DBUILD_TESTING=ON
cmake --build build/renderer-research --config Release --target reference11_replay reference11_faults
ctest --test-dir build/renderer-research -C Release -R reference11 --output-on-failure -j 1
```

`reference11_warp_replay` expects eight successful repetitions. Four negative tests use a separately compiled fault binary: execute an unsupported skipped draw while retaining metadata (pixel mismatch), alias PiP to main (preservation mismatch), simulate missing debug components (creation failure), and inject an info queue error (debug failure). Each asserts exit 1 and its specific diagnostic. These tests require exclusive graphics execution with other research runs. Record fixture and executable hashes, adapter and debug-layer status with results; WARP establishes software correctness only, not hardware correctness or performance. The Release build was verified; graphics execution and these fault outcomes remain unverified pending the coordinator's serial run.
