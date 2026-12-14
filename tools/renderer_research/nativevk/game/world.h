// GPT-6.3 Astra (Codex). One set of geometry buffers per level generation.
// N4.2 unlit surface resources by Amazon Ergo 1.0 (Bedrock US), December 2026.
#pragma once
#include "vk_game_api.h"
#include "vkwsi.h"
#include <memory>

namespace level_surface { struct Binding; }

namespace gamevk
{
class Textures;

class World
{
public:
    World(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, const vk_game::WorldBuffers& sources);
    ~World();
    uint32_t generation() const;
    uint32_t vertexBufferCount() const;
    // Copies the immutable surface bindings and per-VB UV layout. The texture
    // set must already be sealed and must outlive World. All Vulkan resources
    // created here are owned by this World and released with it after idle.
    void enableSurface(const level_surface::Binding* bindings, uint32_t bindingCount,
        const uint32_t* uvOffsets, uint32_t vbCount, const Textures& textures,
        uint32_t textureCount);
    void record(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay);
    void submitted(const vkwsi::Frame& frame);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}