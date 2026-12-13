# Phase 3 boundary · partial replay, strict comparison failed

GPT-6.3 Astra · 13 December 2026

The [terrain](TERRAIN.md), [sun](SUN.md) and [lifetime](LIFETIME_SETUP.md) results stand. The linked lens and lighting differences and absence of independent final images block 3.2 and 3.3. No new tolerances were introduced.

## Moving terrain

[Cold](../../../tools/vulkan_research/moving_cold.json) and [warm](../../../tools/vulkan_research/moving_warm.json) were captured with -Moving -Offset 192 -LensTrace, ordinal 0 on the private install. Both used the same compiler hashes as terrain. The validator normalizes upper-case PowerShell input digests and absent optional expected hashes. The warm launch additionally required the VS/PS hashes from the cold one. All four cold shader pairs were misses. Check cache status per stage in the manifests.

| Launch | Frames | PiP changed position pixels | Main changed position pixels |
|---|---|---|---|
| Cold | 1026–1027 | 78,961 / 78,924 | 957,933 / 956,774 |
| Warm | 1014–1015 | 80,068 / 80,007 | 957,699 / 956,393 |

All [64 readbacks](moving.csv) across 16 detached processes matched the captured after-images, including packed depth/stencil and main velocity. The initial PiP trial matched bytes but raised two unbound fragment output warnings. [The PiP specialization](../../../tools/vulkan_research/lower_pip.py) removes only the two unused output variables, declarations and stores from the pinned terrain module. The full rerun was clean. Both views bind the same mesh and material. Both have previous W and V matching their own prior frame. PiP previous P matches the prior main P and differs from prior PiP P. Replay initializes every draw from its own archive. It cannot establish independent temporal accumulation.

## Lighting

[Cold and warm proof](../../../tools/vulkan_research/light_proof.json) covers stub_screen_space and combine_1. The archived full-screen triangle samples two environment cubemaps. The Vulkan path uploads six faces in D3D subresource order and applies captured blend and D24S8 stencil state. [Metrics and image hashes](light.json) cover both paired replays and four skip controls. D3D11 matched exactly. Vulkan changed the same 3,509,748 and 3,514,401 pixels with zero changed-mask differences, exact packed depth/stencil and respectively 1,235 and 1,219 unequal RGBA16F pixels. Maximum channel differences were one and two binary16 steps respectively. Both fail. These are separate stationary launches, not the output of the moving sequence.

Build frozen11 normally. Build nativevk_linked and nativevk_opaque with the MSBuild OutDir set to D:/Build/OGSR-vulkan-research/motion-build/ to keep outstanding probes on the original binaries. Use run_light.ps1 with -Backend d3d and vk separately and run_moving.ps1 with fresh output directories. Each runner acquires the shared lock for each process. Use light_ledger.py with the build root for offline comparison.

## Lens localization

[Paired probes](lens_probes.csv) run with blend disabled and archived t5 on both APIs. White matches exactly on 228,999 pixels. Interpolated tc0 differs at 37. The unmodified shader differs on 32,881 pixels and changes one extra Vulkan pixel. Neutralizing procedural grain reduces the mismatch to 27,128 pixels and reduces maximum shared-pixel error from 0.007141 to 0.002441. It does not repair the coverage discrepancy. The grain and bezel-alpha probes implicate the outer ring. They do not prove a single cause. The scope_tc diagnostic is excluded because D3D11 emitted 1,826 nonfinite binary16 components, first at (1298,490). Several early returns follow the original bezel branch, so their outputs still include that branch. The diagnostic derivative and dot-product variants in lower_lens_ps.py have only been validated offline.

Use lens_probes.py and run_lens_probe.ps1, then analyze_lens_probes.py over the finite cases in the CSV. Preserve [the original linked failures](LINKED.md). No source override or diagnostic shader is accepted as production output.
