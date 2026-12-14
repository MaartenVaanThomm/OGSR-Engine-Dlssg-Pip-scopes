// GPT-6.3 Astra (Codex). One set of geometry buffers per level generation.
// N4.2 unlit surface resources by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.3 instanced static-tree frames by Amazon Ergo 1.0 (Bedrock US), December 2026.
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026. AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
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
    // uvOffsets entries are 0, 24, 28 or vk_game::treeLayout.
    void enableSurface(const level_surface::Binding* bindings, uint32_t bindingCount,
        const uint32_t* uvOffsets, uint32_t vbCount, const Textures& textures,
        uint32_t textureCount);
    void record(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay);
    // N4.3: treeFrame has the same frame and capture semantics as record, but
    // batches names every tree-layout draw exactly once. An empty batch list is
    // valid and still writes an empty main.trees when capture is active.
    void recordTrees(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount);
    // N4.3 fail-closed CPU validation before the presenter is opened.
    void validateTreeFrame(const level_view::Draw* draws, uint32_t count,
        const vk_game::TreeBatch* batches, uint32_t batchCount) const;
    void submitted(const vkwsi::Frame& frame);
private:
    void recordFrame(const vkwsi::Frame& frame, const float* vp,
        const level_view::Draw* draws, uint32_t count, int32_t capturePlay,
        bool treeFrame, const vk_game::TreeBatch* batches, uint32_t batchCount);
    struct State;
    std::unique_ptr<State> state_;
};
}