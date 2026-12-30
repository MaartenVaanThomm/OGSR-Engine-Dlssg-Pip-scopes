// Vulkan implementation of Include/level_backend.h (N7 V3).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#pragma once

#include "../../Include/vk_frame.h"

// Selects the Vulkan backend; called once by the -vk_collect renderer.
void VkInstallLevelBackend();
// What the engine-side frame check validates against (vk_frame::validate).
vk_frame::Resident VkLevelResident();
// Adds the flat UI to the frame of this device frame and submits it; called
// after the UI has drawn, before present.
void VkFlushCollectFrame();
// An unsupported loaded terrain variant needs a UI-only frame before the caster walk.
void VkRefuseLoadedTerrain(bool pip, uint32_t play);
