// Named NOT DRAWN lines of the Vulkan route (omission review S05, S08, S09, S22, L02).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "vk_not_drawn.h"

TEST(VkNotDrawn, S08LaterPriority0Pass)
{
    CHECK(!vk_not_drawn::laterPass(0, 5, 5));
    CHECK(!vk_not_drawn::laterPass(1, 0, 0));
    CHECK(vk_not_drawn::laterPass(1, 1, 0));
    CHECK(vk_not_drawn::laterPass(2, 0, 1));
}

TEST(VkNotDrawn, S09ForwardTrees)
{
    CHECK(!vk_not_drawn::forwardTrees(0));
    CHECK(vk_not_drawn::forwardTrees(1));
}

TEST(VkNotDrawn, L02NonSkeletalLeaf)
{
    CHECK(!vk_not_drawn::nonSkeletalLeaf(true));
    CHECK(vk_not_drawn::nonSkeletalLeaf(false));
}

TEST(VkNotDrawn, S05UnshadowedSpot)
{
    CHECK(vk_not_drawn::unshadowedSpot(true, 0, 0.f, 0.1f, 0.f));
    CHECK(!vk_not_drawn::unshadowedSpot(false, 0, 1.f, 1.f, 1.f)); // point lights have no texture to miss
    CHECK(!vk_not_drawn::unshadowedSpot(true, 1, 1.f, 1.f, 1.f));
    CHECK(!vk_not_drawn::unshadowedSpot(true, 0, 0.f, 0.f, 0.f)); // adds no light in R4 either
}

TEST(VkNotDrawn, S22LocalShadowSoftness)
{
    CHECK(!vk_not_drawn::localSoftShadow(0, 1));
    CHECK(!vk_not_drawn::localSoftShadow(2, 0));
    CHECK(vk_not_drawn::localSoftShadow(1, 1));
}

TEST(VkNotDrawn, S21FilterChangedInPlay)
{
    CHECK(!vk_not_drawn::filterStale(0, 0.f, 4, -1.f)); // no textures yet
    CHECK(!vk_not_drawn::filterStale(16, -0.5f, 16, -0.5f));
    CHECK(!vk_not_drawn::filterStale(16, -0.5f, 99, -0.5f)); // clamped as the loader clamps
    CHECK(vk_not_drawn::filterStale(16, -0.5f, 4, -0.5f));
    CHECK(vk_not_drawn::filterStale(16, -0.5f, 16, -1.f));
}

TEST(VkNotDrawn, LineIsRefusedByTheScorerAndReportedOnce)
{
    const std::string text = vk_not_drawn::line("forward_trees", "trees\\trees_new");
    CHECK(text == "R5VK collect NOT DRAWN forward_trees trees\\trees_new");
    CHECK(vk_not_drawn::line("x", nullptr) == "R5VK collect NOT DRAWN x");
    CHECK(vk_not_drawn::line("x", std::string(200, 'a').c_str()).size() == 23 + 1 + 1 + 96);
    CHECK(vk_not_drawn::firstTime(text));
    CHECK(!vk_not_drawn::firstTime(text));
}
