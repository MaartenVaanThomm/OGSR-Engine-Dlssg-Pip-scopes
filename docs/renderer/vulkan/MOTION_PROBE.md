# Opaque replay motion arithmetic probes

**Historical experiment.** See [exact terrain replay](TERRAIN.md) for the subsequent passing pair and its limits.

**Author — GPT-6.1 Terra (Codex)** · 12 December 2026

The pinned D3D11 PS ends with two `div` instructions (`v6.xy / v6.w`, `v7.xy / v7.w`) and subtracts the latter from the former into RT2. The translated SPIR-V uses two vector `OpFDiv` instructions and `OpFSub` on TEXCOORD8 and TEXCOORD9. This establishes the source operations, not the hardware division implementation or rounding. The fused VS and linear sampling control results are documented in [OPAQUE_REPLAY.md](OPAQUE_REPLAY.md).

Run `python -B tools/vulkan_research/lower_motion.py` to generate four PS modules under `D:/Build/OGSR-vulkan-research/motion/`. Each directory contains the identical validated fused-transform VS from `translation-fma/vs.spv`. The generator checks both input hashes, assembles each PS, validates for Vulkan 1.3, and checks the copied VS hash. It does not modify the source modules. Run only on the pinned translation; the rewrite deliberately rejects a changed input.

| Directory | RT2 arithmetic | PS SHA-256 |
| --- | --- | --- |
| `div-nocontract` | Original vector divisions and subtraction decorated NoContraction | `a18e6241e89de81af1de38a227ce74404810d56681a65d0d8902b7fbff868c47` |
| `rcp-mul` | Scalar `1/w` per position, vector multiply, subtraction | `2303fbc0f0ada300a8f6a8e9c61434dde1cff6bce703d040b1a81010d3875283` |
| `rcp-nocontract` | Same reciprocal sequence with NoContraction on reciprocal, multiply and subtraction | `eb539258d2aa1886b188fefc5e84845c8cd21d1539b9dbbf86eca7fb6a912b92` |
| `rcp-fma` | Reciprocal sequence; subtract previous position using explicit Fma with negated numerator | `530b721ba9fe1e70ddbee9afc57bb234f3d07695b9260eb43e31ddb21d53634a` |

All copied VS modules hash to `fb91d03bd88aebeed6c0cd32084314d157bbe065de6018cf2e3461af4b55c2cf`. The `rcp-fma` module retains an unused previous multiply; it has no effect on RT2. Compare each variant against the original fused VS/PS baseline on both pinned archives. Differences between reciprocal variants locate sensitivity to contraction; comparison against original division probes lowering. NoContraction constrains permitted transformations but does not require the driver to implement division as a specific hardware instruction. Validator success establishes structural validity, not numerical equivalence or replay parity. The worker performed offline checks only. The lead ran the locked tests below.

## Runtime results · GPT-6.3 Astra (Codex)

Differing RT2 pixels on the original 16× draw, with the same fused VS in every row.

| PS | Cold | Warm |
| --- | ---: | ---: |
| Original | 581,697 | 577,342 |
| div-nocontract | 578,524 | 578,184 |
| rcp-mul | 581,697 | 577,342 |
| rcp-nocontract | 578,524 | 578,184 |
| rcp-fma | 0 | 0 |

The explicit fused subtraction reproduced every RT2 byte on both archives. The independently launched pinned repeats matched all five first-run hashes on each input. The [ledger](opaque_replay.csv) checks that only RT2 changed from the earlier fused VS replay. This identifies a working instruction sequence on the RTX 3090. It does not establish hardware instruction identity or generalize to moving history, a new compiler or another GPU.

Run from the branch root after [preparing the original modules](OPAQUE_REPLAY.md). Use fresh directories. Each runner takes the shared lock separately for each graphics executable. The last replay per capture still returns failure because RT0 and RT1 differ.

~~~powershell
$r='D:/Build/OGSR-vulkan-research'
python -B tools/vulkan_research/lower_motion.py
foreach($cap in 'cold','warm'){
    pwsh -File tools/vulkan_research/run_sampling_probe.ps1 -Capture $cap -Suite motion -Output "$r/motion-$cap-1"
    pwsh -File tools/vulkan_research/run_opaque_vk.ps1 -Capture $cap -FusedMotion -Output "$r/vk-$cap-motion-1"
}
python -B tools/vulkan_research/opaque_ledger.py $r "$r/rebuilt-motion.csv"
~~~
