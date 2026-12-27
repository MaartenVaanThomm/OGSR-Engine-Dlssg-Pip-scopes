// N6.3 flat UI display pass by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 reticle Bresenham line rasterization option by Gemini 4 Hydrogen (Medium), December 2026.
#pragma once

#include "level_ui.h"
#include "vk_game_api.h"
#include "vkwsi.h"

#include <memory>

namespace gamevk
{
class Flat
{
public:
    Flat(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, bool bresenhamLines = false,
        bool anisotropy = false); // the device has samplerAnisotropy enabled
    ~Flat();
    Flat(const Flat&) = delete;
    Flat& operator=(const Flat&) = delete;

    void record(const vkwsi::Frame& frame, const level_ui::Frame& ui, level_ui::Result& result);
    void finishAfterWait(const vkwsi::Frame& frame, level_ui::Result& result);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
