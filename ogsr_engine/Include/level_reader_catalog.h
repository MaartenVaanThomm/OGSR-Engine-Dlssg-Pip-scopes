#pragma once
// Populate the portable level_catalog from an owned level_reader::Level.
//
// This is the CPU-only bridge used by both Vulkan N4.2 paths. The native
// Vulkan path passes native=true after verify_retained() and carries the
// verified source hashes forward. The R4 control passes native=false after
// verify_retained() and deliberately claims no readback verification.
// Level data is copied into the catalog; the caller may release the reader
// buffers as soon as this returns. No engine, D3D, Vulkan or filesystem type
// appears here.
//
// The conversion and ordering rules follow
// tools/renderer_research/level_catalog/catalog_crosscheck.cpp:
// shaders in id order, normal then alternate buffers, global SWI table, then
// visuals with their normal/alternate ranges and resolved slide windows.
//
// Author: Amazon Ergo 1.0 (Bedrock US), model ID us.amazon.ergo-1.0,
// provider amazon-bedrock, December 2026.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock).

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "level_catalog.h"
#include "level_reader.h"

namespace level_reader_catalog {

namespace detail {

inline level_geometry::VertexLayout makeLayout(const level_reader::VertexBuffer& source)
{
    level_geometry::VertexLayout layout{};
    layout.stride = source.stride;
    layout.vertexCount = source.vertexCount;
    layout.elementCount = static_cast<uint32_t>(source.elements.size());
    for (size_t i = 0; i < source.elements.size(); ++i)
    {
        const level_reader::Element& in = source.elements[i];
        level_geometry::Element& out = layout.elements[i];
        out.stream = static_cast<uint8_t>(in.stream);
        out.type = static_cast<uint8_t>(static_cast<uint32_t>(in.type) + 1u);
        out.usage = static_cast<uint8_t>(static_cast<uint32_t>(in.usage) + 1u);
        out.usageIndex = in.usageIndex;
        out.method = in.method;
        out.offset = in.offset;
    }
    return layout;
}

inline std::vector<uint8_t> littleEndianIndexBytes(const level_reader::IndexBuffer& source)
{
    std::vector<uint8_t> bytes;
    bytes.reserve(source.indices.size() * 2u);
    for (const uint16_t value : source.indices)
    {
        bytes.push_back(static_cast<uint8_t>(value & 0xFFu));
        bytes.push_back(static_cast<uint8_t>(value >> 8));
    }
    return bytes;
}

inline std::vector<level_catalog::SlideWindow> makeWindows(const std::vector<level_reader::SlideWindow>& source)
{
    std::vector<level_catalog::SlideWindow> windows;
    windows.reserve(source.size());
    for (const level_reader::SlideWindow& in : source)
        windows.push_back({in.offset, in.numTris, in.numVerts});
    return windows;
}

inline level_geometry::GeometryRef makeRef(const level_reader::GeometryRef& source,
                                           const std::vector<level_reader::SlideWindow>& windows)
{
    level_geometry::GeometryRef ref{};
    ref.valid = source.valid;
    if (!source.valid)
        return ref;
    ref.vbId = source.vbId;
    ref.ibId = source.ibId;
    ref.vBase = source.vBase;
    ref.vCount = source.vCount;
    ref.iBase = source.iBase;
    ref.iCount = source.iCount;
    ref.lodCount = static_cast<uint32_t>(windows.size());
    return ref;
}

inline bool fail(level_catalog::Catalog& catalog, std::string& error, const char* what)
{
    error = std::string(what);
    if (!catalog.lastError.empty())
        error += ": " + catalog.lastError;
    catalog.clear();
    return false;
}

} // namespace detail

// native=true requires the caller to have completed verify_retained() already
// (the Vulkan N4.2 caller does). The R4 control likewise verifies the decode
// before calling; this function mirrors catalog_crosscheck.cpp and only
// converts/populates, so synthetic callers can build a catalog directly.
inline bool populate(const level_reader::Level& level, bool native, level_catalog::Catalog& catalog,
                     std::string& error)
{
    error.clear();
    if (catalog.active)
        catalog.clear();
    if (!catalog.begin(native))
        return detail::fail(catalog, error, "catalog begin failed");
    if (level.shaders.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
        return detail::fail(catalog, error, "too many shaders");
    if (!catalog.beginShaders(static_cast<uint32_t>(level.shaders.size())))
        return detail::fail(catalog, error, "catalog shader begin failed");
    for (size_t id = 0; id < level.shaders.size(); ++id)
    {
        if (!catalog.addShader(static_cast<uint32_t>(id), level.shaders[id].raw.c_str()))
            return detail::fail(catalog, error, "catalog shader add failed");
    }

    for (int set = 0; set < 2; ++set)
    {
        const bool alternate = set != 0;
        const std::vector<level_reader::VertexBuffer>& vbs = alternate ? level.alternateVbs : level.normalVbs;
        if (vbs.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
            return detail::fail(catalog, error, "too many vertex buffers");
        if (!catalog.beginVertexBuffers(alternate, static_cast<uint32_t>(vbs.size())))
            return detail::fail(catalog, error, "catalog vertex-table begin failed");
        for (size_t id = 0; id < vbs.size(); ++id)
        {
            if (vbs[id].bytes.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
                return detail::fail(catalog, error, "vertex-buffer byte size overflow");
            if (vbs[id].elements.size() > level_geometry::maxElements)
                return detail::fail(catalog, error, "vertex-buffer element count overflow");
            const level_geometry::VertexLayout layout = detail::makeLayout(vbs[id]);
            if (!catalog.addVertexBuffer(alternate, static_cast<uint32_t>(id), layout,
                                         vbs[id].bytes.data(), static_cast<uint32_t>(vbs[id].bytes.size()),
                                         native, native ? vbs[id].srcHash : 0u))
                return detail::fail(catalog, error, "catalog vertex-buffer add failed");
        }
    }

    for (int set = 0; set < 2; ++set)
    {
        const bool alternate = set != 0;
        const std::vector<level_reader::IndexBuffer>& ibs = alternate ? level.alternateIbs : level.normalIbs;
        if (ibs.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
            return detail::fail(catalog, error, "too many index buffers");
        if (!catalog.beginIndexBuffers(alternate, static_cast<uint32_t>(ibs.size())))
            return detail::fail(catalog, error, "catalog index-table begin failed");
        for (size_t id = 0; id < ibs.size(); ++id)
        {
            if (ibs[id].indices.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)() / 2u))
                return detail::fail(catalog, error, "index-buffer byte size overflow");
            const std::vector<uint8_t> bytes = detail::littleEndianIndexBytes(ibs[id]);
            if (!catalog.addIndexBuffer(alternate, static_cast<uint32_t>(id), ibs[id].indexCount,
                                        bytes.data(), static_cast<uint32_t>(bytes.size()),
                                        native, native ? ibs[id].srcHash : 0u))
                return detail::fail(catalog, error, "catalog index-buffer add failed");
        }
    }

    if (level.globalSwis.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
        return detail::fail(catalog, error, "too many global SWI entries");
    if (!catalog.beginGlobalSWIs(static_cast<uint32_t>(level.globalSwis.size())))
        return detail::fail(catalog, error, "catalog global-SWI begin failed");
    for (size_t id = 0; id < level.globalSwis.size(); ++id)
    {
        const std::vector<level_catalog::SlideWindow> windows = detail::makeWindows(level.globalSwis[id]);
        if (!catalog.addGlobalSWI(static_cast<uint32_t>(id), windows.data(), static_cast<uint32_t>(windows.size())))
            return detail::fail(catalog, error, "catalog global-SWI add failed");
    }

    if (level.visuals.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
        return detail::fail(catalog, error, "too many visuals");
    for (size_t id = 0; id < level.visuals.size(); ++id)
    {
        const level_reader::Visual& source = level.visuals[id];
        if (source.id != id)
            return detail::fail(catalog, error, "visual id does not match source position");
        if (source.normal.windows.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()) ||
            source.alternate.windows.size() > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
            return detail::fail(catalog, error, "visual window count overflow");
        level_catalog::VisualEntry visual{};
        visual.levelIndex = source.id;
        visual.type = source.type;
        visual.shaderId = source.shaderId;
        visual.normal.ref = detail::makeRef(source.normal.ref, source.normal.windows);
        visual.alternate.ref = detail::makeRef(source.alternate.ref, source.alternate.windows);
        const std::vector<level_catalog::SlideWindow> normalWindows = detail::makeWindows(source.normal.windows);
        const std::vector<level_catalog::SlideWindow> alternateWindows = detail::makeWindows(source.alternate.windows);
        if (!catalog.addVisual(visual, normalWindows.data(), static_cast<uint32_t>(normalWindows.size()),
                               alternateWindows.data(), static_cast<uint32_t>(alternateWindows.size())))
            return detail::fail(catalog, error, "catalog visual add failed");
    }

    if (!catalog.finalize())
        return detail::fail(catalog, error, "catalog finalize failed");
    return true;
}

} // namespace level_reader_catalog