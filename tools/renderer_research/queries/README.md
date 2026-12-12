# D3D11 timestamp queries

Author: GPT-6.1-Terra (OpenAI)

Standalone C++17 immediate-context collector and WARP debug validation. Configure this directory directly or add it as a CMake subdirectory. Build with VS 2022 x64 Release; install the Windows Graphics Tools optional feature for the required D3D11 debug layer.

```powershell
cmake -S tools/renderer_research/queries -B <build-dir> -G "Visual Studio 17 2022" -A x64
cmake --build <build-dir> --config Release
ctest --test-dir <build-dir> -C Release --output-on-failure -R queries_validation_cpu
ctest --test-dir <build-dir> -C Release --output-on-failure
<build-dir>/Release/queries_warp.exe --output <sample.json>
python tools/renderer_research/timing/reconcile.py <sample.json>
```

Initialize once with a bounded capacity. On the immediate-context thread call `beginFrame(first, second)` with an optional second key, then issue all eight `mark` values in order for each view. Keys must name the same frame and distinct valid views; invocation numbers are independent. `begin` remains the single-view shorthand. Poll with `pollFrame`; `poll` handles single-view samples and returns `Misuse` if it encounters a pair, without consuming it. Polling returns a sample only on `Ready`, and validates a nondecreasing shared timeline and common frequency.

A full ring returns `Dropped` and increments the counter. Never emit markers for a dropped frame. `cancelFrame` closes an active recording; subsequent polls drain its issued queries before the slot can be reused, without returning a sample. Poll even when only cancelled frames remain. `Pending` does not flush or wait. Disjoint and invalid results are reported separately without changing the output; failed `GetData` returns its HRESULT and quarantines the slot because safe reuse is unknown. A marker-order mistake returns `Misuse`; finish in order or cancel. Initialization allocates all queries and slots; collection and polling allocate nothing. The caller must retain and serialize access to the immediate context and manage submission independently.

Each frame uses one disjoint query. The noncopyable collector owns its query objects and slot state. The WARP harness tests paired overflow, cancellation, reuse and key preservation, and exports a clean pair with independently specified keys. The gap reuses Gbuffer end and lights begin, avoiding extra timestamp queries. Uncovered intervals are not evidence of GPU idleness. The harness issues real offscreen clears, flushes and waits with a timeout, checks the debug info queue, and fails if timestamps are disjoint, invalid, inverted, or have a zero-length named span. Equal timestamps at the root and inter-span boundaries are valid. No graphics execution is needed to build.

The CPU test exercises pure validation without graphics. When Python 3.10 or later is available at configure time, CTest also registers a serial WARP export/reconcile test; it creates a fresh temporary directory and independently checks both view keys and gap accounting. Without Python, the C++ targets and tests remain available. Both WARP tests require the debug layer and graphics execution.
