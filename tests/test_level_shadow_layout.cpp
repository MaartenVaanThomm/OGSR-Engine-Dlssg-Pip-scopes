#include "mini_test.h"

#include "../ogsr_engine/Include/level_shadow_layout.h"

#include <cstdint>
#include <vector>

// CPU-only tests for the portable pending-singleton layout proof in
// level_shadow_layout.h: the exact six-element stride-32 declaration of the
// unbatched tree-shadow normal item (Float3 POSITION0 at byte 0, Color4x8
// NORMAL0/TANGENT0/BINORMAL0/COLOR0 at bytes 12/16/20/24, Short2 TEXCOORD0
// at byte 28), the full catalog/live/pass proof, and every rejection:
// wrong VS/PS signature, extra COLOR/instance inputs, wrong element or
// visual type, duplicate semantics, out-of-range draws, alternate geometry,
// generation/binding/actual mismatches and hull/domain stages. No D3D,
// device or game state.
// Tests by Muse Spark 1.3 (Meta, T3 Code).

namespace
{
using level_catalog::Catalog;
namespace lsl = level_shadow_layout;

constexpr uint32_t kLiveGen = 7;
constexpr const char* kVs = "shadow_direct_tree_aref";
constexpr const char* kPs = "shadow_direct_base_aref";

level_geometry::VertexLayout PendingLayout(uint32_t verts)
{
    level_geometry::VertexLayout l{};
    l.stride = 32;
    l.vertexCount = verts;
    l.elementCount = 6;
    l.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
    l.elements[1] = {0, level_geometry::Color4x8, level_geometry::Normal, 0, 0, 12};
    l.elements[2] = {0, level_geometry::Color4x8, level_geometry::Tangent, 0, 0, 16};
    l.elements[3] = {0, level_geometry::Color4x8, level_geometry::Binormal, 0, 0, 20};
    l.elements[4] = {0, level_geometry::Color4x8, level_geometry::Color, 0, 0, 24};
    l.elements[5] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 28};
    return l;
}

level_geometry::GeometryRef GoodRef()
{
    level_geometry::GeometryRef r{};
    r.valid = true;
    r.vbId = 0;
    r.ibId = 0;
    r.vBase = 0;
    r.vCount = 8;
    r.iBase = 0;
    r.iCount = 12;
    r.lodCount = 0;
    return r;
}

// One MT_NORMAL visual (type 0, shader 1) over vb/ib 0 with the given
// normal layout; alternate set optional for the alternate-rejection test.
bool BuildCatalog(Catalog& cat, const level_geometry::VertexLayout& layout, uint32_t type,
                  bool withAlternate)
{
    const std::vector<unsigned char> vb(layout.vertexCount * layout.stride, 0);
    const std::vector<unsigned char> ib(12 * 2, 0);
    const std::vector<unsigned char> alt(8 * 12, 0);
    if (!cat.begin(false) || !cat.beginShaders(2) || !cat.addShader(0, "shadow_direct_base") ||
        !cat.addShader(1, "shadow_direct_base_aref") || !cat.beginVertexBuffers(false, 1) ||
        !cat.beginVertexBuffers(true, withAlternate ? 1u : 0u) ||
        !cat.addVertexBuffer(false, 0, layout, vb.data(), static_cast<uint32_t>(vb.size()), false, 0))
        return false;
    if (withAlternate)
    {
        level_geometry::VertexLayout al{};
        al.stride = 12;
        al.vertexCount = 8;
        al.elementCount = 1;
        al.elements[0] = {0, level_geometry::Float3, level_geometry::Position, 0, 0, 0};
        if (!cat.addVertexBuffer(true, 0, al, alt.data(), static_cast<uint32_t>(alt.size()), false, 0))
            return false;
    }
    if (!cat.beginIndexBuffers(false, 1) || !cat.beginIndexBuffers(true, withAlternate ? 1u : 0u) ||
        !cat.addIndexBuffer(false, 0, 12, ib.data(), static_cast<uint32_t>(ib.size()), false, 0))
        return false;
    if (withAlternate &&
        !cat.addIndexBuffer(true, 0, 12, ib.data(), static_cast<uint32_t>(ib.size()), false, 0))
        return false;
    if (!cat.beginGlobalSWIs(0))
        return false;
    level_catalog::VisualEntry v{};
    v.levelIndex = 0;
    v.type = type;
    v.shaderId = 1;
    v.normal.ref = GoodRef();
    if (withAlternate)
    {
        v.alternate.ref = GoodRef();
        v.alternate.ref.vbId = 0;
    }
    if (!cat.addVisual(v, nullptr, 0, nullptr, 0))
        return false;
    return cat.finalize();
}

