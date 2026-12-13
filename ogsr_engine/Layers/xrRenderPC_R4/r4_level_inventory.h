#pragma once
// API-independent description of level geometry, for the opt-in -r4_level_inventory
// diagnostic (docs/DX12_NATIVE_PLAN.md N0/N2). No D3D/DXGI/Vulkan type appears here;
// only the loader (r4_loader.cpp) translates API vertex declarations into this form.
// Needs -r4_draw_capture -r4_stationary -r4_snapshot -r4_level_inventory (exact
// switches); otherwise every function below is a no-op and `active` stays false.
// Identity: a visual's stable index is its chunk index in the level's visuals chunk
// (CRender::Visuals); buffer ids are the container indices inside level.geom
// (normal set) and level.geomX (alternate set). Neither depends on encounter order.
// Threading: registration runs on the loading thread; select() is called from the
// render thread of its context (immediate or one deferred context) and writes only
// that context's capture state. Registry is read-only while a frame is captured.
// Pointers passed to visual() are lookup keys only: never dereferenced or exported.
// Output prefix is LEVELINV (see r4_draw_capture.cpp / r4_casters.cpp); the R4DRAW
// and R4CAST line formats are unchanged. Implementation: Claude Sonnet 5.5.
#include <cstddef>
#include <cstdint>

namespace r4level {
constexpr uint32_t unknown = 0xFFFFFFFFu;
constexpr unsigned maxElements = 32;

// Own numbering (not an API enum); the loader maps API values onto it.
enum ElementType : uint8_t {
    TypeUnknown, Float1, Float2, Float3, Float4, Color4x8, UByte4, Short2, Short4,
    UByte4N, Short2N, Short4N, UShort2N, UShort4N, UDec3, Dec3N, Float16x2, Float16x4
};
enum ElementUsage : uint8_t {
    UsageUnknown, Position, BlendWeight, BlendIndices, Normal, PointSize, TexCoord,
    Tangent, Binormal, TessFactor, PositionT, Color, Fog, Depth, Sample
};
inline const char* typeName(uint8_t t) {
    static const char* const n[] = {"unk", "f1", "f2", "f3", "f4", "c4u8", "u4", "s2", "s4",
        "u4n", "s2n", "s4n", "us2n", "us4n", "udec3", "dec3n", "h2", "h4"};
    return t < sizeof(n) / sizeof(n[0]) ? n[t] : "unk";
}
inline const char* usageName(uint8_t u) {
    static const char* const n[] = {"unk", "pos", "bw", "bi", "nrm", "psz", "tex", "tan", "bin",
        "tess", "post", "col", "fog", "dep", "smp"};
    return u < sizeof(n) / sizeof(n[0]) ? n[u] : "unk";
}
struct Element { uint8_t stream, type, usage, usageIndex, method; uint16_t offset; };
struct VertexLayout {
    uint32_t stride = 0, vertexCount = 0, elementCount = 0;
    bool truncated = false; // more elements than maxElements
    Element elements[maxElements];
};

// Which buffer containers and range a visual draws from, as loaded from the level.
struct GeometryRef {
    bool valid = false;            // false: visual owns its buffers or data not loaded from containers
    uint32_t vbId = unknown, ibId = unknown;
    uint32_t vBase = 0, vCount = 0, iBase = 0, iCount = 0;
    uint32_t lodCount = 0;         // slide-window count; 0 = not progressive
};
struct VisualMeta {
    uint32_t levelIndex = unknown, type = unknown, shaderId = 0; // shaderId 0 = none/unknown
    GeometryRef normal, alternate;                                // alternate.valid false = no fast path
};

enum class GeomSet : uint8_t { unknown, normal, alternate };
// What one Render call actually chose. lodId -1 = not progressive.
struct Selection {
    bool valid = false;
    GeomSet set = GeomSet::unknown;
    int32_t lodId = -1;
    uint32_t lodCount = 0, windowOffset = 0, windowVerts = 0, windowTris = 0;
};

extern bool active; // true only with -r4_level_inventory (and its prerequisites) in force

// True when the diagnostic is requested and valid. Safe to call at load time.
bool enabled();
// Loader adapter. Counts are reset by unload(); set indexes with alternate=false/true.
void beginVertexBuffers(bool alternate, uint32_t count);
void beginIndexBuffers(bool alternate, uint32_t count);
void vertexBuffer(bool alternate, uint32_t id, const VertexLayout& layout);
void indexBuffer(bool alternate, uint32_t id, uint32_t indexCount);
void shader(uint32_t id, const char* name);
void visual(const void* key, const VisualMeta& meta);
void unload();
// Called by a visual's Render for the context that is drawing it.
void select(unsigned contextId, const Selection& s);
// Capture-side helpers (used by r4_draw_capture.cpp and r4_casters.cpp, main thread).
const VisualMeta* find(const void* key);
void beginBlock(const char* kind, unsigned frame);   // prints "LEVELINV begin <kind> <frame> <visuals>"
// Writes the fields after the caller's own prefix: level type shader set vb ib baseV startI count
// lod lodCount winOffset winVerts winTris range; "-" = unknown, range = ok|bad|unk.
void describe(char* buf, size_t n, const void* visual, const Selection& sel, unsigned baseV, unsigned startI, unsigned count);
void endBlock(const char* kind, unsigned frame, unsigned count); // shaders used, buffers (draw only), end line
}
