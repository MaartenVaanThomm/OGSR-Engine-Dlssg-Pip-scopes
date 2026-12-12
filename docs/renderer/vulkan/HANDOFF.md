# Frozen draw handoff preflight

**Author — GPT-6.3 Astra (Codex, medium)** · 12 December 2026

This offline preparation uses the published DX12 checkpoint [cd3c4f40f](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/cd3c4f40f109c152f75931a3cb7f4b18228cd03a/tools/renderer_research/frozen). It earns no Phase 2 milestones. The producer still needs review and integration. Detached D3D11 output and shader provenance remain unverified.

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
