#pragma once
// Fills targets with rectangles of constant values before a pass that draws
// over earlier contents. Layouts are the caller's.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "gpu_pass.h"
#include "raster_fixture.h"

#include <initializer_list>

namespace prefill
{
struct Fill
{
    raster_fixture::Rect rect;
    VkClearValue value;
};

// The first fill should cover the target: nothing else initialises it.
inline void apply(VkCommandBuffer command, const gamevk::Target& target, std::initializer_list<Fill> fills)
{
    const bool depth = target.depth();
    VkRenderingAttachmentInfo attachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    attachment.imageView = target.view();
    attachment.imageLayout = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                   : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = target.extent();
    rendering.layerCount = 1;
    if (depth)
        rendering.pDepthAttachment = &attachment;
    else
    {
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &attachment;
    }
    vkCmdBeginRendering(command, &rendering);
    for (const Fill& fill : fills)
    {
        const VkClearAttachment clear{target.aspect(), 0, fill.value};
        const VkClearRect rect{
            {{fill.rect.x, fill.rect.y}, {fill.rect.width, fill.rect.height}}, 0, 1};
        vkCmdClearAttachments(command, 1, &clear, 1, &rect);
    }
    vkCmdEndRendering(command);
}
}
