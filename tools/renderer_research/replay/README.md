# Typed fixture replay

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

[decode](replay.cpp) takes a validated or hand-constructed [fixture](../fixture/README.md), revalidates it, then converts ordered strings into owning [Scene values](replay.h). The caller can release the input after decoding. The decoder owns no device resources and stores no global frame state. Each backend can read the scene through a const reference for every repetition.

## Profile and identity

Only resource version 1 and shader token `synthetic-flat-v1` are supported. That token selects a contract implemented by embedded HLSL. There is no binary cache lookup. The viewport is 64×64 pixels. Each of frames 0 and 1 has three passes in shadow, main, PiP order. The reader enforces the order before the decoder maps positions to pass kinds. Preserve both checks if extending the profile.

A draw has three distinct identifiers. Material `opaque` maps to ordered identity 1 and `exotic` to 2. The mesh name selects the single vertex/index array. The pixel shader writes a separate object ID such as 11 for main. Do not join history by object ID or vector position. A real capture with repeated materials needs a new stable draw key and explicit handling for disappearing objects.

## Transforms and history

Matrices are row-major with translation at offsets 12–14. The shaders compute `float4(position,1) * world * view`. The draw range starts in indices, with signed base vertex in vertices. Bounds are clip-space data. The replays submit the selected range without a visibility pass.

Frame 1 selects the earlier frame by number, the pass by kind and each draw by unique identity. Previous view and world must equal those prior current matrices exactly after float conversion, including skipped draws. For PiP, current X translation is 0.5 and previous is 0.75. Substituting 0.5 in both is a stale-world error even with the right frame number. This checks CPU continuity only. There are no motion vectors or temporal textures.

## Reporting

`metadata(frame)` initializes frame number, ordered pass kinds and main/PiP history from the input. The backend appends visited identities, skipped identities and readback pixels. Copying these lists from the input would hide execution mistakes. See [the decision](../../../docs/renderer/decisions/0002-observability.md).

[Tests](tests.cpp) cover geometry, empty result lists, stale or absent history, ambiguous identities, draw reordering and unsupported dimensions. Run `ctest --test-dir $out -C Release -R "fixture_tests|replay_tests" --output-on-failure` after the [clean build](../../../docs/renderer/README.md). Decode errors throw `std::runtime_error` before graphics work.
