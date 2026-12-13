// Portable level-reader CPU tests: fixture coverage, decoded fields and corruption.
// Author: DeepSeek V4.1 Flash (T3 Code) - 13 December 2026.
// Revised by the same author, 13 December 2026: fixture graph order corrected, decoded
// field assertions added, geom/geomx corruption tested independently.
//
// Fixture facts used by the bytes below:
//   * every visual stores its ogf_header as the payload of an OGF_HEADER chunk,
//   * sector chunks carry the real sector ids 0 and 1, not 0 twice,
//   * the shader table starts with the reserved empty entry followed by valid
//     "shader/texture" strings,
//   * MT_PROGRESSIVE uses inline OGF_SWIDATA (FProgressive.cpp:37-46); the global
//     fsL_SWIS table is exercised separately on MT_TREE_PM (FTreeVisual.cpp:287-303),
//   * one empty (zero-triangle and zero-vertex) window is a valid fixture value.
//
// Contract under test:
//   #include "../ogsr_engine/Include/level_reader.h"
//   namespace level_reader
//   struct Level            // default constructible
//   inline bool decode(const std::vector<uint8_t>& level,
//                      const std::vector<uint8_t>& geom,
//                      const std::vector<uint8_t>& geomx,
//                      Level& out, std::string& error);
//
// The accepted synthetic variants return true with an empty error string and are checked
// field by field (header, shaders, graph, windows, buffers, sectors, portals, digests).
// Each negative test starts from a valid fixture and changes exactly one field, so a
// rejection is attributable to that field. The graph is a DAG whose links always point to
// a lower visual id, because the engine loads children before their parent.
//
// The MT_TREE_PM fixture covers the geometry and global-SWI path only and deliberately
// omits OGF_TREEDEF2 instancing data, which is outside the level-reader contract; add it
// if the reader starts requiring tree instancing chunks.
//
// Synthetic bytes follow the real engine formats, no engine headers or assets:
//   level      fsL_HEADER/fsL_SHADERS/fsL_VISUALS/fsL_PORTALS/fsL_SECTORS chunks
//              (ogsr_engine/xr_3da/xrLevel.h; Layers/xrRenderPC_R4/r4_loader.cpp
//              CRender::level_Load/LoadSectors)
//   shaders    u32 count, then NUL-terminated strings; entry 0 is the reserved empty
//              string and every other entry is a "shader/texture" pair, split at the
//              first '/' by CRender::level_Load (r4_loader.cpp)
//   ogf header xrOGF format 4, MT type, shader id, bbox, bsphere; 44-byte payload of an
//              OGF_HEADER chunk (xr_3da/fmesh.h, ogf_header)
//   visuals    OGF_GCONTAINER (normal buffers), OGF_FASTPATH (alternate buffers),
//              OGF_SWIDATA (inline windows), OGF_SWICONTAINER (global table id)
//              (r4_loader.cpp LoadVisuals; FVisual.cpp; FProgressive.cpp)
//   hierarchy  OGF_CHILDREN_L: u32 count + u32 visual ids (FHierrarhyVisual::Load)
//   portal     u16 sector_front, u16 sector_back, svector<Fvector,6> = six inline
//              vertices followed by a u32 count (r__sector.h CPortal::level_portal_data_t,
//              FixedVector.h svector)
//   sectors    fsL_SECTORS holds one chunk per sector; the chunk id is the sector id and
//              the payload holds fsP_Portals (u16 portal ids) and fsP_Root (u32 visual id)
//   geometry   fsL_VB/fsL_IB/fsL_SWIS as decoded by r4_loader.cpp LoadBuffers/LoadSWIs;
//              packed D3DVERTEXELEMENT9 declarations ending in D3DDECL_END. level.geom
//              holds the normal set, level.geomx the alternate set. A global SWI item is
//              16 reserved bytes, a u32 window count, then the windows.

#include "mini_test.h"

#include "../ogsr_engine/Include/level_reader.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace
{
using Bytes = std::vector<uint8_t>;

// Real chunk ids (fsL_Chunks, OGF_Chunks, fsESectorChunks).
constexpr uint32_t kChunkHeader = 1;
constexpr uint32_t kChunkShaders = 2;
constexpr uint32_t kChunkVisuals = 3;
constexpr uint32_t kChunkPortals = 4;
constexpr uint32_t kChunkSectors = 8;
constexpr uint32_t kChunkVb = 9;
constexpr uint32_t kChunkIb = 10;
constexpr uint32_t kChunkSwis = 11;

constexpr uint32_t kOgfHeader = 1;
constexpr uint32_t kOgfSwiData = 6;
constexpr uint32_t kOgfChildrenLink = 10;
constexpr uint32_t kOgfSwiContainer = 20;
constexpr uint32_t kOgfGContainer = 21;
constexpr uint32_t kOgfFastPath = 22;

constexpr uint32_t kSectorPortals = 1; // fsP_Portals
constexpr uint32_t kSectorRoot = 2;    // fsP_Root

constexpr uint16_t kLevelVersion = 14; // XRCL_PRODUCTION_VERSION
constexpr uint16_t kLevelQuality = 1;  // ebqHigh
constexpr uint8_t kOgfFormatVersion = 4;
constexpr uint8_t kOgfTypeNormal = 0;      // MT_NORMAL
constexpr uint8_t kOgfTypeHierarchy = 1;   // MT_HIERRARHY
constexpr uint8_t kOgfTypeProgressive = 2; // MT_PROGRESSIVE
constexpr uint8_t kOgfTypeTreePm = 11;     // MT_TREE_PM

constexpr uint8_t kSentinelStream = 0xFF;
constexpr uint8_t kSentinelType = 17; // D3DDECLTYPE_UNUSED

void PutU8(Bytes& b, uint8_t v)
{
    b.push_back(v);
}

void PutU16(Bytes& b, uint16_t v)
{
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void PutU32(Bytes& b, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i)
        b.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFFu));
}

