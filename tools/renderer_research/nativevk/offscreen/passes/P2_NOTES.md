# Track P2 notes: particles, glass, distortion

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

## For N8

- R4's `particle.ps` writes a second target, the heat image (`SV_Target1`: luminance in green where alpha > 0.2), bound with the scene at `r4_rendertarget_phase_combine.cpp:189`. The offscreen particle pass does not write it. It is outside N7's normal view (thermal and night vision).

## For V5: readers of `rt_Generic_0` alpha after the forward pass

Paths under `Game/Resources_SoC_1.0006/gamedata/shaders/r3/` and `ogsr_engine/Layers/`.

| Where | What it does with alpha |
|---|---|
| `postprocess_taa.ps:104` | Reads history `.w` as the previous motion magnitude. History is normally TAA's own output, but after a history reset it is a copy of `rt_Generic_0` (`xrRender/RenderTargetPhaseAA.cpp:23`), so with TAA the first frame reads the forward alpha. |
| `combine_distort.ps:17`, `combine_tonemap.ps:13,71` | Copy it through unchanged; no decision uses it. |
| `ssss_mrmnwar_display.ps:35` | Arithmetic into output alpha only. |
| SMAA neighbourhood blend (`smaa_neighbour_blend.ps:34`) | Filtered along with rgb. |
| DLSS and FSR colour input (`xrRender/RenderTargetPhaseAA.cpp:407,799`) | Whether the SDKs read alpha: unverified. |

`bloom_build.ps`, `3dss.s` readers and `combine_2_naa.ps` take rgb only. The volumetric combine writes rgb only (`r4_rendertarget_phase_combine.cpp:678`). The search covered readers bound to `$user$generic0` and the `s_image` users in r3; shaders that receive it by other names are not covered.
