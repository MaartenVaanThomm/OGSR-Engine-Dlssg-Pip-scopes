#include "mini_test.h"
#include "vk_not_drawn.h"
#include "../ogsr_engine/Include/vk_refused_settings.h"

#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// VF-4 refusal decision and the V6 sorting of refused settings. Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

TEST(VkRefusedSettings, TerrainParallaxIsRefusedByName)
{
    CHECK(vk_refused::terrainSetting(false) == nullptr);
    const char* name = vk_refused::terrainSetting(true);
    CHECK(name != nullptr && std::string_view(name) == "terrain_parallax");
    CHECK(std::string_view(vk_refused::terrainSetting(true, true)) == "terrain_parallax");
    CHECK(std::string_view(vk_refused::terrainSetting(false, true)) == "terrain_parallax_reload");
}

namespace
{
std::string backendSource()
{
    std::string path = __FILE__;
    path = path.substr(0, path.find_last_of("/\\") + 1) + "../ogsr_engine/Layers/xrRenderPC_R4/vk_level_backend.cpp";
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    const std::string all = text.str();
    const size_t first = all.find("const char* refusedSetting(");
    const size_t last = all.find("void reportNotDrawn(");
    return first == std::string::npos || last == std::string::npos ? std::string() : all.substr(first, last - first);
}
}

// The C3 names in C3's order: a replay returns the first one that is on.
TEST(VkRefusedSettings, ReplayRefusesEveryNameAsBefore)
{
    const std::vector<std::string> c3 = {"wetness", "hud_rain_drops", "depth_of_field", "ssfx_lut", "visor", "gas_mask",
        "night_vision", "heat_vision", "rain_drops", "motion_blur", "sky_debanding", "indirect_light", "terrain_parallax",
        "color_map", "old_style_flare", "lamp_flares", "sun_details", "volumetric_lights", "item_ui",
        "sunshafts_volumetric", "rain", "thunderbolt", "wet_surfaces", "pda_3d", "faded_portals", "anti_aliasing",
        "ambient_occlusion", "ssfx_shadows", "ssfx_sss", "volumetric_smoke", "sunshafts_manowar", "height_fog_off"};
    const std::string source = backendSource();
    CHECK(!source.empty());
    // Every returned name is returned only behind refuseCondition, which is true in replay.
    const std::regex returned("return \"([a-z_0-9]+)\";|terrainRefusal\\(");
    std::vector<std::string> names;
    for (std::sregex_iterator it(source.begin(), source.end(), returned), end; it != end; ++it)
    {
        const std::string name = (*it)[1].matched ? (*it)[1].str() : "terrain_parallax";
        names.push_back(name);
        if ((*it)[1].matched)
            CHECK(source.find("refuseCondition(\"" + name + "\"") != std::string::npos);
    }
    CHECK(source.find("refuseCondition(n, drops)") != std::string::npos); // the near terrain
    CHECK(source.find("\", true)") == std::string::npos); // no other name drops the preview's view
    CHECK(names == c3);

    vk_refused::Gate gate;
    gate.begin(false);
    for (const std::string& name : c3)
    {
        CHECK(gate.refuse(name.c_str()));
        CHECK(gate.refuse(name.c_str(), true));
    }
    CHECK(gate.dropName() == nullptr);
}

TEST(VkRefusedSettings, PreviewDropsOnlyMarkedNames)
{
    vk_refused::Gate gate;
    gate.begin(true);
    CHECK(!gate.refuse("motion_blur"));
    CHECK(gate.dropName() == nullptr);
    CHECK(!gate.refuse("terrain_parallax", true));
    CHECK(!gate.refuse("ssfx_lut"));
    CHECK(!gate.refuse("height_fog_off", true));
    CHECK(gate.dropName() != nullptr && std::string_view(gate.dropName()) == "terrain_parallax");
    gate.begin(true);
    CHECK(gate.dropName() == nullptr);
}

TEST(VkRefusedSettings, NamesAreLoggedOnAppearAndStop)
{
    vk_refused::Gate gate;
    std::string log;
    const auto view = [&](bool pip, std::vector<const char*> on) {
        gate.begin(true);
        for (const char* name : on)
            gate.refuse(name);
        gate.finish(pip, [&](const char* name, bool appeared) { log += (appeared ? "+" : "-") + std::string(name) + " "; });
    };
    view(false, {"a"});
    view(false, {"a"});
    CHECK(log == "+a ");
    // Aiming: the PiP view shares the name and adds its own; neither repeats lines.
    view(true, {"a", "p"});
    view(false, {"a"});
    view(true, {"a", "p"});
    view(false, {"a"});
    CHECK(log == "+a +p ");
    // Lens closed: the PiP-only name stops.
    view(false, {"a"});
    CHECK(log == "+a +p -p ");
    view(false, {});
    CHECK(log == "+a +p -p -a ");
}

