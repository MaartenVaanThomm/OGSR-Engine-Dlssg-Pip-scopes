# Linked PiP reference for Phase 3.2

GPT-6.3 Astra (Codex, medium) · 12 December 2026

## What the archive establishes

Reused the published DX12 capture, issue checks, duplicate and motion probes, colour analysis and D3D11 replay from `03f2cda194a1377fb0fe3bc7ab84986a37a5fb1b` relative to `cd3c4f40f`. The Vulkan branch keeps its wrapper checks, opaque diagnostics and pinned single-draw transcript. The frozen format is unchanged. No DX12 working files or game install were edited. The imported motion and duplicate modes have CPU test coverage here. They have not been exercised in this branch's game runs.

The two private R4 launches use offset 192, GS ordinal 2 and a private shader cache. In each launch, the final PiP tonemap triangle writes one 2560×1440 RGBA16F target. The immediate context then exposes that same resource at lens PS slot 5. The bridge checks COM identity and the issue parser checks frame, order, ordinal and link. Detached replay checks descriptor and byte continuity, then binds the newly rendered producer image. A separate copy of the captured SRV would defeat the poison control.

[Stage evidence](../../../tools/vulkan_research/linked_proof.json) covers the producer VS and PS and lens VS, GS and PS, including source, macros, includes, compiler, archive and attachment hashes. The VS wrapper `3dss_reticle_0` selects `3dss_reticle.vs` with `SKIN_0=1`. All five cold misses and warm hits reproduced the corresponding DXBC with FXC. FXC reports truncations and potentially uninitialized variables including PiP sampling helpers. Matching bytecode does not resolve these warnings.

[Binding table](../../../tools/vulkan_research/linked_bindings.json) values are triples of D3D shader input type, DXBC slot and Vulkan binding in set 0. Type 0 means constant buffer, 2 texture and 3 sampler. Both captures produced the same table. DXC Vulkan 1.3 validation passed for five modules. The offline checks compare stage interfaces, resource names and types, unique bindings and member offsets. They do not prove matrix interpretation or image equivalence. In particular `s_prev_frame` is t5 in D3D11 and binding 61 in Vulkan. GS globals use binding 132. No terrain correction is applied.

## Detached D3D11 measurements

The debug device used frozen11 SHA-256 `a38227f3ee061103dc2b509bd51154d4daff9d6ec441b51ab9063127570c6e58`. The first harness assumed stderr was last. PowerShell interleaved streams, so the corrected harness checks the failure message independently. The repeated strict runs reproduced each numerical transcript. Both producers were byte exact. Neither lens was byte exact.

| Cache | Engine frame | Producer changed pixels | Lens changed pixels | Lens differing pixels / bytes | Max absolute / half ULP | Skip / poisoned mismatched bytes |
|---|---:|---:|---:|---:|---:|---:|
| Cold | 1021 | 263664 | 215303 | 297 / 350 | 0.001220703125 / 5 | 1192371 / 999884 |
| Warm | 1012 | 357083 | 215302 | 318 / 358 | 0.0009765625 / 4 | 1193706 / 999857 |

Both passed the existing [DX12 colour bounds](../../../tools/renderer_research/frozen/colour.h) with no unchanged-pixel or outside-scissor discrepancies. The maximum cold green error was at (1124,823), warm at (1245,783). Alpha matched exactly. These are diagnostic D3D11 bounds only. The cause remains open. Compare Vulkan against both game and detached images, preserve strict reporting and test clipping and reuse separately before claiming parity. Shadow capture is still excluded by the imported indexed draw hook.

## Reproduction

Use fresh output names for new launches. The saved pin refers to the original pair. New frame IDs, run files or hashes require a separate candidate and review. The two PowerShell entry points own the shared test lock per launch through cleanup. All Python commands are offline.

```powershell
$r='D:/Build/OGSR-vulkan-research'
foreach ($mode in 'cold','warm') {
    pwsh -NoProfile -File tools/vulkan_research/run_capture.ps1 -LinkedLens -Mode $mode -Exe "$r/engine/bin_x64/xrEngine.exe" -Output "$r/link-$mode-a" -Cache "$r/link-cache-a"
    if ($LASTEXITCODE) { throw 'Capture failed' }
}
python -B tools/vulkan_research/verify_linked.py "$r/link-cold-a" "$r/link-warm-a"
python -B tools/vulkan_research/translate_opaque.py --linked
python -B tools/vulkan_research/linked_bindings.py "$r/link-cold-a"
python -B tools/vulkan_research/linked_bindings.py "$r/link-warm-a"
pwsh -NoProfile -File tools/vulkan_research/run_linked11.ps1 -Cold "$r/link-cold-a" -Warm "$r/link-warm-a" -Evidence "$r/linked11-b"
```

