// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
// The planted-fault switch of the test-only Vulkan module (game/planted.h).
#include "mini_test.h"

#include "../tools/renderer_research/nativevk/game/planted.h"

namespace planted = gamevk::planted;

TEST(VkPlanted, FaultFromACapturedPlay)
{
    SetEnvironmentVariableA("OGSR_VK_V5_FAULT", "no_water");
    SetEnvironmentVariableA("OGSR_VK_V5_FAULT_FROM", nullptr);
    planted::capturedPlay = -1;
    CHECK(planted::v5("no_water"));
    CHECK(!planted::v5("no_shafts"));
    SetEnvironmentVariableA("OGSR_VK_V5_FAULT_FROM", "1000");
    for (const int play : {-1, 800, 999})
    {
        planted::capturedPlay = play;
        CHECK(!planted::v5("no_water"));
    }
    for (const int play : {1000, 1100})
    {
        planted::capturedPlay = play;
        CHECK(planted::v5("no_water"));
    }
    SetEnvironmentVariableA("OGSR_VK_V5_FAULT_FROM", "abc");
    CHECK(!planted::v5("no_water"));
    SetEnvironmentVariableA("OGSR_VK_V5_FAULT_FROM", "1000junk");
    CHECK(!planted::v5("no_water"));
    SetEnvironmentVariableA("OGSR_VK_V5_FAULT_FROM", nullptr);
    SetEnvironmentVariableA("OGSR_VK_V5_FAULT", nullptr);
    planted::capturedPlay = -1;
}
