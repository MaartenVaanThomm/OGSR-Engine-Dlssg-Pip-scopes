# D3D11 timestamp queries

Author: GPT-6.1-Terra (OpenAI)

Standalone C++17 immediate-context collector and WARP debug validation. Configure this directory directly or add it as a CMake subdirectory. Build with VS 2022 x64 Release; install the Windows Graphics Tools optional feature for the required D3D11 debug layer.

```powershell
cmake -S tools/renderer_research/queries -B <build-dir> -G "Visual Studio 17 2022" -A x64
cmake --build <build-dir> --config Release
ctest --test-dir <build-dir> -C Release --output-on-failure
<build-dir>/Release/queries_warp.exe --output <sample.json>
python tools/renderer_research/timing/reconcile.py <sample.json>
```

Initialize once with a bounded capacity. On the immediate-context thread call `begin`, then all eight `mark` values in order, and poll later. `Ready` from `begin`/`mark` means accepted; `Ready` from `poll` returns a sample. A full ring returns `Dropped` and increments the counter. Never emit markers for a dropped view. `Pending` does not flush or wait. Disjoint and invalid results are reported separately; failed `GetData` returns its HRESULT and quarantines the slot because safe reuse is unknown. A marker-order mistake returns `Misuse`; the caller must still finish the recording in order. Initialization allocates all queries and slots; collection and polling allocate nothing. The caller must retain and serialize access to the immediate context and manage submission independently.

Each view has its own disjoint query and frequency. The harness tests overflow and repeated reuse separately from its single clean exported view. Its expected key and schema are specified independently of the sample. The gap reuses Gbuffer end and lights begin, avoiding extra timestamp queries. Uncovered intervals are not evidence of GPU idleness. The harness issues real offscreen clears, flushes and waits with a timeout, checks the debug info queue, and fails if timestamps are disjoint, invalid, or non-increasing. No graphics execution is needed to build.
