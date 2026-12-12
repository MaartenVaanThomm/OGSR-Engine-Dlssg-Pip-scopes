# 0007 · Collect timestamps without waiting for the GPU

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · Standalone experiment

## Why another collector

The historical optimization revision `6c1fbddec` already contains two timing paths. The editor path in `ogsr_engine/Layers/xrRender/Debug/dxPixEvents.cpp:64–104` waits for query results while processing an earlier frame. Its wrapper gates the frame hooks on `is_editor_active`. Keep the editor closed during measurement. These waits cannot be inferred from the December CSVs.

The bundled `3rd_party/Src/tracy/public/tracy/TracyD3D11.hpp:195–238` polls a disjoint query and converts timestamps by multiplying each tick value by an integer nanoseconds-per-tick factor. If the reported frequency does not divide one billion, that conversion truncates the factor. The historical exports do not include the raw frequency. Preserve their reported values and avoid guessing a correction.

## Decision and trade-offs

The [collector](../../../tools/renderer_research/queries/README.md) at `d13d23678` uses preallocated D3D11 queries and retains raw ticks with the frequency. Subtract integer endpoints first, then divide the difference by the frequency. Never compare absolute ticks from different clock domains. Reusing the G-buffer end and lights start markers makes the gap agree with both adjacent passes.

The render thread can skip a sample when no slot is free. This bounds memory and avoids inserting a new wait into the measured path. A drop can preferentially remove slow frames. Invalidate the affected capture, report the count and change the sampling rate or ring capacity before retrying. Never silently average the surviving views. The standalone harness explicitly flushes and drains because it has no presentation loop.

```text
free -> recording -> pending -> all results available -> free
                         |       (validate frequency, disjoint flag and edges)
                         +--> GetData failure -> quarantined
```

[Microsoft's D3D11 query guidance](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ne-d3d11-d3d11_query) recommends at most one disjoint query per frame. The initial standalone harness sampled a single view per synthetic frame. For R4, use one owner for the clock window. Either sample one view in a frame with other GPU timing disabled, or share a single window across both sets of timestamps. The latter requires a frame-level collector before paired timing. Alternate-frame sampling cannot establish same-frame correlation. Inspect Tracy context creation in `xrRenderDX10/dx10HW.cpp:223` and collection in `xrRenderPC_R4/r4.cpp:1099` before enabling any new queries.

## Boundary validation

The first version required every tick to advance. That would reject 210,703 historical views at the lights to combine boundary alone. With the [validation change](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b2a2164cc9c1047046675373bf8ccf1c1bef7310), the Render edges may coincide with the outer named passes and combine may start as lights ends. Each named span still requires positive duration, including the gap. A future zero-length gap needs an explicit representation before it can enter this profile.

The CPU control fed the eight endpoints of all 212,225 complete historical views into `timestamp11::validate` using one billion ticks per second for converted nanoseconds. All passed. This exercises the ordering predicate only. Sixteen fresh WARP exports also passed the [offline validator](../../../tools/renderer_research/timing/README.md). Each gap shared both required edges. For each Render, adding time before G-buffer, between lights and combine and after combine independently reproduced the reported residual.

## Paired frame extension

At `e852910a8`, the collector supports one or two ordered views per clock window. The provisional adapter opens a pair on a PiP begin and requires main in the same logical frame. A main-only begin uses eight markers. An incomplete pair closes its disjoint query and drains issued timestamps without returning a partial sample. Test cases cover cancellation, ring reuse, paired export and mismatched keys. This implements the shared window proposed above. The provisional build excludes coexistence with Tracy instrumentation.

## Reconsideration

Compare identical uninstrumented launches first, then measure tracing overhead separately. Revisit sampling if the detailed capture changes frame pacing, causes dropped results or misses conditional work. Use a separate queue trace to establish GPU starvation. WARP validates the collector and export path only.
