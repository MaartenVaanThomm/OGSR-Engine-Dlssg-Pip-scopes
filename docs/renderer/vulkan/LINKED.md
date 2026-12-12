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
