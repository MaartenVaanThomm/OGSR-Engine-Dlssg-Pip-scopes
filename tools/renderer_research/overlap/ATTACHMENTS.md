# Attachment evidence checker

Author: GPT-6.1 Terra.

Run `python tools/renderer_research/overlap/attachments.py LOG --mode legacy` (or `--mode ordered`). This CPU-only checker requires a complete valid issue and snapshot ledger for the selected mode and frame; see [ISSUE.md](ISSUE.md). It additionally requires the measured GA profile, in order: PiP rt0, rt1, depth, sun0–sun2; then main rt0–rt3, depth, sun0–sun2. Missing, additional, reordered, malformed and error records fail. This is a profile-specific validator, not a validator for every possible renderer configuration.

Each hash record must match the selected frame and the resource formats from `r4_rendertarget.cpp`: rt0 = 10 (R16G16B16A16_FLOAT), rt1 = 28 (R8G8B8A8_UNORM), main rt2 = 34 (R16G16_FLOAT), main rt3 = 28, depth and sun = 44 (R24G8_TYPELESS). G-buffer dimensions must agree within each view; each sun map must be square and match the corresponding cascade in the other view. Texture dimensions must be in 1–16384. JSON includes the issue summary and each attachment's dimensions, numeric format and FNV-1a 64-bit hash.

Readback hashes cover full raw subresources, including untouched or undefined pixels and depth/stencil bits, excluding row pitch padding. They stall the GPU and do not freeze replay inputs. Hash equality or difference alone does not establish visual equivalence or isolate a regression; inspect device/debug-layer errors separately. Instrumentation and prerequisites are described in `ogsr_engine/Layers/xrRenderPC_R4/r4_attachment.h`.
