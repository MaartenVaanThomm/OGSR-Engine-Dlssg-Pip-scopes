# native12 resource_test

**Author — Muse Spark (muse-spark-1.3)**

**Contributor — Muse Ember 1.1 (muse-ember-1.1)**

**Integration and test results — GPT-6.3 Astra (Codex)**

The standalone test uses the engine's `FrameArena` and `Resources`. It checks alignment, exact fits, failed allocation rollback, descriptor exhaustion, invalid states, stale generations and double retirement. It exercises a 7 × 5 texture with both tight and padded source rows. It also repopulates registry slot 3 after shrinking from four slots to two and growing back to four.

A queue wait holds real GPU work pending. The test retires a resource, verifies that its handle no longer resolves and checks that neither its slot nor the arena can be reused yet. After releasing the gate and draining, it checks reuse and compares the surviving buffer against the original 256 bytes. The buffer readback runs after its fence. The game probe separately compares the texture data.

The bounded fence wait rejects a `UINT64_MAX` completion on either read as `DXGI_ERROR_DEVICE_REMOVED` before comparing values, matching `r5_native_frames.h`. The info queue sets its message count limit with a checked `HRESULT` and no longer clears stored messages at startup, so startup debug messages reach the final drain. The harness also checks `GetDeviceRemovedReason` after all tests. These changes add no counted assertions, so the 59 hardware assertions, `--warp` mode and 10-second waits are unchanged. The [repeat runs at 5fa919011](../../../docs/renderer/evidence/2026-12-13-n1-lifetime.json) passed all 59 checks on both the RTX 3090 and WARP.

## Reproduction

Use PowerShell 7 with the x64 Visual Studio developer environment. Build from the repository root outside the test lock.

```powershell
cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc `
  /Fo"$env:TEMP\resource_test.obj" /Fe"$env:TEMP\resource_test.exe" `
  tools\renderer_research\native12\resource_test.cpp /link d3d12.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE) { throw 'Build failed' }
```

Acquire the T3 mutex separately for each run. The test is synchronous and creates no child processes.

```powershell
foreach ($mode in '--hardware', '--warp') {
    & "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" `
        -Owner "OGSR native / resources $mode" -WaitSeconds 600 -Run {
        if (Get-Process xrEngine,PresentMon*,resource_test,pipeline_test,lifetime_test,renderdoccmd,qrenderdoc,obs64,pixwin,WinPixGpuCapturer,benchmark*,vulkaninfo -ErrorAction SilentlyContinue) {
            throw 'Renderer busy'
        }
        & "$env:TEMP\resource_test.exe" $mode
        if ($LASTEXITCODE) { throw 'Resource test failed' }
    }
}
```

## Verified results

[Both runs at cad8a7e53](../../../docs/renderer/N1_RESOURCES.md#memory-results) passed 59 checks after the failed control exposed command-list lifetime errors and default-buffer state warnings. The upload counter includes recording-only tests. The verified counter counts one submitted buffer readback. See the [evidence](../../../docs/renderer/evidence/2026-12-13-n1-memory.json) for separate engine counters.
