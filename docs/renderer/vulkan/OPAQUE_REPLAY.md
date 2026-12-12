# First real opaque Vulkan replay

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · implementation a4addbb7d

**Phase 3.1 remains open.** Two [pinned R4 draws](OPAQUE.md) ran on RTX 3090 with Vulkan 1.3 dynamic rendering and synchronization validation. The fused vertex variant matches all packed depth and stencil bytes, the untouched RT3 and the reference coverage on both archives. Three other targets differ. The exact reference gate still rejects both launches. This is detached replay only.

## Differing pixels out of 3,686,400

| Input and variant | RT0 normal and position | RT1 color | RT2 motion | RT3 | Packed D24S8 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cold DXC | 694,527 | 545,587 | 1,000,821 | 0 | 848,056 |
| Warm DXC | 779,866 | 579,960 | 997,072 | 0 | 968,240 |
| Cold fused VS | 56,054 | 210,877 | 581,697 | 0 | 0 |
| Warm fused VS | 55,997 | 210,413 | 577,342 | 0 | 0 |
| Cold fused VS and linear control | 25 | 0 | 581,697 | 0 | 0 |
| Warm fused VS and linear control | 27 | 0 | 577,342 | 0 | 0 |

[Ledger](opaque_replay.csv) includes archive, transcript, initial, expected and actual SHA-256 per output. Output 4 is packed depth and stencil. The cold unmodified DXC repeat produced five identical output hashes. Both skip controls restored every initial byte, matching the prior D3D11 mismatch counts. All nine recorded Vulkan runs had clean validation logs. Exclude the earlier invalid reflection-extension experiment described in [translation](TRANSLATION.md).

## What changed the result

1. **Vertex evaluation.** Straight DXC missed three cold stencil pixels. On warm it reproduced the mask but differed at 968,240 depth pixels. Use the original D3D11 VS binary with stream output before clipping to observe current, previous and jittered positions for 339 indexed vertices. Two captures per archive reproduced the same stream hashes. Of 48 sequential product-order and contraction candidates, only x, y, z, w with fused accumulation reproduced all 2,712 current and previous components per archive. Fused jitter matched both captures. Nonfused jitter missed three warm components. The CPU model uses float64 intermediates and float32 rounding on this sample.
2. **Controlled change.** [The VS experiment](../../../tools/vulkan_research/lower_transform.py) expands three matrix products in the pinned disassembly and makes jitter explicit with GLSL.std.450 Fma. The assembled module validates and hashes to fb91d03bd88aebeed6c0cd32084314d157bbe065de6018cf2e3461af4b55c2cf. It consumes live vertex data and constants. No reference positions are substituted. This is a shader-specific diagnostic dependent on the compiler and driver. After this change the 1,006,126 cold and 1,004,911 warm covered pixels match exactly. No color differences outside reference coverage.
3. **Sampling.** With the original anisotropic s1 at 16×, the worst RT1 channel delta was 35 UNORM codes on each archive. The largest RT0 component errors were 0.3894043 cold and 0.3129883 warm. In a separate D3D11 replay change only s1 to linear min/mag/mip with anisotropy 1. Write a new archive and verify it by repeating the D3D11 draw. Replay that archive in Vulkan with the fused VS. RT1 becomes exact and RT0 falls to 25 and 27 differing pixels. This locates sensitivity to filtering. It does not distinguish driver policy from differences in coordinates, derivatives or mip selection. The linear references cannot replace either original capture.
4. **Motion.** After the VS change the largest RT2 component difference on either archive is one binary16 subnormal step, at most 0.000076294 horizontal and 0.000042916 vertical pixels. The sampling control leaves these counts unchanged. The DX12 investigation's separate stationary policy is informative. No tolerance was adopted here.

## Reproduction

Use the private D: tree and the [pinned inputs](OPAQUE.md). Build with the standalone configuration and the Vulkan SDK from [the sweep](SHADERS.md). The runners acquire the shared mutex for each executable through exit. Never wrap them in a second lock. Use fresh output directories. Both normal and fused comparisons currently return failure as intended. The control runner reports differences without awarding parity.

```powershell
$r='D:/Build/OGSR-vulkan-research'
cmake --build "$r/standalone" --config Release --target frozen11 nativevk_opaque opaque_vs11 opaque_state_test nativevk_fixture
python -B tools/vulkan_research/verify_proof.py "$r/cold-a" "$r/warm-a"
python -B tools/vulkan_research/translate_opaque.py
python -B tools/vulkan_research/lower_transform.py
foreach($cap in 'cold','warm'){
    pwsh -File tools/vulkan_research/run_opaque_vk.ps1 -Capture $cap -Output "$r/vk-$cap-normal-2"
    pwsh -File tools/vulkan_research/run_opaque_vk.ps1 -Capture $cap -Mode skip -Output "$r/vk-$cap-skip-2"
    pwsh -File tools/vulkan_research/run_opaque_vk.ps1 -Capture $cap -FusedTransform -Output "$r/vk-$cap-fma-1"
    pwsh -File tools/vulkan_research/run_sampling_probe.ps1 -Capture $cap -Output "$r/sampling-$cap"
    & "$r/analysis/Scripts/python.exe" tools/vulkan_research/probe_transform.py "$r/sampling-$cap/stream.bin"
    & "$r/analysis/Scripts/python.exe" tools/vulkan_research/analyze_opaque.py "$r/vk-$cap-fma-1"
}
pwsh -File tools/vulkan_research/run_opaque_vk.ps1 -Capture cold -Output "$r/vk-cold-normal-3"
python -B tools/vulkan_research/opaque_ledger.py $r "$r/rebuilt.csv"
```

Offline diagnostics used NumPy 2.5.5 in the local analysis venv. The ledger hashes raw logs, so line endings and driver messages matter. The local raw dumps remain private. All nine named CPU suites passed. Both archive-specific fixed-state tests passed, including rejection cases. The refactored standalone fixture completed 128 two-frame repetitions with all 14 attachments matching archived WARP.

## Next discriminating tests

Compare sampled values, UVs and gradients using a small diagnostic PS on both APIs, starting with the base and detail textures. Isolate single-mip and explicit-LOD paths before comparing implicit anisotropic filtering. Check the original sampler state and driver overrides. Separately test projection division and contraction with the verified VS. Repeat the original captures after any fix. Keep shadow, PiP and linked history work downstream of a documented parity decision.
