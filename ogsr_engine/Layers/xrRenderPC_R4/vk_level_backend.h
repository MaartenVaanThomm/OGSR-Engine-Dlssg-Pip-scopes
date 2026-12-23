// Vulkan implementation of Include/level_backend.h (N7 V3).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#pragma once

#include "../../Include/vk_frame.h"

// Selects the Vulkan backend; called once by the -vk_collect renderer.
void VkInstallLevelBackend();
// What the engine-side frame check validates against (vk_frame::validate).
vk_frame::Resident VkLevelResident();
