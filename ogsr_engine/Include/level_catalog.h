#pragma once
// Portable, API-independent in-memory level catalog (N2 M1).
// Self-contained (C++ standard library + level_geometry.h only). No D3D/DXGI/Vulkan
// types appear here. Populated by the renderer loader when native (-r5_native) or
// opt-in -level_catalog is active, kept alive until level unload, and consumable
// for per-view draw submission.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "level_geometry.h"

namespace level_catalog {

// Last enumerators of the own element type/usage numbering (level_geometry.h);
// element fields beyond these values are invalid and rejected at load.
constexpr uint8_t elementTypeMax = static_cast<uint8_t>(level_geometry::Float16x4);
constexpr uint8_t elementUsageMax = static_cast<uint8_t>(level_geometry::Sample);

struct Fnv1a64 {
    static constexpr uint64_t kOffsetBasis = 14695981039346656037ULL;
    static constexpr uint64_t kPrime = 1099511628211ULL;

    uint64_t state = kOffsetBasis;

    void reset() { state = kOffsetBasis; }

    void updateByte(uint8_t b) {
        state ^= static_cast<uint64_t>(b);
        state *= kPrime;
    }

    void updateBytes(const void* data, size_t size) {
        if (size == 0 || !data) return;
        const auto* bytes = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i) {
            state ^= static_cast<uint64_t>(bytes[i]);
            state *= kPrime;
        }
    }

    void updateU32(uint32_t v) {
        updateByte(static_cast<uint8_t>(v & 0xFFu));
        updateByte(static_cast<uint8_t>((v >> 8) & 0xFFu));
        updateByte(static_cast<uint8_t>((v >> 16) & 0xFFu));
        updateByte(static_cast<uint8_t>((v >> 24) & 0xFFu));
    }

    void updateStringWithNul(const char* s) {
        if (!s) {
            updateByte(0);
            return;
        }
        const size_t len = std::strlen(s);
        updateBytes(s, len + 1);
    }

    static uint64_t hashBytes(const void* data, size_t size) {
        Fnv1a64 h;
        h.updateBytes(data, size);
        return h.state;
    }

    static uint64_t hashLayout(const level_geometry::VertexLayout& layout) {
        Fnv1a64 h;
        for (uint32_t i = 0; i < layout.elementCount; ++i) {
            const level_geometry::Element& e = layout.elements[i];
            h.updateU32(e.stream);
            h.updateU32(e.type);
            h.updateU32(e.usage);
            h.updateU32(e.usageIndex);
            h.updateU32(e.method);
            h.updateU32(e.offset);
        }
        return h.state;
    }

    static void formatHex(uint64_t hash, char* buf, size_t bufSize) {
        std::snprintf(buf, bufSize, "%016llx", static_cast<unsigned long long>(hash));
    }
};

struct SlideWindow {
    uint32_t offset = 0;
    uint16_t num_tris = 0;
    uint16_t num_verts = 0;
};

struct VertexBufferMeta {
    level_geometry::VertexLayout layout{};
    uint32_t byteSize = 0;
    uint64_t layoutHash = 0;
    uint64_t srcHash = 0;
    uint64_t verifiedHash = 0;
    bool hasVerifiedHash = false;
};

struct IndexBufferMeta {
    uint32_t indexCount = 0;
    uint32_t byteSize = 0;
    uint64_t srcHash = 0;
    uint64_t verifiedHash = 0;
    bool hasVerifiedHash = false;
};

struct GeometryEntry {
    level_geometry::GeometryRef ref{};
    uint32_t windowBegin = 0;
    uint32_t windowCount = 0;
};

struct VisualEntry {
    uint32_t levelIndex = level_geometry::unknown;
    uint32_t type = level_geometry::unknown;
    uint32_t shaderId = 0;
    GeometryEntry normal{};
    GeometryEntry alternate{};
};

struct Catalog {
    bool active = false;
    bool nativeMode = false;
    bool ready = false;
    bool shadersBegun = false;
    bool normalVBBegun = false;
    bool normalIBBegun = false;
    bool altVBBegun = false;
    bool altIBBegun = false;
    bool swisBegun = false;

    uint32_t expectedShaders = 0;
    uint32_t expectedNormalVBs = 0;
    uint32_t expectedNormalIBs = 0;
    uint32_t expectedAltVBs = 0;
    uint32_t expectedAltIBs = 0;
    uint32_t expectedSWIs = 0;

