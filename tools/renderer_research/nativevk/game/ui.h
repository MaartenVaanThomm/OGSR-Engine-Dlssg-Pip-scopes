// GPT-6.2 Sol (Codex), December 2026.
// N5.2 bounded per-cycle UI retirement by Gemini 4 Hydrogen (Medium), December 2026.
#pragma once

#include "vk_game_api.h"
#include "vkwsi.h"

#include <memory>

namespace gamevk
{
class Ui
{
public:
    Ui(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, bool anisotropy);
    ~Ui();
    Ui(const Ui&) = delete;
    Ui& operator=(const Ui&) = delete;

    static constexpr uint32_t slotCount = 2;
    bool readbackRequested() const;
    void begin(const vkwsi::Frame& frame);
    void record(const vkwsi::Frame& frame);
    void submitted(VkResult presentResult, const vkwsi::Frame& frame);
    vk_game::Texture texture(const uint8_t* pixels, uint32_t width, uint32_t height);
    void release(vk_game::Texture handle);
    bool draw(vk_game::Texture handle, const vk_game::Vertex* vertices, uint32_t count, const vk_game::Rect* clip);
    bool controls();
    // Call after vkDeviceWaitIdle succeeds when retiring a live world surface.
    void retireAfterIdle();
    // Call after the presenter has drained the device, before destroying the device.
    bool shutdown();

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