// R02: only loaded high terrain drops the preview's view; a replay refuses either way.
TEST(VkRefusedSettings, TerrainDropsOnlyWithHighTerrainLoaded)
{
    const auto run = [](bool interactive, bool parallax, bool high, std::string& drop) {
        vk_refused::Gate gate;
        gate.begin(interactive);
        const char* rejected = vk_refused::terrainRefusal(
            parallax, high, [&](const char* name, bool drops) { return gate.refuse(name, drops); });
        drop = gate.dropName() ? gate.dropName() : "";
        return std::string(rejected ? rejected : "");
    };
    std::string drop;
    CHECK_EQ(run(true, true, false, drop), std::string());
    CHECK_EQ(drop, std::string());
    CHECK_EQ(run(true, true, true, drop), std::string());
    CHECK_EQ(drop, std::string("terrain_parallax"));
    run(true, false, true, drop);
    CHECK_EQ(drop, std::string("terrain_parallax_reload"));
    CHECK_EQ(run(false, true, false, drop), std::string("terrain_parallax"));
    CHECK_EQ(run(false, false, true, drop), std::string("terrain_parallax_reload"));
    CHECK_EQ(run(false, false, false, drop), std::string());
}

TEST(VkRefusedSettings, EarlyTerrainDropDoesNotRetireUnevaluatedSettings)
{
    vk_refused::Gate gate;
    std::string log;
    const auto record = [&](const char* name, bool on) { log += (on ? "+" : "-") + std::string(name) + " "; };
    gate.begin(true);
    gate.refuse("anti_aliasing");
    gate.finish(false, record);
    for (const char* name : {"terrain_parallax", "terrain_parallax", "terrain_parallax_reload"})
    {
        gate.begin(true);
        gate.refuse(name, true);
        gate.finish(false, record, true);
    }
    CHECK(log == "+anti_aliasing +terrain_parallax +terrain_parallax_reload -terrain_parallax ");
    log.clear();
    gate.begin(true);
    gate.refuse("anti_aliasing");
    gate.finish(false, record);
    CHECK(log == "-terrain_parallax_reload ");
    gate.begin(true);
    gate.finish(false, record);
    CHECK(log == "-terrain_parallax_reload -anti_aliasing ");
}

TEST(VkRefusedSettings, FailureRowOnePerChange)
{
    vk_refused::ChangeLog rows;
    CHECK(rows.changed("terrain_parallax"));
    CHECK(!rows.changed("terrain_parallax"));
    CHECK(rows.changed("view_extent"));
    rows.clear(); // a view was drawn
    CHECK(rows.changed("view_extent"));
}

// R16: the filter-change line keeps its own memory, cleared when a level loads.
TEST(VkRefusedSettings, FilterRowIsNotUnderTheLineCap)
{
    for (int i = 0; i < 100; ++i)
        vk_not_drawn::firstTime("synthetic " + std::to_string(i));
    CHECK(!vk_not_drawn::firstTime("one more"));
    vk_refused::ChangeLog row;
    CHECK(row.changed("texture_filter_change aniso=16"));
    CHECK(!row.changed("texture_filter_change aniso=16"));
    row.clear();
    CHECK(row.changed("texture_filter_change aniso=16"));
}

// Filter change, back to the level's value, and the same change again: two warnings.
TEST(VkRefusedSettings, FilterWarningRearmsAtTheLevelsValue)
{
    vk_refused::ChangeLog row;
    std::string line;
    int warnings = 0;
    for (const int aniso : {16, 4, 4, 16, 4})
        warnings += vk_not_drawn::filterWarning(row, 16, -0.5f, aniso, -0.5f, line);
    CHECK_EQ(warnings, 2);
    CHECK(line.find("NOT DRAWN texture_filter_change aniso=4") != std::string::npos);
}

// Claude Sonnet 5.6. The order in the engine (levelBegin() clears the mark, then the load asks) needs the
// engine; here the two steps are made by hand.
TEST(VkRefused, HighTerrainPassIsSkippedAndMarksTheLevel)
{
    vk_refused::terrainHighLoaded = true;
    vk_refused::terrainHighLoaded = false; // levelBegin()
    CHECK(!vk_refused::skipHighTerrain("deffer_terrain_high_flat", false));
    CHECK(!vk_refused::skipHighTerrain("deffer_impl_flat", true));
    CHECK(!vk_refused::skipHighTerrain("deffer_terrain_hig", true));
    CHECK(!vk_refused::terrainHighLoaded);
    CHECK(vk_refused::skipHighTerrain("deffer_terrain_high_flat", true));
    CHECK(vk_refused::terrainHighLoaded);
    CHECK(vk_refused::skipHighTerrain("deffer_terrain_high_lmh_bump-hq", true));
    vk_refused::terrainHighLoaded = false;
}
