# Exact detached terrain replay · 3.1

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · implementation 183f8e471

On the RTX 3090, driver ID 2588573696, the same pinned terrain pair reproduced all four color attachments and packed D24S8 byte for byte. The [40-row ledger](terrain.csv) covers five positive launches and three skipped draws. The original D3D11 reference bytes and Vulkan readbacks have independent hashes. No tolerance, substitution of output data, reduced anisotropy or modified capture was used for the passing runs.

| Archive | Covered pixels | Positive launches | Differing bytes | Skipped draw |
| --- | ---: | ---: | ---: | --- |
| [Cold](OPAQUE.md) | 1,006,126 | 2 | 0 | detected |
| [Warm](OPAQUE.md) | 1,004,911 | 2 | 0 | detected |
| [Historical DX12 handoff](HANDOFF.md) | 1,005,924 | 1 | 0 | detected |

The historical input was tested after the shader hashes were fixed. Its DXBC matches the pair, but historical wrapper selection remains unknown. All three cover the same stationary terrain draw. The skip runs returned the expected failure, preserved every initial byte and disagreed with the reference on RT0, RT1, RT2 and depth/stencil. RT3 is untouched by this draw. All eight launches used validation and synchronization validation without reported diagnostics. Cold and warm refer to the R4 shader cache during capture. No pipeline timing or Vulkan cache claim follows.

## What made the difference

1. Retain the [fused vertex transform](OPAQUE_REPLAY.md) and [motion arithmetic](MOTION_PROBE.md). The original sampler and DXC arithmetic still fail in the earlier records.
2. [Solid mip tags](SAMPLING.md) exposed different blending on both captures. A separate grid exercised 256 minor lengths from 1/32 to 8 texels and 128 aspect ratios from 1 to 32.75 in steps of 0.25, with axis-aligned gradients and a fixed UV. Every cell had 25–37 occurrences under the cold stencil mask. Identical repetitions were required. Of 32,768 cells, 21,573 differed, including square footprints. At widths 2, 4 and 8 with ratio 1, the D3D11 green tag was 127, while Vulkan gave 255, 0 and 255. This suggested a shift in the transition between levels. An initial grid shader failed D3D11 linkage because SV_Position landed in v0. Exclude grid-cold-1. Retaining the frozen signature put it in v8.
3. Changing only Vulkan s1 bias from −0.5 to −0.75 in a dedicated diagnostic matched every grid cell. This also eliminated all RT1 differences on the two original captures, leaving 17 and 16 mismatched RT0 pixels in the normal channels. The offset is empirical. No driver setting changed. Neither its cause nor applicability to another driver is established.
4. [Ordered normal arithmetic](../../../tools/vulkan_research/lower_normal.py) made the blend, tangent dot products, position offset and squared-length accumulation explicit. On the adjusted cold sampler this left eight pixels. Rewriting the mask sum still left eight cold and thirteen warm. Expanding the **vertex** tangent-basis matrix product into ordered fused accumulations with the ordered PS eliminated all remaining differences on both. The mask rewrite is unnecessary.
5. The final [terrain shader](../../../tools/vulkan_research/lower_terrain.py) keeps the captured 16× sampler descriptor and applies the same −0.25 correction as a shader Bias operand at all 14 implicit s1 sites. Three linear s0 samples remain unchanged. The fixed-state conversion retains its existing minimum LOD clamp. The ordinary replay path uses no diagnostic sampler override. It verifies the measured GPU and driver and pins both modules. This is a shader-specific translation for the tested configuration. It is not a general sampler policy, a live renderer or a performance result.

## Reproduction

Use fresh output directories, the [private inputs](OPAQUE.md), [standalone build](OPAQUE_REPLAY.md) and historical archive. The runners acquire the shared mutex for each graphics process through exit. Run the other steps offline. The assembler and validator use the pinned Vulkan SDK. Original shader compilation still emits the previously recorded FXC warnings.

~~~powershell
$r='D:/Build/OGSR-vulkan-research'
cmake --build "$r/standalone" --config Release --target frozen11 nativevk_opaque opaque_state_test
python -B tools/vulkan_research/verify_proof.py "$r/cold-a" "$r/warm-a"
python -B tools/vulkan_research/translate_opaque.py
python -B tools/vulkan_research/lower_transform.py
python -B tools/vulkan_research/lower_motion.py
python -B tools/vulkan_research/lower_normal.py
python -B tools/vulkan_research/lower_terrain.py
foreach($cap in 'cold','warm','historical'){
    pwsh -File tools/vulkan_research/run_opaque_vk.ps1 -Capture $cap -Terrain -Output "$r/vk-$cap-terrain-1"
    if($cap -ne 'historical'){
        pwsh -File tools/vulkan_research/run_opaque_vk.ps1 -Capture $cap -Terrain -Output "$r/vk-$cap-terrain-2"
    }
    pwsh -File tools/vulkan_research/run_opaque_vk.ps1 -Capture $cap -Terrain -Mode skip -Output "$r/vk-$cap-terrain-skip"
}
python -B tools/vulkan_research/terrain_ledger.py $r "$r/terrain-check.csv" "$r/terrain/nativevk_opaque.exe"
~~~

The ledger requires the same executable across launches. The optional third argument selects the archived 3.1 executable. Omit it for new runs using the current build. A rebuild may change its hash. To reproduce the exploratory grid and bias control separately, use the same archived shader tools and directory layout.

~~~powershell
python -B tools/vulkan_research/build_sampling.py
pwsh -File tools/vulkan_research/run_sampling_probe.ps1 -Capture cold -Suite grid -Output "$r/grid-cold-2"
pwsh -File tools/vulkan_research/run_sampling_probe.ps1 -Capture cold -Suite encoding -Output "$r/encoding-cold-1"
foreach($cap in 'cold','warm'){
    foreach($suite in 'bias','basis'){
        pwsh -File tools/vulkan_research/run_sampling_probe.ps1 -Capture $cap -Suite $suite -Output "$r/$suite-$cap-1"
    }
}
foreach($dir in 'grid-cold-2','bias-cold-1'){
    & "$r/analysis/Scripts/python.exe" -B tools/vulkan_research/analyze_grid.py "$r/$dir"
}
~~~