The runner accepts a reported strict lens mismatch for investigation. Its exit code indicates the expected control behavior and bounded comparison. Inspect both strict transcripts for equality. The original opaque normal, repeat, skip and history transcripts still match under `control-20261212-220312`.

## Vulkan linked experiment

The [replayer](../../../tools/renderer_research/nativevk/linked.cpp) uses the real tonemap triangle, restores the lens destination before alpha blending and consumes the same producer image through binding 61. The pinned pair has no DSV. The captured depth and stencil settings therefore have no effect. The producer uses scissor [896,1658) × [388,1055). The lens uses the full viewport with depth range 0–0.02 and an active geometry shader. Source alpha and inverse source alpha weight both RGB and alpha. The first pair lacked the Vulkan 1.3 shader demotion feature required by the lens PS. Validation rejected both. They are excluded.

The [ledger](linked.csv) covers fourteen corrected launches on RTX 3090 driver 2588573696 with synchronization validation and no reported diagnostics. Cold and warm refer to the R4 cache at capture time. Each experiment starts a fresh Vulkan process. Strict parity failed.

| Cache | Stage | Pixels / bytes differing from game | Pixels differing from detached D3D11 | Max absolute error vs game | Max binary16 steps |
| --- | --- | ---: | ---: | ---: | ---: |
| Cold | Producer | 496 / 498 | 496 | 0.00048828125 | 1 |
| Warm | Producer | 547 / 549 | 547 | 0.00048828125 | 2 |
| Cold | Lens | 32671 / 62447 | 32552 | 0.00714111328125 | 258 |
| Warm | Lens | 33655 / 64024 | 33540 | 0.007232666015625 | 258 |

Both lens runs changed one extra pixel at (1031,631) relative to their initial image. A change mask cannot distinguish a fragment that rewrites the previous value from one that never covered the pixel. Both largest absolute lens errors occur in red at (1140,915). Both maximum step distances occur in green at (1203,500).

| Control | Cold / warm result | Interpretation |
| --- | --- | --- |
| Skip lens | Zero writes detected, initial hashes restored | The output comparison catches a missing draw. |
| Clear the live producer to magenta after readback | 184074 / 184667 differing lens pixels against the game, both hashes changed from ordinary replay | The lens reads the produced image. |
| Remove producer scissor | 3178146 extra writes outside the rectangle each time, identical lens hashes | A final lens comparison alone misses this clipping error. |
| Replace live t5 with archived game texels | 32530 / 33560 differing lens pixels | Most discrepancies survive perfect producer input. This diagnostic cannot satisfy the live-link requirement. |
| Ordered fused VS products | 31573 / 33655 differing lens pixels | Only the cold result improves. The worst step distance stays at 258. |
| Change lens anisotropic s2 bias from −0.5 to −0.75 | Both original lens hashes unchanged | The terrain adjustment gives no benefit here. |

Next isolate the lens PS and GS against the [DX12 precision experiment](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/8e14ed2e6/docs/renderer/decisions/0016-lens-precision.md) using matched inputs in all arms. Retain the original failures. Shadow, independent histories and multi-frame target recycling remain open.

### Reproduce the diagnostic series

Build nativevk_linked and linked_state_test in the existing standalone Release build. Use fresh directories. The normal and diagnostic launches below deliberately return nonzero on strict mismatch. Inspect the validation log before comparing the files. A clean validation log alone does not grant parity. Each launcher owns the mutex per process. Keep builds, shader lowering and NumPy comparisons outside it.

```powershell
$r='D:/Build/OGSR-vulkan-research'
$py="$r/analysis/Scripts/python.exe"
python -B tools/vulkan_research/lower_lens.py
pwsh -NoProfile -File tools/vulkan_research/run_linked11.ps1 -Cold "$r/link-cold-a" -Warm "$r/link-warm-a" -Evidence "$r/d3d-repeat" -Dump
foreach ($cache in 'cold','warm') {
    $a="$r/link-$cache-a/draw.bin"
    & "$r/standalone/nativevk/Release/linked_state_test.exe" "$a.source" $a
    $base="$r/repeat-$cache"
    pwsh -NoProfile -File tools/vulkan_research/run_linked_vk.ps1 -Capture $cache -Output $base
    & $py -B tools/vulkan_research/analyze_linked.py $base --dump-base "$r/d3d-repeat/$cache"
    foreach ($case in 'skip','poison','unclip','bias','archived') {
        pwsh -NoProfile -File tools/vulkan_research/run_linked_vk.ps1 -Capture $cache -Output "$base-$case" -Mode $case -Baseline $base
    }
    pwsh -NoProfile -File tools/vulkan_research/run_linked_vk.ps1 -Capture $cache -Output "$base-fma" -FusedLens
}
& $py -B tools/vulkan_research/linked_ledger.py $r "$r/linked-check.csv"
```

