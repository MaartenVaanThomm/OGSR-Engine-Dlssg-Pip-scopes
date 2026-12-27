#pragma once
// What every N7 pass needs: a colour or depth target and a graphics pipeline
// from the N7 SPIR-V modules (n7_spv.h). Used by drawing code in game/, so the
// offscreen host and, later, the module share it.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstdint>
#include <span>

namespace gamevk
{
// One 2D image, one mip, device-local, with a view. Usage: attachment,
// sampled, transfer source and transfer destination.
class Target
{
public:
    Target(VkPhysicalDevice physical, VkDevice device, VkFormat format, uint32_t width, uint32_t height);
    // A view of an image someone else owns: nothing is created or destroyed,
    // and transition() must not be used. For passes recorded into the module's
    // own world targets.
    Target(VkImageView view, VkFormat format, VkExtent2D extent)
        : device_(VK_NULL_HANDLE), format_(format), extent_(extent), view_(view), sampled_(view)
    {
    }
    ~Target();
    Target(const Target&) = delete;
    Target& operator=(const Target&) = delete;

    VkImage image() const { return image_; }
    VkImageView view() const { return view_; }             // attachment view, all aspects
    VkImageView sampledView() const { return sampled_; }   // depth aspect only for depth formats
    VkFormat format() const { return format_; }
    VkExtent2D extent() const { return extent_; }
    bool depth() const;
    VkImageAspectFlags aspect() const;

    // Full barrier: every earlier access, then every later one. Passes are not
    // on a hot path here.
    void transition(VkCommandBuffer command, VkImageLayout from, VkImageLayout to) const;

private:
    void release() noexcept;

    VkDevice device_;
    VkFormat format_;
    VkExtent2D extent_;
    VkImage image_{};
    VkDeviceMemory memory_{};
    VkImageView view_{}, sampled_{};
};

struct Shader
{
    std::span<const uint32_t> code;
    const char* entry = nullptr; // the manifest's entry name
};

// Triangle list, one sample, dynamic rendering, dynamic viewport and scissor.
// Front faces are clockwise on screen, as in D3D: draw with setViewport.
struct PipelineDesc
{
    Shader vertex, pixel; // pixel may be empty for depth only
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::span<const VkVertexInputBindingDescription> bindings;
    std::span<const VkVertexInputAttributeDescription> attributes;
    bool dynamicStride = false; // then bind with vkCmdBindVertexBuffers2 and strides
    std::span<const VkFormat> colors;
    VkFormat depth = VK_FORMAT_UNDEFINED; // the next three apply only when set
    bool depthTest = true;
    bool depthWrite = true; // false: test only. Ignored without depthTest.
    VkCompareOp depthCompare = VK_COMPARE_OP_LESS_OR_EQUAL;
    // Blend state and write mask, one per colour attachment. Empty: no
    // blending, all channels written.
    std::span<const VkPipelineColorBlendAttachmentState> blend;
    VkCullModeFlags cull = VK_CULL_MODE_NONE;
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
};
VkPipeline graphicsPipeline(VkDevice device, const PipelineDesc& desc);

// Negative height: clip space as in D3D, so the SPIR-V needs no y inversion.
void setViewport(VkCommandBuffer command, VkExtent2D extent);
}
