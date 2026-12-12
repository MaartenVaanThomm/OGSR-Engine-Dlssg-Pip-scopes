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

It visits shadow, main and PiP in fixture order, uses indexed geometry, compares color, ID and depth against the CPU oracle and checks that main color survives PiP. It requires exactly one non-skipped draw per pass. It serializes every pass with a fence before updating the single uniform and reading the output. The shared decoder checks fixture history; this does not implement temporal image history. Validation errors cause failure. Compare against reference11 separately; this program does not load reference11 readbacks.

The [first locked run](../../../docs/renderer/vulkan/STANDALONE.md) passed eight repetitions on the RTX 3090. Fault injection for skipped draws, aliased targets, viewport, bindings, readbacks and history is not implemented. Descriptor and upload retirement stress with multiple frames in flight is not implemented. Repeating this serialized path is not a retirement stress test. Record those requirements as open, not as passing. This fixture has no textures, stencil, temporal accumulation or production shaders.
