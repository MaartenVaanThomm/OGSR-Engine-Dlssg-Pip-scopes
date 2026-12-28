// Plain OGSR HUD weapons (ABI 15): what the Vulkan route's parameter adds, and
// that the default still refuses it.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

// The equipment producer's vertex packer, without its engine half.
#define LEVEL_SKIN_BRIDGE_CORE_ONLY
#include "../ogsr_engine/Layers/xrRenderPC_R4/level_skin_bridge.h"

#include <limits>

#include "level_emissive.h"
#include "level_equipment.h"
#include "level_model_surface.h"
#include "level_preview.h"
#include "pip_dlssg_math.h"

using level_model_surface::Mode;

TEST(VkHudWeapons, ClassifyNeedsTheVulkanFlag)
{
    Mode mode{};
    CHECK(!level_model_surface::classify("deffer_base_hud_flat", true, false, false, mode));
    CHECK(!level_model_surface::classify("deffer_base_hud_aref_flat", false, false, false, mode));
    CHECK(level_model_surface::classify("deffer_base_hud_flat", true, false, false, mode, true));
    CHECK(mode == Mode::HudFlat);
    CHECK(level_model_surface::classify("deffer_base_hud_aref_flat", false, false, false, mode, true));
    CHECK(mode == Mode::Aref);
    CHECK(!level_model_surface::classify("deffer_base_hud_flat", false, false, false, mode, true));
    CHECK(!level_model_surface::classify("deffer_base_hud_flat", true, true, true, mode, true));
}

TEST(VkHudWeapons, ShaderIssueTakesTwoBonesOnlyWithTheFlag)
{
    using level_preview::equipmentShaderIssue;
    const char* bump = "deffer_base_hud_bump-hq";
    CHECK(equipmentShaderIssue("deffer_model_hud_bump-hq_2", bump, false, false, false, 2));
    CHECK(!equipmentShaderIssue("deffer_model_hud_bump-hq_2", bump, false, false, false, 2, true));
    CHECK(equipmentShaderIssue("deffer_model_hud_bump-hq_3", bump, false, false, false, 3, true));
    CHECK(equipmentShaderIssue("deffer_model_hud_bump-hq_4", bump, false, false, false, 4, true));
    for (const char* ps : {"deffer_base_hud_flat", "deffer_base_hud_aref_flat"})
    {
        CHECK(equipmentShaderIssue("deffer_model_hud_flat_0", ps, true, false, false));
        CHECK(!equipmentShaderIssue("deffer_model_hud_flat_0", ps, true, false, false, 1, true));
        CHECK(!equipmentShaderIssue("deffer_model_hud_flat_1", ps, false, false, false, 1, true));
        CHECK(!equipmentShaderIssue("deffer_model_hud_flat_2", ps, false, false, false, 2, true));
        CHECK(equipmentShaderIssue("deffer_model_hud_flat_3", ps, false, false, false, 3, true));
    }
}

TEST(VkHudWeapons, BindingRefusesHudFlatByDefault)
{
    CHECK(!level_equipment::supports(Mode::HudFlat));
    CHECK(!level_equipment::supports(Mode::Aref));
    CHECK(level_equipment::supports(Mode::HudFlat, true));
    CHECK(level_equipment::supports(Mode::Aref, true));
    level_model_surface::Binding binding{};
    binding.mode = Mode::HudFlat;
    // The mode is refused before anything else is read.
    CHECK(!level_model_surface::validateBinding(binding, true, 1, false));
    CHECK(level_model_surface::stageCount(Mode::HudFlat) == 1u);
}

TEST(VkHudWeapons, EmissiveTakesTwoBonesOnlyWithTheFlag)
{
    using level_emissive::classify;
    level_emissive::Mode mode{};
    CHECK(!classify("deffer_model_flat_2", "accum_lamp", 2, mode));
    CHECK(!classify("shadow_direct_model_2", "models_light_red", 2, mode));
    CHECK(classify("deffer_model_flat_2", "accum_lamp", 2, mode, true));
    CHECK(classify("deffer_model_flat_2", "accum_emissivel", 2, mode, true));
    CHECK(classify("shadow_direct_model_2", "models_light_red", 2, mode, true));
    CHECK(!classify("deffer_model_flat_1", "accum_lamp", 2, mode, true));
    CHECK(!classify("deffer_model_flat_3", "accum_lamp", 3, mode, true));
    CHECK(!classify("deffer_model_flat_4", "accum_lamp", 4, mode, true));
}

