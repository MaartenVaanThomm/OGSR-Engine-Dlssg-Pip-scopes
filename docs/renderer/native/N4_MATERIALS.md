# N4 · Materials and sky on Cordon

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Delivery contract](../../DX12_NATIVE_PLAN.md#n4) · [Tracker](../../DX12_NATIVE_PROGRESS.md#n4--materials-and-sky) · [Architecture](NATIVE_ARCHITECTURE.md) · [Live camera](N3_LIVE_CAMERA.md) · [Reference](N0_CORDON.md)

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

Release x64 `5076f741b` ran on the RTX 3090 at 2560×1440. [Recorded measurements and hashes](../evidence/2026-12-13-n4-textures.json) cover the native no-import route, R4 control, unflagged R4 smoke and isolated sampler tests. The staged build matched all 3,549 tracked engine, ODE and solution files, allowing line-ending conversion. A successful load requires the full source inventory, every native readback and a matching unload.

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

The permanent [texture diagnostic](../../../tools/renderer_research/native12/TEXTURE_TEST.md) at `19ab1a20b` combines the earlier upload and sampling probes. The RTX 3090 run passed 174 checks with 50 uploads over two catalog epochs and six paired samples. With `--wrong-bias`, sample indices 1, 2 and 4 failed in both linear and sRGB checks. Both runs reported zero diagnostic messages and zero discarded messages. Modal Qwen4 35B at XHigh implemented the standalone tool.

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

Release x64 `55cdbccc2` on the RTX 3090 used 2560×1440 views and the pinned Cordon replay. The [surface measurements](../evidence/2026-12-13-n4-surfaces.json) include the failed controls, hashes and per-view counts. The stand-alone fixture and full game test serve different purposes. Only the small fixture ran with the debug layer here.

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

## Instanced vegetation

`-level_foliage` extends the surface controls. A tree is a draw with an ordered list of instances. Treating every tree as an ordinary static mesh would lose its world transform. Expanding it to one draw per instance would change the submission order and batching contract.

| Source | Meaning in the portable view |
| --- | --- |
| Static graph walk | Append each batch after the ordinary items of its shader, at its actual position in the selected draw list. Keep the existing branch filter. |
| Static tree (type 7) | Use the full geometry and LOD −1. |
| Progressive tree (type 11) | Use the selected normal-set slide window, first index including the container base, and the window's own vertex count. |
| Instance data | The original packing has a stride of 80 bytes. Copy the leading 16 floats into a 64-byte stream. The first three rows carry the affine transform and the last row contains UV scale and lighting coefficients. |
| Vertex input | Position is a float triple. The packed tree texture coordinate is a signed short quartet at byte 24. Multiply XY by the instance scale. Transform the position with three row dot products before applying the view projection. |

One ordinary ten-word receipt identifies each submitted batch. Its visual ID belongs to the representative geometry. It cannot identify an individual instance. A second binary receipt, `<view>.trees`, carries the exact ordered payload used for drawing. Read little-endian 32-bit ordinal, signed LOD and instance count, followed by 16 float32 words per instance. The ordinal indexes the entire `.issued` file. An ordinary mesh between tree batches creates a legitimate gap. Compare the whole file and hash the same words without a header, pointer or padding.

Static foliage here means the instance transforms and selected geometry come from the live graph. Wind displacement, grass from the detail manager, shadows and the final vegetation lighting model remain outside this check.

### Foliage verification

Add `-level_foliage` to both [surface runs](#reproduce-the-surface-comparison). In the two Python comparisons replace `--surface` with `--foliage`. Keep the original frame list, shader configuration and source directory. Use a fresh capture root for each replay. A passing pair requires `LEVELTREE` on every view and `LEVELTREEISSUE` only on the control. Compare the ordered count, instance sum, payload digest and number of empty-window decisions. Sampling gates disk output alone. Even on a frame without a capture directory the view must pass validation.

The live R4 control and the sampled D3D11 reference serve different purposes. The former observes the engine's actual calls. The latter consumes the same reduced shading model as the D3D12 backend. To catch shared mistakes, reconstruct the following independently.

1. Read each tree visual's 104-byte `OGF_TREEDEF2` chunk. Interpret the matrix as little-endian float32 and take the first three columns as the three packed affine rows. The last row is `(1/2048, 1/2048, scale.hemi × 0.5 × s, bias.hemi × 0.5 × s)`, where `s = 1.5f * 1.3333f`. Preserve float32 rounding on the operands and products. Computing that product in double precision before narrowing changes its bits from `3ffffe5c` to `3ffffe5d`.
2. Build an index on shader ID, VB, IB, base vertex, base index and the exact 64 bytes above. Resolve every captured instance against the index. Validate each progressive window against the mesh's original slide table. Count a transition only for the same view kind, geometry key and instance bytes with distinct selected windows.
3. At the five N0 sample plays, compare with the original immediate-context `TREEINV` records. The N0 ordinal continues across PiP and main in a device frame. Verify continuity before splitting by view. Compare the ordered geometry, LOD, instance count and FNV-1a32 of the payload with those historical records. They do not contain the new mixed-draw ordinal.
4. Remove only tree batches and densely renumber the remaining draws. They must reproduce the M2 receipts, including the independent N2 reconstruction on plays 250 and 251. Check the original ID, packed colour, depth and both receipt files byte for byte between the two APIs.

The isolated D3D12 test uses a 31×13 target over nine submissions, alternating single and dual views. It exercises a translated instance outside the viewport, a visible second instance, leaf alpha above and below the cutout threshold, and the previous surface behind the cutout. Verify the expected ID, colour and depth at all 5,642 pixel locations and compare the submitted instance words. A hidden or discarded leaf must preserve the previous depth.

### Why the geometry checks need a pixel check

With `88190fbf4` all 13 ordered draw files and all 13 instance files matched. Every ID, colour and depth image differed. The D3D11 reference had created the tree shader, changed its input layout and submitted the instance data, but the original mesh vertex shader remained bound. In 12 of 13 views the reference still produced exactly the earlier image without vegetation. Mistral Large 4 corrected the shader selection at each draw in `0e986f190`. Rebinding the ordinary shader when a mesh follows a tree is equally important. The D3D12 shader and the comparison thresholds stayed unchanged.

### Foliage results

Release x64 `2d2bb3a32` on the RTX 3090 produced the [foliage measurements](../evidence/2026-12-13-n4-foliage.json). The original camera route was unchanged. During the measured replay, 1,901 main and 250 PiP views matched between APIs. They contain 462,175 tree batches and 926,448 instances. The separate comparison of R4's selector against its own actual calls also includes all 368 edge views outside playback.

One pre-replay view differed between APIs. On device frame 51, before play 0, R4 grouped 1,063 instances into 289 batches and the native run grouped them into 288. The trace does not establish a cause. This row remains in the evidence. The N3 contract compares cross-run order only during playback. Do not infer deterministic loading from these results.

| Check | Result |
| --- | --- |
| Real control calls | All 2,519 R4 views matched the independent observer. On plays 250 and 251 the selected sequence contains 1,061 main draws and 276 PiP draws per play. |
| Sampled geometry | 8,089 draws across 13 views. 418 static tree and 1,724 progressive tree batches joined the 5,947 earlier draws. |
| Instance data | All 4,278 instances resolved against the original 6,288 tree definitions. 319 progressive instance keys used multiple windows. The N0 subset matched all 1,213 batches and 2,467 instances. |
| Visibility | At the doorway the main view changed from 188 tree batches at play 1768 to 20 at 1769. Leaf surfaces covered 7,618,425 sampled pixels. |
| Material coverage | 497 base, 25 alpha-tested, four terrain and 22 diagnostic bindings across the 548-entry table. Zero sampled pixels used diagnostic shading. |
| Exact comparison | All 65 files matched. Altering a single instance word, changing colour or depth, reordering receipts and swapping terrain slots on both sides all failed the checks. |
| Tests | 350 C++ tests, 106 live tests, 63 texture tests and 200 startup tests passed. The isolated D3D12 test reported zero faults. |

**Contributors.** Z.ai GLM 5.3 Flash at High implemented the portable contract, loader, graph collection and independent observation. Copilot MAI Code 2 at Medium implemented the native instance stream. Modal Qwen4 35B at XHigh implemented the D3D11 reference. Mistral Large 4 at Low extended both validators and fixed the D3D11 shader selection. OpenRouter Nemotron 3 Ultra Free at High wrote synthetic tests. GPT-6.3 Astra at High defined the interface, ran the builds and captures, reconstructed level content and wrote the evidence and documentation.

## Directional light, sky and fog

Add `-level_atmosphere` to the foliage command line. In the live comparison replace `--foliage` with `--atmosphere`. The texture check still uses `--foliage`. Keep the camera, game clock, environment and sample frames unchanged. The light pass uses live values from `CEnvironment::CurrentEnv` for both main and PiP. It does not import an R4 colour buffer.

### Reconstruct the sky

The sky pass draws a full-screen triangle before the scene, with no depth writes. The surface ID remains zero. Depth stays at one until geometry passes its depth test. Lit sky has opaque alpha. Earlier diagnostics retain their transparent black clear.

For pixel centre `(x + 0.5, y + 0.5)`, map X to [−1, 1] and Y from +1 down to −1. With the engine's row-vector convention and the XYZ parts of the view-projection columns `C0`, `C1` and `C3`, compute the ray and lighting as follows. All vector products in the colour equations operate per channel.

```text
R = normalize(cross(C0 - ndcX * C3, C1 - ndcY * C3))
if dot(R, C3) < 0 then negate R
S = -normalize(incomingSunDirection)
c = saturate(dot(R, S))
gradient = lerp(fogColour, 2 * skyColour, saturate(0.20 + 1.6 * R.y))
sky = saturate(gradient + sunColour * (0.25 * pow(c, 128) + smoothstep(0.99992, 0.99997, c)))
```

The Python checker independently evaluates the expression in double precision on a 32-pixel grid wherever the sky is visible. Outside the narrow solar rim it allows one UNORM code per channel for arithmetic and conversion. The full D3D11 versus D3D12 image comparison remains byte-exact, including the sun and its rim. An enclosed room can have no sky pixels. The sampled route must have some.

### Check geometry lighting independently

Read position from the original 32-byte vertex and the four bytes at offset 12 as UNORM. The normal is stored in BGR order. A check against face normals found these mean signed dot products before adding lighting.

| Visual type | Triangles | BGR | RGB |
| --- | ---: | ---: | ---: |
| Static | 25,753 | 0.976 | 0.526 |
| Progressive | 4,368 | 0.985 | 0.380 |
| Static tree | 23,718 | 0.894 | 0.237 |
| Progressive tree | 14,010 | 0.910 | 0.353 |

Decode `2 * packed.bgr - 1`. Transform tree normals by the instance basis. Normalize the interpolated result in the pixel shader. Let `z` be perspective view depth from clip W, passed as a perspective-correct varying. Use the same `S` as the sky.

```text
light = saturate(0.35 + 2 * ambient + skyColour * (0.2 + 0.2 * saturate(N.y))
                 + sunColour * saturate(dot(N, S)))
fog = saturate((z - fogNear) / (fogFar - fogNear))
output = lerp(albedo * light, fogColour, fog)
```

This reduced model uses a fixed ambient floor and a sky term to show shape without implementing the full deferred lighting pipeline. A diagnostic material stays magenta through the entire calculation.

For every sampled view, require the two receipts, ID and depth from the earlier unlit foliage run to remain byte-identical. On a grid starting at (40, 40) with an 80-pixel step, use the visual ID to recover candidate faces from the original files. Transform all instances, intersect at the pixel centre and find all hits inside a triangle with D32 agreement within 0.00001. Require exactly one hit before applying a minimum barycentric weight of 0.04. Reversing those tests initially chose a rear face at five points because an edge of the front face lay too close to the ray. At play 250, pixel (1880, 600), the front and back depths differed from the observed value by 0.0000000009 and 0.00000264 respectively. Both would pass the depth test in isolation. Exclude previously saturated albedo since quantization has lost information. Interpolate the original normals, then recompute lighting from the earlier unlit colour. Allow 1.01 code values for the combined albedo and result rounding. This conditioned check supplements exact image comparison. Reusing the observed ID and depth means it cannot independently prove visibility.

### What the controls caught

* **Fog distance.** An isolated 31×13 D3D12 test used a plane at two known clip W values, 0.5 and 2, with fog starting at 0 and ending at 16. The first implementation used the reciprocal of the pixel position's W. On this path it gave RGB (55, 54, 70) near and (48, 54, 67) far. The predicted colours were reversed. Both mesh vertex shaders now pass clip W through an ordinary perspective-correct interpolator in `TEXCOORD3` (`2f4e44633`). The outputs then agreed at both distances. This establishes the result on the tested shader path.
* **Shader linkage.** FXC removes the unused constant buffer from the sky vertex shader. Its single input is the system value `SV_VertexID`, with no input layout. The sky pixel shader consumes one 176-byte buffer at b0 and outputs one uint and one float4. Reflect these stages separately. Checking the vertex stage against the geometry contract would reject a valid shader.
* **Arithmetic.** The first full pair differed at 28 foreground pixels and one sky pixel by one code each. Explicit ordered products and sums for dot products in `5024bf74f` still left 29 differences. Replacing division by a square root with multiplication by the reciprocal square root removed the differences. The D3D12 images did not change from the ordered-product run. The D3D11 reference changed at those 29 pixels. The final shader branches around the reciprocal square root for a degenerate length. Keep these tests when changing compilers or drivers. A shared source file alone does not guarantee bit-identical arithmetic.

### What remains outside the shaded view

The shader table retains 22 diagnostic bindings. The original families account for 13 wallmark blends, three `def_trans`, two `def_trans_v`, one glass, one glow, one water and one `details\lod` entry. Some are referenced by multiple level objects, including 2,271 type-6 detail LOD visuals. These counts describe the level. Actual draw counts depend on the pass and view. Check the issued material ID and count visible pixels by ID and binding kind. A missing object cannot be detected by counting magenta pixels.

This is a reduced static-world preview. Transparent and sorted passes, detail grass, wind, dynamic objects, actors, shadows, cloud textures, cubemap blending, exposure, temporal antialiasing and the final post-processing chain remain outside the rendered comparison. The sun can be outside the camera frustum. The synthetic test deliberately places it in view. Loading, resources and UI services still retain D3D11On12. The full-process debug qualification remains open.

### Atmosphere results

Release x64 `459263f0c` on the RTX 3090 passed the [atmosphere checks](../evidence/2026-12-13-n4-atmosphere.json). The executable SHA-256 starts with `f5119d2649d06040`. Use the separate R4 control for both the actual call observations and the isolated image comparison. Keep the 11 sample plays listed in the [surface instructions](#reproduce-the-surface-comparison).

| Check | Result |
| --- | --- |
| Camera and submission | 1,901 main and 250 PiP playback views matched. The route CSV still matches N3 byte for byte. The native run retired 2,297 frames with 2,269 direct world outputs, 28 black loading frames and no unwrap or legacy compose. |
| Environment | Each side logged 2,269 main and 250 PiP environment records including loading and exit. All 17 fields matched for every playback view. |
| Samples | 13 views at 2560×1440 with 8,089 draws. The 65 files matched byte for byte. All 52 geometry and receipt files matched the unlit tree run. |
| Pixel coverage | 24,323,415 base, 13,925,169 terrain, 7,621,735 cutout and 2,052,881 sky pixels. Zero diagnostic draws and zero diagnostic pixels across these samples. |
| Sky | 2,164 grid points, maximum difference one code per channel. No grid point fell in the solar rim exclusion. |
| Lighting | 4,703 unique conditioned hits with maximum error 0.891 code. These included 159 tree hits, 83 fogged hits and 1,993 hits where the normal-to-light dot product exceeded 0.1. Categories overlap. |
| Isolated D3D12 | 5,642 synthetic pixel checks with maximum error below 0.55 code, exact IDs and depths, zero debug faults. |
| Negative controls | Matching black sky pixels in both captures failed. Replacing sky RGB with zeroes in both logs also failed. A one-sided environment change failed the input check. Receipt, instance, terrain-slot, depth and RGB mutations continued to fail. |
| Automated tests | 350 C++ tests and 369 Python tests passed. The Python total covers 106 live, 63 texture and 200 startup tests. |

The cross-run check applies to active playback. The final pair differed on device frame 34 before play 0. Native selected 830 draws with 262 tree batches and 532 instances. R4 selected 828 draws with 259 batches and 537 instances. Both logs retain that row. The real R4 observer agreed with its producer on all 2,519 views, including this one. This is separate from the M3 frame 51 difference. The evidence does not establish deterministic loading or identify a cause.

The isolation checks used the same executable. Default R4, R5 compatibility and the original native hybrid each qualified the 256-sample PiP smoke check. The N3 live, M1 texture-only, M2 surface and M3 foliage modes retained the expected marker sets and reproduced 52, 52, 52 and 65 earlier sample files respectively. No legacy mode implicitly enabled atmosphere.

**Contributors.** Modal Qwen4 35B at XHigh implemented the portable atmosphere capture and validation. Copilot MAI Code 2 at Medium implemented the shared math and D3D12 pass, including the fog varying and ordered products. MAI Code 2 at High isolated the reciprocal-square-root change. Mistral Large 4 at Low implemented the D3D11 reference, corrected the reflection checks and added the Python sky comparison. GPT-6.3 Astra at High defined the contracts, investigated the fog and arithmetic differences, ran integration and regression tests, reconstructed lighting independently and prepared the evidence and documentation.

**Working arrangement.** The N4 writers committed only assigned paths in a shared checkout. The coordinator used a private build tree with pinned dependencies and compared staged sources against Git. This differed from the plan's preference for separate worktrees. A worker pushed the M2 layout fix and tests through `c911e890c` to the intended native branch before the scheduled checkpoint. The archived fork rejected the push. Subsequent checkpoint verification confirmed the intended branch history. Research received the documentation and evidence separately.

### Recording provenance

The private recording build started from `459263f0c`. It changed only the sampling predicate and the capacity of the list of captured plays in the staged bridge. It kept the 11 verification plays and added the main view of every even play from 0 through 1900. The recording binary's SHA-256 was `91d9da2c020e88dc0bee8bceb8e15478d36cf9e8b1c15302c91da7f73eb2b45b`. Its route and all 65 original sample files matched the unmodified test build. The recording change is absent from both branches.

The FFmpeg input was 951 tightly packed 2560×1440 RGBA swap-chain readbacks. Encode in ascending play order at 50 fps with BT.709 conversion, H.264 and 4:2:0 sampling. The smaller copy uses a Lanczos downscale to 1280×720. Both files are silent and last 19.02 seconds. The capture intentionally incurs readback and disk overhead. Playback follows the fixed simulation clock. Use the lossless samples for verification and the video only for viewing.
