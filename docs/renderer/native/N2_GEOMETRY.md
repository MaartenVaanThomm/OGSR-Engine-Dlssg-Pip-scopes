# N2 · Cordon geometry

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Architecture and decisions](NATIVE_ARCHITECTURE.md) · [Checklist](../../DX12_NATIVE_PROGRESS.md#n2--level-geometry) · [R4 control](N0_CORDON.md#ordered-control-at-250-and-251) · [Resource lifetime](N1_RESOURCES.md#frame-ownership)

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

Build Release x64 on the implementation branch. Pin the [N0 inputs](../evidence/2026-12-13-n0-inputs.json) and use the [N1 session procedure](N1_RESOURCES.md#desktop-session-safeguard). Run each arm separately under the [T3 mutex](../../DX12_NATIVE_PLAN.md#t3-test-mutex). Use the disposable executable and working directory from N0. Pass `-r5_native` for the native arm or `-level_catalog` alone for the R4 arm, followed by these arguments.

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

The [milestone 1 evidence](../evidence/2026-12-13-n2-catalog.json) uses the Release x64 build at `338dfbf2c`. Both Cordon runs reproduced all 1,911 route rows byte for byte and matched the N0 ordered level inventory at play 250, device frame 647. The native run retired 2,297 frames. The original, R4 and native catalog digests agreed on geometry `19649977541bcc79` and materials `043d0e62b9ce34ea`. All 50 native GPU readbacks matched all 88,171,692 source bytes. The R4 arm recorded no GPU hash.

Thirteen changes to the real native log failed validation. They covered incorrect GPU, source, layout, material or geometry digests, changed element count, wrong alternate id, embedded marker, repeated field, omission, truncation, duplication and reordering. The CPU checks passed 178 C++ cases, 28 catalog tests including the private source case, and 355 earlier Python checks. These are geometry storage and identity checks. R4 still supplies all visible world pixels.

The [N1 resize script](N1_RESOURCES.md#game-controls) completed at 2560 × 1440, 1280 × 720 and 2560 × 1440. One level catalog spanned all three probe epochs and 681 retired frames. This verifies the absence of a reload during resize. The ordinary R4 and compatibility smoke tests each qualified 256 PiP samples and emitted no catalog markers. The live desktop settings matched the pre-launch snapshots after all five runs. Both overlay DLLs remained resident. The game runs used the normal device without the debug layer. The earlier full-process debug failure remains open.

## Opaque diagnostic contract

**Purpose.** Check that the loader's geometry, material identities and camera reach indexed draws. Keep the two renderers on a deliberately simple opaque pass so differences in lighting, textures, temporal jitter or lens compositing cannot disguise a bad range or transform. The diagnostic targets do not replace the game back buffer.

### Selection and ordering

Use the ordered R4 static list at priority zero, first pass, separately for PiP and main. Retain every directly captured, normal-set, non-progressive `MT_NORMAL` visual whose source shader string begins exactly with `default/`. The original static ordinal includes skipped records. Preserve that ordinal through selection and submission so removing one draw cannot silently renumber later records. Selected vertices start with a stream-zero three-float position at byte offset zero. Retain the source stride and original unsigned 16-bit index data. This choice exercises many materials and shared buffers without introducing instancing or pose dependencies.

| N0 play 250 and 251, per sample | Static source | Instanced | Other type | Other normal materials | Selected | Distinct selected materials | Indices |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| PiP | 276 | 29 | 34 | 52 | 161 | 109 | 158,547 |
| Main | 1,061 | 290 | 107 | 226 | 438 | 185 | 293,877 |

The selected calls are a subset of the [N0 ordered control](N0_CORDON.md#ordered-control-at-250-and-251). The 169 dynamic opaque draws and all shadow lists are outside this table. Counts alone cannot prove identity or order. Compare actual draw receipts to the source records and the rendered pixels to a separate R4 control.

### Shader and targets

The [diagnostic shader](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/859efef53/ogsr_engine/Layers/xrRenderDX10/level_diagnostic_shader.h) uses only `POSITION0`. Independent compilation with SDK 10.0.26100.0 FXC, `/Ges /O3 /WX`, confirmed the VS b0 layout and no pixel-stage resources. The shared 80-byte constant block holds the row-major 4 × 4 view-projection matrix at byte 0, unsigned visual and material IDs at 64 and 68, and two unused words at 72 and 76. The vertex shader multiplies the world-space row vector by that matrix. The two IDs use constant interpolation. For these static draws the world transform is identity.

Use one sample, no blending, no face culling, full depth clipping and less-than depth testing with writes. Draw each view into its own full-size viewport. The source PiP list already reflects scope culling, but this pass does not crop the viewport to the lens. Exclude TAA jitter and history. Compare each view to its own control.

| File suffix | Pixel encoding | Clear | Meaning |
| --- | --- | --- | --- |
| `.id.raw` | Little-endian unsigned 32-bit | 0 | Visual index plus one, reserving zero for background |
| `.color.raw` | Four unsigned bytes in RGBA order | Transparent black | Low, middle and high material-id bytes with alpha 255 |
| `.depth.raw` | Little-endian float32 | 1 | Post-projection depth of the nearest selected fragment |
| `.issued` | ASCII, one line per call | Empty before submission | Source ordinal, visual, material, VB, IB, stride, base vertex, vertex count, first index and index count |

Prefix each name with `pip` or `main`. Raw files store the top row first, four bytes per pixel, without row padding. A 2560 × 1440 plane is exactly 14,745,600 bytes. Every foreground ID must resolve to a submitted visual, every colour must decode to that visual's material, and all depth samples must be finite and in range. Empty views cannot pass.

### Reconstructing the camera and checking individual pixels

A single shader source keeps the two APIs comparable. It also lets a shared mistake survive an exact pair comparison. For a separate check, reconstruct a small set of rays directly from the original Cordon files and the frozen N0 logs. Use the original reference for each play frame, including the scope's own matrices.

1. For each static view require an identity world matrix and one unique view matrix and projection matrix across the captured draws. Reinterpret the logged hexadecimal words as float32. Multiply view by projection in float64. Compare each component of the logged live transform with that product using absolute tolerance `2e-6` plus relative tolerance `2e-7`. Between API runs the transform words must match exactly.
2. Recover each selected visual's original material, base vertex, vertex count, first index and index count from its level chunk. Check its ordered record and receipt against those fields. For each triangle, fetch three positions using the normal-set declaration stride and the unsigned indices plus base vertex. Append a homogeneous one and multiply each vertex by the reconstructed transform.
3. Start at pixel (40, 40) and step 80 pixels along both axes. Test the centre of each pixel. Convert to normalized device coordinates `u = 2(x + 0.5)/width − 1` and `v = 1 − 2(y + 0.5)/height`. For the three clip-space vertices form the two triples `X − uW` and `Y − vW`. Their cross product gives triangle weights after division by their sum. Skip a zero sum, negative weights and hits outside `0 < Z < W`. Interpolating before the perspective divide allows triangles that cross the eye plane.
4. Choose the smallest interpolated `Z/W`. Discard the sample if its smallest weight is below 0.04 or the next hit is less than `1e-5` farther in depth. These exclusions avoid ambiguous edge coverage and near ties. Require the exact visual ID and at most `1e-5` absolute depth error for every retained point. This sparse float64 check does not relax the full-image comparison.

The sampling grid, filters and thresholds were set before reading either GPU result. The N0 inputs produce 113 PiP samples spanning 28 visual IDs and 94 main samples spanning 25 visual IDs per frame. The raw reference logs and level bytes stay private.

## Native draw results

The [milestone 2 record](../evidence/2026-12-13-n2-geometry.json) pins the executable, ordered frame, input matrices, plane and receipt hashes, selection counts and residuals. Use the loader procedure with both `-r5_native` and `-level_catalog`, adding `-level_draw_dir <fresh-dir>`. The directory must not already exist. For play 250 use offset 200. For play 251 use offset 201 in a separate process with another directory. Leave the game running to normal exit so the fence and file checks complete.

**Preflight.** A private 31 × 13 two-view test on the RTX 3090 exercised the actual native upload and draw classes under the debug layer. The first attempt failed with `E_INVALIDARG`. FXC had removed all pixel-stage resources, but the cache request expected the vertex constant buffer in both stages. Supplying the reflected empty pixel set allowed the draw to run. The next attempt produced correct pixels and four debug warnings, ID 820. Providing matching zero clear values when creating the two render targets in each view eliminated those warnings. The final test checked both 256-byte pitch and tight output, simulated an incomplete fence reading after submission, then collected once and drained again. All 806 pixels had the expected view-specific visual ID, material 300 and depth 0.5. No warning, error or message loss was reported. This synthetic control covers the isolated diagnostic classes.

**Game.** Release x64 `10841c38c` ran play 250 at device frame 647 with the debug layer off. Both actual call receipts matched the original ranges and order. The 1,911 route rows matched N0 byte for byte. All 2,297 hybrid frames retired. The desktop settings matched the initial snapshot and both overlay modules were resident. The game-window result still comes from R4. These counts describe the offscreen opaque subset only.

| View | Calls | Triangles | Visible IDs | Foreground pixels | Checked rays | Largest sampled depth error |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| PiP | 161 | 52,849 | 101 | 1,013,804 | 113 | 0.000001876 |
| Main | 438 | 97,959 | 166 | 816,050 | 94 | 0.000002021 |

A call can be completely occluded or outside the diagnostic viewport. The receipt therefore checks calls that a pixel comparison cannot observe. Both views passed the independent projection test. A separate complete scan found no unexpected IDs, invalid depths, background inconsistencies or material colour errors.

## Matched R4 comparison

Use the same Release executable for both arms. Omit `-r5_native` for the D3D11 reference. Keep `-level_catalog`, the ordered capture switches and the route in both processes. For each offset use fresh directories, the corresponding pair of logs and separate startup, route and catalog checks. Run the [comparison tool](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/dx12-native-level/tools/renderer_research/level_draw) outside the test lock with NumPy available to Python 3.11.

```powershell
$tool = "tools/renderer_research/level_draw"
py -3.11 -B -m unittest discover -s $tool
py -3.11 -B "$tool/level_draw.py" --play 250 --log $r4Log --dump $r4Dir --other-log $nativeLog --other-dump $nativeDir --output $report
```

Repeat with `--play 251` and the offset-201 logs and outputs. A zero exit and an `ok` report require both individual captures and their comparison to pass. The tool does not infer a process exit, mode, build or save revision from an image. Verify those separately. A same-log self-comparison is useful for debugging and cannot qualify two renderers.

**How to read a failure.** The log records the selected inputs. The receipt records the ordered calls at the API boundary. Pixel checks cover the surfaces those calls actually produced. Start with `actual_log` and `diagnostic` for selection, filter, frame and camera mismatches. Look at `receipt` for omitted or reordered calls and `outputs` for a bad plane. Finally inspect `pair_comparison.images` for changed-pixel counts. A bit change in a float32 depth sample counts even if both values display the same rounded decimal.

### Results at 10841c38c

[Milestone 3 evidence](../evidence/2026-12-13-n2-comparison.json) covers four separate launches on the same adapter. Each matched the frozen route and the corresponding N0 ordered level inventory. Both hybrid runs verified and retired all 2,297 frames. Desktop snapshots matched for every run. Overlay modules remained resident. The game debug layer was off.

| Play | Device frame | View | Calls per API | Foreground pixels | ID differences | Colour differences | Depth differences |
| ---: | ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 250 | 647 | PiP | 161 | 1,013,804 | 0 | 0 | 0 |
| 250 | 647 | Main | 438 | 816,050 | 0 | 0 | 0 |
| 251 | 648 | PiP | 161 | 1,013,800 | 0 | 0 | 0 |
| 251 | 648 | Main | 438 | 816,045 | 0 | 0 | 0 |

All 12 pairs of 14,745,600-byte planes matched exactly. A second comparison read the files as little-endian 32-bit words and checked both SHA-256 values and changed-pixel totals. The logged input matrices, live transform bits, 1,198 ordered records per API and corresponding call receipts matched. The independent camera and source checks also passed for every view. The result applies to this diagnostic shader and the tested hardware. The numeric exceptions from the full N0 scene do not apply here.

**Negative controls.** Revision `ff1398961` could accept a shared colour error, since matching bytes alone do not prove the material encoding. Revision `01478a5aa` checks each pixel against its own material table and background state. Its 17 tests passed. One clean control passed and ten altered real inputs failed. Swapping the frame-251 outputs into the frame-250 comparison changed 390 PiP and 148 main IDs. Other cases included single-bit differences in each main plane, a shared material error on both sides, reversed receipt rows, missing final line feed and missing view, filter or draw records. These were offline mutations. The next check changes actual D3D12 calls.

## Geometry gaps and next integration boundary

Both ordered frames have the same counts. These categories are mutually exclusive within the two static scopes. They come from joining ordered `LEVELINV draw` rows to the shader table and visual type, with instance batches counted once per submitted call.

| Static category | PiP | Main | Disposition |
| --- | ---: | ---: | --- |
| Normal, `default/` | 161 | 438 | Diagnostic ID, material colour and depth |
| Normal, `def_shaders\def_vertex` | 37 | 168 | Vertex-lit family omitted |
| Normal, `levels\l01_escape_grass` | 9 | 32 | Terrain material omitted |
| Normal, `levels\l01_escape_sand` | 3 | 3 | Terrain material omitted |
| Normal, `def_shaders\def_aref_noblend` | 3 | 23 | Alpha-tested family omitted |
| Progressive, type 2 | 34 | 107 | Windows retained in the catalog, draw selection pending |
| Instanced | 29 | 290 | Batch payload and instance submission pending |
| **Total** | **276** | **1,061** | **599 selected, 738 excluded** |

The fallback reason count is 63 for PiP and 397 for main. It includes both the progressive and instanced rows because the capture classifies them before the portable type check. The remaining excluded calls are normal geometry with other material families. The table counts calls, not visible surface area. Some selected calls contribute no pixels, and an omitted surface can uncover another one.

Beyond those scopes the 37 PiP and 132 main dynamic calls, alternate shadow meshes, caster accumulation, terrain blending, grass detail, skinned geometry, sky, lights, shadows, transparent effects, HUD, UI, temporal state and lens compositing remain outside this diagnostic. The loader's 50 verified buffers include alternate data, but all 599 draws use the normal set. A material-table index proves no texture, sampler or shader permutation equivalence.

For N3 move the portable record producer before D3D11 binding and drive it every frame. Carry actual LOD and object-generation identity. Keep per-view cameras and ordered ranges separate through traversal and worker joins. Replace the one-shot readback targets with view resources retired on the frame timeline. Test the turn and portal crossing with surface import disabled. Preserve the frozen N2 control as a regression check.

## Submission fault controls

These controls are explicit options on the diagnostic run only. Repeat the play-250 native command twice with fresh directories. Add one of the following options per launch. Use the clean R4 log and directory as the first arm. Keep the same save, replay, build and capture offset.

| Option | Point of injection | Required observation |
| --- | --- | --- |
| `-level_draw_fault omit:341` | Skip main static ordinal 341 immediately before native binding and issue | The issued list loses exactly that row. The visual disappears from the ID plane. |
| `-level_draw_fault shift` | Add one eighth of the clip-space W column to the X column in each uploaded main transform | All receipts stay equal. Main output moves right by 160 pixels at width 2560. |
| `-level_draw_fault omit:4294967295` | Request an ordinal outside the captured selection | Reject before creating the directory or submitting either view. Check the error marker and absence of files. |

Ordinal 341 is the 42nd selected main draw. It is visual 1155, stored as 1156 in the raw ID plane. It had the largest visible main footprint in the clean frame, which makes the omission easy to distinguish from an occluded draw. The ordinal belongs to this input and frame. No source ID is hardcoded in the injection path.

The bridge holds the native PiP view until main validation succeeds. It preserves the logged inputs in both fault runs. `LEVELDRAW_FAULT` records the requested change separately. The application can still complete normally. The comparison must return exit 1. Check both the genuine pair and a second offline control that substitutes the clean log for the second log while still using the faulted directory. The latter is a deliberate mismatch of evidence used solely to test detection. It must never be treated as a renderer run.

```powershell
py -3.11 -B "$tool/level_draw.py" --play 250 --log $r4Log --dump $r4Dir --other-log $faultLog --other-dump $faultDir --output $marked
if ($LASTEXITCODE -ne 1) { throw "Expected marked capture rejection" }
py -3.11 -B "$tool/level_draw.py" --play 250 --log $r4Log --dump $r4Dir --other-log $r4Log --other-dump $faultDir --output $blind
if ($LASTEXITCODE -ne 1) { throw "Expected rejection without the fault marker" }
```

Check the actual reason in both reports. A missing file, malformed log or nonzero process exit cannot replace a measured receipt or pixel failure. Both PiP receipts and all three PiP planes must remain exactly equal.

### Fault results at 65a5c9816

[Milestone 4 evidence](../evidence/2026-12-13-n2-faults.json) records the positive pairs, negative reports and input hashes. The main diagnostic covers 3,686,400 pixels. Counts below describe differences against the same-build clean R4 pass at play 250.

| Main result | Calls | Changed IDs | Changed colours | Changed depths | Marked comparison exit | Blind comparison exit |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Clean | 438 | 0 | 0 | 0 | 0 | — |
| Omit 341 | 437 | 175,631 | 175,631 | 175,630 | 1 | 1 |
| Shift | 438 | 602,972 | 594,104 | 913,370 | 1 | 1 |

**Omission.** Exactly one row disappeared, visual 1155, material 128, VB 11, IB 8, stride 32, base vertex 43,730, 1,282 vertices, first index 37,950 and 2,523 indices. Every ID change was within its previous footprint. No replacement was closer. At (2391, 331) visual 1578 became visible at the same float32 depth word `0x3f7cd626`. Depth alone missed that changed sample.

**Transform.** The 438 main receipts stayed identical. Checking the intended translation independently, the overlapping region after a 160-pixel horizontal realignment contained four different ID words out of 3,456,000. Moving by 159 or 161 instead left 31,082 or 31,072 mismatches respectively. The 160-pixel overlap still had 24,268 depth-word differences. This supplementary check confirms the direction and magnitude of the movement. The actual comparison uses the original pixel coordinates without alignment.

Both fault launches completed the normal replay. The selected draw and camera markers stayed equal to the control, as did all PiP outputs. Without access to either fault marker the checker still rejected both runs. The omission failed receipt and image checks. The transform failed image checks alone.

### Final checks

At `65a5c9816`, four fresh clean runs repeated the two positive comparisons. All eight files for each capture matched the corresponding milestone 3 outputs. Requesting the absent ordinal 4294967295 logged `LEVELDRAW error fault_omit_ordinal_absent_4294967295` and produced no diagnostic directory. The checker rejected the run. The game still finished its 1,911-row route and retired 2,297 frames. The native bridge queues neither view when main selection fails this check.

Three additional smoke runs omitted the ordered, reference and diagnostic switches. Default R4, compatibility and hybrid each qualified 256 PiP samples. None emitted draw diagnostics. The hybrid alone recorded its normal level catalog and retired 1,090 frames. All ten game launches on this revision returned zero, retained the desktop settings and used the normal device with the debug layer off. Both overlay modules remained resident. The isolated 31 × 13 debug preflight with faults disabled passed again on hardware. The CPU suites passed 188 C++ and 400 Python tests.

For the next phase keep the N1 hybrid debug failure visible. No translated stock shader warning has been waived by these tests. The native targets are still offscreen. The game does not yet present an independently rendered native world.

## Rebuilding and tracing a regression

Use the implementation branch. The documentation mirror on `dx12-research` does not carry the N2 engine files. The final tested source is `65a5c9816372104477afdfcdd491bc8725b1f5a1`. Build a disposable copy with the [repository prerequisites](../../../CLAUDE.md#project-facts), preserve the build log outside the checkout and keep the game install separate. The recorded build used VS 2022 Release x64 with this command from the staged solution directory.

```powershell
MSBuild.exe Engine.sln -m:6 -nologo -v:m -p:Configuration=Release -p:Platform=x64 -nr:false
Get-FileHash ./bin_x64/xrEngine.exe -Algorithm SHA256
```

Record the new executable hash. The published digest identifies the tested binary. The compiler and linker can produce different bytes on a fresh build. When reusing an existing build directory verify the staged sources against the intended Git tree, including headers and ODE. Replace stale or deleted paths as well as edited files. Rebuild if the project inputs, dependencies or compiler changed.

| First discrepancy | Inspect first | Next independent check |
| --- | --- | --- |
| Missing buffer, stale hash or layout | `CRender::LoadBuffers`, `level_catalog::Catalog`, `r5::native::LevelUpload` | Decode the original three files and compare `LEVELCAT` in both modes. |
| Wrong selected count, range or material | `r4draw::collectStaticLevelView`, `level_view::selectStaticDraw` | Compare shader prefixes and source ordinals with `LEVELINV` including skips. |
| Wrong view or frame | `level_view_bridge::onStaticGraphEnd` | Check route index, device frame, PiP before main, `R4SNAP` inputs and `LEVELDRAW vp`. |
| Correct selection, wrong receipt | `r4diag::submit` and `LevelDiagnostic::recordView` | Find the first differing ordinal. Check index units, base vertex and the selected buffer set. |
| Correct receipts, wrong image | `level_diagnostic_shader.h`, constants, depth and viewport state | Confirm the camera at the sampled rays. Check clear values, interpolation and readback pitch. |
| Correct draws, missing files | `r5::present`, `LevelDiagnostic::commit`, `collect` and `drain` | Check the actual submission fence, completion value, fresh directory and process teardown. |

For a clean rollback launch the default R4 path without `-r5_native`, the native renderer alias or any diagnostic switches. Restore the disposable install's original executable, profile and prefetch file after testing. Recheck the desktop session before releasing the test lease.

See the [independent review](../../DX12_NATIVE_CHECKPOINT.md#13-december-2026--n2-phase-review) and [integration risks](NATIVE_ARCHITECTURE.md#n2-review-and-integration-risks) before extending this diagnostic to multiple frames or levels.