    std::vector<std::string> shaders;
    std::vector<VertexBufferMeta> normalVBs;
    std::vector<IndexBufferMeta> normalIBs;
    std::vector<VertexBufferMeta> alternateVBs;
    std::vector<IndexBufferMeta> alternateIBs;
    std::vector<std::vector<SlideWindow>> globalSWIs;
    std::vector<SlideWindow> windows;
    std::vector<VisualEntry> visuals;

    uint64_t materialsHash = 0;
    uint64_t geometryHash = 0;
    uint32_t normalCount = 0;
    uint32_t alternateCount = 0;
    uint32_t windowRefCount = 0;

    std::string lastError;

    void clear() {
        active = false;
        nativeMode = false;
        ready = false;
        shadersBegun = false;
        normalVBBegun = false;
        normalIBBegun = false;
        altVBBegun = false;
        altIBBegun = false;
        swisBegun = false;

        expectedShaders = 0;
        expectedNormalVBs = 0;
        expectedNormalIBs = 0;
        expectedAltVBs = 0;
        expectedAltIBs = 0;
        expectedSWIs = 0;

        shaders.clear();
        normalVBs.clear();
        normalIBs.clear();
        alternateVBs.clear();
        alternateIBs.clear();
        globalSWIs.clear();
        windows.clear();
        visuals.clear();

        materialsHash = 0;
        geometryHash = 0;
        normalCount = 0;
        alternateCount = 0;
        windowRefCount = 0;
        lastError.clear();
    }

    bool fail(const char* msg) {
        lastError = msg ? msg : "unknown error";
        return false;
    }

    bool begin(bool isNative) {
        if (active)
            return fail("level_catalog::begin called while already active");
        clear();
        active = true;
        nativeMode = isNative;
        return true;
    }

    bool beginShaders(uint32_t count) {
        if (!active || ready)
            return fail("beginShaders called in invalid catalog state");
        if (shadersBegun)
            return fail("beginShaders called more than once");
        shadersBegun = true;
        expectedShaders = count;
        shaders.reserve(count);
        return true;
    }

    bool addShader(uint32_t id, const char* name) {
        if (!active || ready || !shadersBegun)
            return fail("addShader called in invalid catalog state");
        if (id != shaders.size() || id >= expectedShaders)
            return fail("addShader id out of sequence or out of bounds");
        shaders.emplace_back(name ? name : "");
        return true;
    }

    bool beginVertexBuffers(bool alternate, uint32_t count) {
        if (!active || ready)
            return fail("beginVertexBuffers called in invalid catalog state");
        bool& begun = alternate ? altVBBegun : normalVBBegun;
        if (begun)
            return fail("beginVertexBuffers called more than once for set");
        begun = true;
        if (alternate) {
            expectedAltVBs = count;
            alternateVBs.reserve(count);
        } else {
            expectedNormalVBs = count;
            normalVBs.reserve(count);
        }
        return true;
    }

    bool addVertexBuffer(
        bool alternate,
        uint32_t id,
        const level_geometry::VertexLayout& layout,
        const void* src,
        uint32_t byteSize,
        bool hasVerified,
        uint64_t verifiedHash,
        VertexBufferMeta* outMeta = nullptr)
    {
        if (!active || ready)
            return fail("addVertexBuffer called in invalid catalog state");
        const bool begun = alternate ? altVBBegun : normalVBBegun;
        const uint32_t expected = alternate ? expectedAltVBs : expectedNormalVBs;
        auto& vec = alternate ? alternateVBs : normalVBs;
        if (!begun)
            return fail("addVertexBuffer called before beginVertexBuffers");
        if (id != vec.size() || id >= expected)
            return fail("addVertexBuffer id out of sequence or out of bounds");
        if (layout.elementCount == 0)
            return fail("addVertexBuffer empty vertex layout");
        if (layout.truncated || layout.elementCount > level_geometry::maxElements)
            return fail("addVertexBuffer layout truncated or exceeds maxElements");
        for (uint32_t i = 0; i < layout.elementCount; ++i) {
            const level_geometry::Element& e = layout.elements[i];
            if (e.type == level_geometry::TypeUnknown || e.type > elementTypeMax)
                return fail("addVertexBuffer element type unknown or outside enum");
            if (e.usage == level_geometry::UsageUnknown || e.usage > elementUsageMax)
                return fail("addVertexBuffer element usage unknown or outside enum");
        }
        if (layout.vertexCount > 0 && layout.stride == 0)
            return fail("addVertexBuffer non-empty vertex buffer with zero stride");
        const uint64_t expectedBytes = static_cast<uint64_t>(layout.vertexCount) * static_cast<uint64_t>(layout.stride);
        if (expectedBytes > (std::numeric_limits<uint32_t>::max)() || expectedBytes != byteSize)
            return fail("addVertexBuffer byteSize overflow or mismatch");
        if (byteSize > 0 && !src)
            return fail("addVertexBuffer null source pointer for non-empty buffer");

        VertexBufferMeta meta;
        meta.layout = layout;
        meta.byteSize = byteSize;
        meta.layoutHash = Fnv1a64::hashLayout(layout);
        meta.srcHash = Fnv1a64::hashBytes(src, byteSize);
        meta.verifiedHash = verifiedHash;
        meta.hasVerifiedHash = hasVerified;
        vec.push_back(meta);
        if (outMeta)
            *outMeta = meta;
        return true;
    }

