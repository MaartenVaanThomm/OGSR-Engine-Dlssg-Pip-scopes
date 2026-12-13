// CPU-only independent cross-check of level_reader against level_catalog.
// Author: mai-code-2 (model ID: mai-code-2).

#include "ogsr_engine/Include/level_catalog.h"
#include "ogsr_engine/Include/level_reader.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;

bool fail(const std::string& message, std::string& error) {
    error = message;
    return false;
}

bool require(bool condition, const char* message, std::string& error) {
    return condition ? true : fail(message, error);
}

bool readFile(const std::filesystem::path& path, Bytes& out, std::string& error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
        return fail("cannot open a required level file", error);
    const std::streamoff end = file.tellg();
    if (end < 0)
        return fail("cannot determine a required level file size", error);
    const auto size = static_cast<uint64_t>(end);
    if (size > static_cast<uint64_t>((std::numeric_limits<size_t>::max)()))
        return fail("required level file is too large", error);
    out.resize(static_cast<size_t>(size));
    file.seekg(0, std::ios::beg);
    if (!out.empty() && !file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size())))
        return fail("cannot read a required level file", error);
    return true;
}

level_geometry::VertexLayout makeLayout(const level_reader::VertexBuffer& source) {
    level_geometry::VertexLayout layout{};
    layout.stride = source.stride;
    layout.vertexCount = source.vertexCount;
    layout.elementCount = static_cast<uint32_t>(source.elements.size());
    for (size_t i = 0; i < source.elements.size(); ++i) {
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

Bytes littleEndianIndexBytes(const level_reader::IndexBuffer& source) {
    Bytes bytes;
    bytes.reserve(source.indices.size() * 2u);
    for (const uint16_t value : source.indices) {
        bytes.push_back(static_cast<uint8_t>(value & 0xFFu));
        bytes.push_back(static_cast<uint8_t>(value >> 8));
    }
    return bytes;
}

std::vector<level_catalog::SlideWindow> makeWindows(const std::vector<level_reader::SlideWindow>& source) {
    std::vector<level_catalog::SlideWindow> windows;
    windows.reserve(source.size());
    for (const level_reader::SlideWindow& in : source)
        windows.push_back({in.offset, in.numTris, in.numVerts});
    return windows;
}

level_geometry::GeometryRef makeRef(const level_reader::GeometryRef& source,
                                    const std::vector<level_reader::SlideWindow>& windows) {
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

bool populateCatalog(const level_reader::Level& level, level_catalog::Catalog& catalog, std::string& error) {
    if (!catalog.begin(false))
        return fail("catalog begin failed: " + catalog.lastError, error);
    if (!catalog.beginShaders(static_cast<uint32_t>(level.shaders.size())))
        return fail("catalog shader begin failed: " + catalog.lastError, error);
    for (size_t id = 0; id < level.shaders.size(); ++id)
        if (!catalog.addShader(static_cast<uint32_t>(id), level.shaders[id].raw.c_str()))
            return fail("catalog shader add failed: " + catalog.lastError, error);

    for (int set = 0; set < 2; ++set) {
        const bool alternate = set != 0;
        const std::vector<level_reader::VertexBuffer>& vbs =
            alternate ? level.alternateVbs : level.normalVbs;
        if (!catalog.beginVertexBuffers(alternate, static_cast<uint32_t>(vbs.size())))
            return fail("catalog vertex-table begin failed: " + catalog.lastError, error);
        for (size_t id = 0; id < vbs.size(); ++id) {
            const level_geometry::VertexLayout layout = makeLayout(vbs[id]);
            if (!catalog.addVertexBuffer(alternate, static_cast<uint32_t>(id), layout,
                                         vbs[id].bytes.data(), static_cast<uint32_t>(vbs[id].bytes.size()),
                                         false, 0))
                return fail("catalog vertex-buffer add failed: " + catalog.lastError, error);
        }
    }

    for (int set = 0; set < 2; ++set) {
        const bool alternate = set != 0;
        const std::vector<level_reader::IndexBuffer>& ibs =
            alternate ? level.alternateIbs : level.normalIbs;
        if (!catalog.beginIndexBuffers(alternate, static_cast<uint32_t>(ibs.size())))
            return fail("catalog index-table begin failed: " + catalog.lastError, error);
        for (size_t id = 0; id < ibs.size(); ++id) {
            const Bytes bytes = littleEndianIndexBytes(ibs[id]);
            if (!catalog.addIndexBuffer(alternate, static_cast<uint32_t>(id), ibs[id].indexCount,
                                        bytes.data(), static_cast<uint32_t>(bytes.size()), false, 0))
                return fail("catalog index-buffer add failed: " + catalog.lastError, error);
        }
    }

    if (!catalog.beginGlobalSWIs(static_cast<uint32_t>(level.globalSwis.size())))
        return fail("catalog global-SWI begin failed: " + catalog.lastError, error);
    for (size_t id = 0; id < level.globalSwis.size(); ++id) {
        const std::vector<level_catalog::SlideWindow> windows = makeWindows(level.globalSwis[id]);
        if (!catalog.addGlobalSWI(static_cast<uint32_t>(id), windows.data(), static_cast<uint32_t>(windows.size())))
            return fail("catalog global-SWI add failed: " + catalog.lastError, error);
    }

    for (size_t id = 0; id < level.visuals.size(); ++id) {
        const level_reader::Visual& source = level.visuals[id];
        level_catalog::VisualEntry visual{};
        visual.levelIndex = source.id;
        visual.type = source.type;
        visual.shaderId = source.shaderId;
        visual.normal.ref = makeRef(source.normal.ref, source.normal.windows);
        visual.alternate.ref = makeRef(source.alternate.ref, source.alternate.windows);
        const std::vector<level_catalog::SlideWindow> normalWindows = makeWindows(source.normal.windows);
        const std::vector<level_catalog::SlideWindow> alternateWindows = makeWindows(source.alternate.windows);
        if (!catalog.addVisual(visual, normalWindows.data(), static_cast<uint32_t>(normalWindows.size()),
                               alternateWindows.data(), static_cast<uint32_t>(alternateWindows.size())))
            return fail("catalog visual add failed: " + catalog.lastError, error);
    }

    if (!catalog.finalize())
        return fail("catalog finalize failed: " + catalog.lastError, error);
    return true;
}

bool sameLayout(const level_geometry::VertexLayout& catalog, const level_geometry::VertexLayout& expected) {
    if (catalog.stride != expected.stride || catalog.vertexCount != expected.vertexCount ||
        catalog.elementCount != expected.elementCount || catalog.truncated != expected.truncated)
        return false;
    for (uint32_t i = 0; i < expected.elementCount; ++i) {
        const level_geometry::Element& a = catalog.elements[i];
        const level_geometry::Element& b = expected.elements[i];
        if (a.stream != b.stream || a.type != b.type || a.usage != b.usage ||
            a.usageIndex != b.usageIndex || a.method != b.method || a.offset != b.offset)
            return false;
    }
    return true;
}

bool sameWindows(const std::vector<level_catalog::SlideWindow>& actual,
                 const std::vector<level_reader::SlideWindow>& expected) {
    if (actual.size() != expected.size())
        return false;
    for (size_t i = 0; i < actual.size(); ++i)
        if (actual[i].offset != expected[i].offset || actual[i].num_tris != expected[i].numTris ||
            actual[i].num_verts != expected[i].numVerts)
            return false;
    return true;
}

bool sameWindowSlice(const level_catalog::Catalog& catalog, const level_catalog::GeometryEntry& entry,
                     const std::vector<level_reader::SlideWindow>& expected) {
    uint32_t count = 0;
    const level_catalog::SlideWindow* actual = catalog.getWindows(entry, count);
    if (count != static_cast<uint32_t>(expected.size()))
        return false;
    for (size_t i = 0; i < expected.size(); ++i)
        if (!actual || actual[i].offset != expected[i].offset ||
            actual[i].num_tris != expected[i].numTris || actual[i].num_verts != expected[i].numVerts)
            return false;
    return true;
}

bool sameRef(const level_geometry::GeometryRef& actual, const level_reader::GeometryRef& expected,
             size_t windowCount) {
    if (actual.valid != expected.valid)
        return false;
    if (!expected.valid)
        return actual.lodCount == 0;
    return actual.vbId == expected.vbId && actual.ibId == expected.ibId &&
           actual.vBase == expected.vBase && actual.vCount == expected.vCount &&
           actual.iBase == expected.iBase && actual.iCount == expected.iCount &&
           actual.lodCount == static_cast<uint32_t>(windowCount);
}

bool verifyCatalog(const level_reader::Level& level, const level_catalog::Catalog& catalog,
                   std::string& error) {
    if (!require(catalog.ready && !catalog.nativeMode, "catalog did not finalize in R4 mode", error))
        return false;
    if (!require(catalog.shaders.size() == level.shaders.size(), "material table size mismatch", error))
        return false;
    for (size_t i = 0; i < level.shaders.size(); ++i)
        if (!require(catalog.shaders[i] == level.shaders[i].raw, "material value mismatch", error))
            return false;
    if (!require(catalog.materialsHash == level.materialsHash, "material digest mismatch", error) ||
        !require(catalog.geometryHash == level.geometryHash, "geometry digest mismatch", error) ||
        !require(catalog.normalCount == level.normalCount, "normal geometry count mismatch", error) ||
        !require(catalog.alternateCount == level.alternateCount, "alternate geometry count mismatch", error) ||
        !require(catalog.windowRefCount == level.windowRefCount, "window reference count mismatch", error))
        return false;

    for (int set = 0; set < 2; ++set) {
        const bool alternate = set != 0;
        const std::vector<level_reader::VertexBuffer>& expectedVbs =
            alternate ? level.alternateVbs : level.normalVbs;
        const std::vector<level_catalog::VertexBufferMeta>& actualVbs =
            alternate ? catalog.alternateVBs : catalog.normalVBs;
        if (!require(actualVbs.size() == expectedVbs.size(), "vertex table size mismatch", error))
            return false;
        for (size_t i = 0; i < expectedVbs.size(); ++i) {
            const level_reader::VertexBuffer& source = expectedVbs[i];
            const level_catalog::VertexBufferMeta& actual = actualVbs[i];
            const level_geometry::VertexLayout expected = makeLayout(source);
            if (!require(sameLayout(actual.layout, expected), "vertex layout mismatch", error) ||
                !require(actual.byteSize == source.bytes.size(), "vertex byte-size mismatch", error) ||
                !require(actual.layoutHash == source.layoutHash, "vertex layout hash mismatch", error) ||
                !require(actual.srcHash == source.srcHash, "vertex source hash mismatch", error) ||
                !require(!actual.hasVerifiedHash && actual.verifiedHash == 0, "vertex verification metadata mismatch", error))
                return false;
        }

        const std::vector<level_reader::IndexBuffer>& expectedIbs =
            alternate ? level.alternateIbs : level.normalIbs;
        const std::vector<level_catalog::IndexBufferMeta>& actualIbs =
            alternate ? catalog.alternateIBs : catalog.normalIBs;
        if (!require(actualIbs.size() == expectedIbs.size(), "index table size mismatch", error))
            return false;
        for (size_t i = 0; i < expectedIbs.size(); ++i) {
            const level_reader::IndexBuffer& source = expectedIbs[i];
            const level_catalog::IndexBufferMeta& actual = actualIbs[i];
            if (!require(actual.indexCount == source.indexCount, "index-count mismatch", error) ||
                !require(actual.byteSize == static_cast<uint32_t>(source.indices.size() * 2u), "index byte-size mismatch", error) ||
                !require(actual.srcHash == source.srcHash, "index source hash mismatch", error) ||
                !require(!actual.hasVerifiedHash && actual.verifiedHash == 0, "index verification metadata mismatch", error))
                return false;
        }
    }

    if (!require(catalog.globalSWIs.size() == level.globalSwis.size(), "global SWI table size mismatch", error))
        return false;
    for (size_t i = 0; i < level.globalSwis.size(); ++i)
        if (!require(sameWindows(catalog.globalSWIs[i], level.globalSwis[i]), "global SWI entry mismatch", error))
            return false;

    if (!require(catalog.visuals.size() == level.visuals.size(), "visual table size mismatch", error))
        return false;
    for (size_t i = 0; i < level.visuals.size(); ++i) {
        const level_reader::Visual& source = level.visuals[i];
        const level_catalog::VisualEntry& actual = catalog.visuals[i];
        if (!require(actual.levelIndex == source.id, "visual identity mismatch", error) ||
            !require(actual.type == source.type, "visual type mismatch", error) ||
            !require(actual.shaderId == source.shaderId, "visual material mismatch", error) ||
            !require(sameRef(actual.normal.ref, source.normal.ref, source.normal.windows.size()), "normal visual range mismatch", error) ||
            !require(sameRef(actual.alternate.ref, source.alternate.ref, source.alternate.windows.size()), "alternate visual range mismatch", error) ||
            !require(sameWindowSlice(catalog, actual.normal, source.normal.windows), "normal visual windows mismatch", error) ||
            !require(sameWindowSlice(catalog, actual.alternate, source.alternate.windows), "alternate visual windows mismatch", error))
            return false;
    }
    return true;
}

level_reader::SourceDigest sourceDigest(const Bytes& bytes) {
    level_reader::SourceDigest digest{};
    digest.length = static_cast<uint64_t>(bytes.size());
    digest.fnv = level_reader::Fnv1a64::of(bytes.data(), bytes.size());
    digest.sha256 = level_reader::Sha256::of(bytes.data(), bytes.size());
    return digest;
}

bool verifySources(const level_reader::Level& level, const level_reader::SourceDigest expected[3],
                   std::string& error) {
    for (size_t i = 0; i < 3; ++i) {
        if (level.sources[i].length != expected[i].length || level.sources[i].fnv != expected[i].fnv ||
            level.sources[i].sha256 != expected[i].sha256)
            return fail("source identity digest or size mismatch", error);
    }
    return true;
}

bool mutateOneIndex(level_reader::Level& level) {
    for (int set = 0; set < 2; ++set) {
        const bool alternate = set != 0;
        std::vector<level_reader::IndexBuffer>& buffers =
            alternate ? level.alternateIbs : level.normalIbs;
        for (auto& buffer : buffers) {
            if (!buffer.indices.empty()) {
                buffer.indices[0] ^= 1u;
                return true;
            }
        }
    }
    return false;
}

bool mutateOneRange(level_reader::Level& level) {
    for (int set = 0; set < 2; ++set) {
        for (level_reader::Visual& visual : level.visuals) {
            level_reader::GeometrySet& geometry = set ? visual.alternate : visual.normal;
            if (!geometry.ref.valid)
                continue;
            const bool alternate = set != 0;
            const std::vector<level_reader::VertexBuffer>& vbs =
                alternate ? level.alternateVbs : level.normalVbs;
            const std::vector<level_reader::IndexBuffer>& ibs =
                alternate ? level.alternateIbs : level.normalIbs;
            if (geometry.ref.vbId >= vbs.size() || geometry.ref.ibId >= ibs.size())
                return false;
            const uint64_t vEnd = static_cast<uint64_t>(geometry.ref.vBase) + geometry.ref.vCount;
            const uint64_t iEnd = static_cast<uint64_t>(geometry.ref.iBase) + geometry.ref.iCount;
            if (geometry.ref.vBase > 0) {
                --geometry.ref.vBase;
                return true;
            }
            if (vEnd < vbs[geometry.ref.vbId].vertexCount) {
                ++geometry.ref.vBase;
                return true;
            }
            if (geometry.ref.iBase > 0) {
                --geometry.ref.iBase;
                return true;
            }
            if (iEnd < ibs[geometry.ref.ibId].indexCount) {
                ++geometry.ref.iBase;
                return true;
            }
            if (geometry.windows.empty() && geometry.ref.vCount > 0) {
                --geometry.ref.vCount;
                return true;
            }
        }
    }
    return false;
}

bool runNegativeControls(const level_reader::Level& baseline, const level_catalog::Catalog& baselineCatalog,
                         std::string& error) {
    {
        level_reader::Level mutated = baseline;
        if (!mutateOneIndex(mutated))
            return fail("negative index control has no retained index to mutate", error);
        std::string retainedError;
        if (level_reader::verify_retained(mutated, retainedError))
            return fail("negative index control was not detected by retained verification", error);
        level_catalog::Catalog catalog;
        if (!populateCatalog(mutated, catalog, error))
            return false;
        bool changed = false;
        for (size_t i = 0; i < catalog.normalIBs.size(); ++i)
            changed = changed || catalog.normalIBs[i].srcHash != baselineCatalog.normalIBs[i].srcHash;
        for (size_t i = 0; i < catalog.alternateIBs.size(); ++i)
            changed = changed || catalog.alternateIBs[i].srcHash != baselineCatalog.alternateIBs[i].srcHash;
        if (!changed)
            return fail("negative index control did not diverge from baseline", error);
    }

    {
        level_reader::Level mutated = baseline;
        if (mutated.shaders.empty())
            return fail("negative material control has no material to mutate", error);
        mutated.shaders.front().raw.push_back('#');
        std::string retainedError;
        if (level_reader::verify_retained(mutated, retainedError))
            return fail("negative material control was not detected by retained verification", error);
        level_catalog::Catalog catalog;
        if (!populateCatalog(mutated, catalog, error))
            return false;
        if (catalog.materialsHash == baselineCatalog.materialsHash)
            return fail("negative material control did not diverge from baseline", error);
    }

    {
        level_reader::Level mutated = baseline;
        if (!mutateOneRange(mutated))
            return fail("negative range control could not preserve a valid range mutation", error);
        std::string retainedError;
        if (level_reader::verify_retained(mutated, retainedError))
            return fail("negative range control was not detected by retained verification", error);
        level_catalog::Catalog catalog;
        if (!populateCatalog(mutated, catalog, error))
            return fail("negative range control mutated an invalid catalog range: " + error, error);
        if (catalog.geometryHash == baselineCatalog.geometryHash)
            return fail("negative range control did not diverge from baseline", error);
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: catalog_crosscheck <level-folder>\n";
        return 2;
    }

    const std::filesystem::path folder = argv[1];
    Bytes levelBytes, geomBytes, geomxBytes, cformBytes;
    std::string error;
    if (!readFile(folder / "level", levelBytes, error) ||
        !readFile(folder / "level.geom", geomBytes, error) ||
        !readFile(folder / "level.geomx", geomxBytes, error) ||
        !readFile(folder / "level.cform", cformBytes, error)) {
        std::cerr << "ERROR: " << error << '\n';
        return 1;
    }

    const level_reader::SourceDigest expectedSources[3] = {
        sourceDigest(levelBytes), sourceDigest(geomBytes), sourceDigest(geomxBytes)
    };
    level_reader::Level level;
    if (!level_reader::decode(levelBytes, geomBytes, geomxBytes, level, error)) {
        std::cerr << "ERROR: decode failed: " << error << '\n';
        return 1;
    }
    if (!level_reader::decode_cform(cformBytes, level.cform, error)) {
        std::cerr << "ERROR: cform decode failed: " << error << '\n';
        return 1;
    }

    if (!verifySources(level, expectedSources, error)) {
        std::cerr << "ERROR: " << error << '\n';
        return 1;
    }

    Bytes().swap(levelBytes);
    Bytes().swap(geomBytes);
    Bytes().swap(geomxBytes);
    Bytes().swap(cformBytes);
    if (!level_reader::verify_retained(level, error)) {
        std::cerr << "ERROR: retained verification failed: " << error << '\n';
        return 1;
    }

    level_catalog::Catalog catalog;
    if (!populateCatalog(level, catalog, error) || !verifyCatalog(level, catalog, error) ||
        !runNegativeControls(level, catalog, error)) {
        std::cerr << "ERROR: " << error << '\n';
        return 1;
    }

    std::cout << "OK shaders=" << level.shaders.size()
              << " visuals=" << level.visuals.size()
              << " nv=" << level.normalVbs.size()
              << " ni=" << level.normalIbs.size()
              << " xv=" << level.alternateVbs.size()
              << " xi=" << level.alternateIbs.size()
              << " global_swis=" << level.globalSwis.size()
              << " windows=" << level.windowRefCount
              << " cform=" << level.cform.vertexCount << '/' << level.cform.faceCount
              << " retained=" << level.retainedBytes
              << " controls=3\n";
    return 0;
}
