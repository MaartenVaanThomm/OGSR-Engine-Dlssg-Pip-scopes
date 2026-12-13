# N2 · Cordon geometry

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Architecture and decisions](NATIVE_ARCHITECTURE.md) · [Checklist](../DX12_NATIVE_PROGRESS.md#n2--level-geometry) · [R4 control](N0_CORDON.md#ordered-control-at-250-and-251) · [Resource lifetime](N1_RESOURCES.md#frame-ownership)

## Loader contract

The selected native renderer creates a portable catalog for the loaded level. The optional `-level_catalog` switch enables a CPU control on R4. Ordinary R4 and compatibility runs do not opt in. In the native path the existing R4 loader still constructs legacy resources too. This duplicates geometry storage during the hybrid phase.

1. `CRender::level_Load` records shader strings by their level table index. Empty entries count, including reserved index zero. The id identifies the source shader and texture list within this content revision. It cannot describe a complete compiled permutation, sampler set or pipeline.
2. `CRender::LoadBuffers` decodes normal `level.geom` and alternate `level.geomx` declarations to the portable `VertexLayout`. The loader hands off each original byte range before releasing the CPU allocation. Keys are the geometry set, vertex or index kind, and container index. Vertex and index offsets in visuals are element counts. The index representation is unsigned 16-bit. Derive byte offsets only at a buffer boundary.
3. `LoadSWIs` retains global slide windows. `LoadVisuals` walks visual chunk IDs in order, resolves global tree windows and inline progressive windows, and preserves each available alternate range. It checks the engine visual type and material id against the header and compares `Fvisual` ranges where available. Hierarchy and LOD container entries retain their identity even without direct geometry.
4. After finalization readers may borrow catalog entries until level unload. Resolve the selected window relative to the visual's index base. A zero-triangle window is an empty selection. Keeping its ordinal preserves subsequent LOD choices. Unload waits for the level resources on the shared queue, then clears the CPU catalog. A swap-chain resize leaves the level owner intact.

The portable descriptions live in `ogsr_engine/Include/level_geometry.h` and `level_catalog.h`. The loader adapter is `ogsr_engine/Layers/xrRenderPC_R4/r4_loader.cpp`. The SDK-free call surface in `Layers/xrRenderDX10/r5_level_upload.h` is implemented in `r5_device.cpp`. D3D12-specific storage and submission live in `r5_native_level.h` alongside the N1 resource code.

## Upload decision

Use a dedicated level registry with room for 256 buffers and a 4 MiB staging arena. The largest pinned buffer is 2,097,150 bytes. Reject exhaustion or larger inputs. These bounds apply to this bring-up and need revisiting before supporting other content. Buffer keys can recur after unload. Borrowed resource pointers and catalog entries must not cross that boundary.

Each buffer goes to a persistent default heap through the existing direct queue. The list also copies the buffer to readback memory and transitions the original for vertex or index use. After execution the registry accounts for buffer state decay. The loader signals the shared fence, waits with the N1 timeout, compares **every byte** with the still-live source and hashes the readback. This is intentionally synchronous at load. It keeps temporary storage bounded and makes corruption attributable to a specific container. It adds 50 waits for the pinned level. Do not copy this pattern into frame submission or use these loads to estimate shipping performance.

## Independent checks

The [offline checker](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/level_catalog) decodes the three original files. The engine writes a single `LEVELCAT begin`, the ordered normal VB, normal IB, alternate VB and alternate IB records, a `ready` summary and an `unload`. A buffer record carries the set, kind, id, element count, stride, layout digest, source digest and GPU digest. Index layouts and R4 GPU digests use a dash.

All catalog digests use FNV-1a 64 with offset basis 14695981039346656037 and prime 1099511628211. They are compact regression checks. SHA-256 separately pins the original files and run artifacts.

- Layouts feed stream, portable type, portable usage, usage index, method and byte offset for each element. Exclude the end sentinel. Scalars are little-endian uint32 throughout the structured hashes.
- Materials feed the ordered original string bytes, including each NUL terminator. Buffer hashes cover raw bytes without padding added by the backend.
- Geometry feeds each visual index, type and shader id, then its normal and alternate validity flags, each followed immediately by its own payload if present. A payload feeds VB id, vertex base and count, IB id, index base and count, window count, then offset, triangle count and vertex count for each window. Repeated references to a shared global table count each time.

### Source census

| Set | Vertex buffers | Vertex bytes | Index buffers | Index bytes | Visual references |
| --- | ---: | ---: | ---: | ---: | ---: |
| Normal | 22 | 43,100,640 | 10 | 20,934,078 | 11,416 |
| Alternate | 10 | 7,858,944 | 8 | 16,278,030 | 4,871 |

The three original files describe 16,513 visuals, 549 shader entries and 450,887 resolved windows. Of those windows, 26 alternate selections contain zero triangles. For example, visual 2 has an alternate window at ordinal 177 with offset 0, nine vertices and zero triangles. Preserve it in the ordered digest. Do not invent indices to make the selection nonempty.

## Reproducing the loader check

Build Release x64 on the implementation branch. Pin the [N0 inputs](evidence/2026-12-13-n0-inputs.json) and use the [N1 session procedure](N1_RESOURCES.md#desktop-session-safeguard). Run each arm separately under the [T3 mutex](../DX12_NATIVE_PLAN.md#t3-test-mutex). Use the disposable executable and working directory from N0. Pass `-r5_native` for the native arm or `-level_catalog` alone for the R4 arm, followed by these arguments.

```text
-nodlssg -immersion_sim -immersion_reference -r4_ordered -r4_level_inventory -r4_stationary -r4_draw_capture -r4_draw_offset 200 -r4_snapshot -r4_bounds -immersion_replay immersion_replay\cordon.imr -start server(test/single/alife/load) client(localhost)
```

Outside the lease, set `$level` to a directory with the extracted original files, `$log` to one game log, `$control` to an ordered N0 log at play 250, and `$mode` to `native` or `r4`. Check the actual process exit and the [route](N0_CORDON.md#reproduction). Append `--require-pipeline` to the startup check for native runs only. Require each command to return zero.

```powershell
$tools = "tools/renderer_research"
$env:LEVEL_CATALOG_DIR = $level
tests/run_tests.cmd LevelCatalog
py -3.11 -B -m unittest discover -s "$tools/level_catalog"
py -3.11 -B "$tools/startup/startup.py" --log $log --mode $mode --exit-code $gameExit
py -3.11 -B "$tools/level_catalog/level_catalog.py" --level-dir $level --mode $mode --log $log --output $report
py -3.11 -B "$tools/level_inventory/level_inventory.py" $log --pair $control
```

The catalog checker assumes the pinned uncompressed chunk format and packed stream-zero declarations with default methods. A successful catalog comparison checks the full level table. The ordered comparison separately checks the subset observed by R4 on the selected frame. Neither comparison proves that the native backend drew the scene.

## Loader results

The initial R4 and native smoke tests at `dc24a4365` matched the source digests. The first offline checker at `fbd76ca1e` accepted any well-formed GPU hash and checked window indices against the whole visual. Its verdict alone could miss corrupt readbacks or references outside a selected LOD. The revision at `5a6f9c812` compares the actual GPU digest with the decoded source and checks both full visual spans and each selected window's own vertex limit. The portable catalog at `338dfbf2c` also rejects missing or mismatched native verification and rolls back an invalid append.

The [milestone 1 evidence](evidence/2026-12-13-n2-catalog.json) uses the Release x64 build at `338dfbf2c`. Both Cordon runs reproduced all 1,911 route rows byte for byte and matched the N0 ordered level inventory at play 250, device frame 647. The native run retired 2,297 frames. The original, R4 and native catalog digests agreed on geometry `19649977541bcc79` and materials `043d0e62b9ce34ea`. All 50 native GPU readbacks matched all 88,171,692 source bytes. The R4 arm recorded no GPU hash.

Thirteen changes to the real native log failed validation. They covered incorrect GPU, source, layout, material or geometry digests, changed element count, wrong alternate id, embedded marker, repeated field, omission, truncation, duplication and reordering. The CPU checks passed 178 C++ cases, 28 catalog tests including the private source case, and 355 earlier Python checks. These are geometry storage and identity checks. R4 still supplies all visible world pixels.

The [N1 resize script](N1_RESOURCES.md#game-controls) completed at 2560 × 1440, 1280 × 720 and 2560 × 1440. One level catalog spanned all three probe epochs and 681 retired frames. This verifies the absence of a reload during resize. The ordinary R4 and compatibility smoke tests each qualified 256 PiP samples and emitted no catalog markers. The live desktop settings matched the pre-launch snapshots after all five runs. Both overlay DLLs remained resident. The game runs used the normal device without the debug layer. The earlier full-process debug failure remains open.