    bool beginIndexBuffers(bool alternate, uint32_t count) {
        if (!active || ready)
            return fail("beginIndexBuffers called in invalid catalog state");
        bool& begun = alternate ? altIBBegun : normalIBBegun;
        if (begun)
            return fail("beginIndexBuffers called more than once for set");
        begun = true;
        if (alternate) {
            expectedAltIBs = count;
            alternateIBs.reserve(count);
        } else {
            expectedNormalIBs = count;
            normalIBs.reserve(count);
        }
        return true;
    }

    bool addIndexBuffer(
        bool alternate,
        uint32_t id,
        uint32_t indexCount,
        const void* src,
        uint32_t byteSize,
        bool hasVerified,
        uint64_t verifiedHash,
        IndexBufferMeta* outMeta = nullptr)
    {
        if (!active || ready)
            return fail("addIndexBuffer called in invalid catalog state");
        const bool begun = alternate ? altIBBegun : normalIBBegun;
        const uint32_t expected = alternate ? expectedAltIBs : expectedNormalIBs;
        auto& vec = alternate ? alternateIBs : normalIBs;
        if (!begun)
            return fail("addIndexBuffer called before beginIndexBuffers");
        if (id != vec.size() || id >= expected)
            return fail("addIndexBuffer id out of sequence or out of bounds");
        const uint64_t expectedBytes = static_cast<uint64_t>(indexCount) * 2ULL;
        if (expectedBytes > (std::numeric_limits<uint32_t>::max)() || expectedBytes != byteSize)
            return fail("addIndexBuffer byteSize overflow or mismatch");
        if (byteSize > 0 && !src)
            return fail("addIndexBuffer null source pointer for non-empty buffer");

        IndexBufferMeta meta;
        meta.indexCount = indexCount;
        meta.byteSize = byteSize;
        meta.srcHash = Fnv1a64::hashBytes(src, byteSize);
        meta.verifiedHash = verifiedHash;
        meta.hasVerifiedHash = hasVerified;
        vec.push_back(meta);
        if (outMeta)
            *outMeta = meta;
        return true;
    }

    bool beginGlobalSWIs(uint32_t count) {
        if (!active || ready)
            return fail("beginGlobalSWIs called in invalid catalog state");
        if (swisBegun)
            return fail("beginGlobalSWIs called more than once");
        swisBegun = true;
        expectedSWIs = count;
        globalSWIs.reserve(count);
        return true;
    }

    bool addGlobalSWI(uint32_t id, const SlideWindow* sw, uint32_t count) {
        if (!active || ready || !swisBegun)
            return fail("addGlobalSWI called in invalid catalog state");
        if (id != globalSWIs.size() || id >= expectedSWIs)
            return fail("addGlobalSWI id out of sequence or out of bounds");
        if (count > 0 && !sw)
            return fail("addGlobalSWI null window pointer");
        std::vector<SlideWindow> copy;
        if (count > 0)
            copy.assign(sw, sw + count);
        globalSWIs.push_back(static_cast<std::vector<SlideWindow>&&>(copy));
        return true;
    }