void PutF32(Bytes& b, float f)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    PutU32(b, bits);
}

void Append(Bytes& dst, const Bytes& src)
{
    dst.insert(dst.end(), src.begin(), src.end());
}

Bytes Chunk(uint32_t type, const Bytes& payload)
{
    Bytes b;
    PutU32(b, type);
    PutU32(b, static_cast<uint32_t>(payload.size()));
    Append(b, payload);
    return b;
}

Bytes Chunk(uint32_t type, std::initializer_list<Bytes> parts)
{
    Bytes payload;
    for (const Bytes& p : parts)
        Append(payload, p);
    return Chunk(type, payload);
}

// D3D9 declarator type sizes; index = D3DDECLTYPE (0..16). Anything else -> 0.
uint32_t DeclTypeSize(uint8_t type)
{
    static const uint8_t kSize[] = {4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8};
    return type < sizeof(kSize) ? kSize[type] : 0;
}

// One packed D3DVERTEXELEMENT9: stream, offset, type, method, usage, usage index.
void PutDeclElement(Bytes& b, uint16_t stream, uint16_t offset, uint8_t type, uint8_t method, uint8_t usage, uint8_t usageIndex)
{
    PutU16(b, stream);
    PutU16(b, offset);
    PutU8(b, type);
    PutU8(b, method);
    PutU8(b, usage);
    PutU8(b, usageIndex);
}

struct Window
{
    uint32_t offset = 0;
    uint16_t tris = 0;
    uint16_t verts = 0;
};

// Every knob starts at a value that produces a minimal internally consistent level.
// A test changes exactly one field so a rejection is attributable to that field.
struct Spec
{
    // fsL_HEADER (hdrLEVEL).
    uint16_t version = kLevelVersion;
    uint16_t quality = kLevelQuality;

    // fsL_SHADERS: reserved empty entry, then two valid shader/texture pairs.
    uint32_t shaderCount = 3;

    // Visual 0: MT_NORMAL with normal geometry and a FASTPATH alternate.
    uint16_t normalType = kOgfTypeNormal;
    uint16_t normalShader = 1;

    // Geometry ranges shared by visual 0 and visual 2.
    uint32_t vbId = 0;
    uint32_t vBase = 0;
    uint32_t vCount = 4;
    uint32_t ibId = 0;
    uint32_t iBase = 0;
    uint32_t indexCount = 6;
    uint16_t indices[8] = {0, 1, 2, 1, 2, 3, 0, 0};

    // Visual 2 kind and shader:
    //   true  MT_PROGRESSIVE with inline OGF_SWIDATA (normal and FASTPATH alternate),
    //   false MT_TREE_PM with a global OGF_SWICONTAINER id into fsL_SWIS.
    bool progressiveInline = true;
    uint16_t visual2Shader = 2;
    uint32_t swiId = 0;

    // Slide windows. The second window is deliberately empty (0 triangles, 0 vertices);
    // the engine accepts it and renders no primitives for that LOD.
    uint32_t windowCount = 2;
    Window windows[4] = {{0, 2, 4}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}};

    // Visual 1 and 3: hierarchy roots with OGF_CHILDREN_L. The engine loads children
    // first, so every child id is lower than its parent (1 -> 0, 3 -> 0 and 2). Visual 0
    // is shared, which keeps the graph a valid DAG.
    uint16_t hierarchy1Type = kOgfTypeHierarchy;
    uint16_t hierarchy3Type = kOgfTypeHierarchy;
    uint32_t childCount1 = 1;
    uint32_t children1[2] = {0, 0};
    uint32_t childCount3 = 2;
    uint32_t children3[2] = {0, 2};

    // Per-visual bounds in the OGF header (valid by default).
    float bbMin[3] = {-1.0f, -1.0f, -1.0f};
    float bbMax[3] = {1.0f, 1.0f, 1.0f};

    // fsL_PORTALS: one portal linking sectors 0 and 1.
    uint16_t portalFront = 0;
    uint16_t portalBack = 1;
    uint32_t portalVertexCount = 3;

    // fsL_SECTORS: two sectors, each listing portal 0, with distinct hierarchy roots.
    uint32_t sectorCount = 2;
    uint16_t sectorIds[2] = {0, 1};
    uint16_t sector0Portal = 0;
    uint16_t sector1Portal = 0;
    uint32_t sector0Root = 1;
    uint32_t sector1Root = 3;

    // level.geom fsL_VB: position f3 at 0 plus a second element, then D3DDECL_END.
    uint16_t decl1Stream = 0;
    uint16_t decl1Offset = 12;
    uint8_t decl1Type = 4; // D3DDECLTYPE_D3DCOLOR, 4 bytes, stride 16
    uint8_t decl1Method = 0;
    uint8_t decl1Usage = 3;
    uint8_t decl1UsageIndex = 0;
    uint32_t vertexCount = 4;
    uint32_t vbDataBytes = 0; // 0 = vertexCount * stride

    // level.geom fsL_SWIS: one item carrying the windows above.
    bool geomHasSwis = true;
    uint32_t swiItemCount = 1;
};

struct Files
{
    Bytes level;
    Bytes geom;
    Bytes geomx;
};

uint32_t DeclStride(const Spec& s)
{
    return 12u + DeclTypeSize(s.decl1Type);
}

Bytes BuildDecl(const Spec& s)
{
    Bytes b;
    PutDeclElement(b, 0, 0, 2, 0, 0, 0); // float3 position at offset 0
    PutDeclElement(b, s.decl1Stream, s.decl1Offset, s.decl1Type, s.decl1Method, s.decl1Usage, s.decl1UsageIndex);
    PutDeclElement(b, kSentinelStream, 0, kSentinelType, 0, 0, 0);
    return b;
}

