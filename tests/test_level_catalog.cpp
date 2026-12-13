#include "mini_test.h"

#include "../ogsr_engine/Include/level_catalog.h"

#include <cstdint>
#include <string>
#include <vector>

namespace
{
using level_catalog::Catalog;
using level_catalog::SlideWindow;
using level_geometry::GeometryRef;

constexpr uint32_t kVertStride = 20;

std::vector<unsigned char> MakeBytes(size_t n, unsigned char seed)
{
    std::vector<unsigned char> b(n);
    for (size_t i = 0; i < n; ++i)
        b[i] = static_cast<unsigned char>(seed + i * 7);
    return b;
}

// Two-element layout: Position f3 at 0, TexCoord f2 at 12.
level_geometry::VertexLayout MakeLayout(uint32_t vertices, uint32_t stride)
{
    level_geometry::VertexLayout l{};
    l.stride = stride;
    l.vertexCount = vertices;
    l.elementCount = 2;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    l.elements[1] = {0, level_geometry::Float2, level_geometry::TexCoord, 1, 0, 12};
    return l;
}

GeometryRef MakeRef(uint32_t vbId, uint32_t ibId, uint32_t vBase, uint32_t vCount,
                    uint32_t iBase, uint32_t iCount, uint32_t lodCount)
{
    GeometryRef r{};
    r.valid = true;
    r.vbId = vbId;
    r.ibId = ibId;
    r.vBase = vBase;
    r.vCount = vCount;
    r.iBase = iBase;
    r.iCount = iCount;
    r.lodCount = lodCount;
    return r;
}

// The verified hash the loader would report: source hash in native mode, none otherwise.
uint64_t Verified(bool native, const std::vector<unsigned char>& bytes)
{
    return native ? level_catalog::Fnv1a64::hashBytes(bytes.data(), bytes.size()) : 0;
}

// Fully populated catalog (2 shaders, 2 normal + 1 alternate VB/IB, one global SWI row,
// two visuals incl. a zero-triangle window) without finalize.
bool PopulateFull(Catalog& cat, bool native, const char* shader0 = "materials\\lens")
{
    const std::vector<unsigned char> vb0 = MakeBytes(8 * kVertStride, 0);
    const std::vector<unsigned char> vb1 = MakeBytes(4 * 24, 64);
    const std::vector<unsigned char> avb = MakeBytes(4 * 28, 128);
    const std::vector<unsigned char> ib0 = MakeBytes(12 * 2, 200);
    const std::vector<unsigned char> ib1 = MakeBytes(6 * 2, 230);
    const std::vector<unsigned char> aib = MakeBytes(6 * 2, 240);

    if (!cat.begin(native))
        return false;
    if (!cat.beginShaders(2))
        return false;
    if (!cat.addShader(0, shader0))
        return false;
    if (!cat.addShader(1, "materials\\wall"))
        return false;

    if (!cat.beginVertexBuffers(false, 2))
        return false;
    if (!cat.addVertexBuffer(false, 0, MakeLayout(8, kVertStride), vb0.data(),
                             static_cast<uint32_t>(vb0.size()), native, Verified(native, vb0)))
        return false;
    if (!cat.addVertexBuffer(false, 1, MakeLayout(4, 24), vb1.data(),
                             static_cast<uint32_t>(vb1.size()), native, Verified(native, vb1)))
        return false;
    if (!cat.beginVertexBuffers(true, 1))
        return false;
    if (!cat.addVertexBuffer(true, 0, MakeLayout(4, 28), avb.data(),
                             static_cast<uint32_t>(avb.size()), native, Verified(native, avb)))
        return false;

    if (!cat.beginIndexBuffers(false, 2))
        return false;
    if (!cat.addIndexBuffer(false, 0, 12, ib0.data(), static_cast<uint32_t>(ib0.size()),
                            native, Verified(native, ib0)))
        return false;
    if (!cat.addIndexBuffer(false, 1, 6, ib1.data(), static_cast<uint32_t>(ib1.size()),
                            native, Verified(native, ib1)))
        return false;
    if (!cat.beginIndexBuffers(true, 1))
        return false;
    if (!cat.addIndexBuffer(true, 0, 6, aib.data(), static_cast<uint32_t>(aib.size()),
                            native, Verified(native, aib)))
        return false;

    if (!cat.beginGlobalSWIs(1))
        return false;
    const SlideWindow globalWins[2] = {{0, 2, 8}, {6, 2, 4}};
    if (!cat.addGlobalSWI(0, globalWins, 2))
        return false;

    level_catalog::VisualEntry v0{};
    v0.levelIndex = 0;
    v0.type = 0x1;
    v0.shaderId = 1;
    v0.normal.ref = MakeRef(0, 0, 0, 8, 0, 12, 2);
    v0.alternate.ref = MakeRef(0, 0, 0, 4, 0, 6, 1);
    const SlideWindow nw0[2] = {{0, 2, 8}, {6, 2, 4}};
    const SlideWindow aw0[1] = {{0, 2, 4}};
    if (!cat.addVisual(v0, nw0, 2, aw0, 1))
        return false;

    level_catalog::VisualEntry v1{};
    v1.levelIndex = 1;
    v1.type = 0x3;
    v1.shaderId = 0;
    v1.normal.ref = MakeRef(1, 1, 0, 4, 0, 6, 1);
    const SlideWindow nw1[1] = {{3, 0, 2}}; // zero-triangle window: legal
    if (!cat.addVisual(v1, nw1, 1, nullptr, 0))
        return false;

    return true;
}

void ExpectPositive(Catalog& cat, bool native)
{
    CHECK(cat.ready);
    CHECK_EQ(cat.nativeMode, native);
    CHECK_EQ(cat.visuals.size(), 2u);
    CHECK_EQ(cat.shaders.size(), 2u);
    CHECK_EQ(cat.normalCount, 2u);
    CHECK_EQ(cat.alternateCount, 1u);
    CHECK_EQ(cat.windowRefCount, 4u);
    CHECK(cat.materialsHash != 0);
    CHECK(cat.geometryHash != 0);

    CHECK(cat.findVisual(0) != nullptr);
    CHECK(cat.findVisual(1) != nullptr);
    CHECK(cat.findVisual(2) == nullptr);
    CHECK_EQ(*cat.getShader(0), std::string("materials\\lens"));
    CHECK_EQ(*cat.getShader(1), std::string("materials\\wall"));
    CHECK(cat.getShader(2) == nullptr);

    // Verified-hash contract holds for both buffer types in both modes.
    const level_catalog::VertexBufferMeta* nvb = cat.getVertexBuffer(false, 0);
    CHECK(nvb != nullptr);
    if (nvb) {
        CHECK_EQ(nvb->hasVerifiedHash, native);
        if (native)
            CHECK_EQ(nvb->srcHash, nvb->verifiedHash);
        CHECK(nvb->layoutHash != 0);
    }
    const level_catalog::VertexBufferMeta* avb = cat.getVertexBuffer(true, 0);
    CHECK(avb != nullptr);
    if (avb)
        CHECK_EQ(avb->hasVerifiedHash, native);
    const level_catalog::IndexBufferMeta* nib = cat.getIndexBuffer(false, 0);
    CHECK(nib != nullptr);
    if (nib) {
        CHECK_EQ(nib->hasVerifiedHash, native);
        if (native)
            CHECK_EQ(nib->srcHash, nib->verifiedHash);
        CHECK_EQ(nib->indexCount, 12u);
    }
    CHECK(cat.getIndexBuffer(true, 0) != nullptr);
    CHECK(cat.getVertexBuffer(false, 1) != nullptr);
    CHECK(cat.getVertexBuffer(false, 2) == nullptr);
    CHECK(cat.getIndexBuffer(false, 2) == nullptr);

    const level_catalog::VisualEntry* v0 = cat.findVisual(0);
    CHECK(v0 != nullptr);
    if (v0) {
        uint32_t count = 0;
        const SlideWindow* wins = cat.getWindows(v0->normal, count);
        CHECK(wins != nullptr);
        CHECK_EQ(count, 2u);
        if (wins) {
            CHECK_EQ(wins[0].offset, 0u);
            CHECK_EQ(wins[0].num_tris, 2);
            CHECK_EQ(wins[0].num_verts, 8);
            CHECK_EQ(wins[1].offset, 6u);
            CHECK_EQ(wins[1].num_tris, 2);
            CHECK_EQ(wins[1].num_verts, 4);
        }
        const SlideWindow* altWin = cat.getWindow(v0->alternate, 0);
        CHECK(altWin != nullptr);
        if (altWin) {
            CHECK_EQ(altWin->num_tris, 2);
            CHECK_EQ(altWin->num_verts, 4);
        }
        CHECK(cat.getWindow(v0->normal, 2) == nullptr);
        CHECK(cat.getWindow(v0->alternate, 1) == nullptr);
    }

    const level_catalog::VisualEntry* v1 = cat.findVisual(1);
    CHECK(v1 != nullptr);
    if (v1) {
        const SlideWindow* zero = cat.getWindow(v1->normal, 0);
        CHECK(zero != nullptr);
        if (zero) {
            CHECK_EQ(zero->num_tris, 0);
            CHECK_EQ(zero->offset, 3u);
            CHECK_EQ(zero->num_verts, 2);
        }
        uint32_t altCount = 7;
        CHECK(cat.getWindows(v1->alternate, altCount) == nullptr && altCount == 0);
    }

    // Global SWI table content.
    CHECK_EQ(cat.globalSWIs.size(), 1u);
    if (cat.globalSWIs.size() == 1) {
        CHECK_EQ(cat.globalSWIs[0].size(), 2u);
        if (cat.globalSWIs[0].size() == 2) {
            CHECK_EQ(cat.globalSWIs[0][0].num_tris, 2);
            CHECK_EQ(cat.globalSWIs[0][1].offset, 6u);
        }
    }

    // Catalog is closed after finalize: no further mutation, no second finalize.
    level_catalog::VisualEntry extra{};
    extra.levelIndex = 2;
    CHECK(!cat.addVisual(extra, nullptr, 0, nullptr, 0));
    CHECK(!cat.addShader(0, "x"));
    CHECK(!cat.finalize());
    CHECK(!cat.lastError.empty());
}

TEST(LevelCatalog, PositiveNative)
{
    Catalog cat;
    CHECK(PopulateFull(cat, true));
    CHECK(cat.finalize());
    ExpectPositive(cat, true);
}

TEST(LevelCatalog, PositiveNonNative)
{
    Catalog cat;
    CHECK(PopulateFull(cat, false));
    CHECK(cat.finalize());
    ExpectPositive(cat, false);
}

TEST(LevelCatalog, EmptyGlobalSWITableIsLegal)
{
    // Cordon-like: every table begun, global SWI table empty, visual not progressive.
    Catalog cat;
    CHECK(cat.begin(true));
    CHECK(cat.beginShaders(1));
    CHECK(cat.addShader(0, "materials\\terrain"));
    const std::vector<unsigned char> vb = MakeBytes(6 * kVertStride, 16);
    const std::vector<unsigned char> ib = MakeBytes(6 * 2, 90);
    CHECK(cat.beginVertexBuffers(false, 1));
    CHECK(cat.beginVertexBuffers(true, 0));
    CHECK(cat.beginIndexBuffers(false, 1));
    CHECK(cat.beginIndexBuffers(true, 0));
    CHECK(cat.addVertexBuffer(false, 0, MakeLayout(6, kVertStride), vb.data(),
                              static_cast<uint32_t>(vb.size()), true, Verified(true, vb)));
    CHECK(cat.addIndexBuffer(false, 0, 6, ib.data(), static_cast<uint32_t>(ib.size()),
                             true, Verified(true, ib)));
    CHECK(cat.beginGlobalSWIs(0));
    level_catalog::VisualEntry e{};
    e.levelIndex = 0;
    e.type = 0x1;
    e.shaderId = 0;
    e.normal.ref = MakeRef(0, 0, 0, 6, 0, 6, 0);
    CHECK(cat.addVisual(e, nullptr, 0, nullptr, 0));
    CHECK(cat.finalize());
    CHECK(cat.ready);
    CHECK(cat.globalSWIs.empty());
    CHECK_EQ(cat.windowRefCount, 0u);
    CHECK(cat.findVisual(0) != nullptr && cat.findVisual(0)->normal.ref.lodCount == 0);
}

TEST(LevelCatalog, FinalizeRequiresAllTableBegins)
{
    {
        // Global SWI table never begun.
        Catalog cat;
        CHECK(cat.begin(false));
        CHECK(cat.beginShaders(1));
        CHECK(cat.addShader(0, "m"));
        CHECK(cat.beginVertexBuffers(false, 0));
        CHECK(cat.beginVertexBuffers(true, 0));
        CHECK(cat.beginIndexBuffers(false, 0));
        CHECK(cat.beginIndexBuffers(true, 0));
        level_catalog::VisualEntry e{};
        e.levelIndex = 0;
        e.shaderId = 0;
        CHECK(cat.addVisual(e, nullptr, 0, nullptr, 0));
        CHECK(!cat.finalize());
        CHECK(!cat.lastError.empty());
    }
    {
        // Alternate VB table never begun.
        Catalog cat;
        CHECK(cat.begin(true));
        CHECK(cat.beginShaders(1));
        CHECK(cat.addShader(0, "m"));
        CHECK(cat.beginVertexBuffers(false, 0));
        CHECK(cat.beginIndexBuffers(false, 0));
        CHECK(cat.beginIndexBuffers(true, 0));
        CHECK(cat.beginGlobalSWIs(0));
        level_catalog::VisualEntry e{};
        e.levelIndex = 0;
        e.shaderId = 0;
        CHECK(cat.addVisual(e, nullptr, 0, nullptr, 0));
        CHECK(!cat.finalize());
        CHECK(!cat.lastError.empty());
    }
}

TEST(LevelCatalog, FinalizeRejectsPartialTables)
{
    // Shader table begun with two, only one added.
    Catalog cat;
    CHECK(cat.begin(false));
    CHECK(cat.beginShaders(2));
    CHECK(cat.addShader(0, "a"));
    CHECK(cat.beginVertexBuffers(false, 0));
    CHECK(cat.beginVertexBuffers(true, 0));
    CHECK(cat.beginIndexBuffers(false, 0));
    CHECK(cat.beginIndexBuffers(true, 0));
    CHECK(cat.beginGlobalSWIs(0));
    CHECK(!cat.finalize());
    CHECK(!cat.lastError.empty());
}

TEST(LevelCatalog, FinalizeRejectsEmptyCatalog)
{
    {
        // Every table begun but nothing in it: no visuals.
        Catalog cat;
        CHECK(cat.begin(false));
        CHECK(cat.beginShaders(0));
        CHECK(cat.beginVertexBuffers(false, 0));
        CHECK(cat.beginVertexBuffers(true, 0));
        CHECK(cat.beginIndexBuffers(false, 0));
        CHECK(cat.beginIndexBuffers(true, 0));
        CHECK(cat.beginGlobalSWIs(0));
        CHECK(!cat.finalize());
        CHECK(!cat.lastError.empty());
    }
    {
        // Visuals without container geometry do not excuse empty primary tables.
        Catalog cat;
        CHECK(cat.begin(false));
        CHECK(cat.beginShaders(1));
        CHECK(cat.addShader(0, "m"));
        CHECK(cat.beginVertexBuffers(false, 0));
        CHECK(cat.beginVertexBuffers(true, 0));
        CHECK(cat.beginIndexBuffers(false, 0));
        CHECK(cat.beginIndexBuffers(true, 0));
        CHECK(cat.beginGlobalSWIs(0));
        level_catalog::VisualEntry e{};
        e.levelIndex = 0;
        e.shaderId = 0;
        CHECK(cat.addVisual(e, nullptr, 0, nullptr, 0));
        CHECK(!cat.finalize());
        CHECK(!cat.lastError.empty());
    }
}

TEST(LevelCatalog, VerifiedHashFlagMustMatchMode)
{
    const std::vector<unsigned char> vb = MakeBytes(4 * kVertStride, 1);
    const std::vector<unsigned char> ib = MakeBytes(6 * 2, 2);

    {
        // Verified flag set outside native mode.
        Catalog cat;
        CHECK(cat.begin(false));
        CHECK(cat.beginShaders(1));
        CHECK(cat.addShader(0, "m"));
        CHECK(cat.beginVertexBuffers(false, 1));
        CHECK(cat.beginVertexBuffers(true, 0));
        CHECK(cat.beginIndexBuffers(false, 1));
        CHECK(cat.beginIndexBuffers(true, 0));
        CHECK(cat.addVertexBuffer(false, 0, MakeLayout(4, kVertStride), vb.data(),
                                  static_cast<uint32_t>(vb.size()), true, 0));
        CHECK(cat.addIndexBuffer(false, 0, 6, ib.data(), static_cast<uint32_t>(ib.size()),
                                 false, 0));
        CHECK(cat.beginGlobalSWIs(0));
        level_catalog::VisualEntry e{};
        e.levelIndex = 0;
        e.shaderId = 0;
        e.normal.ref = MakeRef(0, 0, 0, 4, 0, 6, 0);
        CHECK(cat.addVisual(e, nullptr, 0, nullptr, 0));
        CHECK(!cat.finalize());
        CHECK(!cat.lastError.empty());
    }
    {
        // Verified flag missing in native mode.
        Catalog cat;
        CHECK(cat.begin(true));
        CHECK(cat.beginShaders(1));
        CHECK(cat.addShader(0, "m"));
        CHECK(cat.beginVertexBuffers(false, 1));
        CHECK(cat.beginVertexBuffers(true, 0));
        CHECK(cat.beginIndexBuffers(false, 1));
        CHECK(cat.beginIndexBuffers(true, 0));
        CHECK(cat.addVertexBuffer(false, 0, MakeLayout(4, kVertStride), vb.data(),
                                  static_cast<uint32_t>(vb.size()), true,
                                  level_catalog::Fnv1a64::hashBytes(vb.data(), vb.size())));
        CHECK(cat.addIndexBuffer(false, 0, 6, ib.data(), static_cast<uint32_t>(ib.size()),
                                 false, 0));
        CHECK(cat.beginGlobalSWIs(0));
        level_catalog::VisualEntry e{};
        e.levelIndex = 0;
        e.shaderId = 0;
        e.normal.ref = MakeRef(0, 0, 0, 4, 0, 6, 0);
        CHECK(cat.addVisual(e, nullptr, 0, nullptr, 0));
        CHECK(!cat.finalize());
        CHECK(!cat.lastError.empty());
    }
}

TEST(LevelCatalog, NativeHashMismatchRejected)
{
    const std::vector<unsigned char> vb = MakeBytes(4 * kVertStride, 3);
    const std::vector<unsigned char> ib = MakeBytes(6 * 2, 4);
    const uint64_t vbHash = level_catalog::Fnv1a64::hashBytes(vb.data(), vb.size());
    const uint64_t ibHash = level_catalog::Fnv1a64::hashBytes(ib.data(), ib.size());

    {
        // Vertex buffer verified hash does not match the source hash.
        Catalog cat;
        CHECK(cat.begin(true));
        CHECK(cat.beginShaders(1));
        CHECK(cat.addShader(0, "m"));
        CHECK(cat.beginVertexBuffers(false, 1));
        CHECK(cat.beginVertexBuffers(true, 0));
        CHECK(cat.beginIndexBuffers(false, 1));
        CHECK(cat.beginIndexBuffers(true, 0));
        CHECK(cat.addVertexBuffer(false, 0, MakeLayout(4, kVertStride), vb.data(),
                                  static_cast<uint32_t>(vb.size()), true, vbHash ^ 1));
        CHECK(cat.addIndexBuffer(false, 0, 6, ib.data(), static_cast<uint32_t>(ib.size()),
                                 true, ibHash));
        CHECK(cat.beginGlobalSWIs(0));
        level_catalog::VisualEntry e{};
        e.levelIndex = 0;
        e.shaderId = 0;
        e.normal.ref = MakeRef(0, 0, 0, 4, 0, 6, 0);
        CHECK(cat.addVisual(e, nullptr, 0, nullptr, 0));
        CHECK(!cat.finalize());
        CHECK(!cat.lastError.empty());
    }
    {
        // Index buffer verified hash does not match the source hash.
        Catalog cat;
        CHECK(cat.begin(true));
        CHECK(cat.beginShaders(1));
        CHECK(cat.addShader(0, "m"));
        CHECK(cat.beginVertexBuffers(false, 1));
        CHECK(cat.beginVertexBuffers(true, 0));
        CHECK(cat.beginIndexBuffers(false, 1));
        CHECK(cat.beginIndexBuffers(true, 0));
        CHECK(cat.addVertexBuffer(false, 0, MakeLayout(4, kVertStride), vb.data(),
                                  static_cast<uint32_t>(vb.size()), true, vbHash));
        CHECK(cat.addIndexBuffer(false, 0, 6, ib.data(), static_cast<uint32_t>(ib.size()),
                                 true, ibHash + 1));
        CHECK(cat.beginGlobalSWIs(0));
        level_catalog::VisualEntry e{};
        e.levelIndex = 0;
        e.shaderId = 0;
        e.normal.ref = MakeRef(0, 0, 0, 4, 0, 6, 0);
        CHECK(cat.addVisual(e, nullptr, 0, nullptr, 0));
        CHECK(!cat.finalize());
        CHECK(!cat.lastError.empty());
    }
}

TEST(LevelCatalog, InvalidLayoutsRejected)
{
    const std::vector<unsigned char> vb = MakeBytes(4 * kVertStride, 5);
    Catalog cat;
    CHECK(cat.begin(false));
    CHECK(cat.beginVertexBuffers(false, 2));

    level_geometry::VertexLayout empty{};
    CHECK(!cat.addVertexBuffer(false, 0, empty, vb.data(), 0, false, 0));

    level_geometry::VertexLayout truncated = MakeLayout(4, kVertStride);
    truncated.truncated = true;
    CHECK(!cat.addVertexBuffer(false, 0, truncated, vb.data(),
                               static_cast<uint32_t>(vb.size()), false, 0));

    level_geometry::VertexLayout unkType = MakeLayout(4, kVertStride);
    unkType.elements[0].type = level_geometry::TypeUnknown;
    CHECK(!cat.addVertexBuffer(false, 0, unkType, vb.data(),
                               static_cast<uint32_t>(vb.size()), false, 0));

    level_geometry::VertexLayout unkUsage = MakeLayout(4, kVertStride);
    unkUsage.elements[1].usage = level_geometry::UsageUnknown;
    CHECK(!cat.addVertexBuffer(false, 0, unkUsage, vb.data(),
                               static_cast<uint32_t>(vb.size()), false, 0));

    level_geometry::VertexLayout badType = MakeLayout(4, kVertStride);
    badType.elements[0].type = 200;
    CHECK(!cat.addVertexBuffer(false, 0, badType, vb.data(),
                               static_cast<uint32_t>(vb.size()), false, 0));

    level_geometry::VertexLayout badUsage = MakeLayout(4, kVertStride);
    badUsage.elements[0].usage = 200;
    CHECK(!cat.addVertexBuffer(false, 0, badUsage, vb.data(),
                               static_cast<uint32_t>(vb.size()), false, 0));

    level_geometry::VertexLayout noStride = MakeLayout(4, 0);
    CHECK(!cat.addVertexBuffer(false, 0, noStride, vb.data(),
                               static_cast<uint32_t>(vb.size()), false, 0));

    // Rejected adds do not consume ids; the valid add still lands.
    CHECK(cat.addVertexBuffer(false, 0, MakeLayout(4, kVertStride), vb.data(),
                              static_cast<uint32_t>(vb.size()), false, 0));
    CHECK_EQ(cat.normalVBs.size(), 1u);
}

TEST(LevelCatalog, SizeOverflowRejected)
{
    const std::vector<unsigned char> vb = MakeBytes(4 * kVertStride, 6);
    const std::vector<unsigned char> ib = MakeBytes(6 * 2, 7);
    Catalog cat;
    CHECK(cat.begin(false));
    CHECK(cat.beginVertexBuffers(false, 2));
    CHECK(cat.beginIndexBuffers(false, 2));

    // vertexCount * stride exceeds uint32.
    level_geometry::VertexLayout big = MakeLayout(0x10000, 0x10000);
    CHECK(!cat.addVertexBuffer(false, 0, big, vb.data(), 0xFFFFFFFFu, false, 0));

    // vertexCount * stride does not match byteSize.
    CHECK(!cat.addVertexBuffer(false, 0, MakeLayout(4, kVertStride), vb.data(), 79, false, 0));

    // Null source with a non-empty buffer.
    CHECK(!cat.addVertexBuffer(false, 0, MakeLayout(4, kVertStride), nullptr, 80, false, 0));

    // indexCount * 2 exceeds uint32.
    CHECK(!cat.addIndexBuffer(false, 0, 0x80000000u, ib.data(), 0xFFFFFFFFu, false, 0));

    // indexCount * 2 does not match byteSize.
    CHECK(!cat.addIndexBuffer(false, 0, 6, ib.data(), 11, false, 0));

    // Null source with a non-empty index buffer.
    CHECK(!cat.addIndexBuffer(false, 0, 6, nullptr, 12, false, 0));

    // Valid adds still land after the rejections.
    CHECK(cat.addVertexBuffer(false, 0, MakeLayout(4, kVertStride), vb.data(),
                              static_cast<uint32_t>(vb.size()), false, 0));
    CHECK(cat.addIndexBuffer(false, 0, 6, ib.data(), static_cast<uint32_t>(ib.size()),
                             false, 0));
    CHECK_EQ(cat.normalVBs.size(), 1u);
    CHECK_EQ(cat.normalIBs.size(), 1u);
}

TEST(LevelCatalog, GlobalSWITableSequence)
{
    Catalog cat;
    CHECK(cat.begin(false));
    CHECK(cat.beginGlobalSWIs(3));
    const SlideWindow wins[2] = {{0, 1, 4}, {3, 1, 4}};

    CHECK(!cat.addGlobalSWI(1, wins, 2));   // out of sequence
    CHECK(cat.addGlobalSWI(0, nullptr, 0)); // empty row: no nullptr arithmetic
    CHECK(!cat.addGlobalSWI(1, nullptr, 1)); // null pointer with non-zero count
    CHECK(cat.addGlobalSWI(1, wins, 2));
    CHECK(!cat.addGlobalSWI(3, wins, 1));   // id out of bounds

    CHECK_EQ(cat.globalSWIs.size(), 2u);
    CHECK(cat.globalSWIs[0].empty());
    CHECK_EQ(cat.globalSWIs[1].size(), 2u);
    CHECK_EQ(cat.globalSWIs[1][0].num_tris, 1);
    CHECK_EQ(cat.globalSWIs[1][1].offset, 3u);
}

TEST(LevelCatalog, AddVisualBoundsRejected)
{
    Catalog cat;
    CHECK(cat.begin(false));
    CHECK(cat.beginShaders(1));
    CHECK(cat.addShader(0, "m"));
    const std::vector<unsigned char> vb = MakeBytes(4 * kVertStride, 8);
    const std::vector<unsigned char> ib = MakeBytes(6 * 2, 9);
    CHECK(cat.beginVertexBuffers(false, 1));
    CHECK(cat.beginVertexBuffers(true, 0));
    CHECK(cat.beginIndexBuffers(false, 1));
    CHECK(cat.beginIndexBuffers(true, 0));
    CHECK(cat.addVertexBuffer(false, 0, MakeLayout(4, kVertStride), vb.data(),
                              static_cast<uint32_t>(vb.size()), false, 0));
    CHECK(cat.addIndexBuffer(false, 0, 6, ib.data(), static_cast<uint32_t>(ib.size()),
                             false, 0));
    CHECK(cat.beginGlobalSWIs(0));

    const SlideWindow win[1] = {{0, 2, 4}};

    level_catalog::VisualEntry e{};
    e.type = 0x1;

    e.levelIndex = 0;
    e.shaderId = 1; // shaderId out of bounds
    CHECK(!cat.addVisual(e, nullptr, 0, nullptr, 0));

    e.shaderId = 0;
    e.levelIndex = 1; // levelIndex out of sequence
    CHECK(!cat.addVisual(e, nullptr, 0, nullptr, 0));

    e.levelIndex = 0;
    e.normal.ref = MakeRef(5, 0, 0, 4, 0, 6, 0); // vbId out of bounds
    CHECK(!cat.addVisual(e, nullptr, 0, nullptr, 0));

    e.normal.ref = MakeRef(0, 9, 0, 4, 0, 6, 0); // ibId out of bounds
    CHECK(!cat.addVisual(e, nullptr, 0, nullptr, 0));

    e.normal.ref = MakeRef(0, 0, 0, 5, 0, 6, 0); // vertex range exceeds container
    CHECK(!cat.addVisual(e, nullptr, 0, nullptr, 0));

    e.normal.ref = MakeRef(0, 0, 0, 4, 3, 4, 0); // index range exceeds container
    CHECK(!cat.addVisual(e, nullptr, 0, nullptr, 0));

    e.normal.ref = MakeRef(0, 0, 0, 4, 0, 6, 1); // lodCount does not match window count
    CHECK(!cat.addVisual(e, nullptr, 0, nullptr, 0));

    const SlideWindow overTri[1] = {{4, 1, 3}}; // window tris exceed iCount
    CHECK(!cat.addVisual(e, overTri, 1, nullptr, 0));

    const SlideWindow overVerts[1] = {{0, 1, 5}}; // window verts exceed vCount
    CHECK(!cat.addVisual(e, overVerts, 1, nullptr, 0));

    e.normal.ref.valid = false; // invalid set with windows
    CHECK(!cat.addVisual(e, win, 1, nullptr, 0));

    CHECK(cat.visuals.empty());
    CHECK(cat.windows.empty()); // nothing leaked by failed appends

    e.normal.ref = MakeRef(0, 0, 0, 4, 0, 6, 1); // a valid visual still lands
    CHECK(cat.addVisual(e, win, 1, nullptr, 0));
    CHECK_EQ(cat.visuals.size(), 1u);
    CHECK_EQ(cat.visuals[0].normal.windowBegin, 0u);
}

TEST(LevelCatalog, AddVisualRollsBackWindows)
{
    Catalog cat;
    CHECK(cat.begin(false));
    CHECK(cat.beginShaders(1));
    CHECK(cat.addShader(0, "m"));
    const std::vector<unsigned char> nvb = MakeBytes(8 * kVertStride, 10);
    const std::vector<unsigned char> avb = MakeBytes(4 * 28, 11);
    const std::vector<unsigned char> nib = MakeBytes(12 * 2, 12);
    const std::vector<unsigned char> aib = MakeBytes(6 * 2, 13);
    CHECK(cat.beginVertexBuffers(false, 1));
    CHECK(cat.beginVertexBuffers(true, 1));
    CHECK(cat.beginIndexBuffers(false, 1));
    CHECK(cat.beginIndexBuffers(true, 1));
    CHECK(cat.addVertexBuffer(false, 0, MakeLayout(8, kVertStride), nvb.data(),
                              static_cast<uint32_t>(nvb.size()), false, 0));
    CHECK(cat.addVertexBuffer(true, 0, MakeLayout(4, 28), avb.data(),
                              static_cast<uint32_t>(avb.size()), false, 0));
    CHECK(cat.addIndexBuffer(false, 0, 12, nib.data(), static_cast<uint32_t>(nib.size()),
                             false, 0));
    CHECK(cat.addIndexBuffer(true, 0, 6, aib.data(), static_cast<uint32_t>(aib.size()),
                             false, 0));
    CHECK(cat.beginGlobalSWIs(0));

    level_catalog::VisualEntry v0{};
    v0.levelIndex = 0;
    v0.shaderId = 0;
    v0.normal.ref = MakeRef(0, 0, 0, 8, 0, 12, 2);
    v0.alternate.ref = MakeRef(0, 0, 0, 4, 0, 6, 1);
    const SlideWindow nw0[2] = {{0, 2, 8}, {6, 2, 4}};
    const SlideWindow awBad[1] = {{4, 1, 3}}; // alternate set fails after normal appended
    CHECK(!cat.addVisual(v0, nw0, 2, awBad, 1));
    CHECK(cat.windows.empty());
    CHECK(cat.visuals.empty());

    const SlideWindow awOk[1] = {{0, 2, 4}};
    CHECK(cat.addVisual(v0, nw0, 2, awOk, 1));
    CHECK_EQ(cat.visuals.size(), 1u);
    CHECK_EQ(cat.visuals[0].normal.windowBegin, 0u);
    CHECK_EQ(cat.visuals[0].alternate.windowBegin, 2u);

    level_catalog::VisualEntry v1{};
    v1.levelIndex = 1;
    v1.shaderId = 0;
    v1.normal.ref = MakeRef(0, 0, 0, 8, 0, 12, 2);
    const SlideWindow badNw[2] = {{0, 2, 8}, {13, 0, 0}}; // second window fails mid-append
    CHECK(!cat.addVisual(v1, badNw, 2, nullptr, 0));
    CHECK_EQ(cat.windows.size(), 3u); // rolled back to the pre-call size
    CHECK_EQ(cat.visuals.size(), 1u);

    v1.normal.ref = MakeRef(0, 0, 0, 8, 0, 12, 1); // valid retry after the rollback
    const SlideWindow nw1[1] = {{0, 4, 8}};
    CHECK(cat.addVisual(v1, nw1, 1, nullptr, 0));
    CHECK_EQ(cat.visuals.size(), 2u);
    CHECK_EQ(cat.visuals[1].normal.windowBegin, 3u); // no orphan windows shifted it
    CHECK_EQ(cat.windows.size(), 4u);
}

TEST(LevelCatalog, MaterialIdentity)
{
    Catalog a;
    Catalog b;
    Catalog c;
    CHECK(PopulateFull(a, false));
    CHECK(PopulateFull(b, false));
    CHECK(PopulateFull(c, false, "materials\\lens_variant"));
    CHECK(a.finalize());
    CHECK(b.finalize());
    CHECK(c.finalize());
    CHECK_EQ(a.materialsHash, b.materialsHash);
    CHECK_EQ(a.geometryHash, b.geometryHash);
    CHECK(a.materialsHash != c.materialsHash); // shader names feed materials identity
    CHECK_EQ(a.geometryHash, c.geometryHash);  // geometry is independent of shader names
}

TEST(LevelCatalog, HashesIndependentOfMode)
{
    Catalog nativeCat;
    Catalog plainCat;
    CHECK(PopulateFull(nativeCat, true));
    CHECK(PopulateFull(plainCat, false));
    CHECK(nativeCat.finalize());
    CHECK(plainCat.finalize());
    CHECK_EQ(nativeCat.materialsHash, plainCat.materialsHash);
    CHECK_EQ(nativeCat.geometryHash, plainCat.geometryHash);
}

TEST(LevelCatalog, ClearAndReload)
{
    Catalog cat;
    CHECK(PopulateFull(cat, true));
    CHECK(cat.finalize());
    const uint64_t materials = cat.materialsHash;
    const uint64_t geometry = cat.geometryHash;

    cat.clear();
    CHECK(!cat.active && !cat.ready && !cat.nativeMode);
    CHECK(!cat.shadersBegun && !cat.normalVBBegun && !cat.normalIBBegun);
    CHECK(!cat.altVBBegun && !cat.altIBBegun && !cat.swisBegun);
    CHECK(cat.shaders.empty() && cat.visuals.empty() && cat.windows.empty());
    CHECK(cat.normalVBs.empty() && cat.normalIBs.empty());
    CHECK(cat.alternateVBs.empty() && cat.alternateIBs.empty() && cat.globalSWIs.empty());
    CHECK_EQ(cat.materialsHash, 0u);
    CHECK_EQ(cat.geometryHash, 0u);
    CHECK_EQ(cat.normalCount, 0u);
    CHECK_EQ(cat.alternateCount, 0u);
    CHECK_EQ(cat.windowRefCount, 0u);
    CHECK(cat.lastError.empty());
    CHECK(cat.findVisual(0) == nullptr);

    // Reload into the same object, in the other mode.
    CHECK(PopulateFull(cat, false));
    CHECK(cat.finalize());
    CHECK(cat.ready && !cat.nativeMode);
    CHECK_EQ(cat.materialsHash, materials);
    CHECK_EQ(cat.geometryHash, geometry);
}

TEST(LevelCatalog, BeginWhileActiveFails)
{
    Catalog cat;
    CHECK(cat.begin(true));
    CHECK(!cat.begin(true));
    CHECK(!cat.lastError.empty());
    cat.clear();
    CHECK(cat.begin(false)); // reusable after clear
}

TEST(LevelCatalog, ErrorStates)
{
    Catalog cat;
    CHECK(cat.findVisual(0) == nullptr);
    CHECK(cat.getShader(0) == nullptr);
    CHECK(cat.getVertexBuffer(false, 0) == nullptr);
    CHECK(cat.getIndexBuffer(true, 0) == nullptr);
    level_catalog::GeometryEntry invalid{};
    uint32_t count = 7;
    CHECK(cat.getWindows(invalid, count) == nullptr && count == 0);
    CHECK(cat.getWindow(invalid, 0) == nullptr);
    CHECK(!cat.finalize()); // never begun
    CHECK(!cat.lastError.empty());

    CHECK(cat.begin(false));
    CHECK(!cat.addShader(0, "m")); // before beginShaders
    CHECK(cat.beginShaders(1));
    CHECK(!cat.beginShaders(1)); // more than once
    CHECK(!cat.addShader(1, "m")); // out of sequence
    CHECK(cat.addShader(0, "m"));
    CHECK(!cat.addShader(1, "m")); // out of bounds
    CHECK(!cat.finalize()); // remaining tables never begun
    CHECK(!cat.lastError.empty());
}
} // namespace
