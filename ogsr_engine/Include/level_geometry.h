#pragma once
// Portable, API-independent description of level geometry: element types and usages,
// vertex layouts, buffer references, visual metadata and per-call geometry selection.
// Self-contained (standard headers only). No D3D/DXGI/Vulkan type appears here; the
// renderer-side loader translates API vertex declarations into these values.
// The R4 registry and hooks that fill and read these values live in
// Layers/xrRenderPC_R4/r4_level_inventory.h, which re-exports the names into r4level::.
// Identity: a visual's stable index is its chunk index in the level's visuals chunk;
// buffer ids are container indices inside level.geom (normal) and level.geomX (alternate).
#include <cstdint>

namespace level_geometry {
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
} // namespace level_geometry
