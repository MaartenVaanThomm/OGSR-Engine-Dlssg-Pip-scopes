// Which HUD models load with the ordinary material on the Vulkan route.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "../ogsr_engine/Include/vk_prefetch_hud.h"
#include <string>
#include <vector>

namespace {
// The engine hands over one merged section: its own lines and the parent's.
const std::vector<std::string> keys{
    "actors\\stalker", // the section's own line
    "weapons\\ak74\\wpn_ak74_hud", // inherited from [prefetch_visuals_weapons]
    "weapons\\val\\wpn_val_hud.ogf"};

bool rule(bool vulkan, bool prefetch, bool hud, const char* model) {
    return vk_prefetch_hud::loadWithoutHudFlag(
        vulkan, prefetch, hud, keys, [](const std::string& k) { return std::string_view(k); }, model);
}

TEST(VkPrefetchHud, ListedAndInheritedModelsLoadWithoutTheFlag) {
    CHECK(rule(true, true, true, "weapons\\ak74\\wpn_ak74_hud"));
    CHECK(rule(true, true, true, "Weapons\\Val\\WPN_VAL_HUD"));
    CHECK(rule(true, true, true, "actors\\stalker.ogf"));
}

TEST(VkPrefetchHud, OtherModelsKeepTheFlag) {
    CHECK(!rule(true, true, true, "weapons\\ak74\\wpn_ak74_hud_2"));
    CHECK(!rule(true, true, true, "weapons\\ak74\\wpn_ak74"));
    CHECK(!rule(true, true, true, "weapons\\hands\\wpn_hand_01"));
}

TEST(VkPrefetchHud, NoPrefetchNoHudLoadOrR4RouteChangesNothing) {
    CHECK(!rule(true, false, true, "weapons\\ak74\\wpn_ak74_hud"));
    CHECK(!rule(true, true, false, "weapons\\ak74\\wpn_ak74_hud"));
    CHECK(!rule(false, true, true, "weapons\\ak74\\wpn_ak74_hud"));
}
} // namespace
