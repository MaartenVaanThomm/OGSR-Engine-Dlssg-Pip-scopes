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
// N6.4 console save thumbnail (opt-in -vk_live + -level_ui only), Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5).
// queueSave owns the requested absolute .dds path until the next game world frame consumes it once.
// false (and a sticky LEVELUI error) for a duplicate pending request or an invalid name.
bool queueSave(const char* name);
// Level unload: a still pending save can no longer be satisfied and fails the run.
void retire();
void shutdown();
} // namespace vk_flat