TEST(VkHudWeapons, SlideWindowIsTheOneR4Picks)
{
    using pipdlssg::slideWindow;
    CHECK(slideWindow(1.f, 5) == 0);
    CHECK(slideWindow(0.f, 5) == 4);
    CHECK(slideWindow(0.5f, 5) == 2);
    CHECK(slideWindow(0.9f, 5) == 0); // 0.4 rounds down
    CHECK(slideWindow(0.8f, 5) == 1);
    CHECK(slideWindow(2.f, 5) == 0);
    CHECK(slideWindow(-1.f, 5) == 4);
    CHECK(slideWindow(0.3f, 1) == 0);
    CHECK(slideWindow(0.5f, 0) == -1);
    CHECK(slideWindow(std::numeric_limits<float>::quiet_NaN(), 5) == -1);
}

// T05: a two-window slide table as CSkeletonX_PM holds it, and the window
// R4 (FSkinned.cpp:302) picks on both sides of the rounding boundary.
TEST(VkHudWeapons, TwoWindowTableSelectsBySlideWindowAndRefusesAnOverrun)
{
    struct Window
    {
        uint32_t offset, triangles, vertices;
    };
    constexpr uint32_t meshVertices = 8, meshIndices = 18;
    const Window table[2]{{0, 4, 8}, {12, 2, 5}};
    const struct
    {
        float lod;
        uint32_t first, triangles, vertices;
    } picks[]{{1.f, 0, 4, 8}, {0.501f, 0, 4, 8}, {0.5f, 12, 2, 5}, {0.499f, 12, 2, 5}, {0.f, 12, 2, 5}};
    for (const auto& pick : picks)
    {
        const int id = pipdlssg::slideWindow(pick.lod, 2);
        CHECK(id >= 0 && id < 2);
        CHECK(table[id].offset == pick.first);
        CHECK(table[id].triangles == pick.triangles);
        CHECK(table[id].vertices == pick.vertices);
        CHECK(level_equipment::windowValid(
            table[id].vertices, table[id].offset, table[id].triangles, meshVertices, meshIndices));
    }
    CHECK(!level_equipment::windowValid(5, 15, 2, meshVertices, meshIndices)); // ends at index 21 of 18
    CHECK(!level_equipment::windowValid(9, 12, 2, meshVertices, meshIndices));
}

// T05: a raw 2W vertex (vertBoned2W: matrix0, matrix1, w) through the producer's
// packer, on both sides of R4's weight rounding (FSkinned.cpp:97). The stored
// weight moves with bone 1, the residual with bone 0.
TEST(VkHudWeapons, RawTwoBoneVertexKeepsSlotOrderAndR4Rounding)
{
    const float position[3]{1.f, 2.f, 3.f}, normal[3]{0.f, 0.f, -1.f};
    const uint16_t joints[4]{3, 7, 0, 0};
    for (const auto& [stored, code] : {std::pair{100.49f / 255.f, 100}, std::pair{100.51f / 255.f, 101}})
    {
        const float weights[4]{stored, 0.f, 0.f, 0.f};
        level_skin::Vertex out;
        const char* error = nullptr;
        CHECK(level_skin_bridge::core::packVertex(position, normal, joints, weights, 2, out, error));
        CHECK(out.joints[0] == 3 && out.joints[1] == 7);
        const float q = static_cast<float>(code) / 255.f;
        CHECK(out.weights[1] == q);
        CHECK(out.weights[0] == 1.f - q);
        // Bone 3 moves x by 1, bone 7 moves y by 1.
        const float x = out.position[0] + out.weights[0] * 1.f, y = out.position[1] + out.weights[1] * 1.f;
        CHECK(std::fabs(x - (1.f + static_cast<float>(255 - code) / 255.f)) < 1e-6f);
        CHECK(std::fabs(y - (2.f + static_cast<float>(code) / 255.f)) < 1e-6f);
    }
}

// A prefetch-list HUD model has the ordinary materials; the artefact's glow
// parts are alpha-tested ones. Author: Claude Sonnet 5.6 (claude-sonnet-5-6).
TEST(VkHudWeapons, OrdinaryArefFlatPartsNeedTheVulkanFlag)
{
    using level_preview::equipmentShaderIssue;
    const char* ps = "deffer_base_aref_flat";
    CHECK(equipmentShaderIssue("deffer_model_flat_1", ps, false, false, false, 1));
    CHECK(!equipmentShaderIssue("deffer_model_flat_1", ps, false, false, false, 1, true));
    CHECK(!equipmentShaderIssue("deffer_model_flat_0", ps, true, false, false, 1, true));
    Mode mode{};
    CHECK(level_model_surface::classify(ps, false, false, false, mode, true));
    CHECK(mode == Mode::Aref);
}
