# native12 pipeline_test

**Author — Muse Spark (muse-spark-1.3)**

Standalone D3D12 exercise for the real `r5_native_pipeline.h` header (plus `r5_native_shader.h`, `r5_native_arena.h`, `r5_native_resources.h`) against the actual N1 flat permutation DXBC (`n1-flat.vs.dxbc` / `n1-flat.ps.dxbc`, passed on the command line, never copied into the repo). It asserts the independent named bindings (VS `dynamic_transforms` b0 464B; PS same b0 plus `s_base` t0 Texture2D and `smp_base` s0), 4 RTVs (`R16G16B16A16_FLOAT`, `R8G8B8A8_UNORM`, `R16G16_FLOAT`, `R8G8B8A8_UNORM`) plus `D24S8`, exact-byte key compares (moved-blob hits, two separately D3DCompile-built input-less constant-color pixel shaders differing only in bytes, input-layout values, case-only semantic rename plus an extra unused input element, blend/raster/depth/sample-mask/format changes with restore-to-hit with size/hit counts instead of PSO pointer identity), negative bindings on hits AND misses, invalid-state/unsupported-field rejection before any device work (null/distinct-empty foreign root, empty bytecode, wrong-stage bytes, GS/HS/DS, stream output, cached PSO, node mask, flags, topology, strip cut, layout, sample count, corrupt DXBC), `get()`-before-`init` precedence (`E_INVALIDARG` for null out, `E_UNEXPECTED` otherwise with null out), capacity `E_OUTOFMEMORY` with no eviction, then short deterministic indexed draws (fullscreen triangle into a 4x4 offscreen RT, 3 frame slots reused over 6 frames, serial-dependent `L_hotness`, real 1x1 Texture2D SRV, static point sampler) with post-fence GPU readback of RTV1/RTV3 and wrong-constant / wrong-texel negative controls, and `reset()` after GPU idle. Debug layer is enabled before device creation with the retrieval filter untouched and stored messages never cleared; the message-count limit set is checked; hardware adapter only, never WARP. Prints `ADAPTER`, `RESULT` and `COUNTS` lines; exit 0 on pass, 1 on any failed check, unexpected HRESULT, timeout, removal, debug warning/error or lost message, 2 on usage or I/O error.

## Build (compile/link only)

From the checkout root in an x64 Native Tools prompt, outputs under `%TEMP%`:

```powershell
mkdir $env:TEMP\r5pipetest -Force
cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc /Iogsr_engine\Layers\xrRenderDX10 tools\renderer_research\native12\pipeline_test.cpp /Fo$env:TEMP\r5pipetest\ /Fe$env:TEMP\r5pipetest\pipeline_test.exe /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
```

## Run

GPU runs are serialised under the T3 mutex (not done here). Hardware only; there is no WARP fallback:

```powershell
& $env:TEMP\r5pipetest\pipeline_test.exe <n1-flat.vs.dxbc> <n1-flat.ps.dxbc>
```

## Limitations

Compile/link verified only (`/W4 /WX`, outputs under `%TEMP%\r5pipetest`); no GPU execution was performed in this session. Hardware run `E:/Build/native-N0-20261213/n1-pipe-a` failed 48 of 219 checks: the foreign-root probe reused an interned identical root, the tiny pixel shaders took an `SV_Position` input the real VS outputs on another register, `XOSITION`/offset-13/`POSITION1` layouts were rejected by the device, the footprint check compared the unpadded row size against the pitch, and the `get()`-before-`init` null-out case expected the wrong HRESULT. All are fixed here; a re-run under the T3 mutex is still needed to confirm green. No WARP fallback exists by design.