bool Proven(const Catalog& cat, const level_geometry::GeometryRef& bindingNormal,
            const level_geometry::GeometryRef& bindingAlternate, uint32_t bindingType = 0,
            uint32_t bindingShader = 1, uint32_t bindingGen = kLiveGen, uint32_t liveGen = kLiveGen,
            uint32_t actualType = 0, uint32_t actualShader = 1, bool haveActual = true,
            const char* vsn = kVs, const char* psn = kPs, bool hs = false, bool ds = false)
{
    return lsl::isProvenPendingSingleton(cat, 0, bindingType, bindingShader, bindingGen, bindingNormal,
                                         bindingAlternate, liveGen, actualType, actualShader, haveActual,
                                         vsn, psn, hs, ds);
}

bool ProvenGood(const Catalog& cat)
{
    const level_geometry::GeometryRef noAlt{};
    return Proven(cat, GoodRef(), noAlt);
}

} // namespace

TEST(LevelShadowLayout, ExactLayoutAccepted)
{
    CHECK(lsl::isUnbatchedTreeShadowLayout(PendingLayout(8)));
    CHECK(!PendingLayout(8).truncated);
}

TEST(LevelShadowLayout, FullProofAcceptsExact)
{
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, false));
    CHECK(ProvenGood(cat));
}

TEST(LevelShadowLayout, MissingLayout)
{
    // Five elements (COLOR0 dropped): one instance vector short of even the
    // observed set, so non-submission is unproven.
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, false));
    level_geometry::VertexLayout short5 = PendingLayout(8);
    short5.elementCount = 5;
    CHECK(!lsl::isUnbatchedTreeShadowLayout(short5));

    Catalog cat5;
    CHECK(BuildCatalog(cat5, short5, 0, false));
    CHECK(!ProvenGood(cat5));
}

TEST(LevelShadowLayout, WrongSignature)
{
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, false));
    const level_geometry::GeometryRef noAlt{};
    // Still pair, plain tree pair and mismatched pixel shader: none of them
    // is the observed aref non-submission signature.
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 0, 1, true, "shadow_direct_tree_s",
                  "shadow_direct_base"));
    CHECK(
        !Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 0, 1, true, "shadow_direct_tree",
                "shadow_direct_base"));
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 0, 1, true, kVs, "dumb"));
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 0, 1, true, nullptr, kPs));
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 0, 1, true, kVs, nullptr));
}

TEST(LevelShadowLayout, ExtraColorInput)
{
    // A seventh COLOR1 element: with the missing instance row present the
    // layout may build, so it must not count as proven non-submittable.
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, false));
    level_geometry::VertexLayout wide = PendingLayout(8);
    wide.stride = 36;
    wide.elementCount = 7;
    wide.elements[6] = {0, level_geometry::Color4x8, level_geometry::Color, 1, 0, 32};
    CHECK(!lsl::isUnbatchedTreeShadowLayout(wide));

    Catalog catWide;
    CHECK(BuildCatalog(catWide, wide, 0, false));
    CHECK(!ProvenGood(catWide));
}

TEST(LevelShadowLayout, ExtraInstanceInput)
{
    // A stream-1 per-instance TEXCOORD row: an instanced declaration outside
    // the observed unbatched signature.
    level_geometry::VertexLayout inst = PendingLayout(8);
    inst.elementCount = 7;
    inst.elements[6] = {1, level_geometry::Float4, level_geometry::TexCoord, 1, 1, 0};
    CHECK(!lsl::isUnbatchedTreeShadowLayout(inst));
}

TEST(LevelShadowLayout, WrongElementType)
{
    // UV0 as Float2 instead of Short2, and COLOR0 as UByte4 instead of
    // Color4x8: neither matches the observed declaration.
    level_geometry::VertexLayout badUv = PendingLayout(8);
    badUv.elements[5].type = level_geometry::Float2;
    CHECK(!lsl::isUnbatchedTreeShadowLayout(badUv));

    level_geometry::VertexLayout badCol = PendingLayout(8);
    badCol.elements[4].type = level_geometry::UByte4;
    CHECK(!lsl::isUnbatchedTreeShadowLayout(badCol));

    Catalog cat;
    CHECK(BuildCatalog(cat, badUv, 0, false));
    CHECK(!ProvenGood(cat));
}

