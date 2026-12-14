#pragma once
// N6.3 flat UI bridge declarations by Gemini 4 Hydrogen (Medium), December 2026.

#include <cstdint>

namespace vk_game
{
struct FlatScene;
}

namespace vk_flat
{
bool enabled();
bool menuOpen();
bool selected(uint32_t dev);
bool submitNative(const vk_game::FlatScene* scene);
bool finishReference();
void shutdown();
} // namespace vk_flat