// Raw ogf_header payload (44 bytes). Every visual stores it inside an OGF_HEADER chunk;
// the header is never emitted bare in the visuals chunk.
Bytes BuildOgfHeader(const Spec& s, uint16_t type, uint16_t shader)
{
    Bytes b;
    PutU8(b, kOgfFormatVersion);
    PutU8(b, static_cast<uint8_t>(type));
    PutU16(b, shader);
    for (float v : s.bbMin)
        PutF32(b, v);
    for (float v : s.bbMax)
        PutF32(b, v);
    PutF32(b, 0.0f);  // bounding sphere centre x
    PutF32(b, 0.0f);  // y
    PutF32(b, 0.0f);  // z
    PutF32(b, 2.0f);  // radius
    return b;
}

Bytes BuildGContainer(uint32_t vb, uint32_t vbase, uint32_t vcount, uint32_t ib, uint32_t ibase, uint32_t icount)
{
    Bytes p;
    PutU32(p, vb);
    PutU32(p, vbase);
    PutU32(p, vcount);
    PutU32(p, ib);
    PutU32(p, ibase);
    PutU32(p, icount);
    return Chunk(kOgfGContainer, p);
}

Bytes BuildChildren(uint32_t count, const uint32_t* ids)
{
    Bytes p;
    PutU32(p, count);
    for (uint32_t i = 0; i < count; ++i)
        PutU32(p, ids[i]);
    return Chunk(kOgfChildrenLink, p);
}

// OGF_SWICONTAINER: a single u32 id into the level.geom fsL_SWIS table.
Bytes BuildSwiContainer(uint32_t id)
{
    Bytes p;
    PutU32(p, id);
    return Chunk(kOgfSwiContainer, p);
}

// u32 window count followed by FSlideWindow records (offset u32, tris u16, verts u16).
Bytes BuildWindowList(const Spec& s)
{
    Bytes p;
    PutU32(p, s.windowCount);
    for (uint32_t i = 0; i < s.windowCount; ++i)
    {
        PutU32(p, s.windows[i].offset);
        PutU16(p, s.windows[i].tris);
        PutU16(p, s.windows[i].verts);
    }
    return p;
}

// OGF_SWIDATA: 16 reserved bytes, then the window count and windows (FProgressive.cpp).
Bytes BuildSwiData(const Spec& s)
{
    Bytes p;
    PutU32(p, 0);
    PutU32(p, 0);
    PutU32(p, 0);
    PutU32(p, 0);
    Append(p, BuildWindowList(s));
    return Chunk(kOgfSwiData, p);
}

// fsL_SWIS item: 16 reserved bytes, window count, windows (r4_loader.cpp LoadSWIs).
Bytes BuildSwisItem(const Spec& s)
{
    Bytes p;
    PutU32(p, 0);
    PutU32(p, 0);
    PutU32(p, 0);
    PutU32(p, 0);
    Append(p, BuildWindowList(s));
    return p;
}

Bytes BuildNormalVisual(const Spec& s)
{
    Bytes v = Chunk(kOgfHeader, BuildOgfHeader(s, s.normalType, s.normalShader));
    Append(v, BuildGContainer(s.vbId, s.vBase, s.vCount, s.ibId, s.iBase, s.indexCount));
    Append(v, Chunk(kOgfFastPath, {BuildGContainer(s.vbId, s.vBase, s.vCount, s.ibId, s.iBase, s.indexCount)}));
    return v;
}

// MT_PROGRESSIVE: normal geometry plus inline windows at the visual root; alternate
// geometry and its own inline windows inside OGF_FASTPATH (FProgressive.cpp:36-60).
Bytes BuildProgressiveVisual(const Spec& s)
{
    Bytes v = Chunk(kOgfHeader, BuildOgfHeader(s, kOgfTypeProgressive, s.visual2Shader));
    Append(v, BuildGContainer(s.vbId, s.vBase, s.vCount, s.ibId, s.iBase, s.indexCount));
    Append(v, BuildSwiData(s));
    Append(v, Chunk(kOgfFastPath, {BuildGContainer(s.vbId, s.vBase, s.vCount, s.ibId, s.iBase, s.indexCount),
                                  BuildSwiData(s)}));
    return v;
}

// MT_TREE_PM: normal geometry plus a global SWI id (FTreeVisual.cpp:287-303).
Bytes BuildTreePmVisual(const Spec& s)
{
    Bytes v = Chunk(kOgfHeader, BuildOgfHeader(s, kOgfTypeTreePm, s.visual2Shader));
    Append(v, BuildGContainer(s.vbId, s.vBase, s.vCount, s.ibId, s.iBase, s.indexCount));
    Append(v, BuildSwiContainer(s.swiId));
    return v;
}

Bytes BuildHierarchyVisual(const Spec& s, uint16_t type, uint32_t count, const uint32_t* ids)
{
    Bytes v = Chunk(kOgfHeader, BuildOgfHeader(s, type, 0));
    Append(v, BuildChildren(count, ids));
    return v;
}

// The visual id is the chunk index inside fsL_VISUALS; ids must be dense from 0.
Bytes BuildVisuals(const Spec& s)
{
    Bytes v0 = BuildNormalVisual(s);
    Bytes v1 = BuildHierarchyVisual(s, s.hierarchy1Type, s.childCount1, s.children1);
    Bytes v2 = s.progressiveInline ? BuildProgressiveVisual(s) : BuildTreePmVisual(s);
    Bytes v3 = BuildHierarchyVisual(s, s.hierarchy3Type, s.childCount3, s.children3);
    return Chunk(kChunkVisuals, {Chunk(0, v0), Chunk(1, v1), Chunk(2, v2), Chunk(3, v3)});
}

