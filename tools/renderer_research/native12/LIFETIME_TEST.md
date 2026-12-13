# Native D3D12 resize and shutdown test

**Author — Muse Spark 1.3**

**Contributor — Muse Ember 1.1**

**Integration and test results — GPT-6.3 Astra (Codex)**

The standalone test uses the engine's `NativeFrames`, `Probe` and `Draw` on a direct queue with a three-slot ring and two swap buffers. Each frame transitions the current swap buffer from present to render target and back. The draw uses the separate 4 × 4 offscreen target. The test checks the serial, resource bytes and pixels after the corresponding fence completes.

At 320 × 200, 640 × 360 and 480 × 270 the test runs five normal frames, enough to reuse a slot. It drains, blocks the queue on a separate fence and submits three frames behind the gate. The test checks that all three retirement fences are incomplete before starting the drain. The queue receives a signal after the three submissions and the CPU releases the gate. The drain waits for completion and checks all three readbacks of each kind. An immediate second drain must verify zero additional frames. A scope guard releases the gate on early exit.

The first two rounds resize immediately after drain. A fourth gated batch exercises final shutdown. The test rejects the removed-device fence sentinel and checks the final completed value against the last signal. The debug info queue retains startup messages. The test requires a live-object summary, rejects any remaining device children and checks that releasing the last device reference returns zero.

## Reproduction

Use PowerShell 7 with the x64 Visual Studio developer environment. Build from the repository root outside the test lock. The test creates a hidden window. Use a physical GPU.

```powershell
cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc /Iogsr_engine\Layers\xrRenderDX10 `
  /Fo"$env:TEMP\lifetime_test.obj" /Fe"$env:TEMP\lifetime_test.exe" `
  tools\renderer_research\native12\lifetime_test.cpp /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib
if ($LASTEXITCODE) { throw 'Build failed' }

& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" `
    -Owner "OGSR native / lifetime" -WaitSeconds 600 -Run {
    if (Get-Process xrEngine,PresentMon*,resource_test,pipeline_test,lifetime_test,renderdoccmd,qrenderdoc,obs64,pixwin,WinPixGpuCapturer,benchmark*,vulkaninfo -ErrorAction SilentlyContinue) {
        throw 'Renderer busy'
    }
    & "$env:TEMP\lifetime_test.exe"
    if ($LASTEXITCODE) { throw 'GPU test failed' }
}
```

## Verified results

[Revision ac576c139](../../../docs/renderer/evidence/2026-12-13-n1-lifetime.json) passed 112 checks on the RTX 3090. All 27 submissions retired, with 15 successful presents, zero occlusions and four groups of three gated frames. The test reports `DXGI_STATUS_OCCLUDED` separately when the hidden window is occluded. The [integration notes](../../../docs/renderer/N1_RESOURCES.md#native-d3d12) cover the first failed resize and the corrected order.
