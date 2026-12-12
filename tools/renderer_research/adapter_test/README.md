# R4 capture adapter WARP harness

Builds the actual `r4_capture.cpp` with the real capture header, query collector and copy accounting code. CMake copies the adapter into a build-tree mirror so its relative includes resolve to copied headers and stub engine headers; no production files are changed. This targets Windows x64, C++17 and the D3D11 debug layer. Install the Windows Graphics Tools optional feature for the debug layer.

From the repository root, using a VS 2022 developer environment:

```powershell
cmake -S tools/renderer_research/adapter_test -B build/adapter_test -A x64
cmake --build build/adapter_test --config Release
.\build\adapter_test\Release\adapter_test.exe
.\build\adapter_test\Release\adapter_test.exe --negative
.\build\adapter_test\Release\adapter_test.exe --window
.\build\adapter_test\Release\adapter_test.exe --interrupted
ctest --test-dir build/adapter_test -C Release --output-on-failure
```

The default run checks switch token boundaries, one paired PiP/main frame and one main-only frame, actual WARP depth copies between markers 2 and 3, marker queries, bounded polling, accounting and D3D11 debug errors. The negative run cancels an incomplete capture before the same successful sequence. The window run checks the window switch alone, ignored main frames before PiP, 256 paired frames with a harness-only flush and bounded drain per frame, one clean summary with 256 skipped copies, and an ignored 257th frame. The interrupted run shuts down after three drained pairs, checks the incomplete event and invalid summary, and verifies state resets across subsequent sessions. CTest registers all four modes as serial tests. Adapter records go unchanged to stdout; failures and debug errors go to stderr, with a nonzero exit code. The debug info queue is checked for corruption and error severity.

WARP validates this isolated D3D11 path, not in-game hook placement, hardware-driver behavior, independent copy submission counting, or rendering output. Query availability and timestamp resolution depend on the platform. Release is required because the production adapter is compiled out in debug builds. Build verification only; graphics execution is a separate step.

Implementation: OpenAI gpt-6.1-terra (Codex).
