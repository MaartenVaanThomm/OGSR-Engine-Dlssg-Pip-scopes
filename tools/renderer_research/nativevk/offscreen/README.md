# N7 offscreen host

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

`n7_offscreen [--out <dir>] [pass...]` creates one Vulkan device with validation and synchronization validation, runs the registered passes in name order and exits 0 only when every pass succeeded and validation reported no error. It opens no window. It does use the GPU: run it under the shared test lock.

Stdout is the same on every run. `--out` also writes each pass's files to `<dir>/<pass>/`; two runs must produce equal files.

## Adding a pass

Add files under `passes/`; no existing file changes.

| File | Purpose |
|---|---|
| `passes/<name>.cpp` | `offscreen::Outcome run(const offscreen::Device&)` and `HOST_PASS(<name>, run);` (see `host.h`) |
| `passes/<name>.cmake` | Optional. Settings for target `n7_offscreen`, such as generated shader headers |

Upload level geometry with `gamevk::LevelGpu` (`../game/level_gpu.h`). The module's `uploadLevel` uses the same class.

Build: `cmake -S tools/renderer_research -B <dir> -A x64 -DRESEARCH_VULKAN=ON`, then `cmake --build <dir> --config Release --target n7_offscreen`.
