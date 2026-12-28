# N7 offscreen host

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

`n7_offscreen [--out <dir>] [pass...]` creates one Vulkan device with validation and synchronization validation, runs the registered passes in name order and exits 0 only when every pass succeeded and validation reported no error and no warning outside the two named ones. The last lines print `errors`, `warnings` (validation and performance types), `other` (every other warning), `expected` (vertex outputs the fragment shader does not read) and `loader` (the loader's layer naming notice). `errors`, `warnings` or `other` above 0 fails the run; see `../wsi/message_class.h`. It opens no window. It does use the GPU: run it under the shared test lock.

Stdout is the same on every run. `--out` also writes each pass's files to `<dir>/<pass>/`; two runs must produce equal files.

## Adding a pass

Add files under `passes/`; no existing file changes.

| File | Purpose |
|---|---|
| `passes/<name>.cpp` | `offscreen::Outcome run(const offscreen::Device&)` and `HOST_PASS(<name>, run);` (see `host.h`) |
| `passes/<name>.cmake` | Optional. Settings for target `n7_offscreen`, such as generated shader headers |

## Where the code goes (all passes)

- Drawing code lives in `../game/<pass>.{h,cpp}`. It takes `vk_frame` data plus `gamevk::LevelGpu` and `gamevk::Textures`, and records into a command buffer it is given. V4 and V5 call the same code from the module without a rewrite.
- `passes/` holds only fixtures, expected values and checks.
- A pass adds its own sources through its `.cmake` file. Do not edit `yard/CMakeLists.txt` or `game.cpp` for a pass; the lead assigns module wiring at integration.

## Shared helpers

| What | Where |
|---|---|
| Colour or depth target, graphics pipeline, D3D-style viewport | `../game/gpu_pass.h` |
| Every pinned N7 SPIR-V module | `#include "n7_spv.h"` (generated) |
| Shadow caster depth into any number of targets | `../game/caster_recorder.h` |
| Target readback, submit, hashing, output files | `host.h` |

Upload level geometry with `gamevk::LevelGpu` (`../game/level_gpu.h`). The module's `uploadLevel` uses the same class.

Build: `cmake -S tools/renderer_research -B <dir> -A x64 -DRESEARCH_VULKAN=ON`, then `cmake --build <dir> --config Release --target n7_offscreen`.

## Module entry point check

`n7_module_level <renderer_r5_vk.dll>` loads the module and calls `uploadLevel` for real: upload and unload, then a rejected second upload followed by a clean unload. It creates a GPU device and a hidden window: run it under the shared test lock. It exits 0 and ends with `RESULT pass failures=0`. The rejected upload is recorded as a module failure, so `destroy` returns false in that session by design.

`n7_module_frames new <dll> <new outdir> <olddir> -r5_frame_log` needs the switch (the module reads the command line). `quiet <dll> <new outdir> <newdir>\world\f0` runs without it: no per-frame row, one "world first presented" line per generation, the same planes. (Claude Sonnet 5.6)
