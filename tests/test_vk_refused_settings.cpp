#include "mini_test.h"
#include "../ogsr_engine/Include/vk_refused_settings.h"

#include <string_view>

// VF-4 refusal decision. Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

TEST(VkRefusedSettings, TerrainParallaxIsRefusedByName)
{
    CHECK(vk_refused::terrainSetting(false) == nullptr);
    const char* name = vk_refused::terrainSetting(true);
    CHECK(name != nullptr && std::string_view(name) == "terrain_parallax");
}
