// Unit tests for the portable N71StaticDraw helpers (cordon_static.h).
// Mistral Vibe (mistral-large-4-0), 14 December 2026.
// Converted to mini_test and expanded by Gemini 4 Hydrogen (Medium)
// (Google Antigravity), N71StaticDraw2, 14 December 2026.
// Extended by Gemini 4 Hydrogen (Medium) (Google Antigravity), N71StaticDraw3,
// 14 December 2026: ExtraFamily::Glass and extra_glass coverage.

#include "mini_test.h"

#include "../ogsr_engine/Layers/xrRenderPC_R4/cordon_static.h"

#include <cstring>
#include <string>
#include <vector>

namespace
{
using namespace level_static_material;

level_view::Draw makeDraw(uint32_t ordinal, uint32_t material)
{
    level_view::Draw d{};
    d.ordinal = ordinal;
    d.visual = ordinal + 1;
    d.material = material;
    d.vb = 0;
    d.ib = 0;
    d.stride = 32;
    d.baseVertex = 0;
    d.vertexCount = 3;
    d.firstIndex = 0;
    d.indexCount = 3;
    return d;
}

TEST(CordonStatic, RenumberContiguousAndTreeBatchFollows)
{
    std::vector<level_view::Draw> draws = {makeDraw(0, 1), makeDraw(5, 2), makeDraw(9, 3)};
    std::vector<level_view::TreeBatch> trees;
    level_view::TreeBatch b{};
    b.ordinal = 2; // owns draw index 2 (the third draw)
    trees.push_back(b);
    cordon_static::renumber(draws, trees);
    CHECK_EQ(draws[0].ordinal, 0u);
    CHECK_EQ(draws[1].ordinal, 1u);
    CHECK_EQ(draws[2].ordinal, 2u);
    CHECK_EQ(trees[0].ordinal, 2u);
}

TEST(CordonStatic, ExtraFamilyDistinguishesDefTransAndDefTransV)
{
    Resolver r;
    r.entries.resize(7);
    r.entries[1].extra = Extra::Water;
    r.entries[1].source.family = "effects\\water";
    r.entries[2].extra = Extra::Transparent;
    r.entries[2].source.family = "def_shaders\\def_trans";
    r.entries[3].extra = Extra::Transparent;
    r.entries[3].source.family = "DEF_SHADERS\\DEF_TRANS_V";
    r.entries[4].extra = Extra::Wallmark;
    r.entries[4].source.family = "effects\\wallmarkblend";
    r.entries[5].extra = Extra::Transparent;
    r.entries[5].source.family = "def_shaders\\def_trans_unknown";
    r.entries[6].extra = Extra::Glass;
    r.entries[6].source.family = "glass";

    CHECK(cordon_static::extraFamilyOf(r, 0) == cordon_static::ExtraFamily::None);
    CHECK(cordon_static::extraFamilyOf(r, 1) == cordon_static::ExtraFamily::Water);
    CHECK(cordon_static::extraFamilyOf(r, 2) == cordon_static::ExtraFamily::DefTrans);
    CHECK(cordon_static::extraFamilyOf(r, 3) == cordon_static::ExtraFamily::DefTransV);
    CHECK(cordon_static::extraFamilyOf(r, 4) == cordon_static::ExtraFamily::Wallmark);
    CHECK(cordon_static::extraFamilyOf(r, 5) == cordon_static::ExtraFamily::None); // fail closed on unknown transparent
    CHECK(cordon_static::extraFamilyOf(r, 6) == cordon_static::ExtraFamily::Glass);
    CHECK(cordon_static::extraFamilyOf(r, 99) == cordon_static::ExtraFamily::None); // out of range

    CHECK_EQ(std::string(cordon_static::extraFamilyName(cordon_static::ExtraFamily::Water)), std::string("water"));
    CHECK_EQ(std::string(cordon_static::extraFamilyName(cordon_static::ExtraFamily::DefTrans)), std::string("def_trans"));
    CHECK_EQ(std::string(cordon_static::extraFamilyName(cordon_static::ExtraFamily::DefTransV)), std::string("def_trans_v"));
    CHECK_EQ(std::string(cordon_static::extraFamilyName(cordon_static::ExtraFamily::Wallmark)), std::string("wallmark"));
    CHECK_EQ(std::string(cordon_static::extraFamilyName(cordon_static::ExtraFamily::Glass)), std::string("glass"));
    CHECK_EQ(std::string(cordon_static::extraFamilyName(cordon_static::ExtraFamily::None)), std::string("unknown"));
}

TEST(CordonStatic, SameGlossBitwiseAllFields)
{
    level_gloss::Binding base{};
    base.mode = level_gloss::Mode::Bump;
    base.images[0] = 7;
    base.scale = 1.0f;
    base.dry = 0.0f;
    base.wet = 0.5f;
    base.foliageNormal = 11;
    base.detailImage = 12;
    base.detailCorrection = 13;
    base.flatDetailScale = 2.0f;
    base.parallax = level_gloss::Parallax::Steep;
    base.heightImage = 14;
    base.parallaxHeight = 0.02f;
    base.pom[0] = 1.0f;
    base.pom[1] = 2.0f;
    base.pom[2] = 3.0f;
    base.pom[3] = 4.0f;

    CHECK(cordon_static::sameGloss(base, base));

    auto diff = base; diff.foliageNormal = 99; CHECK(!cordon_static::sameGloss(base, diff));
    diff = base; diff.detailImage = 99; CHECK(!cordon_static::sameGloss(base, diff));
    diff = base; diff.detailCorrection = 99; CHECK(!cordon_static::sameGloss(base, diff));
    diff = base; diff.flatDetailScale = 3.0f; CHECK(!cordon_static::sameGloss(base, diff));
    diff = base; diff.parallax = level_gloss::Parallax::Classic; CHECK(!cordon_static::sameGloss(base, diff));
    diff = base; diff.heightImage = 99; CHECK(!cordon_static::sameGloss(base, diff));
    diff = base; diff.parallaxHeight = 0.03f; CHECK(!cordon_static::sameGloss(base, diff));
    diff = base; diff.pom[2] = 9.0f; CHECK(!cordon_static::sameGloss(base, diff));

    // Bitwise float check: -0.0f != +0.0f
    diff = base; diff.dry = -0.0f;
    CHECK(!cordon_static::sameGloss(base, diff));
}

TEST(CordonStatic, DigestIncludesAllGlossFoliageDetailParallaxWords)
{
    level_gloss::Binding g{};
    g.mode = level_gloss::Mode::Foliage;
    g.images[0] = 7;
    g.scale = 2.f;
    g.foliageNormal = 15;
    g.detailImage = 20;
    g.detailCorrection = 21;
    g.flatDetailScale = 1.5f;
    g.parallax = level_gloss::Parallax::Steep;
    g.heightImage = 22;
    g.parallaxHeight = 0.04f;
    g.pom[0] = 1.f; g.pom[1] = 2.f; g.pom[2] = 3.f; g.pom[3] = 4.f;

    auto hashOne = [&](const level_gloss::Binding& b, float mat = 0.5f,
                       level_hemi::Source hs = level_hemi::Source::Lightmap, uint32_t hi = 42) {
        cordon_static::Stats st;
        cordon_static::digestDraw(st, mat, b, hs, hi);
        return st.digest.state;
    };

    const uint64_t ref = hashOne(g);
    auto mod = g; mod.foliageNormal = 16; CHECK(hashOne(mod) != ref);
    mod = g; mod.detailImage = 25; CHECK(hashOne(mod) != ref);
    mod = g; mod.detailCorrection = 26; CHECK(hashOne(mod) != ref);
    mod = g; mod.flatDetailScale = 2.5f; CHECK(hashOne(mod) != ref);
    mod = g; mod.parallax = level_gloss::Parallax::Classic; CHECK(hashOne(mod) != ref);
    mod = g; mod.heightImage = 27; CHECK(hashOne(mod) != ref);
    mod = g; mod.parallaxHeight = 0.05f; CHECK(hashOne(mod) != ref);
    mod = g; mod.pom[3] = 5.f; CHECK(hashOne(mod) != ref);
    CHECK(hashOne(g, 0.75f) != ref);
    CHECK(hashOne(g, 0.5f, level_hemi::Source::Tree, 42) != ref);
    CHECK(hashOne(g, 0.5f, level_hemi::Source::Lightmap, 43) != ref);
}

TEST(CordonStatic, LevelStaticLineFormatAndPathless)
{
    cordon_static::Stats st;
    st.hq = 526; st.lq = 12;
    st.extras.water = 10; st.extras.defTrans = 4; st.extras.defTransV = 2; st.extras.wallmark = 3; st.extras.glass = 5;
    st.instances = 538;
    st.hemiVertex = 400; st.hemiLightmap = 100; st.hemiTerrain = 30; st.hemiTree = 8;
    const std::string line = cordon_static::levelStaticLine(77, 250, st, 19);
    CHECK(line.find("LEVELSTATIC dev=77 play=250 hq=526 lq=12") == 0);
    CHECK(line.find("extra_water=10 extra_def_trans=4 extra_def_trans_v=2 extra_wallmark=3 extra_glass=5") != std::string::npos);
    CHECK(line.find("instances=538") != std::string::npos);
    CHECK(line.find("hemi_v=400 hemi_l=100 hemi_t=30 hemi_tree=8") != std::string::npos);
    CHECK(line.find("skipped=19 digest=") != std::string::npos);
    CHECK(line.find('/') == std::string::npos && line.find('\\') == std::string::npos);
}

TEST(CordonStatic, GbRowsExactGrammarAndOrder)
{
    std::vector<float> words(20, 1.0f); // two chunks: 16 + 4
    std::vector<level_gloss::Binding> bindings(5);
    bindings[0].mode = level_gloss::Mode::Bump;
    bindings[1].mode = level_gloss::Mode::Foliage;
    bindings[1].foliageNormal = 77;
    bindings[1].detailImage = 9;
    bindings[1].detailCorrection = 3;
    bindings[1].flatDetailScale = 0.5f;
    bindings[2].parallax = level_gloss::Parallax::Classic;
    bindings[2].heightImage = 4;
    bindings[2].parallaxHeight = 0.02f;

    std::string out;
    cordon_static::appendSampledGbRows(out, 5, words, bindings);

    const size_t pMat0 = out.find("LEVELGBMAT 5 main 0 ");
    const size_t pMat16 = out.find("LEVELGBMAT 5 main 16 ");
    const size_t pGloss0 = out.find("LEVELGBGLOSS 5 main 0 ");
    const size_t pGloss4 = out.find("LEVELGBGLOSS 5 main 4 ");
    const size_t pLeaf = out.find("LEVELGBLEAF 5 main 1 77\n");
    const size_t pDetail = out.find("LEVELGBDETAIL 5 main 1 9 3 3f000000\n");
    const size_t pPom = out.find("LEVELGBPOM 5 main 2 1 4 3ca3d70a ");

    CHECK(pMat0 == 0);
    CHECK(pMat16 != std::string::npos && pMat16 > pMat0);
    CHECK(pGloss0 != std::string::npos && pGloss0 > pMat16);
    CHECK(pGloss4 != std::string::npos && pGloss4 > pGloss0);
    CHECK(pLeaf != std::string::npos && pLeaf > pGloss4);
    CHECK(pDetail != std::string::npos && pDetail > pLeaf);
    CHECK(pPom != std::string::npos && pPom > pDetail);
}

TEST(CordonStatic, NegativeEmptyAndUnusedFilters)
{
    std::string out;
    cordon_static::appendSampledGbRows(out, 1, {}, {});
    CHECK(out.empty());

    std::vector<level_gloss::Binding> nonLeaf(2);
    nonLeaf[0].mode = level_gloss::Mode::Flat;
    nonLeaf[1].mode = level_gloss::Mode::Terrain;
    cordon_static::appendLeafRows(out, 1, nonLeaf);
    cordon_static::appendDetailRows(out, 1, nonLeaf);
    cordon_static::appendPomRows(out, 1, nonLeaf);
    CHECK(out.empty());
}
} // namespace
