# Frozen draw handoff and detached reference

**Author — GPT-6.3 Astra (Codex, medium)** · 12 December 2026

**Historical DX12 archive** · The detached control passed. Its wrapper selection remains unknown. [New R4 captures](OPAQUE.md) verify their own source selection. For the branch handoff see [Build and launch](../../VULKAN_HANDOFF.md).

## Historical preflight

The initial offline preparation used the published DX12 checkpoint [cd3c4f40f](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/cd3c4f40f109c152f75931a3cb7f4b18228cd03a/tools/renderer_research/frozen). At that point the producer had yet to be integrated and the detached control had yet to run.

## What was checked

Exported tools/renderer_research with git archive at that revision into D:/Build/OGSR-vulkan-research/handoff-cd3c4f40f. Copied only draw.bin, LN64/game.log and freeze.json from E:/Build/r4-p3-freeze-8a0cc05c7-0. The Python freeze checker recomputed the archive SHA-256 and matched the full JSON ledger. The C++ frozen::read path separately checked the payload checksum and structure. MSVC 19.44 Release x64 built frozen11. The format, velocity and depth-plane CPU tests passed 3/3.

The log at line 1173 identifies frame 680, main view 1, ordinal 0, base vertex 51659, first index 496878 and 339 indices. The issue ledger gives object 1, material 1, pass index 0 and shadow 0. Archive SHA-256 is `c35bc355f3c548613e815c4dfb9514f890f860d23665aa0061f7b5b7b2d31932`.

## A real alias in the historical shader cache

An offline inspection helper wrote the exact vs.code and ps.code byte vectors from frozen::read to private files. SDK 10.0.26100.0 FXC /dumpbin reported the bindings below. The geometry stage was empty. These counts agree with the serialized stage counts. Slot-by-slot layout and content validation is still required.

| Stage | Bytes | SHA-256 | Reflected bindings |
| --- | ---: | --- | --- |
| VS | 3028 | `61ae79ebc12822a472f57385bb8cf453bad254284fbb5d1cb9973ec3d451ce77` | dynamic_transforms b0 |
| PS | 11004 | `c7a64aa39ee00a8eb6a84623e61416c2371388fa234d4f1ac9c7bca2f26e2f27` | dynamic_transforms b0, static_globals b1, s0–1, t0–13 |

For each regular file under the archived R4 smoke install's _appdata_/shaders_cache with size equal to the stage size plus eight, compare the suffix after the first two little-endian uint32 fields to the entire stage byte vector. Check the second field against CRC32 of that suffix. The following three matches were present during the read-only scan. The cache is mutable and independent of the frozen archive.

| Relative cache key | Preprocessed CRC32 | Bytecode CRC32 |
| --- | ---: | ---: |
| deffer_base_bump_d-hq.vs/main-vs_5_0-8 | 203610780 | 1310589666 |
| deffer_impl_flat_d.vs/main-vs_5_0-8 | 4291178955 | 1310589666 |
| deffer_impl_flat_d.ps/main-ps_5_0-8 | 213932018 | 1504542624 |

The two VS payloads are byte-identical. This is a many-to-one compile result, with no evidence of a SHA-256 collision. Choosing a filename by material resemblance or taking the first cache hit would hide the ambiguity. Even the single PS candidate does not prove which source tree was used at capture.

## Consequence for Phase 2

At [shader_compile](../../../ogsr_engine/Layers/xrRenderPC_R4/r4.cpp) record the actual source, ordered definitions, entry, target, flags and resolved include bytes for that invocation. Preserve preprocessing provenance on the cache-hit path as well as compilation. Link the selected creation record to the bound D3D11 object and the frozen stage. The DX12 metadata helper currently stores the code bytes. Preserve existing readers and distinguish aliases with a versioned side record. Reject absent or ambiguous associations. Exercise both VS aliases as a regression case. Keep the original archive as a detached control even if a new instrumented capture is required.

## Phase 2.1–2.2 · Detached opaque control

Commit 7443098cb imported the eight engine files, frozen subtree and two overlap scripts from cd3c4f40f. A staged tree comparison against that revision was empty for those paths. Only the frozen subdirectory registration was merged into the existing research CMake project. The producer selects one actual indexed submission, captures its bound state and pre-draw contents on the immediate context, then reads back post-draw contents before writing the archive. The selected ordinal includes unsupported calls. A failure cannot advance to a more convenient draw. This branch has exercised the reader on an existing capture. A fresh engine capture is pending.

Build Release x64 with RESEARCH_VULKAN enabled as in [standalone](STANDALONE.md). Use the private directory described above and run from the worktree root.

~~~powershell
$b = 'D:/Build/OGSR-vulkan-research/standalone'
cmake --build $b --config Release --target frozen_capture frozen11 frozen_format_test frozen_depth_planes_test frozen_velocity_test vulkan_opaque_digest vulkan_reflect
ctest --test-dir $b -C Release -R '^(frozen_.*_test|overlap_python_tests)$' --output-on-failure --no-tests=error
pwsh -NoProfile -File tools/vulkan_research/test_reflect.ps1
pwsh -NoProfile -File tools/vulkan_research/run_opaque_control.ps1
~~~

The first four CPU suites passed. Reflection accepted the archived VS and PS, then rejected missing t0, s0 or b0, short b0, an incorrect view dimension, PS bytecode in VS and a missing VS output. The [test](../../../tools/vulkan_research/test_reflect.ps1) requires a specific diagnostic for each. This checks variable ranges against captured buffer lengths. Independent HLSL layout, resource content semantics and SPIR-V parity are still open. See the [wrapper and cache audit](PROVENANCE_AUDIT.md).

The [runner](../../../tools/vulkan_research/run_opaque_control.ps1) checks the original log hash and full issue ledger, verifies two stage and ten attachment [SHA-256 digests](../../../tools/vulkan_research/opaque.sha256) offline, then takes a fresh mutex for each synchronous process. Each attachment line identifies role, numeric DXGI resource format, dimensions, byte count and hash of the single tightly packed subresource. These are archive digests. The detached hardware debug device independently copied its results to staging and compared every logical byte against those post-draw contents. It did not log its adapter identity. No performance inference follows.

The first complete series is under D:/Build/OGSR-vulkan-research/control-20261212-201310. The final runner with the offline digest gate repeated all four outcomes in control-20261212-201408. The executable SHA-256 was ddaac34ffce4676048696c5cdb577d2f61202d229f6374c11bb076a6030c3cf1. Both normal processes returned zero with zero differing bytes across all five outputs. The two faults exited 1 with the exact archived [transcripts](../../../tools/vulkan_research/opaque_control.json). No D3D11 error or corruption message appeared.

| 2560×1440 attachment | Normal changed pixels | Skip mismatched bytes | Current as history mismatched bytes |
| --- | ---: | ---: | ---: |
| RT0 | 1,005,924 | 8,035,820 | 0 |
| RT1 | 1,005,924 | 4,023,682 | 0 |
| RT2 velocity | 1,005,620 | 2,238,463 | 3,518,906 |
| RT3 | 0 | 0 | 0 |
| Packed depth and stencil | 1,005,924 | 4,015,811 | 0 |

Require exact bytes for this detached D3D11 control. RT3 demonstrates preservation only. Replacing the previous matrix at offset 208 with the current one at offset 0 changed velocity alone. Retain the original draw as a regression control. A new capture with verified source identity will need its own hashes, repeated reference and predeclared comparison rules before Vulkan replay.
