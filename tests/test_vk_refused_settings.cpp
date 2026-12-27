#include "mini_test.h"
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
    const std::regex returned("return \"([a-z_0-9]+)\";|terrainSetting\\(");
    std::vector<std::string> names;
    for (std::sregex_iterator it(source.begin(), source.end(), returned), end; it != end; ++it)
    {
        const std::string name = (*it)[1].matched ? (*it)[1].str() : "terrain_parallax";
        names.push_back(name);
        if ((*it)[1].matched)
            CHECK(source.find("refuseCondition(\"" + name + "\"") != std::string::npos);
    }
    CHECK(source.find("refuseCondition(name, true)") != std::string::npos);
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