Bytes BuildPortal(const Spec& s)
{
    Bytes p;
    PutU16(p, s.portalFront);
    PutU16(p, s.portalBack);
    // svector<Fvector, 6>: six inline vertices followed by the live count.
    for (uint32_t i = 0; i < 6; ++i)
    {
        if (i < s.portalVertexCount)
        {
            PutF32(p, static_cast<float>(i) * 0.5f);
            PutF32(p, i == 1 ? 1.0f : 0.0f);
            PutF32(p, 0.0f);
        }
        else
        {
            PutF32(p, 0.0f);
            PutF32(p, 0.0f);
            PutF32(p, 0.0f);
        }
    }
    PutU32(p, s.portalVertexCount);
    return p;
}

// One sector sub-chunk: the chunk id is the sector id (r4_loader.cpp LoadSectors
// enumerates open_chunk(0), open_chunk(1), ... until a chunk is missing).
Bytes BuildSector(uint16_t id, uint16_t portal, uint32_t root)
{
    Bytes portals;
    PutU16(portals, portal);
    Bytes rootId;
    PutU32(rootId, root);
    return Chunk(id, {Chunk(kSectorPortals, portals), Chunk(kSectorRoot, rootId)});
}

Bytes BuildSectors(const Spec& s)
{
    Bytes sectors;
    for (uint32_t i = 0; i < s.sectorCount; ++i)
    {
        const uint16_t portal = i == 0 ? s.sector0Portal : s.sector1Portal;
        const uint32_t root = i == 0 ? s.sector0Root : s.sector1Root;
        Append(sectors, BuildSector(s.sectorIds[i], portal, root));
    }
    return Chunk(kChunkSectors, sectors);
}

// fsL_SHADERS: u32 count, then NUL-terminated entries. Entry 0 is the engine's reserved
// empty string; other entries are "shader/texture" pairs (CRender::level_Load splits at
// the first '/').
Bytes BuildShaders(const Spec& s)
{
    const char* const kEntries[] = {"", "default/stone", "default/tree"};
    Bytes p;
    PutU32(p, s.shaderCount);
    for (uint32_t i = 0; i < s.shaderCount; ++i)
    {
        const char* entry = i < 3 ? kEntries[i] : "";
        for (const char* c = entry; *c != '\0'; ++c)
            p.push_back(static_cast<uint8_t>(*c));
        p.push_back(0);
    }
    return Chunk(kChunkShaders, p);
}

Bytes BuildLevel(const Spec& s)
{
    Bytes level;

    Bytes header;
    PutU16(header, s.version);
    PutU16(header, s.quality);
    Append(level, Chunk(kChunkHeader, header));

    Append(level, BuildShaders(s));
    Append(level, BuildVisuals(s));
    Append(level, Chunk(kChunkPortals, BuildPortal(s)));
    Append(level, BuildSectors(s));

    return level;
}

// `seed` makes the vertex payload of level.geom and level.geomx differ, so a decode that
// reads the wrong file for the alternate set is detectable (see the positive tests).
Bytes BuildVertexPayload(const Spec& s, uint8_t seed)
{
    const uint32_t stride = DeclStride(s);
    Bytes p;
    PutU32(p, 1); // one vertex buffer
    Append(p, BuildDecl(s));
    PutU32(p, s.vertexCount);
    const std::size_t bytes = s.vbDataBytes != 0 ? s.vbDataBytes : static_cast<std::size_t>(s.vertexCount) * stride;
    for (std::size_t i = 0; i < bytes; ++i)
        p.push_back(static_cast<uint8_t>((i + static_cast<std::size_t>(seed) * 97u) & 0xFFu));
    return p;
}

Bytes BuildIndexPayload(const Spec& s)
{
    Bytes p;
    PutU32(p, 1); // one index buffer
    PutU32(p, s.indexCount);
    for (uint32_t i = 0; i < s.indexCount; ++i)
        PutU16(p, s.indices[i & 7u]);
    return p;
}

Bytes BuildSwiPayload(const Spec& s)
{
    Bytes p;
    PutU32(p, s.swiItemCount);
    for (uint32_t item = 0; item < s.swiItemCount; ++item)
    {
        if (item == 0)
            Append(p, BuildSwisItem(s));
        else
        {
            // Extra items keep the table dense; no visual references them.
            PutU32(p, 0);
            PutU32(p, 0);
            PutU32(p, 0);
            PutU32(p, 0);
            PutU32(p, 0);
        }
    }
    return p;
}

Bytes BuildGeometry(const Spec& s, bool withSwis, uint8_t seed)
{
    Bytes g;
    Append(g, Chunk(kChunkVb, BuildVertexPayload(s, seed)));
    Append(g, Chunk(kChunkIb, BuildIndexPayload(s)));
    if (withSwis && s.geomHasSwis)
        Append(g, Chunk(kChunkSwis, BuildSwiPayload(s)));
    return g;
}

Files Build(const Spec& s)
{
    Files f;
    f.level = BuildLevel(s);
    f.geom = BuildGeometry(s, true, 0);
    f.geomx = BuildGeometry(s, false, 1);
    return f;
}

bool Decode(const Bytes& level, const Bytes& geom, const Bytes& geomx, std::string& error)
{
    level_reader::Level out;
    return level_reader::decode(level, geom, geomx, out, error);
}

uint32_t LoadU32(const Bytes& b, std::size_t at)
{
    return static_cast<uint32_t>(b[at]) | (static_cast<uint32_t>(b[at + 1]) << 8) |
           (static_cast<uint32_t>(b[at + 2]) << 16) | (static_cast<uint32_t>(b[at + 3]) << 24);
}

void StoreU16(Bytes& b, std::size_t at, uint16_t v)
{
    b[at] = static_cast<uint8_t>(v & 0xFFu);
    b[at + 1] = static_cast<uint8_t>(v >> 8);
}

