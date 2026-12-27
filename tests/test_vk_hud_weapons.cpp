// Plain OGSR HUD weapons (ABI 15): what the Vulkan route's parameter adds, and
// that the default still refuses it.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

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
