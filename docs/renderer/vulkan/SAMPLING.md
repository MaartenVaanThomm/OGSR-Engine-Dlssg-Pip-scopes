# Filtering boundary on the frozen terrain draw

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

The original 16× [draw](OPAQUE.md) still fails on RT0 and RT1. On the RTX 3090 we can reproduce a discrepancy with a single BC1 detail lookup on matched coordinates and explicit coarse gradients. The results constrain the next experiment. They do not identify a driver bug or a portable solution.

## Paired pixel shaders

[The same HLSL](../../../tools/vulkan_research/sampling.hlsl) compiles through FXC and DXC. Retain the original D3D11 VS and the Vulkan fused VS. TEXCOORD0 and TEXCOORD5 share a register in DXBC and occupy locations 0 and 6 in SPIR-V. During coordinate tests, store the four bytes of detail U as exact half integers in RT0 and V as normalized bytes in RT1. Compare both attachments byte for byte. During sample tests, RT0 holds the one-level BC3 base sample (t0) and RT1 holds the 12-level BC1 detail sample (t2) quantized to RGBA8. Both use s1. These probes omit the rest of the terrain shader, including its later UV adjustment.

With the cold draw, the default derivative probe differs at 380,395 U and 351,970 V pixels for X, and 379,845 U and 351,522 V pixels for Y. FXC emitted coarse operations, while DXC emitted unqualified derivatives. Explicit coarse derivatives eliminate all four differences. On both captures the raw detail coordinates and both explicit coarse gradients match bitwise. Even then the filtered detail values disagree.

| Detail lookup | Cold differing RT1 pixels | Warm differing RT1 pixels |
| --- | ---: | ---: |
| Implicit | 54,056 | 53,967 |
| Explicit level 0 | 0 | 0 |
| Default gradients | 135,146 | 133,219 |
| Coarse gradients | 54,056 | 53,967 |
| Fine gradients | 53,642 | 53,617 |

The base sample matches in every lookup above. The cold implicit and explicit coarse detail images have identical hashes within each API. The probes compare output precision only. A matching level-zero sample does not establish that every other mip is equivalent.

## Original PS with controlled sampler changes

The original s1 repeats on all axes, has bias −0.5 and uses 16× anisotropy. Each control changes one field on both APIs and uses the [motion variant](MOTION_PROBE.md). Each derived archive passed an independent D3D11 replay. All rows have exact motion, RT3 and D24S8.

| Cold s1 | RT0 differing pixels | RT1 differing pixels |
| --- | ---: | ---: |
| 1× | 25 | 0 |
| 2× | 233,960 | 413,527 |
| 4× | 105,083 | 231,393 |
| 8× | 59,439 | 221,446 |
| 16× original | 56,054 | 210,877 |
| 16× bias zero | 113,395 | 377,195 |

An exploratory Vulkan build passing through the captured negative minimum LOD instead of clamping to zero produced the original cold mismatch counts. The branch retains the clamp. Exclude sampler-cold-1, which selected linear for every case. The corrected sampler-cold-2 runner checks the actual requested D3D11 descriptor transcript before repeating the derived draw. No driver settings were changed. Next separate mip weights from within-level sampling with distinct solid colors per mip, then isolate the residual RT0 arithmetic.

## Reproduction

Use the [standalone build](OPAQUE_REPLAY.md), [motion modules](MOTION_PROBE.md) and fresh output paths. The PowerShell runner takes the shared mutex once per executable. All analysis and compilation are offline. Each case saves local input hashes, DXBC and SPIR-V paths where applicable, logs and readbacks. No derived archive replaces an original input.

~~~powershell
$r='D:/Build/OGSR-vulkan-research'
cmake --build "$r/standalone" --config Release --target frozen11 nativevk_opaque
python -B tools/vulkan_research/build_sampling.py
foreach($cap in 'cold','warm'){
    pwsh -File tools/vulkan_research/run_sampling_probe.ps1 -Capture $cap -Suite sampling -Output "$r/samples-$cap-1"
    pwsh -File tools/vulkan_research/run_sampling_probe.ps1 -Capture $cap -Suite derivatives -Output "$r/derivatives-$cap-1"
}
pwsh -File tools/vulkan_research/run_sampling_probe.ps1 -Capture cold -Suite sampler -Output "$r/sampler-cold-2"
~~~

## Solid-color mip control

Replace only the t2 BC1 payload in each paired lookup experiment. Every block selects the same RGB565 endpoint within a level. The red field is 2 × level + 1 and green alternates between 0 and 63. Keep all 12 levels, the existing texture dimensions and the original 16× sampler. Each D3D11 reference repeated exactly. Both APIs produced RGBA8 (8, 0, 0, 255) across the entire covered region at explicit level zero.

Implicit sampling differed at 56,444 of 1,006,126 cold pixels and 56,362 of 1,004,911 warm pixels. The explicit coarse images were byte-identical to their respective implicit images within each API. Maximum absolute differences were 9 red and 128 green codes on both runs. No differences outside coverage. Spatial variation within a mip is unnecessary to reproduce the discrepancy. The experiment implicates the effective blend of mip levels but does not distinguish an LOD calculation from a filtering optimization. Next vary the gradient magnitude and aspect ratio independently using known inputs.

~~~powershell
foreach($cap in 'cold','warm'){
    pwsh -File tools/vulkan_research/run_sampling_probe.ps1 -Capture $cap -Suite mips -Output "$r/mips-$cap-1"
}
& "$r/analysis/Scripts/python.exe" -B tools/vulkan_research/analyze_mips.py "$r/mips-cold-1" "$r/mips-warm-1"
~~~
