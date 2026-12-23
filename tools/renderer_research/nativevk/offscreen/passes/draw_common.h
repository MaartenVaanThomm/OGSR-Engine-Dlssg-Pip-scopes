#pragma once
// Small helpers of the passes that draw and compare pixels.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "gpu_pass.h"

#include <cmath>
#include <cstdint>

namespace pass_common
{
inline float fromHalf(uint16_t h)
{
    const int exponent = (h >> 10) & 31, mantissa = h & 1023;
    const float value = exponent ? std::ldexp(static_cast<float>(1024 + mantissa), exponent - 25)
                                 : std::ldexp(static_cast<float>(mantissa), -24);
    return exponent == 31 ? NAN : (h & 0x8000 ? -value : value);
}

inline VkRenderingAttachmentInfo attachment(const gamevk::Target& target, VkImageLayout layout,
    VkAttachmentLoadOp load)
{
    VkRenderingAttachmentInfo info{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    info.imageView = target.view();
    info.imageLayout = layout;
    info.loadOp = load;
    info.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    return info;
}

inline void clearSquare(VkCommandBuffer command, uint32_t x, uint32_t y, uint32_t edge, VkImageAspectFlags aspect,
    const VkClearValue& value)
{
    const VkClearAttachment clear{aspect, 0, value};
    const VkClearRect rect{{{static_cast<int32_t>(x), static_cast<int32_t>(y)}, {edge, edge}}, 0, 1};
    vkCmdClearAttachments(command, 1, &clear, 1, &rect);
}
}
