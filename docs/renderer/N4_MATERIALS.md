# N4 · Materials and sky on Cordon

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Delivery contract](../DX12_NATIVE_PLAN.md#n4) · [Tracker](../DX12_NATIVE_PROGRESS.md#n4--materials-and-sky) · [Architecture](NATIVE_ARCHITECTURE.md) · [Live camera](N3_LIVE_CAMERA.md) · [Reference](N0_CORDON.md)

## What crosses the backend boundary

N3 ends with a stream of ordered level draws and a material ID per draw. Use that ID to index the original shader table in the level. Preserve the shader family and every texture slot, including repeated slots. A material that uses a texture in a different slot can produce the same set of image names and a different frame.

The first N4 check isolates ingestion from shading. The N3 material-ID image remains the reference for that check. The next check must show which descriptors the shaders sampled, which surfaces they covered and where the result differs from the matched R4 pass.

### Ownership and identity

| Data | Lifetime and identity | Backend responsibility |
| --- | --- | --- |
| Shader family and texture list | `level_texture::Catalog` tracks one entry per original shader ID. ID zero is reserved. Names get dense IDs by first occurrence across all comma-separated slots. | Resolve the texture IDs in slot order. Keep the generation tied to the loaded level. |
| Decoded image | One `level_texture::Image` and its borrowed mip rows are valid during the upload call. Each mip describes logical width and height in texels, row and slice pitches in bytes and a data pointer. | Copy bytes before the decoder releases them. The shared catalog owns no GPU handles or pixel pointers. |
| Format and colour space | The decoded format distinguishes linear and sRGB variants, signed formats and BC block types. | Translate the format explicitly. Preserve the decoder's transfer function. Do not infer sRGB from a texture name. |
| Sampling | The base sampler wraps on all three axes and uses anisotropic filtering. The profile supplies maximum anisotropy and mip bias. | Build the device sampler. Verify its behaviour with controlled texture samples. |
| Device storage | A level owns its default-heap images and descriptor heaps. Resize can replace the display buffers while the level remains loaded. | Wait for the last user of the images before unloading. Command lists, barriers, descriptors, upload footprints and retirement fences stay inside the backend. |

### Why four sizes matter

A compressed mip can have a logical extent of 1×1 texels, a storage extent of one 4×4 block, eight active bytes for BC1 and a D3D12 copy pitch of 256 bytes. The last three mips of a 32×16 BC1 probe measured 4×4, 4×4 and 4×4 in `GetCopyableFootprints`. Their logical sizes are 4×2, 2×1 and 1×1. Comparing the footprint directly with the logical size would reject valid images. Rounding the image itself would change its mip chain.

For each mip, validate the row count and active bytes independently. For a padded source the last addressed byte must fit inside the slice. Validate the entire chain before hashing any data. The FNV-1a 64-bit digest starts at 14695981039346656037 and consumes active row bytes from largest to smallest mip, in row order, without padding. A second hash over readback data is useful in offline logs. During upload, also compare the actual row bytes after the queue fence completes.

### Vulkan handoff

The portable types live in `ogsr_engine/Include/level_texture.h`. The selection logic in `level_live.h` and geometry catalog in `level_catalog.h` already use the same material IDs. A Vulkan uploader can consume the image and sampler descriptions, select device formats, repack rows for its own copy operations and keep its own image views, descriptors and synchronization. It should produce the same ordered names and active-row hashes. The game filesystem, DirectXTex adapter and R4 startup are still platform integration points. There is no Vulkan backend or Vulkan hardware result here.

## Independent texture inventory

The pinned level's shader chunk contains 549 entries. Of the 548 named entries, 155 have one texture slot, four have two and 389 have three. There are 398 different names. Reading only the first slot yields 381, losing 17 other references. These totals describe the level file. The terrain blender adds a mask and four detail textures from a separate configuration source.

The independent check reads the mounted level, texture and summer add-on archives locally. Apply the add-on overrides and resolve the level copy before the global texture of the same name. This matters for the terrain base. Keep private assets out of the repository. Parse the DDS header and check each mip size against the payload. The pinned files have 331 DXT1, 12 DXT3, 53 DXT5, one uncompressed 24-bit BGR and one 32-bit BGRA image. Expand the 24-bit pixels to RGBA with alpha 255 for comparison with the decoder. Keep the 32-bit BGRA order. The expected total is 3,736 mips and 203,479,052 active bytes. The five formats in the file set do not exercise sRGB decoding. The controlled GPU check covers that separately.

## Texture upload results

Release x64 `5076f741b` ran on the RTX 3090 at 2560×1440. [Recorded measurements and hashes](evidence/2026-12-13-n4-textures.json) cover the native no-import route, R4 control, unflagged R4 smoke and isolated sampler tests. The staged build matched all 3,549 tracked engine, ODE and solution files, allowing line-ending conversion. A successful load requires the full source inventory, every native readback and a matching unload.

| Check | Result |
| --- | --- |
| Native vs decoded data | 398 of 398 images, 3,736 mips, 203,479,052 bytes. The uploader compared each active row after the copy fence. |
| Independent DDS source vs both decodes | All 398 names, formats, extents, mip counts, sizes and active-row hashes matched. The chosen files came from 353 global, 19 level and 26 summer add-on entries. |
| Native vs R4 vs N3 no-import baseline | Identical route CSV, 2,519 view records, 2,519 progressive selections and all 52 sampled ID, material colour, depth and submission files. Native had 2,269 direct frames and 28 blank frames. Both legacy import counters were zero. |
| Plain R4 | 256 qualified PiP samples. Zero texture, catalog or live markers. |
| CPU checks | 239 C++ tests, including 30 texture tests, and 35 offline texture validator tests passed. |

The archive evidence uses two aggregate SHA-256 values. The first hashes the concatenated binary SHA-256 digests of the original DDS files in dense texture order. The second hashes the ASCII rows from image ID through source hash with single spaces and a trailing LF per row. The second also covers the name and format. The R4 and native logs contain those fields independently.

### Sampling controls

The pinned sampler used anisotropy 16 and mip bias −0.5. A standalone debug-device run covered 24 formats over two load/unload cycles with padded source rows, five mips per image and stale lookup checks. It completed 48 uploads without a debug fault. A separate compute shader sampled linear and sRGB views of the same three byte values across three mips. The first expected-value calculation ignored the bias at integer LODs 1 and 2. That run failed. With the bias included, the correct values are equal blends of the two adjacent levels, with sRGB converted before interpolation. All six sample pairs passed at absolute errors below 0.00001 linear and 0.002 sRGB. Changing only the sampler bias to zero failed three sample pairs. The evidence retains the original failed calculation and the deliberate negative control.

### Reproduce the comparison

Use the [N3 controls](N3_LIVE_CAMERA.md) with the pinned Cordon replay and a fresh output directory per invocation. Add `-level_materials` to both runs. Native requires `-r5_native -level_live -level_live_no_import`. The control uses `-level_catalog -level_live_control` on R4. These flags enable a second decode of level assets for verification. The existing N3 diagnostic colour remains visible. This milestone makes no claim about texture sampling by world draws, streaming speed, full-process debug cleanliness or Vulkan execution.

```powershell
$frames = '80,250,251,800,1342,1375,1408,1768,1769,1775,1900'
$tools = 'tools/renderer_research'
py -3.11 -B "$tools/level_texture/level_texture.py" --log $native --other-log $control --level-dir $levelDir
py -3.11 -B "$tools/level_live/level_live.py" --log $native --dump $nativeDump --other-log $control --other-dump $controlDump --frames $frames --last 1900 --require-lod --output $report
```

Use the directory containing the unpacked `level` for `$levelDir`. The second command needs NumPy. Check both exit codes. The first command checks the level's original name table, dimensions, byte counts, sampler and hashes. The additional DDS archive comparison needs the private pinned installation. Keep saves, bytecode, original images and raw captures local.

### Contributors

| Model and effort | Work |
| --- | --- |
| Copilot MAI Code 2, Medium | D3D12 texture owner, upload, readback, descriptors, sampler and block-rounded footprint correction |
| Z.ai GLM 5.3 Flash, High | Portable format and mip contract, filesystem resolution, DDS decoding and catalog lifecycle |
| Mistral Large 4, Low | Offline inventory and pair validator, malformed input checks and synthetic cases |
| Modal Qwen4 35B, XHigh | Absolute progressive index bound and regression in preparation for surface draws |
| OpenRouter Nemotron 3 Ultra Free, High | Synthetic mip tests and correction of string comparisons, padding and order fixtures. No private captures or assets supplied. |
| GPT-6.3 Astra, High | Interface decisions, original archive audit, isolated sampling controls, Release build, locked game runs, integration evidence and documentation |

## Reduced surface pass

Add `-level_surface` to the paired texture runs for the second milestone. The control keeps the original R4 pass and its independent issue observer. At sampled views the control additionally draws a reduced reference. The native run draws that same material model every world frame. This comparison checks the renderer boundary. Full R4 lighting, normal maps, parallax, shadowing and post-processing have separate delivery gates.

| Binding | Inputs and calculation |
| --- | --- |
| Base | The first texture named in the level shader entry supplies RGB for `default` and `def_shaders\def_vertex`. |
| Terrain | The level-local base and its `_mask` use the mesh UV. Read the four detail names in `r2_r`, `r2_g`, `r2_b`, `r2_a` order from the active shader configuration. Sample details at the base UV multiplied by the texture description scale. Normalize the four mask weights and multiply the weighted detail RGB by twice the base RGB. Use the base alone when the weight sum is zero. |
| Cutout | Read the first `alpha_ref` component and divide by 255. This is 33/255 for `def_shaders\def_aref_noblend`. The reduced profile uses 0.5 for `flora\leaf_wave`, whose section has no explicit threshold. Reject below threshold before writing ID, opaque colour or depth. |
| Diagnostic | Emit opaque magenta for unsupported bindings. Attribute pixels via the ID plane and the binding kind. Counting RGB alone could include a magenta source texel. |

All four terrain entries use the same base. The mask and four detail images extend the original inventory to 403 images, 3,782 mips and 244,023,348 active bytes. The mask has a single level. One 4096² detail image stops after seven levels. Do not generate or assume additional mips.

For both 32-byte mesh declarations, fetch a signed short pair at byte 24 or 28. Add the normalized tangent and binormal W components and divide by 1024, following `common_functions.h` in the R3 shaders. A first FXC disassembly showed implicit-gradient samples under a pixel-dependent mask branch. In `a739b9db9` all four detail samples precede the zero-weight selection. The remaining terrain branch depends on the draw's uniform material kind.

### Independent fixtures

The permanent [texture diagnostic](../../tools/renderer_research/native12/TEXTURE_TEST.md) at `19ab1a20b` combines the earlier upload and sampling probes. The RTX 3090 run passed 174 checks with 50 uploads over two catalog epochs and six paired samples. With `--wrong-bias`, sample indices 1, 2 and 4 failed in both linear and sRGB checks. Both runs reported zero diagnostic messages and zero discarded messages. Modal Qwen4 35B at XHigh implemented the standalone tool.

The isolated surface probe cycles nine frames through three slots. Each frame has a 31×13 main target and alternate frames also have PiP. The two vertex layouts deliberately encode different UVs into the same bytes. The first selects RGB (100, 120, 140), the second (180, 200, 220). A mask ratio of 1:2:3:4 over four known detail colours produces (56, 54, 57). The two alpha cases check both rejection with clear ID, colour and depth, and acceptance with the expected foreground ID and depth. The comparison covers 5,642 pixels in 14 views.

The final D3D12 probe ran with the debug layer and produced zero faults. Swapping only the red and green detail slots in a second probe changed exactly 1,209 terrain colours across three views. Every other pixel and every ID and depth value remained identical. The swap is an intentional negative control. The shader cannot detect a valid descriptor that points at the wrong texture.

### Reproduce the surface comparison

Keep the same replay and frame list. Add `-level_surface` to both texture commands. Supply the active, unpacked `shaders.ltx` as `$shaderConfig`. Use a short absolute output path and omit redundant inventory flags. The executable path, spaces, quotes, arguments and NUL must fit xrCore's 512-byte startup buffer. An early pilot exceeded the buffer and reached the CRT invalid-parameter handler before creating a log. The process exited with code zero, so the harness also requires a complete log, replay and matching settings snapshot. The shorter pilot exercised native drawing alone. Only paired runs with both adapters present count for acceptance.

```powershell
py -3.11 -B "$tools/level_texture/level_texture.py" --log $native --other-log $control --level-dir $levelDir --surface --shaders-ltx $shaderConfig
py -3.11 -B "$tools/level_live/level_live.py" --log $native --dump $nativeDump --other-log $control --other-dump $controlDump --frames $frames --last 1900 --surface --output $report
```

The six slot fields in `LEVELMAT bind` are integer image IDs. The first synthetic check incorrectly used texture names. Rebuild the ID table from first occurrences in the level, then append new terrain entries in shader and slot order. Check that the actual bindings resolve to the original names. Separately, read the terrain base's THM detail record. The float after the NUL-terminated detail name in chunk `0x0815` is 144. All four bindings must use that value on this installation.

To check the draw order independently, start with the N2 static R4 calls on plays 250 and 251. Keep pass-zero normal-set type 0 and nonempty type 2 submissions in order. Resolve each type 2 span against the original slide-window table to recover its vertex count. Preserve the visual, shader, buffer IDs, stride, base vertex and index range. Renumber this subset densely and compare each ten-word receipt. The replay-wide observer separately checks real control submissions before any image comparison.

### Two discrepancies during integration

On `7442d5f9f`, the reduced D3D11 and D3D12 images differed in one channel at one pixel. In the PiP view at play 250, pixel (1534, 1297) covered terrain visual 2700. The red values were 45 on D3D11 and 44 on D3D12. Repeating each API reproduced its result. Both paths already used the same FXC source and optimization level. In `1dd5cb92d`, `precise` on the terrain arithmetic and output restricted compiler reassociation and contraction. The shader formula, sampling and output format stayed the same. In the next pair all 52 files matched and both red values were 45. This is evidence for the arithmetic change on the tested driver. No single fused instruction was isolated.

The observer still rejected 14 main views during the loading camera rotation. `906a5440b` added a `LEVELMISSED` record without changing the verdict. Every failure on device frames 68 through 81 was visual 81, type 0, shader 59, VB 4, IB 3, base vertex 19466, first index 662424 and 144 indices. This is the level's single ordinary static mesh assigned `flora\leaf_wave`. Its static vertex declaration provides one colour and a short pair for the UV. The tree shader expects additional instance rows at `COLOR1` through `COLOR3`. The original N0 debug capture already reported those missing elements. R4 caches the null input layout and returns before issuing an indexed call. The replay itself starts later, on device frame 397.

A comparison that drops the warm-up rows would hide this mismatch. The selection rule must distinguish a missing instance stream from a real tree batch, and the observer must still reject any missing valid draw. Neither path should special-case a camera frame, a numeric visual ID or a shader table index.

In `55cdbccc2` the selector checks for that incompatible declaration only after normal geometry validation. The exclusion requires a type 0 mesh, the exact `flora\leaf_wave/` family prefix, a 32-byte stride, packed colour at byte 24, a short UV pair at byte 28 and no instance colours 1–3. The independent observer still sees the leaf. An actual indexed call on that layout now fails with `unexpected_indexed_tree_layout`. A missing call on any eligible leaf still fails with `leaf_without_indexed`. The two sides retain every warm-up view. Regression cases in `c911e890c` exercise both outcomes, compatible layouts and changes in visual ID.

### Surface results

Release x64 `55cdbccc2` on the RTX 3090 used 2560×1440 views and the pinned Cordon replay. The [surface measurements](evidence/2026-12-13-n4-surfaces.json) include the failed controls, hashes and per-view counts. The stand-alone fixture and full game test serve different purposes. Only the small fixture ran with the debug layer here.

| Check | Result |
| --- | --- |
| Material inventory | 548 bindings across 403 independently checked images. Four terrain, 464 base, 25 alpha-tested and 55 unsupported bindings in the complete shader table. |
| Submission order | Independent R4 observation agreed with the live selector throughout all 2,519 views, including precache. The 1,901 active main and 250 active PiP views matched between APIs. |
| Output | The 11 sampled plays covered 13 views. All 52 receipts and ID, RGBA and depth planes were byte-identical. Native reported 2,269 direct frames, 28 black frames, zero unwraps and zero legacy compositions. |
| Geometry | Original files corroborated 5,071 static and 876 progressive draws. 104 progressive visuals changed windows. On both 250 and 251, 771 main and 247 PiP receipts also matched independent N2 reconstruction. |
| Pixel coverage | 15,786,736 terrain pixels, 24,642,002 base pixels and 25,244 cutout pixels. No sampled pixel used a diagnostic binding. 7,469,218 pixels remained clear. These totals count all samples, including the two simultaneous views. |
| Negative controls | Changing one RGB byte, substituting a different camera's depth, exchanging two issued rows or assigning the same wrong terrain slots on both sides failed validation. |
| CPU checks | 289 C++ tests, 94 live comparison tests, 63 texture tests and 200 startup tests passed. |

The pass still omits instanced trees, sky and dynamic objects. Counts refer to the normal static pass. Nothing here qualifies final R4 lighting, full composition, runtime performance or a Vulkan device.

**Contributors.** Copilot MAI Code 2 at Medium implemented the shared HLSL, native surface pipeline and precision change. Z.ai GLM 5.3 Flash at High handled material resolution, progressive draw order and the independent R4 observer. Modal Qwen4 35B at XHigh implemented the D3D11 reference. Mistral Large 4 at Low built the two offline validators. OpenRouter Nemotron 3 Ultra Free at High wrote 42 synthetic surface tests. GPT-6.3 Astra at High handled interface design, builds, game runs, original-file checks, controls and documentation.
