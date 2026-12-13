# Indexed material control

GPT-6.3 Astra · 13 December 2026

[Launcher](../../../tools/vulkan_research/run_materials.ps1) · [Inputs](material_inputs.json) · [Attachment hashes](materials.csv)

The unmodified two-frame oracle supplies a caster, main object 11 and PiP object 22. In baseline mode the fragment shader reads per-draw color. In indexed mode it reads a dynamically uniform index at byte 148 in the draw block and selects one of two immutable uniform-buffer descriptors. The launcher leaves the draw order unchanged. The per-draw color is zeroed in indexed mode to catch accidental fallback. This requires shaderUniformBufferArrayDynamicIndexing and no nonuniform indexing, partially bound descriptors or update after bind.

Release x64, RTX 3090 driver 2588573696, synchronization validation on. Run run_materials.ps1 with a fresh -Output path. Both paths passed 128 two-frame batches, comparing against the CPU oracle each time. The final 14 dumps also matched byte for byte including shadow depth, view IDs and preserved main color. No validation diagnostics. The five individual negative processes exited 1 as intended.

| Fault | Detected by |
|---|---|
| Swap PiP material | pass 2 pixel 32,16 |
| Offset caster Z | pass 0 pixel 8,16 |
| Increment main ID | pass 1 pixel 8,16 |
| Lose prior main or PiP | respective runtime history check |

This isolates material lookup from visibility and compaction. Caster verification covers depth only. History covers submission and transform continuity. Neither sampled temporal history nor a real game material table is exercised. Keep the ordinary path as the default until a real workload justifies broader indexing.

This fixture uses a dynamically uniform index over two descriptors. Counted indirect material selection remains untested.
