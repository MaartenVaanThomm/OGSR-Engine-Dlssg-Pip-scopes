// Vulkan implementation of Include/level_backend.h (N7 V3).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#include "stdafx.h"
#include "../../Include/level_backend.h"

namespace level_backend
{
// Uploads and submit arrive with the later V3a commits; until then each one
// refuses, so an armed run cannot pass by accident.
bool levelBegin() { return false; }
bool levelBuffer(bool, bool, uint32_t, const void*, uint32_t, uint64_t&) { return false; }
bool levelEnd() { return false; }
bool levelUnload() { return false; }
bool textureBegin(uint32_t, const level_texture::Sampler&) { return false; }
bool textureUpload(const level_texture::Image&, uint64_t&) { return false; }
bool textureEnd() { return false; }
bool submit(const level_view::View&) { return false; }
void rejectInfo(const char** guard, int* ordinal, long* hr)
{
    *guard = "not_implemented";
    *ordinal = -1;
    *hr = 0;
}
} // namespace level_backend
