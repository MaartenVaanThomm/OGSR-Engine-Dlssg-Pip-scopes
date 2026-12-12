# Offline opaque shader translation

**Author — gpt-6.1-terra (Codex, medium reasoning), runtime update by GPT-6.3 Astra (Codex)** · 12 December 2026

The pinned [opaque proof](../../../tools/vulkan_research/opaque_proof.json) stages were compiled from the dedicated install, with all root and recorded include hashes checked and the 20 macros passed in their pinned order. Run `python -B tools/vulkan_research/translate_opaque.py` from this checkout. It writes `D:/Build/OGSR-vulkan-research/translation/{vs,ps}.spv`, compile and validation logs, SPIR-V disassembly and SPIRV-Cross JSON. It uses Vulkan SDK 1.4.363.0 DXC, SPIRV-Tools and SPIRV-Cross, with the tool identities recorded in [SHADERS.md](SHADERS.md). DXC flags: `-spirv -fspv-target-env=vulkan1.3 -fvk-use-dx-layout -fvk-auto-shift-bindings -HV 2018 -Zpr`, profiles `vs_6_0`/`ps_6_0`, entry `main`, and per-class set-0 shifts b/t/s/u of 0/32/64/96 for VS and 16/32/64/96 for PS. No Y inversion flag is used. Both modules pass `spirv-val --target-env vulkan1.3` without scalar layout enabled. SHA-256: VS `65e04cd740413e759f75482a0ecf7339772dd49925abb6b40eb13a22e566f6c4`, PS `ab42b27f24c801a9810d3987f66010c7917b6e571d0d67b4dc52c5f999d4ab13`. DXC reports implicit vector truncations; see compile logs.

## Interfaces

VS inputs match the rebuilt pinned DXBC signature by semantic and type: location 0 NORMAL float4, 1 TANGENT float4, 2 BINORMAL float4, 3 TEXCOORD0 int2, 4 POSITION float4. These are shader types, not vertex buffer formats; the replay must map captured formats and offsets separately.

SPIR-V VS outputs and PS inputs agree by semantic, location and type: TEXCOORD0/1/2/3/4 at 0/1/2/3/4, TEXCOORD5 at 6, TEXCOORD8 at 7 and TEXCOORD9 at 8. The VS also declares TEXCOORD7 at 5; PS does not consume it. DXBC packs TEXCOORD0 and 5 into components of one register and has an unused TEXCOORD7; do not use DXBC register numbers as Vulkan locations. FXC warns the VS output is not completely initialized. The missing TEXCOORD7 is unused by PS; other behavioral effects remain to be tested. PS outputs locations 0–3 have types float4, float4, float2, float4, matching DXBC targets. The captured RT3 was preserved; configure captured output/write-mask state and verify it, rather than assuming declaration alone preserves it.

## Descriptor mapping

All are set 0. DXBC bindings below come from the captured archive's `vulkan_reflect.exe`; translated bindings are from SPIRV-Cross. DXC allocates implicit registers differently, so use this name mapping, not DXBC register plus a constant.

| Stage | Resource | DXBC | SPIR-V binding |
| --- | --- | --- | --- |
| VS | dynamic_transforms | b0 | 0 |
| PS | dynamic_transforms | b0 | 16 |
| PS | static_globals | b1 | 18 |
| PS | s_base | t0 | 32 |
| PS | s_mask | t1 | 40 |
| PS | s_dt_r, s_dt_g, s_dt_b, s_dt_a | t2–t5 | 41–44 |
| PS | s_dn_r, s_dn_g, s_dn_b, s_dn_a | t6–t9 | 45–48 |
| PS | s_puddles_normal, s_puddles_perlin, s_puddles_mask, s_rainsplash | t10–t13 | 60–63 |
| PS | smp_linear, smp_base | s0–s1 | 66–67 |

SPIR-V retains all 14 2D textures, two samplers and both PS buffers in the DXBC reflection. The VS and PS `dynamic_transforms` blocks have size 464; PS `static_globals` size 608. Every reflected member offset matches the DXBC reflection, including matrix offsets; matrix stride is 16. SPIR-V uses `ColMajor` decorations on transposed matrix types for HLSL row-major storage: do not infer a storage mismatch from that decoration alone. Actual numerical matrix behavior requires replay verification.

The DXBC signature and layouts were inspected from FXC disassembly rebuilt with the pinned options and macros; SHA-256 of both rebuilt binaries equals the pinned archive values. This is a CPU-only translation and reflection check, not evidence of equivalent rasterization, sampling, output writes or pixel results. The script checks the recorded source files but does not independently trace DXC include traversal or prove no additional include was opened; captured provenance and the previous FXC proof establish the source baseline.

## Runtime correction

The exploratory modules compiled with `-fspv-reflect` passed offline validation but declared SPV_GOOGLE_hlsl_functionality1 and SPV_GOOGLE_user_type without corresponding device extensions. Reject that launch. The hashes above identify the rebuilt modules without that switch. The runtime reads the documented binding map keyed by the two module hashes in the launcher. SPIRV-Cross still exposes names and bindings. The initial DXBC comparison was a manual inspection, not an automated equivalence test. See [opaque replay](OPAQUE_REPLAY.md) for the separate vertex arithmetic experiment.
