#include "mini_test.h"

#include "../ogsr_engine/Include/level_view.h"

#include <cmath>
#include <limits>
#include <string>

// CPU-only tests for the portable deferred static material rule in
// level_view.h: the six exact 0.95f terrain variants, the exact 0.15f
// deffer_base_aref_bump-hq pin, the (m_material+.5f)/4.f base formula for
// every other deffer_base_* name, inclusive [0, 4/3] word boundaries one ulp
// wide, nonfinite words, invalid names and unknown families (no guess, no
// fallback). No D3D/device/game state involved.

namespace
{
constexpr float kSentinel = 42.f;

// Runs the rule with a fresh error string, returning the rule's own words.
bool Select(const char* name, float textureMaterial, float& out, std::string& error)
{
    error.clear();
    return level_view::selectStaticMaterial(name, textureMaterial, out, error);
}

bool SelectRejects(const char* name, float textureMaterial, const char* expected, float& out)
{
    std::string error;
    const bool ok = Select(name, textureMaterial, out, error);
    return !ok && error == expected;
}

bool SelectAccepts(const char* name, float textureMaterial, float& out)
{
    std::string error;
    return Select(name, textureMaterial, out, error);
}

} // namespace

TEST(LevelStaticMaterial, TerrainVariantsPinExactWord)
{
    // The pinned word ignores the sbase texture entirely, even for values
    // that would fail the range check through the formula path.
    for (size_t i = 0; i < level_view::kStaticMaterialTerrainCount; ++i)
    {
        const char* name = level_view::kStaticMaterialTerrain[i];
        for (float textureMaterial : {0.f, 3.3f, 10.f, std::numeric_limits<float>::quiet_NaN()})
        {
            float out = kSentinel;
            std::string error;
            CHECK(Select(name, textureMaterial, out, error));
            CHECK_EQ(out, 0.95f);
            CHECK(error.empty());
        }
    }
}

TEST(LevelStaticMaterial, TerrainNamesExactAndCaseSensitive)
{
    const char* nearMisses[] = {
        "deffer_impl_flatx",
        "deffer_impl_fl",
        "deffer_impl",
        "DEFFER_IMPL_FLAT",
        "deffer_impl_flat ",
        " deffer_impl_flat",
        "deffer_impl_lmh_flat_",
        "deffer_impl_lmh_flat_dx",
        "deffer_terrain_high",
        "deffer_terrain_high_flat_dx",
        "deffer_base-impl_flat",
        "l_deffer_impl_flat",
    };
    for (const char* name : nearMisses)
    {
        float out = kSentinel;
        CHECK(SelectRejects(name, 3.3f, "static_material_family_unsupported", out));
        CHECK_EQ(out, kSentinel); // untouched: the rejection precedes any write
    }
}

TEST(LevelStaticMaterial, TerrainIndexHelperExact)
{
    for (size_t i = 0; i < level_view::kStaticMaterialTerrainCount; ++i)
        CHECK_EQ(level_view::staticMaterialTerrainIndex(level_view::kStaticMaterialTerrain[i]),
                 static_cast<int>(i));
    CHECK_EQ(level_view::staticMaterialTerrainIndex("deffer_impl_flatx"), -1);
    CHECK_EQ(level_view::staticMaterialTerrainIndex(""), -1);
    CHECK_EQ(level_view::staticMaterialTerrainIndex("deffer_base_aref_bump-hq"), -1);
}

TEST(LevelStaticMaterial, ArefBumpHqPinsExactWord)
{
    for (float textureMaterial : {0.f, 3.3f, 10.f, std::numeric_limits<float>::quiet_NaN()})
    {
        float out = kSentinel;
        std::string error;
        CHECK(Select("deffer_base_aref_bump-hq", textureMaterial, out, error));
        CHECK_EQ(out, 0.15f);
        CHECK(error.empty());
    }
}

