# Native D3D12 research tools

**Author — GPT-6.1 Terra (Codex)** · **Resource and retirement notes — GPT-6.3 Astra (Codex)**

`native12_smoke` clears and reads a 64×64 RGBA8 target repeatedly. `native12_replay` decodes the [version 1 fixture](../fixture/README.md), executes its ordered shadow, main and PiP passes, and compares color, integer ID and depth readbacks against the independent validation oracle. These are synthetic offscreen correctness experiments, not engine integration or performance measurements.

## Build and run

Windows, a C++17 MSVC toolchain, Windows SDK and the Windows Graphics Tools debug layer are required. From the repository root, use a dedicated build directory:

```powershell
cmake -S tools/renderer_research -B build/native12-release -A x64 -DBUILD_TESTING=ON
cmake --build build/native12-release --config Release
ctest --test-dir build/native12-release -C Release --output-on-failure -j 1
```

Run graphics tests serially with exclusive GPU access. `native12_smoke --warp --repeat 8` and `native12_replay --fixture tools/renderer_research/fixture/example.fixture --warp --repeat 8` select WARP; replace `--warp` with `--hardware` for a hardware correctness run. The tools print the adapter and require the debug layer; errors fail the run. Record commands, adapter, debug status and fixture and executable hashes when reporting evidence. WARP establishes software correctness only, not hardware correctness or performance.

## Replay contract

The fixture fixes the viewport, row-major transforms, RGBA8 color, R32_UINT ID and D32_FLOAT depth formats, clear values, LESS depth and expected results. See the fixture guide for geometry, expected pixels, history and tolerance. The single direct queue renders shadow, main and PiP in order. Main and PiP have distinct color targets but reuse ID and depth, clearing both before each view. Each pass is copied to readback and retired before allocator reset or CPU mapping. After PiP, main color is copied again and compared byte-for-byte with its earlier readback; pass comparisons also check the independent oracle. This catches a PiP overwrite that per-pass snapshots alone cannot detect. The [retirement helper](fence_wait.h) checks the final fence value and removal reason even after the event signals. A failed operation racing with completion throws and permits cleanup. Confirmed removal also throws. Pending work without confirmed removal exits without unwinding. See the [decision](../../../docs/renderer/decisions/0003-retirement.md) and [fault cases](FENCE.md).

### Binding and lifetime

The single recording thread owns the direct queue, allocator and command list for the run. Three RTV descriptors name main colour, PiP colour and the shared ID texture. One DSV names shared depth. The descriptors stay fixed as passes select their views. On reuse, the tracked state moves from COPY_SOURCE to RENDER_TARGET or DEPTH_WRITE before clear and draw, then back to COPY_SOURCE before copying. Readback buffers stay in COPY_DEST. The copy footprint supplies the offset and row pitch. The post-PiP copy of main has a separate destination.

The embedded vs_5_0 shader transforms float3 POSITION by the current world and view matrices. Root constants at b0 hold 16 DWORDs per matrix, four normalized colour components and one unsigned object ID. The ps_5_0 shader writes colour and ID to targets 0 and 1. Shadow uses the depth-only pipeline. Changing the shader layout requires updating the root signature, offsets, pipeline descriptors and expected outputs together. There is no persistent PSO cache to invalidate.

### Fault tests

The `native12_replay_faults` executable exists only with `BUILD_TESTING`. Its CTests deliberately execute a skipped main draw without changing the recorded skip metadata, or bind PiP to main color. The scripts require exit code 1 and the relevant pixel diagnostic; unrelated startup or debug-layer failures do not count as success. The normal executable has no fault switches. Additions to passes or attachments require matching resource state transitions, readbacks, independent oracle expectations and fault coverage. The experiment supports only the fixture's fixed pipeline and does not implement production fallback or general shader permutations.
