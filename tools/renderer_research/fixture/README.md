# Renderer fixture v1 contract

**Author — GPT-6.1 Terra (Codex)** · 12 December 2026

This is a synthetic, API-independent fixture, not a game capture. UTF-8 ASCII subset, LF or CRLF, whitespace-separated tokens; no comments, quoting, or optional records. Records occur in the order shown in `example.fixture`; counts precede variable arrays. The final `end` must be the last record; blank lines are rejected. IDs and hash tokens are nonempty ASCII letters, digits, `_`, `-`, or `.`. Numbers are decimal, finite, and use the classic locale. Unknown versions, records, enum values, trailing tokens, bad counts, duplicate IDs and invalid references are errors. Readers impose limits of 4096 records per array and 16 MiB per file.

Resources carry stable IDs, versions, kinds and shader content hashes (synthetic identifiers here, not cryptographic digests). Mesh vertices are float3 in D3D clip space; indices are zero-based uint32. Draw ranges use index offset/count and signed base vertex. Matrices are row-major 4x4; vectors multiply on the left. Bounds are min/max float3 in clip space. The viewport is shared by all views; each view declares current/previous view-projection matrices. Draws declare current/previous world matrices, bounds, geometry range, material and shader references. Frames have ordered passes; pass targets and clears are explicit. `none` is the absent-resource/history sentinel. History names a previous frame and the same view. Unsupported materials use `unsupported` and a non-`none` reason: draws using them must declare `skip`, never silently disappear. Supported opaque draws use `draw` and reason `none`.

The fixture's viewport is 64×64, D3D viewport mapping (x right, y down, depth 0..1). Clears: RGBA8_UNORM (0,0,0,255), R32_UINT 0, D32_FLOAT 1; depth comparison LESS, culling disabled. A depth-only shadow pass precedes main and pip in each frame. All passes clear their own targets. The indexed quad covers [8,32)×[16,48) in frame 0, [16,40)×[16,48) in frame 1 in main and shadow; PiP reflects each final rectangle around x=32. Depth is 0.25. Main writes red and ID 11; PiP writes green and ID 22. Frame 0 has no history; frame 1 refers to frame 0 per view. Clear and interior colour/ID samples are exact; depth tolerance is 1e-6. Boundary rasterization is not an interior sample. No performance target is asserted by this synthetic fixture.

`fixture.h` exposes `renderer_fixture::read`, `write`, and `validate`, returning errors via `std::runtime_error`. `read` accepts an input stream, `write` validates before serializing to an output stream. In-memory structs retain record order. The example is the normative concrete layout; the API exposes all fields. Unsupported records are data, not an instruction to render. Integrators must report skipped draws and their reasons. V1 deliberately excludes textures, blending, stencil, motion vectors, real shader binaries and GPU handles.

## Records and fields

| Record | Fields in order |
| --- | --- |
| `fixture`, `viewport` | version; width height |
| `resources`, `resource` | count; ID kind version shader-hash-or-none |
| `mesh`, `vertex`, `index` | mesh-ID vertex-count index-count; xyz; index |
| `materials`, `material` | count; ID opaque-or-unsupported fallback-reason |
| `frames`, `frame` | count; frame-number pass-count |
| `pass` | view-ID kind history-frame-or-none color-target-or-none ID-target-or-none depth-target color-format ID-format depth-format clear-R clear-G clear-B clear-A clear-ID clear-depth comparison cull draw-count |
| `view` | current view-projection matrix, previous view-projection matrix |
| `draw` | mesh-ID material-ID shader-ID first-index index-count base-vertex RGBA object-ID draw-or-skip fallback-reason topology |
| `transform`, `bounds` | current world matrix then previous world matrix; min xyz max xyz |
| `end` | no fields |

V1 supports one mesh record, three ordered passes named `shadow`, `main`, `pip` per frame and previous-frame history only. A pass cannot resume drawing after a skipped fallback. Integer values are limited to signed 32-bit range in this implementation. Shader hashes are opaque stable tokens; the synthetic value is a placeholder, not a hash of a binary. `Fixture::records` stores ordered `Record` values, with string fields in the table order; callers convert numeric tokens after validation. The writer emits canonical single-space-separated LF records.

For a parent CMake project call `include(CTest)` at the top level and `add_subdirectory(fixture)`; standalone: `cmake -S tools/renderer_research/fixture -B <build>`, `cmake --build <build> --config Release`, `ctest --test-dir <build> -C Release --output-on-failure`.

**Review fixes — GPT-6.1 Terra (Codex)** · Frozen target bindings are shadow (`none`, `none`, `depth`), main (`main_color`, `main_id`, `depth`) and PiP (`pip_color`, `main_id`, `depth`). Each skipped exotic draw overlaps its opaque draw at depth 0.125 with blue color and ID 99, so an accidental submission changes the result even with LESS depth testing. Its previous world transform also contains the nearer depth translation. Typed replay rejects missing or ambiguous historical draw identities and previous view or world matrices that differ from the corresponding prior pass or draw. Replay metadata initializes pass kinds and histories only; backends populate draw and skip IDs and images from observed work.