// Overwrites the first index of the first index buffer in a level.geom/level.geomx image and
// touches no other byte. Returns false when the image does not have the expected shape.
bool SetFirstGeometryIndex(Bytes& file, uint16_t value)
{
    std::size_t at = 0;
    while (at + 8 <= file.size())
    {
        const uint32_t id = LoadU32(file, at);
        const uint32_t size = LoadU32(file, at + 4);
        if (id == kChunkIb)
        {
            const std::size_t p = at + 8;
            if (p + 12 > file.size() || LoadU32(file, p) < 1 || LoadU32(file, p + 4) < 1)
                return false;
            StoreU16(file, p + 8, value);
            return true;
        }
        at += 8 + static_cast<std::size_t>(size);
    }
    return false;
}

bool SameIds(const std::vector<uint32_t>& got, std::initializer_list<uint32_t> want)
{
    return got.size() == want.size() && std::equal(got.begin(), got.end(), want.begin());
}

// Positive helper: accepts with an empty error string; `out` receives the decoded level.
void CheckAccepted(const char* file, int line, const Files& f, const char* what, level_reader::Level& out)
{
    out = level_reader::Level();
    std::string error;
    if (!level_reader::decode(f.level, f.geom, f.geomx, out, error))
    {
        mini::Fail(file, line, std::string("decode rejected valid input: ") + what + " (" + error + ")");
        return;
    }
    if (!error.empty())
        mini::Fail(file, line, std::string("decode accepted with a non-empty error: ") + what + " (" + error + ")");
}

// Negative helper: rejects, and explains the defect in the failure line.
void CheckRejected(const char* file, int line, const Bytes& level, const Bytes& geom, const Bytes& geomx, const char* what)
{
    std::string error;
    if (Decode(level, geom, geomx, error))
    {
        mini::Fail(file, line, std::string("decode accepted corrupted input: ") + what);
        return;
    }
    if (error.empty())
        mini::Fail(file, line, std::string("decode rejected without an error string: ") + what);
}

#define EXPECT_REJECT_SPEC(spec, what)                                                              \
    do                                                                                              \
    {                                                                                               \
        const Files files_ = Build((spec));                                                         \
        CheckRejected(__FILE__, __LINE__, files_.level, files_.geom, files_.geomx, (what));         \
    } while (0)

#define EXPECT_REJECT_FILES(levelBytes, geomBytes, geomxBytes, what)                                \
    CheckRejected(__FILE__, __LINE__, (levelBytes), (geomBytes), (geomxBytes), (what))
} // namespace

// ---------------------------------------------------------------------------------------------
// Accepted fixtures: inline windows (MT_PROGRESSIVE) and the global SWI table (MT_TREE_PM).
// Each positive test checks the decoded fields, not just the return code.
// ---------------------------------------------------------------------------------------------