    bool validateAndAppendGeometry(
        bool alternate,
        GeometryEntry& geom,
        const SlideWindow* wins,
        uint32_t winCount)
    {
        if (!geom.ref.valid) {
            if (winCount != 0 || geom.ref.lodCount != 0)
                return fail("invalid geometry set cannot have windows");
            geom.windowBegin = 0;
            geom.windowCount = 0;
            return true;
        }

        const auto& vbs = alternate ? alternateVBs : normalVBs;
        const auto& ibs = alternate ? alternateIBs : normalIBs;
        if (geom.ref.vbId >= vbs.size() || geom.ref.ibId >= ibs.size())
            return fail("visual buffer id out of bounds");

        const uint32_t vbVerts = vbs[geom.ref.vbId].layout.vertexCount;
        const uint32_t ibIndices = ibs[geom.ref.ibId].indexCount;

        const uint64_t vEnd = static_cast<uint64_t>(geom.ref.vBase) + static_cast<uint64_t>(geom.ref.vCount);
        const uint64_t iEnd = static_cast<uint64_t>(geom.ref.iBase) + static_cast<uint64_t>(geom.ref.iCount);
        if (vEnd > vbVerts || iEnd > ibIndices)
            return fail("visual vertex or index range exceeds container bounds");

        if (winCount > 0 && !wins)
            return fail("null window array with non-zero window count");
        if (geom.ref.lodCount != winCount)
            return fail("geometry lodCount does not match window count");

        if (windows.size() + winCount > (std::numeric_limits<uint32_t>::max)())
            return fail("total window count overflow");

        geom.windowBegin = static_cast<uint32_t>(windows.size());
        geom.windowCount = winCount;
        for (uint32_t i = 0; i < winCount; ++i) {
            const SlideWindow& w = wins[i];
            const uint64_t wEnd = static_cast<uint64_t>(w.offset) + static_cast<uint64_t>(w.num_tris) * 3ULL;
            if (wEnd > geom.ref.iCount || static_cast<uint32_t>(w.num_verts) > geom.ref.vCount)
                return fail("slide window range exceeds visual geometry bounds");
            windows.push_back(w);
        }
        return true;
    }

    bool addVisual(
        VisualEntry entry,
        const SlideWindow* normalWins,
        uint32_t normalWinCount,
        const SlideWindow* altWins,
        uint32_t altWinCount)
    {
        if (!active || ready)
            return fail("addVisual called in invalid catalog state");
        if (entry.levelIndex != visuals.size())
            return fail("addVisual levelIndex out of sequence");
        if (shadersBegun && entry.shaderId >= shaders.size())
            return fail("addVisual shaderId out of bounds");

        const size_t windowsBefore = windows.size();
        if (!validateAndAppendGeometry(false, entry.normal, normalWins, normalWinCount) ||
            !validateAndAppendGeometry(true, entry.alternate, altWins, altWinCount)) {
            // A failing set may have appended windows before its validation error;
            // roll back so the failed append cannot leave orphan windows behind.
            windows.resize(windowsBefore);
            return false;
        }

        visuals.push_back(entry);
        return true;
    }

