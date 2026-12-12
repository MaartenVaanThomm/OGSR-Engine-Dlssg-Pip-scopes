# Historical depth-copy accounting

Author: GPT-6.1-Terra (OpenAI)

This standalone C++17 library accounts for the three `CopyResource` sites in
`6c1fbddec:ogsr_engine/Layers/xrRenderPC_R4/r4_R_render.cpp:419-478`.
It does not issue GPU commands or instrument the engine.

Provide a contiguous array of `Record` and an independently observed total number
of submitted copies to `account`. Each invocation key consists of frame, view,
and invocation ID; use distinct IDs for distinct invocations in the same frame
and view. Group records by key. A main invocation requires, in order, `scope`
(`rt_tempzb`), `scope_depth` (`rt_tempzb_dof`), and `zbuffer` (`rt_zbuffer`),
all issued. A PiP invocation requires one `zbuffer` record, issued or skipped
with `pip_dead_copy`. Record every invocation: the API cannot detect an entirely
omitted invocation or establish whether a skip was justified. The submission
count must come from an independent observation, not the records being checked.

Issued records require pointers to the actual source and destination
`D3D11_TEXTURE2D_DESC` values, alive throughout the call. The supported profile
is matching nonzero dimensions (within D3D11 texture limits), R24G8_TYPELESS,
one mip, one array slice, one sample and quality zero. Other formats, mip or
array counts and multisampling are unsupported. Descriptor validation covers
these copy and accounting fields, not every D3D11 resource-creation constraint,
resource identity, subresource state, or actual GPU submission. Skipped records
need no descriptors. Errors return zero totals. No allocation is performed;
duplicate-key detection uses quadratic worst-case time. The caller must bound
input size and supply a valid array of the specified length.

For each issued copy, logical reads and writes are independently counted as
width × height × 4 bytes, with checked 64-bit accumulation. These are logical
resource bytes, not measured memory traffic, bandwidth, time, or speedup.
For example, four 1920×1080 copies yield 33,177,600 bytes read and the same
number written; four 3840×2160 copies yield 132,710,400 bytes in each direction.

Standalone Windows build and test:

```powershell
cmake -S tools/renderer_research/copies -B <build-dir> -G "Visual Studio 17 2022" -A x64
cmake --build <build-dir> --config Release
ctest --test-dir <build-dir> -C Release --output-on-failure
```
