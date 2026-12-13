# native12 resource_test

**Author — Muse Spark (muse-spark-1.3)**

Standalone D3D12 diagnostic for the real `r5_native_arena.h` + `r5_native_resources.h` headers. It asserts exact-fit/exhaustion with alignment and failure atomicity, 256-padded constants, descriptor count and rewind, sticky fence guards (begin sentinel, duplicate seal), invalid transitions and COPY_DEST mixing, stale/double-release, clearIdle and re-init at changed capacities, deferred collect with no early reuse and post-fence reuse, odd-width (7x5) padded footprints, and generation assignment. Pending work is demonstrated on the private queue gated by a separate unsignalled fence released by the CPU, with bounded waits and guaranteed release on unwind; buffer bytes are read back and compared after the drain. Prints `ADAPTER`, `RESULT` and `COUNTS` lines; exit nonzero on any failed check, unexpected HRESULT, timeout, removal, debug warning/error or lost message.

## Build (compile/link only)

From the checkout root in an x64 Native Tools prompt, outputs under `%TEMP%`:

```powershell
mkdir $env:TEMP\r5restest -Force
cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc tools\renderer_research\native12\resource_test.cpp /Fo$env:TEMP\r5restest\ /Fe$env:TEMP\r5restest\resource_test.exe /link d3d12.lib dxgi.lib dxguid.lib
```

## Run

GPU runs are serialised under the T3 mutex (not done here). Hardware is default; `--warp` selects WARP:

```powershell
& $env:TEMP\r5restest\resource_test.exe --hardware
```

## Limitations

Compile/link verified only; no GPU execution was performed in this session. Validity of the asserted D3D12 behavior still needs a hardware run under the T3 mutex.