TEST(LevelShadowLayout, WrongVisualType)
{
    // Progressive (2) and hierarchy (1) visuals are never the observed
    // ordinary static singleton, even over the exact declaration.
    Catalog prog;
    CHECK(BuildCatalog(prog, PendingLayout(8), 2, false));
    CHECK(!ProvenGood(prog));

    Catalog hier;
    CHECK(BuildCatalog(hier, PendingLayout(8), 1, false));
    CHECK(!ProvenGood(hier));
}

TEST(LevelShadowLayout, DuplicateSemantic)
{
    // Two TEXCOORD0 elements (COLOR0 rewritten as a second UV0): ambiguous
    // sampler source, never the exact six-element signature.
    level_geometry::VertexLayout dup = PendingLayout(8);
    dup.elements[4] = {0, level_geometry::Short2, level_geometry::TexCoord, 0, 0, 24};
    CHECK(!lsl::isUnbatchedTreeShadowLayout(dup));

    Catalog cat;
    CHECK(BuildCatalog(cat, dup, 0, false));
    CHECK(!ProvenGood(cat));
}

TEST(LevelShadowLayout, TruncatedLayout)
{
    level_geometry::VertexLayout trunc = PendingLayout(8);
    trunc.truncated = true;
    CHECK(!lsl::isUnbatchedTreeShadowLayout(trunc));
}

TEST(LevelShadowLayout, Bounds)
{
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, false));
    const level_geometry::GeometryRef noAlt{};
    // Draw range past the vertex container.
    cat.visuals[0].normal.ref.vCount = 9;
    CHECK(!Proven(cat, cat.visuals[0].normal.ref, noAlt));
    cat.visuals[0].normal.ref = GoodRef();
    // Draw range past the index container (multiple of 3, so only the range
    // check can fail).
    cat.visuals[0].normal.ref.iCount = 15;
    CHECK(!Proven(cat, cat.visuals[0].normal.ref, noAlt));
    cat.visuals[0].normal.ref = GoodRef();
    // Declared bytes past the stored vertex buffer.
    cat.normalVBs[0].byteSize = 100;
    CHECK(!Proven(cat, GoodRef(), noAlt));
    cat.normalVBs[0].byteSize = 8u * 32u;
    // Declared bytes past the stored index buffer.
    cat.normalIBs[0].byteSize = 10;
    CHECK(!Proven(cat, GoodRef(), noAlt));
    cat.normalIBs[0].byteSize = 12u * 2u;
    CHECK(ProvenGood(cat));
}

TEST(LevelShadowLayout, Alternate)
{
    // A valid alternate set on the visual is never the observed
    // alternate-invalid singleton.
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, true));
    CHECK(!ProvenGood(cat));
    // A live binding carrying an alternate reference fails the same way.
    Catalog plain;
    CHECK(BuildCatalog(plain, PendingLayout(8), 0, false));
    CHECK(!Proven(plain, GoodRef(), GoodRef()));
}

TEST(LevelShadowLayout, GenerationMismatch)
{
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, false));
    const level_geometry::GeometryRef noAlt{};
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen + 1u));
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, 0u));
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, 0u, kLiveGen));
}

TEST(LevelShadowLayout, BindingMismatch)
{
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, false));
    const level_geometry::GeometryRef noAlt{};
    // Binding visual/type/shader disagreeing with the catalog entry.
    CHECK(!Proven(cat, GoodRef(), noAlt, 2, 1));
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 0));
    // Binding geometry reference differing from the catalog entry.
    level_geometry::GeometryRef otherVb = GoodRef();
    otherVb.vbId = 5;
    CHECK(!Proven(cat, otherVb, noAlt));
    // Unknown shader id in the binding.
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 41));
}

TEST(LevelShadowLayout, ActualMismatch)
{
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, false));
    const level_geometry::GeometryRef noAlt{};
    // Live visual type/shader disagreeing with the binding.
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 7, 1));
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 0, 0));
    // Without readable actuals the catalog proof still holds.
    CHECK(Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 0, 0, false));
}

TEST(LevelShadowLayout, HullDomainPresent)
{
    Catalog cat;
    CHECK(BuildCatalog(cat, PendingLayout(8), 0, false));
    const level_geometry::GeometryRef noAlt{};
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 0, 1, true, kVs, kPs, true, false));
    CHECK(!Proven(cat, GoodRef(), noAlt, 0, 1, kLiveGen, kLiveGen, 0, 1, true, kVs, kPs, false, true));
}

TEST(LevelShadowLayout, CatalogNotReady)
{
    Catalog cat;
    CHECK(!cat.ready);
    const level_geometry::GeometryRef noAlt{};
    CHECK(!Proven(cat, GoodRef(), noAlt));
}