TEST(LevelReader, AcceptsProgressiveWithInlineWindows)
{
    Spec s;
    s.progressiveInline = true;
    const Files f = Build(s);
    level_reader::Level level;
    CheckAccepted(__FILE__, __LINE__, f, "MT_PROGRESSIVE with inline normal and FASTPATH SWIDATA", level);

    CHECK_EQ(level.xrlcVersion, static_cast<uint32_t>(kLevelVersion));
    CHECK_EQ(level.xrlcQuality, static_cast<uint32_t>(kLevelQuality));
    CHECK_EQ(level.sources[0].length, static_cast<uint64_t>(f.level.size()));
    CHECK_EQ(level.sources[1].length, static_cast<uint64_t>(f.geom.size()));
    CHECK_EQ(level.sources[2].length, static_cast<uint64_t>(f.geomx.size()));
    CHECK(level.sources[1].fnv != level.sources[2].fnv);

    CHECK_EQ(level.shaders.size(), static_cast<std::size_t>(3));
    CHECK(level.shaders[0].raw.empty());
    CHECK_EQ(level.shaders[1].engine, std::string("default"));
    CHECK_EQ(level.shaders[1].textures, std::string("stone"));
    CHECK_EQ(level.shaders[2].textures, std::string("tree"));

    CHECK_EQ(level.visuals.size(), static_cast<std::size_t>(4));
    CHECK_EQ(level.visuals[0].type, static_cast<uint32_t>(kOgfTypeNormal));
    CHECK_EQ(level.visuals[0].shaderId, static_cast<uint32_t>(s.normalShader));
    CHECK_EQ(level.visuals[1].type, static_cast<uint32_t>(kOgfTypeHierarchy));
    CHECK(SameIds(level.visuals[1].children, {0}));
    CHECK_EQ(level.visuals[2].type, static_cast<uint32_t>(kOgfTypeProgressive));
    CHECK_EQ(level.visuals[3].type, static_cast<uint32_t>(kOgfTypeHierarchy));
    CHECK(SameIds(level.visuals[3].children, {0, 2}));
    CHECK_EQ(level.typeCounts[kOgfTypeHierarchy], 2u);
    CHECK_EQ(level.typeCounts[kOgfTypeProgressive], 1u);
    CHECK_EQ(level.childLinkCount, 3u);

    // Normal set: container range and the decoded index buffer.
    CHECK(level.visuals[0].normal.ref.valid);
    CHECK_EQ(level.visuals[0].normal.ref.vCount, 4u);
    CHECK_EQ(level.visuals[0].normal.ref.iCount, 6u);
    CHECK_EQ(level.normalIbs[0].indices.size(), static_cast<std::size_t>(6));
    CHECK_EQ(level.normalIbs[0].indices[0], static_cast<uint16_t>(0));
    CHECK_EQ(level.normalIbs[0].indices[1], static_cast<uint16_t>(1));
    CHECK_EQ(level.normalIbs[0].indices[2], static_cast<uint16_t>(2));
    CHECK_EQ(level.normalIbs[0].indices[3], static_cast<uint16_t>(1));
    CHECK_EQ(level.normalIbs[0].indices[4], static_cast<uint16_t>(2));
    CHECK_EQ(level.normalIbs[0].indices[5], static_cast<uint16_t>(3));

    // Inline windows: a normal one, then the empty (zero-triangle, zero-vertex) one.
    CHECK(level.visuals[2].normal.swiSource == level_reader::SwiSource::Inline);
    CHECK_EQ(level.visuals[2].normal.windows.size(), static_cast<std::size_t>(2));
    CHECK_EQ(level.visuals[2].normal.windows[0].offset, 0u);
    CHECK_EQ(level.visuals[2].normal.windows[0].numTris, static_cast<uint16_t>(2));
    CHECK_EQ(level.visuals[2].normal.windows[0].numVerts, static_cast<uint16_t>(4));
    CHECK_EQ(level.visuals[2].normal.windows[1].numTris, static_cast<uint16_t>(0));
    CHECK_EQ(level.visuals[2].normal.windows[1].numVerts, static_cast<uint16_t>(0));
    CHECK(level.visuals[2].alternate.swiSource == level_reader::SwiSource::Inline);
    CHECK_EQ(level.visuals[2].alternate.windows.size(), static_cast<std::size_t>(2));

    // Alternate selection: the FASTPATH set must come from level.geomx, whose vertex
    // payload differs from level.geom (seed 1 vs 0) while the range and counts match.
    CHECK(level.visuals[0].alternate.ref.valid);
    CHECK_EQ(level.normalVbs.size(), static_cast<std::size_t>(1));
    CHECK_EQ(level.alternateVbs.size(), static_cast<std::size_t>(1));
    CHECK_EQ(level.normalVbs[0].vertexCount, 4u);
    CHECK_EQ(level.alternateVbs[0].vertexCount, 4u);
    CHECK_EQ(level.normalVbs[0].stride, level.alternateVbs[0].stride);
    CHECK(level.normalVbs[0].bytes != level.alternateVbs[0].bytes);
    CHECK(level.normalVbs[0].srcHash != level.alternateVbs[0].srcHash);
    CHECK_EQ(level.normalVbs[0].bytes.size(), static_cast<std::size_t>(64));
    CHECK_EQ(level.alternateVbs[0].bytes.size(), static_cast<std::size_t>(64));

    // Portals and sectors.
    CHECK_EQ(level.portals.size(), static_cast<std::size_t>(1));
    CHECK_EQ(level.portals[0].front, static_cast<uint16_t>(0));
    CHECK_EQ(level.portals[0].back, static_cast<uint16_t>(1));
    CHECK_EQ(level.portals[0].vertexCount, 3u);
    CHECK_EQ(level.sectors.size(), static_cast<std::size_t>(2));
    CHECK_EQ(level.sectors[0].root, 1u);
    CHECK_EQ(level.sectors[1].root, 3u);
    CHECK_EQ(level.sectors[0].portals.size(), static_cast<std::size_t>(1));
    CHECK_EQ(level.sectors[0].portals[0], static_cast<uint16_t>(0));

    // Counters and owned sizes.
    CHECK_EQ(level.normalCount, 2u);
    CHECK_EQ(level.alternateCount, 2u);
    CHECK_EQ(level.windowRefCount, 4u);
    CHECK_EQ(level.zeroTriWindows, 2u);
    CHECK_EQ(level.warnings, 0u);
    CHECK_EQ(level.retainedBytes, static_cast<uint64_t>(152)); // 64+64 vertex, 12+12 index
}

TEST(LevelReader, AcceptsTreePmWithGlobalSwiTable)
{
    Spec s;
    s.progressiveInline = false;
    const Files f = Build(s);
    level_reader::Level level;
    CheckAccepted(__FILE__, __LINE__, f, "MT_TREE_PM with OGF_SWICONTAINER id 0 in fsL_SWIS", level);

    CHECK_EQ(level.visuals.size(), static_cast<std::size_t>(4));
    CHECK_EQ(level.visuals[2].type, static_cast<uint32_t>(kOgfTypeTreePm));
    CHECK_EQ(level.typeCounts[kOgfTypeTreePm], 1u);
    CHECK(level.visuals[2].normal.swiSource == level_reader::SwiSource::Global);
    CHECK_EQ(level.visuals[2].normal.swiId, 0u);
    CHECK_EQ(level.visuals[2].normal.windows.size(), static_cast<std::size_t>(2));
    CHECK_EQ(level.visuals[2].normal.windows[0].numTris, static_cast<uint16_t>(2));
    CHECK_EQ(level.visuals[2].normal.windows[0].numVerts, static_cast<uint16_t>(4));
    CHECK_EQ(level.visuals[2].normal.windows[1].numTris, static_cast<uint16_t>(0));
    CHECK_EQ(level.visuals[2].normal.windows[1].numVerts, static_cast<uint16_t>(0));
    // MT_TREE_PM carries no FASTPATH, so the alternate set stays invalid.
    CHECK(!level.visuals[2].alternate.ref.valid);
    CHECK(level.visuals[2].alternate.swiSource == level_reader::SwiSource::None);
    CHECK_EQ(level.alternateCount, 1u);
    CHECK_EQ(level.normalCount, 2u);
    CHECK_EQ(level.windowRefCount, 2u);
    CHECK_EQ(level.zeroTriWindows, 1u);
    CHECK_EQ(level.warnings, 0u);
    CHECK_EQ(level.retainedBytes, static_cast<uint64_t>(152));
}

