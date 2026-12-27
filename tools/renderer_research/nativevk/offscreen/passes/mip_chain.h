#pragma once
// Coloured mip chains for the r__tf_mipbias checks: level 0 is the caller's picture,
// every further level one other colour. A bias of the device's limit sends every
// sample of a biased sampler to the last level. Added for C5-10.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "textures.h"

#include <array>
#include <vector>

namespace mip_chain
{
constexpr std::array<uint8_t, 4> kOther{255, 0, 255, 255};

// level0: edge * edge RGBA8 texels; edge a power of two.
inline void upload(gamevk::Textures& textures, uint32_t id, uint32_t edge, const std::vector<uint8_t>& level0,
    const std::array<uint8_t, 4>& other = kOther)
{
    std::vector<std::vector<uint8_t>> levels{level0};
    for (uint32_t size = edge / 2; size; size /= 2)
    {
        std::vector<uint8_t> level(size_t{size} * size * 4);
        for (size_t i = 0; i < level.size(); ++i)
            level[i] = other[i % 4];
        levels.push_back(std::move(level));
    }
    level_texture::Image image{id, edge, edge, level_texture::Format::RGBA8, {}};
    uint32_t size = edge;
    for (const std::vector<uint8_t>& level : levels)
    {
        image.mips.push_back({size, size, level.data(), size * 4ull, level.size()});
        size /= 2;
    }
    textures.upload(image);
}

inline float deviceBias(VkPhysicalDevice physical)
{
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical, &properties);
    return properties.limits.maxSamplerLodBias;
}
}
