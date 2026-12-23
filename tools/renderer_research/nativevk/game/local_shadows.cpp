// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "local_shadows.h"

#include "local_shadow_array.h"

#include <stdexcept>
#include <vector>

namespace gamevk
{
void LocalShadowPass::record(VkCommandBuffer command, const vk_frame::LocalShadows& local, const CasterInputs& inputs,
    const LocalShadowArray& array, VkCullModeFlags opaqueCull)
{
    if (local.count > array.layers())
        throw std::runtime_error("local shadows: more volumes than layers");
    std::vector<CasterTarget> targets;
    for (uint32_t i = 0; i < local.count; ++i)
    {
        const vk_frame::LocalVolume& v = local.volumes[i];
        if (v.edge > array.edge())
            throw std::runtime_error("local shadows: volume edge larger than the array");
        targets.push_back({&v.graph, array.layerView(i), v.edge});
    }

    // The recorder's clear covers only the tile.
    array.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const VkClearDepthStencilValue clear{1.f, 0};
    const VkImageSubresourceRange range{
        VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 0, 1, 0, array.layers()};
    vkCmdClearDepthStencilImage(command, array.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clear, 1, &range);
    array.transition(command, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    casters_.record(command, inputs, targets, opaqueCull);
    array.transition(command, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
}
}
