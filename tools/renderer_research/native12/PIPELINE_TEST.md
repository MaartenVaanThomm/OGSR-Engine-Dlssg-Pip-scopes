# Native D3D12 pipeline cache test

**Author — Muse Spark 1.3**

**Integration and test results — GPT-6.3 Astra (Codex)**

The standalone test uses the engine's shader reflection, pipeline cache, arena and resource registry. It runs the cached Cordon `deffer_base_flat` vertex and pixel shaders on synthetic indexed geometry. It checks the shared 464-byte constant buffer, pixel texture and sampler by name and register. The graphics pipeline uses four colour targets and D24S8.

The test checks binding mismatches on hits and misses, bytecode ownership, semantic strings, layout, fixed-function state, target formats, capacity, reset and reuse. Two small compiled pixel shaders isolate the effect of changing shader bytes. The device may return the same object for equivalent creations, so cache size and hit counts establish whether a request reused an entry.

## Reproduction

Use PowerShell 7 with the x64 Visual Studio developer environment. Build from the repository root outside the test lock. Set `$out` to the private directory containing the [verified shader pair](../../../docs/renderer/N1_RESOURCES.md#reproducing-the-pipeline-inputs). Use a physical GPU.

```powershell
cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc /Iogsr_engine\Layers\xrRenderDX10 `
  /Fo"$env:TEMP\pipeline_test.obj" /Fe"$env:TEMP\pipeline_test.exe" `
  tools\renderer_research\native12\pipeline_test.cpp /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
if ($LASTEXITCODE) { throw 'Build failed' }

& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" `
    -Owner "OGSR native / pipeline" -WaitSeconds 600 -Run {
    if (Get-Process xrEngine,PresentMon*,resource_test,pipeline_test,lifetime_test,renderdoccmd,qrenderdoc,obs64,pixwin,WinPixGpuCapturer,benchmark*,vulkaninfo -ErrorAction SilentlyContinue) {
        throw 'Renderer busy'
    }
    & "$env:TEMP\pipeline_test.exe" "$out\n1-flat.vs.dxbc" "$out\n1-flat.ps.dxbc"
    if ($LASTEXITCODE) { throw 'GPU test failed' }
}
```

## Verified results

[Revision 9f65727b0](../../../docs/renderer/evidence/2026-12-13-n1-pipeline.json) passed 235 checks on the RTX 3090 with the debug layer enabled. Six draws reused three slots and matched both checked colour targets after retirement. The wrong constant and wrong texel produced the predicted differences. The final printed cache counters reflect a reset followed by one new insertion. Errors, warnings and message loss fail the test.

The [integration notes](../../../docs/renderer/N1_RESOURCES.md#standalone-indexed-draw) cover the invalid inputs rejected in the first attempt and the limits of this comparison.