TEST(LevelReader, AcceptsZeroTriangleWindow)
{
    Spec s;
    s.windowCount = 2;
    s.windows[0] = {0, 0, 0}; // empty window: no triangles and no vertices
    s.windows[1] = {0, 2, 4}; // normal window
    const Files f = Build(s);
    level_reader::Level level;
    CheckAccepted(__FILE__, __LINE__, f, "slide windows with an empty and a normal entry", level);

    CHECK_EQ(level.visuals[2].normal.windows.size(), static_cast<std::size_t>(2));
    CHECK_EQ(level.visuals[2].normal.windows[0].numTris, static_cast<uint16_t>(0));
    CHECK_EQ(level.visuals[2].normal.windows[0].numVerts, static_cast<uint16_t>(0));
    CHECK_EQ(level.visuals[2].normal.windows[1].numTris, static_cast<uint16_t>(2));
    CHECK_EQ(level.visuals[2].normal.windows[1].numVerts, static_cast<uint16_t>(4));
    CHECK_EQ(level.visuals[2].alternate.windows.size(), static_cast<std::size_t>(2));
    CHECK_EQ(level.visuals[2].alternate.windows[0].numVerts, static_cast<uint16_t>(0));
    CHECK_EQ(level.zeroTriWindows, 2u);
    CHECK_EQ(level.windowRefCount, 4u);
}

TEST(LevelReader, LevelIsDefaultConstructible)
{
    level_reader::Level implicit;
    level_reader::Level value{};
    CHECK(implicit.empty());
    CHECK(value.empty());
    CHECK_EQ(implicit.xrlcVersion, 0u);
    CHECK_EQ(implicit.visuals.size(), static_cast<std::size_t>(0));
    CHECK_EQ(implicit.sources[0].length, static_cast<uint64_t>(0));
}

TEST(LevelReader, RejectsEmptyInputs)
{
    level_reader::Level level;
    std::string error;
    CHECK(!level_reader::decode({}, {}, {}, level, error));
    CHECK(!error.empty());
}

TEST(LevelReader, ReusesOutputAcrossFailureAndSuccess)
{
    const Files valid = Build(Spec{});
    Spec bad;
    bad.version = kLevelVersion - 1;
    const Files invalid = Build(bad);

    level_reader::Level level;
    std::string error;
    CHECK(level_reader::decode(valid.level, valid.geom, valid.geomx, level, error));
    CHECK_EQ(level.visuals.size(), static_cast<std::size_t>(4));
    CHECK(!level_reader::decode(invalid.level, invalid.geom, invalid.geomx, level, error));
    // A failed decode clears the previous output.
    CHECK(level.empty());
    std::string secondError;
    CHECK(level_reader::decode(valid.level, valid.geom, valid.geomx, level, secondError));
    CHECK(secondError.empty());
    CHECK_EQ(level.visuals.size(), static_cast<std::size_t>(4));
}

// ---------------------------------------------------------------------------------------------
// Header, shaders, truncation.
// ---------------------------------------------------------------------------------------------

TEST(LevelReader, RejectsWrongLevelVersion)
{
    Spec s;
    s.version = kLevelVersion - 1;
    EXPECT_REJECT_SPEC(s, "level header version 13");
}

TEST(LevelReader, RejectsTruncatedLevelFile)
{
    const Files f = Build(Spec{});
    Bytes level = f.level;
    level.resize(level.size() - 4);
    EXPECT_REJECT_FILES(level, f.geom, f.geomx, "level file truncated");
}

TEST(LevelReader, RejectsTruncatedGeometryFile)
{
    const Files f = Build(Spec{});
    Bytes geom = f.geom;
    geom.resize(geom.size() - 4);
    EXPECT_REJECT_FILES(f.level, geom, f.geomx, "level.geom truncated");
}

TEST(LevelReader, RejectsEmptyAlternateGeometry)
{
    const Files f = Build(Spec{});
    EXPECT_REJECT_FILES(f.level, f.geom, Bytes{}, "level.geomx empty");
}

TEST(LevelReader, RejectsVisualShaderIdOutOfRange)
{
    Spec s;
    s.normalShader = static_cast<uint16_t>(s.shaderCount);
    EXPECT_REJECT_SPEC(s, "visual shader id 3 with a 3-entry shader table");
}

// ---------------------------------------------------------------------------------------------
// Visual graph.
// ---------------------------------------------------------------------------------------------

TEST(LevelReader, RejectsBrokenHierarchyChildId)
{
    Spec s;
    s.childCount1 = 2;
    s.children1[1] = 9;
    EXPECT_REJECT_SPEC(s, "hierarchy child id 9 beyond 4 visuals");
}

TEST(LevelReader, RejectsHierarchySelfCycle)
{
    Spec s;
    s.childCount1 = 1;
    s.children1[0] = 1;
    EXPECT_REJECT_SPEC(s, "visual 1 lists itself as a child");
}

TEST(LevelReader, RejectsHierarchyTwoNodeCycle)
{
    Spec s;
    s.childCount1 = 1;
    s.children1[0] = 3;
    s.childCount3 = 1;
    s.children3[0] = 1;
    EXPECT_REJECT_SPEC(s, "visuals 1 and 3 form a cycle");
}

// The engine creates the child visual while loading the parent, so a link may only name a
// visual that was loaded earlier (a lower id). The default graph is valid; this changes only
// visual 1's child from 0 to 2, producing a forward link.
TEST(LevelReader, RejectsForwardHierarchyLink)
{
    Spec s;
    s.childCount1 = 1;
    s.children1[0] = 2;
    EXPECT_REJECT_SPEC(s, "visual 1 links forward to visual 2");
}

// ---------------------------------------------------------------------------------------------
// Portals and sectors.
// ---------------------------------------------------------------------------------------------

TEST(LevelReader, RejectsSectorRootOutOfRange)
{
    Spec s;
    s.sector0Root = 4;
    EXPECT_REJECT_SPEC(s, "sector root id 4 beyond 4 visuals");
}

