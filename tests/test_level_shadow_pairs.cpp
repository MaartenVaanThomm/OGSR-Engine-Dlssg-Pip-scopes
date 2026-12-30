#include "mini_test.h"
#include "../ogsr_engine/Include/level_shadow_pairs.h"

#include <cstdint>

// Producer-name contract shared by sun and local classification; this does not assert asset coverage.
// GPT-6.1 Terra (Codex), 30 December 2026.
namespace
{
using level_shadow_pairs::Kind;
struct Expected { const char* vs; const char* ps; Kind kind; std::uint32_t weights; };
// Literal names from the blender passes and the model skinning suffixes.
constexpr Expected pairs[] = {
    {"shadow_direct_base", "dumb", Kind::Opaque, 0},
    {"shadow_direct_base_aref", "shadow_direct_base_aref", Kind::Cutout, 0},
    {"shadow_direct_terrain", "shadow_direct_base", Kind::TerrainParallax, 0},
    {"shadow_direct_tree", "shadow_direct_base", Kind::Trunk, 0},
    {"shadow_direct_tree_s", "shadow_direct_base", Kind::Still, 0},
    {"shadow_direct_tree_aref", "shadow_direct_base_aref", Kind::Branch, 0},
    {"shadow_direct_model_0", "dumb", Kind::Model, 0},
    {"shadow_direct_model_1", "dumb", Kind::Model, 1},
    {"shadow_direct_model_2", "dumb", Kind::Model, 2},
    {"shadow_direct_model_3", "dumb", Kind::Model, 3},
    {"shadow_direct_model_4", "dumb", Kind::Model, 4},
    {"shadow_direct_model_aref_0", "shadow_direct_base_aref", Kind::ModelCutout, 0},
    {"shadow_direct_model_aref_1", "shadow_direct_base_aref", Kind::ModelCutout, 1},
    {"shadow_direct_model_aref_2", "shadow_direct_base_aref", Kind::ModelCutout, 2},
    {"shadow_direct_model_aref_3", "shadow_direct_base_aref", Kind::ModelCutout, 3},
    {"shadow_direct_model_aref_4", "shadow_direct_base_aref", Kind::ModelCutout, 4},
};
}

TEST(LevelShadowPairs, ProducerPairsAndCrossFamilyPixels)
{
    const char* pixels[] = {"dumb", "shadow_direct_base", "shadow_direct_base_aref"};
    for (const auto& expected : pairs)
    {
        const auto result = level_shadow_pairs::classify(expected.vs, expected.ps, false, false);
        CHECK(result.kind == expected.kind);
        CHECK_EQ(result.weights, expected.weights);
        for (const char* pixel : pixels)
        {
            if (std::string_view(pixel) != expected.ps)
                CHECK(level_shadow_pairs::classify(expected.vs, pixel, false, false).kind == Kind::Unknown);
        }
        CHECK(level_shadow_pairs::classify(expected.vs, expected.ps, true, false).kind == Kind::Unknown);
        CHECK(level_shadow_pairs::classify(expected.vs, expected.ps, false, true).kind == Kind::Unknown);
        CHECK(level_shadow_pairs::classify(expected.vs, expected.ps, true, true).kind == Kind::Unknown);
    }
}

TEST(LevelShadowPairs, RejectsUnsupportedAndMalformedNames)
{
    const char* vertices[] = {"", "unknown", "shadow_direct_model", "shadow_direct_model_aref",
        "shadow_direct_model_5", "shadow_direct_model_aref_5", "shadow_direct_model_00",
        "xshadow_direct_model_0", "shadow_direct_model_0x", "shadow_direct_base_extra",
        "xshadow_direct_base", "shadow_direct_tree_s_aref", "particle", "particle-clip", "deffer_grass",
        "lmapE", "stub_notransform_t", "stub_notransform_t_m2", "stub_notransform_t_m4"};
    const char* pixels[] = {"dumb", "shadow_direct_base", "shadow_direct_base_aref", "particle",
        "particle_s-blend", "particle_s-add", "particle_s-mul", "particle_s-aadd",
        "deffer_grass", "lmapE", "stub_default", "stub_default_ma"};
    for (const char* vertex : vertices)
        for (const char* pixel : pixels)
            CHECK(level_shadow_pairs::classify(vertex, pixel, false, false).kind == Kind::Unknown);
    for (const auto& expected : pairs)
    {
        CHECK(level_shadow_pairs::classify(expected.vs, "unknown", false, false).kind == Kind::Unknown);
        CHECK(level_shadow_pairs::classify(expected.vs, "xdumb", false, false).kind == Kind::Unknown);
        CHECK(level_shadow_pairs::classify(expected.vs, "shadow_direct_base_aref_extra", false, false).kind == Kind::Unknown);
        CHECK(level_shadow_pairs::classify(nullptr, expected.ps, false, false).kind == Kind::Unknown);
        CHECK(level_shadow_pairs::classify(expected.vs, nullptr, false, false).kind == Kind::Unknown);
    }
    CHECK(level_shadow_pairs::classify(nullptr, nullptr, false, false).kind == Kind::Unknown);
}
