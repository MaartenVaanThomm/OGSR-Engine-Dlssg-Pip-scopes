# Native Vulkan indexed fixture

**Author — GPT-6.1 Terra (Codex) · Integration and verification — GPT-6.3 Astra (Codex)** · 12 December 2026

This standalone Vulkan 1.3 experiment consumes the shared fixture and replay decoder and compares pass readbacks to the shared CPU oracle. It requires the Vulkan SDK, `glslc`, a graphics queue with dynamic rendering, and the Khronos validation layer with synchronization validation. It chooses the first compatible adapter and prints its name and driver version. Shader binaries are generated into the build directory.

Build offline from the repository root in PowerShell 7:

```powershell
cmake -S tools/renderer_research -B D:/Build/OGSR-vulkan-research/nativevk-worker -DRESEARCH_VULKAN=ON
cmake --build D:/Build/OGSR-vulkan-research/nativevk-worker --config Release --target nativevk_fixture
```

The lead must run GPU work under the shared test lock, after checking for existing test processes and completing cleanup within the lock. Example command inside that wrapper:

```powershell
& D:/Build/OGSR-vulkan-research/nativevk-worker/nativevk/Release/nativevk_fixture.exe --fixture tools/renderer_research/fixture/example.fixture --repeat 8
if ($LASTEXITCODE) { throw "nativevk_fixture failed ($LASTEXITCODE)" }
```

## Paired validation

Use the [standalone build commands](../../../docs/renderer/vulkan/STANDALONE.md) to build the WARP control, fault binary and Vulkan replay together. From the repository root run the following in PowerShell 7. The script acquires the shared lock internally. Do not nest it in another lock.

~~~powershell
python -B tools/vulkan_research/test_compare_fixture.py
pwsh -NoProfile -File tools/vulkan_research/run_fixture.ps1
~~~

Each batch submits shadow, main and PiP twice before the first host wait. Each command buffer has a fence, readback buffer and descriptor set. Its binding rotates across six host-coherent constant buffers between batches. A seventh set and buffer support the skipped draw fault. Shared attachments retain explicit layout transitions and barriers. Reuse starts only after the owner fence has been observed. The program drains the device on exceptions.

Both programs accept `--dump <existing-directory>`. Use separate empty directories. Each contains f0 and f1, each with shadow.depth and main and pip color, id and depth (for example `f1-pip.id`). Each file has 4096 top-down four-byte pixels in little-endian order. The [offline comparator](../../vulkan_research/compare_fixture.py) requires exactly 14 files per side. Every batch must pass the shared CPU oracle. The final unmodified pair supplies the direct comparison.

Vulkan `--shift` translates geometry upward by eight rows and undoes that translation on readback. The [runner](../../vulkan_research/run_fixture.ps1) lists the individual `--fault` switches and required diagnostics. Faults require exit 1 plus the expected diagnostic. Validation messages disqualify positive runs and ordinary negative controls. The dedicated validation-error case requires the injected callback message and a failing exit. No texture, stencil, temporal accumulation, production shader or throughput claims follow from this synthetic fixture.
