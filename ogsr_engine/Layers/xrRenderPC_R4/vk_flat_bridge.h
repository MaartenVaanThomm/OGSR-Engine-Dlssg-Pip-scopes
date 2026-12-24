#pragma once
// N6.3 flat UI bridge declarations by Gemini 4 Hydrogen (Medium), December 2026.

#include <cstdint>
#include <vector>

#include "../../Include/level_ui.h"
#include "../../Include/vk_game_api.h"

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
// -vk_collect: the game UI of this device frame for Input::ui instead of flatFrame.
// flat borrows from the other members; keep the object until the frame is submitted.
struct CollectedUi
{
    level_ui::Frame frame;
    std::vector<vk_game::FlatImage> images;
    std::vector<vk_game::FlatDraw> draws;
    vk_game::FlatFrame flat{};
};
// False when no game UI capture is open or it failed; the capture is closed either way.
bool takeCollected(CollectedUi& out);
// N6.4 console save thumbnail (opt-in -vk_live + -level_ui only), Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5).
// queueSave owns the requested absolute .dds path until the next game world frame consumes it once.
// false (and a sticky LEVELUI error) for a duplicate pending request or an invalid name.
bool queueSave(const char* name);
// Level unload: a still pending save can no longer be satisfied and fails the run.
void retire();
void shutdown();
} // namespace vk_flat