The last command audits the original local evidence under vk-linked-{cache}-{case}-2, with suffix 3 for archived and bias after adding those diagnostic switches. The two interleaved D3D11 dumps per cache used stem linked-dump-{cache}-1/pair. The comparator checks every interleaved reference texel against the same game's reference before using the detached output.

## Precision experiment at offset 101

GPT-6.3 Astra (Codex, medium) · 13 December 2026

Imported the [DX12 overlay generator](../../../tools/renderer_research/frozen/lens_precision.py) unchanged from 84349433b. The test marks VS and GS hpos, w_P and v_P and PS reticle_tc precise. The launcher checks the installed originals against tracked sources, checks the replacement hashes, and restores and hashes each original in its cleanup block. Only the private D: install was staged. The permanent game sources remain unchanged.

[Offset 101 pin](../../../tools/vulkan_research/precise-101.json) covers the cold and warm archives, all five SPIR-V modules and a digest over the full linked proof. Offline FXC rebuilt all five stages byte for byte. Cache misses became hits. The GS grew from 7276 to 7572 bytes. The producer permutation, lens includes, macros, interface checks and resource mappings matched the baseline. FXC truncation and possibly uninitialized value warnings remain. The three VS position products carry NoContraction in SPIR-V and precise dp4 instructions in DXBC. These decorations alone do not establish equal arithmetic.

| Cache / frame | Producer differing pixels D3D11 / Vulkan | Lens differing pixels D3D11 / Vulkan | Vulkan lens bytes | Vulkan vs detached lens pixels |
|---|---:|---:|---:|---:|
| Cold / 940 | 0 / 500 | 19 / 30569 | 60527 | 30565 |
| Warm / 887 | 0 / 560 | 35 / 31936 | 61547 | 31927 |

Each API is compared with its own capture's game output. Detached strict D3D11 repeated the same 20 and 38 lens byte differences. Both passed the inherited linked-colour test. Skip and poisoned-source failed in both runs. Vulkan build 032613c56d2245a3f5389d1011cc8a125000d3260c44dffcd4693ac29cbdec01 produced no validation diagnostics and failed strict comparison in both runs. Each had one additional changed lens pixel at (1031,631), a maximum of 258 binary16 steps in blue at (1204,500), and peak absolute error in red at (1140,915). Different offsets and launches preclude a paired improvement claim against offset 192. The persistent errors rule out this overlay alone as a fix. Reserve 217 and 273 for a candidate that passes 101. Do not adopt a tolerance or change game defaults.

### Reproduction

Use fresh output paths for new captures. The recorded pair is immutable. New captures require independent candidate review and fresh pins. The verifier reconstructs absolute source paths relative to the dedicated install and reads source and includes from the offline mirror. Keep that mirror outside the game.

```powershell
$r='D:/Build/OGSR-vulkan-research'
Copy-Item D:/Gry/OGSR-GA-vulkan-research/gamedata/shaders "$r/precise-shaders" -Recurse
python -B tools/renderer_research/frozen/lens_precision.py "$r/precise-overlay"
Copy-Item "$r/precise-overlay/*" "$r/precise-shaders/r3" -Force
foreach ($m in 'cold','warm') {
    pwsh -NoProfile -File tools/vulkan_research/run_capture.ps1 -LinkedLens -Precise -Offset 101 -Mode $m -Exe "$r/engine/bin_x64/xrEngine.exe" -Output "$r/precise-101-$m" -Cache "$r/precise-101-cache"
}
python -B tools/vulkan_research/verify_precise.py 101 --candidate
python -B tools/vulkan_research/verify_precise.py 101
pwsh -NoProfile -File tools/vulkan_research/run_linked11.ps1 -Cold "$r/precise-101-cold" -Warm "$r/precise-101-warm" -Evidence "$r/precise-101-d3d" -Dump -PreciseOffset 101
foreach ($m in 'cold','warm') {
    pwsh -NoProfile -File tools/vulkan_research/run_linked_vk.ps1 -Capture $m -PreciseOffset 101 -Output "$r/precise-101-vk-$m"
    & "$r/analysis/Scripts/python.exe" -B tools/vulkan_research/analyze_linked.py "$r/precise-101-vk-$m" --dump-base "$r/precise-101-d3d/$m"
}
```

The last two commands in the loop return failure on the observed differences. Inspect validation and process status separately.
