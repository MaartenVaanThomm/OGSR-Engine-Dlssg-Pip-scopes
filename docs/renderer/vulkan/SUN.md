# First-cascade static shadow replay

GPT-6.3 Astra (Codex, medium) · 13 December 2026 · Phase 3.2

The [four archives](../../../tools/vulkan_research/sun_proof.json) cover PiP and main sun0 at stationary offset 64, play frame 314. The cold run used frame 901 and warm used 886. Each selects the first eligible static indexed draw with at least 300 indices, a vertex shader, the resource-free dumb pixel shader, no tessellation or GS, and no colour target. In both lists this is the first recorded caster, base 28449, start 201231, count 339. The [ledger](sun.csv) records 24 accepted test invocations, including failing controls.

| Capture | View | D3D11 pixels written | Plain DXC differing pixels | Fused VS differing bytes |
|---|---|---:|---:|---:|
| Cold | PiP | 157529 | 24650 | 0 |
| Cold | Main | 158610 | 18951 | 0 |
| Warm | PiP | 157522 | 15244 | 0 |
| Warm | Main | 158603 | 23282 | 0 |

## Recording and attribution

The [audit](SHADOW_AUDIT.md) identified deferred recording as the obstacle to reusing immediate capture. The probe leaves the cascade on its original worker. It records staging copies of the vertex, index and VS constant buffers and D24S8 image before issue, then copies the depth image immediately after the indexed draw. Only the controlling thread maps these staging resources, after command-list execution and before releasing the context. The PiP image is therefore preserved before main reuses the map. A separate main opaque freeze from the same frame checks the original immediate-context selection path.

The engine supplies the current vertex layout and shader handles and the applied fixed state. The viewport is recorded at SetViewport, with an explicit full-size check. Scissored draws are excluded. Buffer offsets and R16 indices follow the single-stream backend setters. The per-context selection table cross-checks wrapper, hardware pointer and DXBC digest before submission. Direct context mutations outside the backend are outside this model. The archive intentionally omits resources unused by the reflected pair. Require the exact shader, binding and issue checks before replay. The API debug layer in the detached reference cannot validate the original recording process.

## Detached comparison

The original D3D11 debug replay reproduced every depth and stencil byte. The first runner incorrectly treated a single-line PowerShell transcript as a scalar. After fixing the parser, a fresh eight-run D3D11 set reproduced all four successes and four skipped draws. The same skipped draws on both Vulkan variants left the complete image unchanged and failed strict comparison. Vulkan validation and synchronization validation produced no diagnostics. The cold terrain regression remained exact on all five attachments.

The Vulkan path reuses the opaque upload, D24S8 split and merge, raster, viewport, depth and readback code. POSITION is a float3 at offset zero, stride 12. The vertex shader receives implicit w=1. The single 464-byte buffer is bound at zero. The only output of dumb.ps is constant zero to an unbound colour target. The pipeline therefore uses the vertex stage alone, with no colour attachments. This cannot cover alpha-tested casters. The original matrix product missed depth pixels. Reusing the ordered x/y/z/w fused transform from terrain fixed all four images on the measured RTX 3090 driver. No depth tolerance was used.

## Reproduction

Run captures only with the private D: launcher and a new pair of cache and output paths. The original local archives are immutable. Review candidate hash changes before replacing a pin. Each launcher acquires the shared lock separately for each test. The plain Vulkan command is expected to return a mismatch after collecting all eight runs.

```powershell
$r='D:/Build/OGSR-vulkan-research'
foreach ($mode in 'cold','warm') {
    pwsh -NoProfile -File tools/vulkan_research/run_capture.ps1 -Shadow -Mode $mode -Exe "$r/engine/bin_x64/xrEngine.exe" -Output "$r/sun-$mode-a" -Cache "$r/sun-cache-a"
}
python -B tools/vulkan_research/verify_sun.py
python -B tools/vulkan_research/lower_sun.py
pwsh -NoProfile -File tools/vulkan_research/run_sun.ps1 -Backend d3d -Output "$r/sun11-b"
pwsh -NoProfile -File tools/vulkan_research/run_sun.ps1 -Backend vk -Output "$r/sun-vk-a"
pwsh -NoProfile -File tools/vulkan_research/run_sun.ps1 -Backend fused -Output "$r/sun-fused-a"
& "$r/analysis/Scripts/python.exe" -B tools/vulkan_research/sun_ledger.py $r "$r/sun-check.csv"
```

This comparison covers one real caster per view. The whole-map R4 twin check remains separate. It does not extend Vulkan coverage to all cascades, dynamic geometry, alpha tests, the downstream shadow sampling pass, or moving views.
