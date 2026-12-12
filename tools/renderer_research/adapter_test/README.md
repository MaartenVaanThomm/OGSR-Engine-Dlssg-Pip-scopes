# R4 capture adapter WARP harness

Builds the actual `r4_capture.cpp` and `r4_draw_capture.cpp` with the real capture header, query collector and copy accounting code. CMake copies the adapter into a build-tree mirror so its relative includes resolve to copied headers and stub engine headers; no production files are changed. This targets Windows x64, C++17 and the D3D11 debug layer. Install the Windows Graphics Tools optional feature for the debug layer.

From the repository root, using a VS 2022 developer environment:

```powershell
cmake -S tools/renderer_research/adapter_test -B "$env:TEMP/r4-adapter-build" -A x64
cmake --build "$env:TEMP/r4-adapter-build" --config Release
& "$env:TEMP/r4-adapter-build/Release/adapter_test.exe"
& "$env:TEMP/r4-adapter-build/Release/adapter_test.exe" --negative
& "$env:TEMP/r4-adapter-build/Release/adapter_test.exe" --window
& "$env:TEMP/r4-adapter-build/Release/adapter_test.exe" --interrupted
& "$env:TEMP/r4-adapter-build/Release/adapter_test.exe" --stationary
& "$env:TEMP/r4-adapter-build/Release/adapter_test.exe" --gap
& "$env:TEMP/r4-adapter-build/Release/adapter_test.exe" --sun
& "$env:TEMP/r4-adapter-build/Release/adapter_test.exe" --sun-negative
ctest --test-dir "$env:TEMP/r4-adapter-build" -C Release --output-on-failure
```

The default run checks switch token boundaries, one paired PiP/main frame and one main-only frame, actual WARP depth copies between markers 2 and 3, marker queries, bounded polling, accounting and D3D11 debug errors. The negative run cancels an incomplete capture before the same successful sequence. The window run checks the window switch alone, ignored main frames before PiP, 256 paired frames with a harness-only flush and bounded drain per frame, one clean summary with 256 skipped copies, and an ignored 257th frame. The interrupted run shuts down after three drained pairs, checks the incomplete event and invalid summary, and verifies state resets across subsequent sessions. The stationary run simulates an unset marker, earlier PiPs, the target main view, and the target PiP at `startFrame + 64`; it verifies 256 paired window samples, a draw-capture pair, and no late start after a missed target. The harness supplies its own marker header. The gap run uses the stationary gate and verifies each sample is immediately followed by exactly one correctly keyed R4GAP record with seven ordered timestamps between t2 and t3. The sun run checks six ordered timestamps within gap 4 and 5, keyed to each sample; the sun-negative run rejects missing and out-of-order markers. CTest registers all modes as serial tests. Adapter records go unchanged to stdout; failures and debug errors go to stderr, with a nonzero exit code. The debug info queue is checked for corruption and error severity.

WARP validates this isolated D3D11 path, not in-game hook placement, hardware-driver behavior, independent copy submission counting, or rendering output. Query availability and timestamp resolution depend on the platform. Release is required because the production adapter is compiled out in debug builds. Build verification only; graphics execution is a separate step.

Implementation: OpenAI gpt-6.1-terra (Codex).

With the exact `-r4_stationary` switch, `-r4_capture -r4_capture_pip_window` starts its 256-attempt window only on a PiP at unsigned `startFrame + 64`, provided `startFrame` is nonzero. Separately, `-r4_draw_capture -r4_stationary` starts its single pair on the same condition. If that PiP is missed, neither starts later. Without the switch, existing capture behavior is unchanged.

The exact `-r4_gap` switch enables detailed queries only with `-r4_capture -r4_capture_pip_window -r4_stationary`. Each sample is followed by `R4GAP <frame> <pip|main> <invocation> <g0> <g1> <g2> <g3> <g4> <g5> <g6>` in decimal GPU ticks at the sample frequency. The markers follow, in order: light wait and optional occlusion preparation; scene part 1 including HUD; z-buffer copy decision; optional wallmarks; rain; sun including blend; and emissive rendering. Optional stages still have a marker when skipped.

The exact `-r4_sun` switch requires `-r4_capture -r4_capture_pip_window -r4_stationary -r4_gap`. Each valid sample then also emits `R4SUNGPU <frame> <pip|main> <invocation> <t0> <t1> <t2> <t3> <t4> <t5>` in the same GPU clock and frequency as R4GAP. The caller must issue `r4capture::sun(0..5)` in order around the three cascade Executes, between gap markers 4 and 5. Missing or out-of-order markers cancel the frame. Without the switch no sun queries are allocated.