    bool finalize() {
        if (!active || ready)
            return fail("finalize called in invalid catalog state");
        if (!shadersBegun || !normalVBBegun || !normalIBBegun || !altVBBegun || !altIBBegun || !swisBegun)
            return fail("finalize called before all table begin calls");
        if (shaders.size() != expectedShaders)
            return fail("shader count mismatch at finalize");
        if (normalVBs.size() != expectedNormalVBs)
            return fail("normal VB count mismatch at finalize");
        if (normalIBs.size() != expectedNormalIBs)
            return fail("normal IB count mismatch at finalize");
        if (alternateVBs.size() != expectedAltVBs)
            return fail("alternate VB count mismatch at finalize");
        if (alternateIBs.size() != expectedAltIBs)
            return fail("alternate IB count mismatch at finalize");
        if (globalSWIs.size() != expectedSWIs)
            return fail("global SWI count mismatch at finalize");
        if (visuals.empty())
            return fail("finalize with no visuals");
        if (shaders.empty())
            return fail("finalize with empty shader table");
        if (normalVBs.empty() || normalIBs.empty())
            return fail("finalize with empty primary vertex or index buffer table");

        // Verified-hash contract: in native mode every buffer of both types must
        // carry a verified hash exactly equal to its source hash; outside native
        // mode no buffer may claim one.
        auto verifiedHashOk = [this](bool hasVerified, uint64_t src, uint64_t verified) {
            if (hasVerified != nativeMode)
                return fail("buffer verified-hash flag does not match native mode");
            if (nativeMode && src != verified)
                return fail("native verified hash does not match source hash");
            return true;
        };
        for (const VertexBufferMeta& m : normalVBs)
            if (!verifiedHashOk(m.hasVerifiedHash, m.srcHash, m.verifiedHash)) return false;
        for (const VertexBufferMeta& m : alternateVBs)
            if (!verifiedHashOk(m.hasVerifiedHash, m.srcHash, m.verifiedHash)) return false;
        for (const IndexBufferMeta& m : normalIBs)
            if (!verifiedHashOk(m.hasVerifiedHash, m.srcHash, m.verifiedHash)) return false;
        for (const IndexBufferMeta& m : alternateIBs)
            if (!verifiedHashOk(m.hasVerifiedHash, m.srcHash, m.verifiedHash)) return false;

        Fnv1a64 matHash;
        for (const std::string& s : shaders)
            matHash.updateStringWithNul(s.c_str());

        Fnv1a64 geoHash;
        uint32_t normCnt = 0;
        uint32_t altCnt = 0;
        uint64_t winRefs = 0;

        auto hashGeom = [&](const GeometryEntry& g, uint32_t& setCount) {
            geoHash.updateU32(g.ref.valid ? 1u : 0u);
            if (!g.ref.valid)
                return;
            ++setCount;
            geoHash.updateU32(g.ref.vbId);
            geoHash.updateU32(g.ref.vBase);
            geoHash.updateU32(g.ref.vCount);
            geoHash.updateU32(g.ref.ibId);
            geoHash.updateU32(g.ref.iBase);
            geoHash.updateU32(g.ref.iCount);
            geoHash.updateU32(g.windowCount);
            winRefs += g.windowCount;
            for (uint32_t w = 0; w < g.windowCount; ++w) {
                const SlideWindow& sw = windows[g.windowBegin + w];
                geoHash.updateU32(sw.offset);
                geoHash.updateU32(sw.num_tris);
                geoHash.updateU32(sw.num_verts);
            }
        };

        for (const VisualEntry& v : visuals) {
            geoHash.updateU32(v.levelIndex);
            geoHash.updateU32(v.type);
            geoHash.updateU32(v.shaderId);
            hashGeom(v.normal, normCnt);
            hashGeom(v.alternate, altCnt);
        }

        if (winRefs > (std::numeric_limits<uint32_t>::max)())
            return fail("window reference count overflow");

        materialsHash = matHash.state;
        geometryHash = geoHash.state;
        normalCount = normCnt;
        alternateCount = altCnt;
        windowRefCount = static_cast<uint32_t>(winRefs);
        ready = true;
        return true;
    }

    const VisualEntry* findVisual(uint32_t levelIndex) const {
        if (!ready || levelIndex >= visuals.size())
            return nullptr;
        return &visuals[levelIndex];
    }

    const SlideWindow* getWindows(const GeometryEntry& g, uint32_t& outCount) const {
        if (!ready || !g.ref.valid || g.windowCount == 0) {
            outCount = 0;
            return nullptr;
        }
        if (static_cast<uint64_t>(g.windowBegin) + g.windowCount > windows.size()) {
            outCount = 0;
            return nullptr;
        }
        outCount = g.windowCount;
        return &windows[g.windowBegin];
    }

    const SlideWindow* getWindow(const GeometryEntry& g, uint32_t lodId) const {
        uint32_t count = 0;
        const SlideWindow* ptr = getWindows(g, count);
        if (!ptr || lodId >= count)
            return nullptr;
        return &ptr[lodId];
    }

    const std::string* getShader(uint32_t shaderId) const {
        if (!ready || shaderId >= shaders.size())
            return nullptr;
        return &shaders[shaderId];
    }

    const VertexBufferMeta* getVertexBuffer(bool alternate, uint32_t id) const {
        if (!ready)
            return nullptr;
        const auto& vec = alternate ? alternateVBs : normalVBs;
        return id < vec.size() ? &vec[id] : nullptr;
    }

    const IndexBufferMeta* getIndexBuffer(bool alternate, uint32_t id) const {
        if (!ready)
            return nullptr;
        const auto& vec = alternate ? alternateIBs : normalIBs;
        return id < vec.size() ? &vec[id] : nullptr;
    }
};

inline Catalog& instance() {
    static Catalog s_catalog;
    return s_catalog;
}

} // namespace level_catalog
