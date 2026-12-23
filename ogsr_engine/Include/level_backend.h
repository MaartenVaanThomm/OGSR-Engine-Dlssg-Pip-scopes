// Backend seam for the CPU scene collection shared with DX12 (N7 V3).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
//
// The imported level_* producers and loaders call these instead of r5::. The
// route is selected by -vk_collect; on R4 and on the old Vulkan route
// collecting() is false and nothing here is reached.
#pragma once

#include <cstdint>

#include "level_texture.h"
#include "level_view.h"

extern ENGINE_API bool g_level_collect;

namespace level_backend
{
inline bool collecting() { return g_level_collect; }
// DX12's frozen N7 regression mode does not exist on this route.
constexpr bool legacyN7Mode() { return false; }

// Level geometry. levelBuffer keeps its own copy of the bytes and returns their
// hash; both the normal and the alternate set are kept until levelEnd.
bool levelBegin();
bool levelBuffer(bool alternate, bool index, uint32_t id, const void* data, uint32_t bytes, uint64_t& verifiedHash);
bool levelEnd();
bool levelUnload();

bool textureBegin(uint32_t count, const level_texture::Sampler& sampler);
bool textureUpload(const level_texture::Image& image, uint64_t& verifiedHash);
bool textureEnd();

// One completed view. False rejects the frame; rejectInfo then names the guard.
bool submit(const level_view::View& view);
void rejectInfo(const char** guard, int* ordinal, long* hr);
} // namespace level_backend