TEST(LevelStaticMaterial, ArefNearMissesAndFormulaArefNames)
{
    // Aref-name lookalikes that break the deffer_base_ prefix are unknown
    // families and fail; they never inherit the 0.15f pin.
    float out = kSentinel;
    CHECK(SelectRejects("deffer_base-aref_bump-hq", 3.3f, "static_material_family_unsupported", out));
    CHECK(SelectRejects("deffer_bas_aref_bump-hq", 3.3f, "static_material_family_unsupported", out));
    CHECK(SelectRejects("DEFFER_base_aref_bump-hq", 3.3f, "static_material_family_unsupported", out));
    CHECK_EQ(out, kSentinel);

    // The other observed aref names keep the texture formula - the exact pin
    // is only reachable for the one exact name, because every lookalike that
    // keeps the deffer_base_ prefix takes the formula branch first.
    CHECK(SelectAccepts("deffer_base_aref_flat", 0.f, out));
    CHECK_EQ(out, 0.125f);
    CHECK(SelectAccepts("deffer_base_aref_bump_db-hq", 3.3f, out));
    CHECK_EQ(out, (3.3f + 0.5f) / 4.f);
    CHECK(SelectAccepts("deffer_base_aref_bump_d-hq", 1.f, out));
    CHECK_EQ(out, 0.375f);
    CHECK(SelectAccepts("deffer_base_aref_bump-hq.ps", 3.3f, out));
    CHECK_EQ(out, (3.3f + 0.5f) / 4.f);
    CHECK(SelectAccepts("deffer_base_aref_bump_hq", 3.3f, out));
    CHECK_EQ(out, (3.3f + 0.5f) / 4.f);
    CHECK(SelectAccepts("deffer_base_aref_bump-hq ", 3.3f, out));
    CHECK_EQ(out, (3.3f + 0.5f) / 4.f);
}

TEST(LevelStaticMaterial, BaseFormulaMatchesApplyLmaterial)
{
    float out = kSentinel;
    std::string error;
    CHECK(Select("deffer_base_lmap", 0.f, out, error));
    CHECK_EQ(out, 0.125f);
    CHECK(error.empty());
    CHECK(Select("deffer_base_aref_bump_db-hq", 1.f, out, error));
    CHECK_EQ(out, 0.375f);
    CHECK(error.empty());
    CHECK(Select("deffer_base_anything", 3.3f, out, error));
    CHECK_EQ(out, (3.3f + 0.5f) / 4.f);
    CHECK(error.empty());
    // The exact prefix alone is still the base family by the rule.
    CHECK(Select("deffer_base_", 2.f, out, error));
    CHECK_EQ(out, 0.625f);
    CHECK(error.empty());
}

TEST(LevelStaticMaterial, FormulaBoundsAreInclusive)
{
    // (m + 0.5) / 4 maps m = -0.5 to exactly kStaticMaterialMin and
    // m = max*4 - 0.5 back to exactly kStaticMaterialMax; both accepted.
    float out = kSentinel;
    std::string error;
    CHECK(Select("deffer_base_lmap", -0.5f, out, error));
    CHECK_EQ(out, level_view::kStaticMaterialMin);
    CHECK(error.empty());
    CHECK(Select("deffer_base_lmap", level_view::kStaticMaterialMax * 4.f - 0.5f, out, error));
    CHECK_EQ(out, level_view::kStaticMaterialMax);
    CHECK(error.empty());
}

TEST(LevelStaticMaterial, FormulaBoundsRejectOneUlpOutside)
{
    float out = kSentinel;
    const float below = std::nextafterf(-0.5f, -std::numeric_limits<float>::infinity());
    CHECK(SelectRejects("deffer_base_lmap", below, "static_material_value_range", out));
    const float aboveMaxMaterial = std::nextafterf(level_view::kStaticMaterialMax * 4.f - 0.5f,
                                                   std::numeric_limits<float>::infinity());
    CHECK(SelectRejects("deffer_base_lmap", aboveMaxMaterial, "static_material_value_range", out));
}

TEST(LevelStaticMaterial, NonfiniteAndOutOfRangeWordsFail)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    float out = kSentinel;
    CHECK(SelectRejects("deffer_base_lmap", nan, "static_material_value_range", out));
    CHECK(SelectRejects("deffer_base_lmap", std::numeric_limits<float>::infinity(),
                        "static_material_value_range", out));
    CHECK(SelectRejects("deffer_base_lmap", -std::numeric_limits<float>::infinity(),
                        "static_material_value_range", out));
    CHECK(SelectRejects("deffer_base_lmap", 10.f, "static_material_value_range", out));
    CHECK(SelectRejects("deffer_base_lmap", -1.f, "static_material_value_range", out));
}

TEST(LevelStaticMaterial, EmptyAndUnknownFamiliesStillFail)
{
    float out = kSentinel;
    CHECK(SelectRejects("", 3.3f, "static_material_ps_missing", out));
    CHECK_EQ(out, kSentinel);
    // Names shorter than the prefix never match it.
    CHECK(SelectRejects("deffer_base", 3.3f, "static_material_family_unsupported", out));
    CHECK(SelectRejects("deffer", 3.3f, "static_material_family_unsupported", out));
    CHECK(SelectRejects("s_load", 3.3f, "static_material_family_unsupported", out));
    CHECK(SelectRejects("model_distort4_glass", 3.3f, "static_material_family_unsupported", out));
    CHECK_EQ(out, kSentinel);
}
