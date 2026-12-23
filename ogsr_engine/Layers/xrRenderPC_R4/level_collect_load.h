// Level-load hooks of the shared CPU collection (N7 V3), called by r4_loader.cpp
// only when level_backend::catalogUploads(). Kept in their own unit because the
// DX12 loaders share names with Vulkan's R4 oracle headers.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#pragma once

struct ogf_header;
class dxRender_Visual;

namespace level_collect_load
{
void begin();
void visual(dxRender_Visual* V, u32 index, const ogf_header& H, IReader* chunk);
void finish(const xr_vector<ref_shader>& shaders);
void unload();
} // namespace level_collect_load
