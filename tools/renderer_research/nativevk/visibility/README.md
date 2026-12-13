# Phase 4.2 · Vulkan GPU visibility and indirect draws

**Author — Claude Sonnet 5.5 (Claude Code)**, 13 December 2026. The frustum shader (`../../visibility/cull.hlsl`, `bins.hlsli`), `geometry.{h,cpp}` and the frozen oracle were written by the DX12 branch (GPT-6.3 Astra, Codex). `cull.hlsl` also carries a `VISVK_DOUBLE` variant (double-precision corner math, built here as `CSMain64.spv` from `CSMain` with `-DVISVK_DOUBLE=1`, used for `--subdivide` runs that need `shaderFloat64`); the default `CSMain` path is unchanged. `../device.h` is reused for the validation callback, `shader()`, `Buffer` and `Target`.

**Verified on RTX 3090** for the five dataset cases (results: [VISIBILITY.md](../../../../docs/renderer/vulkan/VISIBILITY.md)). The `--edges` cases and the compaction faults below are new and have **not** been run on a GPU yet. Inputs: [VISIBILITY_INPUTS.md](../../../../docs/renderer/vulkan/VISIBILITY_INPUTS.md).

## Build

Enabled by the native Vulkan build. The directory reuses the `visibility_geometry` target when it exists and builds `../../visibility/geometry.cpp` itself otherwise. It needs `dxc` (SPIR-V codegen) and `glslc` from the Vulkan SDK.

| Target | Purpose |
| --- | --- |
| `visibility_vk` | GPU test, Vulkan 1.3 |
| `visibility_vk_logic_test` | GPU-free tests (CTest name `visibility_vk_logic_test`) |

Offline check used here: a wrapper project outside the repo (`D:/Build/OGSR-vulkan-research/build-vis/wrap`) that adds only this directory. Build is clean at `/W4`. The logic test with the frozen dataset passes (CPU double reference equals the oracle rows and bins for all five cases; the host model of the compaction reproduces the ordered visible lists).

## CLI

~~~text
visibility_vk --dataset D:/Build/OGSR-vulkan-research/visibility-inputs/tree [--cases all|synthetic,swapped,L064,L0192,L0319]
visibility_vk --geometry g.bin [--mask oracle.mask] [--name N]      # no --mask: CPU double reference computed here
visibility_vk --edges                                               # synthetic identity cases, see Edge cases
  [--shaders DIR]   default: the build directory holding the .spv files
  [--size 512]      square integer ID image, 64..4096
  [--fault none|swap-views|undercount|reverse-slots|rotate]   any fault must FAIL (harness self-check)
  [--json FILE]     also stdout; stderr has PASS/FAIL and failing checks
  [--dump DIR]      raw R32 little-endian images <case>_<view>_<mode>.u32
visibility_vk_logic_test [<tree>]    # or env VISVK_DATASET; without a path the dataset part is skipped
~~~

Exit code: 0 all checks passed, 1 a check failed, 2 usage or device error. Needs a Vulkan 1.3 device with `multiDrawIndirect`, `drawIndirectCount`, dynamic rendering and synchronization2, plus the Khronos validation layer. Any validation error fails the case.

## Design

Per case, one submission computes and renders everything:

1. Upload `geometry.bin` only: one camera block (272 B) and the 28-byte leaf rows. No expected bits.
2. `CSMain` is `cull.hlsl` unchanged, compiled with `-spirv -fvk-use-dx-layout` (row stride 28, checked in the SPIR-V) and register shifts (b0 to binding 0, t0 to 1, u0..u6 to 2..8). It writes masks and the fixed 64-leaf bins.
3. `CompactMain` (`cull_vk.hlsl`), one thread per leaf, writes per view
   - **fixed list:** N `VkDrawIndexedIndirectCommand`s in input order, `instanceCount` 0 or 1;
   - **counted list:** visible commands only at slot = (sum of earlier groups' bin counts) + (visible leaves before it in its group). Order is preserved with no atomics. Thread 0 writes the two draw counts.
   A leaf's box is 8 vertices. Command `vertexOffset = 8 * leaf`, so `gl_VertexIndex / 8` is the leaf in `raster.vert`. No first-instance feature is needed.
4. Per view, `raster.vert/frag` draws boxes into a 512x512 `R32_UINT` image with depth, writing the leaf ID (0 = background). Same pipeline and state for all modes:

| Mode | Call | Role |
| --- | --- | --- |
| direct | `vkCmdDrawIndexed` per visible CPU oracle leaf | reference |
| fixed | `vkCmdDrawIndexedIndirect`, N commands | candidate |
| counted | `vkCmdDrawIndexedIndirectCount`, GPU count | candidate |
| full | indirect, all N leaves | control |
| one | indirect-count, one command; the leaf covering most pixels of `full` | control |
| zero | indirect-count with a host buffer holding 0 | control |

`one` is chosen from the `full` image, so a second submission renders it.

### Checks (per case, both views)

| Check | Meaning |
| --- | --- |
| `masks_match_oracle` | ID and both bits of every leaf equal the frozen oracle |
| `bins_match_oracle` | count and ordered IDs of every bin, and untouched slots stay at the `0xFFFFFFFF` sentinel |
| `direct_commands_*` | every command well formed, `instanceCount` equals the oracle flag |
| `counted_count_*`, `counted_commands_*`, `counted_ids_ordered_*` | GPU count and ordered ID sequence equal the oracle visible list |
| `counted_tail_untouched_*` | no write past the count |
| `direct_ids_equal_counted_*` | instanced entries of the fixed list equal the counted list |
| `pixels_direct_equals_counted_*` | exact integer equality |
| `pixels_counted_equals_full_*` | conservative culling changes no pixel |
| `pixel_ids_are_visible_*` | every ID in the image is in the oracle's visible set |
| `control_full_nonblank_*`, `control_zero_blank_*`, `control_one_single_leaf_*`, `control_one_differs_from_full_*` | controls behave, and are not vacuous |
| `validation_errors_zero` | no validation or synchronization-validation error |

## Edge cases (`--edges`)

Six synthetic cases, no input files: zero, one and all leaves visible, each for N=64 (one group) and N=128 (two groups). View and projection are identity, so a box is visible iff it overlaps x,y in [-1,1] and z in [0,1]. Leaves are non-overlapping boxes on a grid (IDs 1..N); hidden leaves are moved to x 3..5, beyond the right plane. In `one` the visible leaf is index 37 (N=64) or 70 (N=128, second group, so the group offset matters). The oracle is the CPU double reference; `edge_visible_count_{pip,main}` additionally requires exactly 0, 1 or N visible leaves, independent of the shader.

`control_full_nonblank_*` now expects a blank direct image when the oracle visible set is empty (and nonblank otherwise), so the zero case cannot pass with a vacuous or wrongly lit image. `control_one_differs_from_full_*` stays vacuous (reported as such) when at most one ID is visible. The zero case also has an empty counted list: `counted_tail_untouched_*` then covers every slot.

## Compaction faults (`--fault`)

`CompactMain` takes a fault code in the push constant. Every fault stays inside the command lists (no out-of-bounds write) and is meant to be caught by the host checks; a run with a fault passes the harness only if it exits 1.

| Fault | Effect | Caught by |
| --- | --- | --- |
| `swap-views` | PiP uses main flags and vice versa | masks/counts/IDs, pixels |
| `undercount` | draw count = total - 1 (0 stays 0) | `counted_count_*`, `counted_ids_ordered_*`, `counted_tail_untouched_*`, pixels |
| `reverse-slots` | slot = total - 1 - (offset + rank) | `counted_ids_ordered_*` (needs 2 or more visible; no-op for 0 or 1) |
| `rotate` | rotate slots by one | `counted_ids_ordered_*` (two or more visible leaves) |

Faults that need 2 or more visible leaves do nothing in the zero and one cases, so a fault run over `--edges` fails through the other cases. The edge runs confirmed the order and count failures on RTX 3090.

## Limitations

- **GPU status.** The five dataset cases passed on the RTX 3090 with synchronization validation (see `VISIBILITY.md`); that run also covered the HLSL row-major mapping and the GLSL `row_major` block through the mask and pixel comparisons. `--edges` and the `undercount`, `reverse-slots` and `rotate` faults are built and SPIR-V validated (`spirv-val --target-env vulkan1.3`) and were exercised on RTX 3090. See docs/renderer/vulkan/edges.
- The pixel checks are relative (direct vs counted vs full) and by membership in the oracle set. There is no independent CPU rasteriser, so a shared rendering error that affects all modes equally would not be seen. IDs, bins and masks are checked against the CPU oracle.
- Binary32 GPU math can differ from the double-precision oracle at grazing planes. Differences are reported, not tolerated.
- Buffers are host-visible and coherent, one submission per phase, timing is wall clock around `submit` and not a performance measurement. Phase 4.2 here establishes correctness only.
- Rendering covers static leaves as boxes. Portals, occlusion, LOD, lens scissor, shadow visibility, materials and the PiP static slot 4 (leaf 3) control path are outside it.
- Compaction scans earlier groups' counts per thread (O(groups)); fine for 665 leaves, not a scalable design. Leaf count is capped at 65535 by `geometry.cpp`.
- One draw state and one 36-index box. Real draw lists with per-draw material, vertex and index ranges are the next step.