TEST(LevelReader, RejectsSectorPortalOutOfRange)
{
    Spec s;
    s.sector0Portal = 1;
    EXPECT_REJECT_SPEC(s, "sector portal id 1 beyond 1 portal");
}

TEST(LevelReader, RejectsPortalSectorOutOfRange)
{
    Spec s;
    s.portalBack = 2;
    EXPECT_REJECT_SPEC(s, "portal back sector 2 beyond 2 sectors");
}

TEST(LevelReader, RejectsDuplicateSectorId)
{
    Spec s;
    s.sectorIds[1] = s.sectorIds[0];
    EXPECT_REJECT_SPEC(s, "two sector chunks with id 0");
}

// ---------------------------------------------------------------------------------------------
// Vertex declarations and buffer references.
// ---------------------------------------------------------------------------------------------

TEST(LevelReader, RejectsUnknownDeclType)
{
    Spec s;
    s.decl1Type = 99;
    EXPECT_REJECT_SPEC(s, "vertex declaration type 99");
}

TEST(LevelReader, RejectsNonContiguousDeclOffset)
{
    Spec s;
    s.decl1Offset = 16;
    EXPECT_REJECT_SPEC(s, "declaration offset 16 after a 12-byte element");
}

TEST(LevelReader, RejectsUnsupportedDeclStream)
{
    Spec s;
    s.decl1Stream = 1;
    EXPECT_REJECT_SPEC(s, "vertex declaration stream 1");
}

TEST(LevelReader, RejectsUnsupportedDeclMethod)
{
    Spec s;
    s.decl1Method = 1;
    EXPECT_REJECT_SPEC(s, "vertex declaration method 1");
}

TEST(LevelReader, RejectsUnknownDeclUsage)
{
    Spec s;
    s.decl1Usage = 14;
    EXPECT_REJECT_SPEC(s, "vertex declaration usage 14");
}

TEST(LevelReader, RejectsVertexBufferIdOutOfRange)
{
    Spec s;
    s.vbId = 1;
    EXPECT_REJECT_SPEC(s, "vertex buffer id 1 beyond 1 buffer");
}

TEST(LevelReader, RejectsIndexBufferIdOutOfRange)
{
    Spec s;
    s.ibId = 1;
    EXPECT_REJECT_SPEC(s, "index buffer id 1 beyond 1 buffer");
}

TEST(LevelReader, RejectsVertexRangeOutOfBounds)
{
    Spec s;
    s.vBase = 1;
    EXPECT_REJECT_SPEC(s, "vertex range 1+4 beyond 4 vertices");
}

TEST(LevelReader, RejectsIndexRangeOutOfBounds)
{
    Spec s;
    s.iBase = 1;
    EXPECT_REJECT_SPEC(s, "index range 1+6 beyond 6 indices");
}

TEST(LevelReader, RejectsIndexBeyondVertexCount)
{
    Spec s;
    s.indices[5] = 4;
    EXPECT_REJECT_SPEC(s, "index 4 with only 4 vertices");
}

// ---------------------------------------------------------------------------------------------
// Slide windows.
// ---------------------------------------------------------------------------------------------

TEST(LevelReader, RejectsWindowSpanBeyondVisual)
{
    Spec s;
    s.windows[0].tris = 4;
    EXPECT_REJECT_SPEC(s, "window of 4 triangles exceeds 6 indices");
}

TEST(LevelReader, RejectsWindowVerticesBeyondVisual)
{
    Spec s;
    s.windows[0].verts = 5;
    EXPECT_REJECT_SPEC(s, "window of 5 vertices exceeds 4");
}

// The window spans all six indices, so vertex 3 is referenced. It is below the visual
// vertex count (4) but at the window limit (3), which the engine would reject as a
// draw beyond SW.num_verts.
TEST(LevelReader, RejectsWindowIndexBeyondWindowVerts)
{
    Spec s;
    s.windows[0].verts = 3;
    EXPECT_REJECT_SPEC(s, "window index 3 at the window vertex limit 3, below visual vCount 4");
}

// ---------------------------------------------------------------------------------------------
// Geometry bytes and the global SWI table.
// ---------------------------------------------------------------------------------------------

TEST(LevelReader, RejectsTruncatedVertexData)
{
    Spec s;
    s.vbDataBytes = static_cast<uint32_t>(s.vertexCount) * DeclStride(s) - 1u;
    EXPECT_REJECT_SPEC(s, "vertex data one byte short");
}

TEST(LevelReader, RejectsCorruptNormalGeomIndex)
{
    Files f = Build(Spec{});
    if (!SetFirstGeometryIndex(f.geom, 4))
    {
        mini::Fail(__FILE__, __LINE__, "fixture has no index buffer to corrupt");
        return;
    }
    EXPECT_REJECT_FILES(f.level, f.geom, f.geomx, "index 4 in level.geom only, level.geomx untouched");
}

TEST(LevelReader, RejectsCorruptAlternateGeomxIndex)
{
    Files f = Build(Spec{});
    if (!SetFirstGeometryIndex(f.geomx, 4))
    {
        mini::Fail(__FILE__, __LINE__, "fixture has no index buffer to corrupt");
        return;
    }
    EXPECT_REJECT_FILES(f.level, f.geom, f.geomx, "index 4 in level.geomx only, level.geom untouched");
}

TEST(LevelReader, RejectsTreePmWithoutGlobalSwiTable)
{
    Spec s;
    s.progressiveInline = false;
    s.geomHasSwis = false;
    EXPECT_REJECT_SPEC(s, "MT_TREE_PM with OGF_SWICONTAINER but no fsL_SWIS table");
}

TEST(LevelReader, RejectsTreePmSwiIdOutOfRange)
{
    Spec s;
    s.progressiveInline = false;
    s.swiId = s.swiItemCount;
    EXPECT_REJECT_SPEC(s, "global SWI id 1 beyond 1 item");
}
