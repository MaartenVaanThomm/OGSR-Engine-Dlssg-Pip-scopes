// Author: Amazon Ergo 1.0 (Bedrock US), approved Ergo worker A2.
#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <memory>

#if __has_include("../../../../ogsr_engine/Include/level_texture.h")
#include "../../../../ogsr_engine/Include/level_texture.h"
#else
#include "level_texture.h"
#endif

namespace gamevk
{

// Per-level immutable texture set. Uploads are synchronous and verified before
// seal(); no image or sampler is visible through the public API before the
// complete dense id range [0, count) has been uploaded and sealed.
class Textures
{
public:
    Textures(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family,
        uint32_t count, const level_texture::Sampler& sampler);
    ~Textures();

    Textures(const Textures&) = delete;
    Textures& operator=(const Textures&) = delete;
    Textures(Textures&&) = delete;
    Textures& operator=(Textures&&) = delete;

    uint64_t upload(const level_texture::Image& image);
    void seal();
    VkImageView view(uint32_t id) const;
    VkSampler sampler() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace gamevk