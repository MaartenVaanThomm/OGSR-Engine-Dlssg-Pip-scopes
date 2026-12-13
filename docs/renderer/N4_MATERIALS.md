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
