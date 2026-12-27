#pragma once

// User settings the Vulkan route refuses by name, as far as they are plain switches with a CPU test.
// Standard library only. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

namespace vk_refused
{
// r_terrain_parallax_enable (VF-4): near terrain then needs four height maps and a parallax loop
// the Vulkan route lacks, so the frame would be drawn flat with the wrong depth. Tested every frame,
// in replay and interactive runs alike. Drawing it: N8.
inline const char* terrainSetting(bool terrainParallax) { return terrainParallax ? "terrain_parallax" : nullptr; }
}
