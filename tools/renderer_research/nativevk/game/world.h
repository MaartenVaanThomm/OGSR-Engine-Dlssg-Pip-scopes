// GPT-6.3 Astra (Codex). One set of geometry buffers per level generation.
#pragma once
#include "vk_game_api.h"
#include "vkwsi.h"
#include <memory>

namespace gamevk
{
class World
{
public:
    World(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, const vk_game::WorldBuffers& sources);
    ~World();
    uint32_t generation() const;
    void record(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay);
    void submitted(const vkwsi::Frame& frame);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
