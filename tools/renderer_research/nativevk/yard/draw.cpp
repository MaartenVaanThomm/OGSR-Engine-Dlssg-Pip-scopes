// Vulkan 1.3 rail-yard draw. See draw.h. Mirrors r5_yard11.cpp state: D32 depth
// LESS_EQUAL + write, no culling, no blending, clear (0.65,0.73,0.78,1), depth 1.
// Author: Claude Sonnet 5.5 (Anthropic).
#include "draw.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#if __has_include("r5_yard.h")
#include "r5_yard.h"
#else
#include "../../../../ogsr_engine/Layers/xrRenderDX10/r5_yard.h"
#endif
#include "yard_spv.h"

namespace yardvk {
namespace {

void check(VkResult r, const char *what) {
  if (r != VK_SUCCESS)
    throw std::runtime_error(std::string("yardvk: ") + what + " failed (" + std::to_string(r) + ")");
}

constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;
constexpr float kClear[4] = {0.65f, 0.73f, 0.78f, 1.0f};
constexpr float kOutline[4] = {1.0f, 0.82f, 0.05f, 1.0f};

struct Rect {
  int32_t x, y;
  uint32_t w, h;
};

} // namespace

struct Draw::Impl {
  VkDevice dev = VK_NULL_HANDLE;
  VkExtent2D extent{};
  VkBuffer buffer = VK_NULL_HANDLE; // vertices, then indices (immutable after ctor)
  VkDeviceMemory bufferMem = VK_NULL_HANDLE;
  VkDeviceSize indexOffset = 0;
  uint32_t indexCount = 0;
  VkImage depth = VK_NULL_HANDLE;
  VkDeviceMemory depthMem = VK_NULL_HANDLE;
  VkImageView depthView = VK_NULL_HANDLE;
  VkShaderModule vs = VK_NULL_HANDLE, ps = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;

  ~Impl() {
    if (!dev)
      return;
    vkDestroyPipeline(dev, pipeline, nullptr);
    vkDestroyPipelineLayout(dev, layout, nullptr);
    vkDestroyShaderModule(dev, vs, nullptr);
    vkDestroyShaderModule(dev, ps, nullptr);
    vkDestroyImageView(dev, depthView, nullptr);
    vkDestroyImage(dev, depth, nullptr);
    vkFreeMemory(dev, depthMem, nullptr);
    vkDestroyBuffer(dev, buffer, nullptr);
    vkFreeMemory(dev, bufferMem, nullptr);
  }

  static uint32_t memoryType(VkPhysicalDevice phys, uint32_t bits, VkMemoryPropertyFlags want,
                             VkMemoryPropertyFlags fallback) {
    VkPhysicalDeviceMemoryProperties p;
    vkGetPhysicalDeviceMemoryProperties(phys, &p);
    for (VkMemoryPropertyFlags need : {want, fallback})
      for (uint32_t i = 0; i < p.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (p.memoryTypes[i].propertyFlags & need) == need)
          return i;
    throw std::runtime_error("yardvk: no suitable memory type");
  }

  VkShaderModule module(const uint32_t *words, size_t count) {
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = count * 4;
    ci.pCode = words;
    VkShaderModule out;
    check(vkCreateShaderModule(dev, &ci, nullptr, &out), "vkCreateShaderModule");
    return out;
  }

  void init(VkPhysicalDevice phys, VkDevice d, VkFormat colorFormat, VkExtent2D ext) {
    if (!ext.width || !ext.height)
      throw std::runtime_error("yardvk: extent too small");
    dev = d;
    extent = ext;

    // Mesh: one buffer, vertices then indices, host-visible (no queue needed).
    const auto mesh = yard::build();
    const VkDeviceSize vbytes = mesh.vertices.size() * sizeof(yard::Vertex);
    const VkDeviceSize ibytes = mesh.indices.size() * sizeof(uint32_t);
    indexOffset = vbytes; // sizeof(Vertex)=36, so 4-byte aligned
    indexCount = static_cast<uint32_t>(mesh.indices.size());
    {
      VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
      bi.size = vbytes + ibytes;
      bi.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
      bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
      check(vkCreateBuffer(dev, &bi, nullptr, &buffer), "vkCreateBuffer");
      VkMemoryRequirements mr;
      vkGetBufferMemoryRequirements(dev, buffer, &mr);
      VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
      ai.allocationSize = mr.size;
      const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
      ai.memoryTypeIndex = memoryType(phys, mr.memoryTypeBits, host | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, host);
      check(vkAllocateMemory(dev, &ai, nullptr, &bufferMem), "vkAllocateMemory(mesh)");
      check(vkBindBufferMemory(dev, buffer, bufferMem, 0), "vkBindBufferMemory(mesh)");
      void *p = nullptr;
      check(vkMapMemory(dev, bufferMem, 0, VK_WHOLE_SIZE, 0, &p), "vkMapMemory");
      std::memcpy(p, mesh.vertices.data(), static_cast<size_t>(vbytes));
      std::memcpy(static_cast<char *>(p) + vbytes, mesh.indices.data(), static_cast<size_t>(ibytes));
      vkUnmapMemory(dev, bufferMem);
    }

    // Shared depth image.
    {
      VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
      ii.imageType = VK_IMAGE_TYPE_2D;
      ii.format = kDepthFormat;
      ii.extent = {ext.width, ext.height, 1};
      ii.mipLevels = ii.arrayLayers = 1;
      ii.samples = VK_SAMPLE_COUNT_1_BIT;
      ii.tiling = VK_IMAGE_TILING_OPTIMAL;
      ii.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
      ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
      ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      check(vkCreateImage(dev, &ii, nullptr, &depth), "vkCreateImage(depth)");
      VkMemoryRequirements mr;
      vkGetImageMemoryRequirements(dev, depth, &mr);
      VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
      ai.allocationSize = mr.size;
      ai.memoryTypeIndex = memoryType(phys, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
      check(vkAllocateMemory(dev, &ai, nullptr, &depthMem), "vkAllocateMemory(depth)");
      check(vkBindImageMemory(dev, depth, depthMem, 0), "vkBindImageMemory(depth)");
      VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
      vi.image = depth;
      vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
      vi.format = kDepthFormat;
      vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
      check(vkCreateImageView(dev, &vi, nullptr, &depthView), "vkCreateImageView(depth)");
    }

    vs = module(yardvk::spv::vs, yardvk::spv::vs_words);
    ps = module(yardvk::spv::ps, yardvk::spv::ps_words);

    VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 16};
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.pushConstantRangeCount = 1;
    li.pPushConstantRanges = &pcr;
    check(vkCreatePipelineLayout(dev, &li, nullptr, &layout), "vkCreatePipelineLayout");

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr};
    stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, ps, "main", nullptr};
    VkVertexInputBindingDescription bind{0, sizeof(yard::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attrs[3] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(yard::Vertex, position)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(yard::Vertex, normal)},
        {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(yard::Vertex, colour)}};
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vin.vertexBindingDescriptionCount = 1;
    vin.pVertexBindingDescriptions = &bind;
    vin.vertexAttributeDescriptionCount = 3;
    vin.pVertexAttributeDescriptions = attrs;
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1; // both dynamic
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState cba{};
    cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dsi{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dsi.dynamicStateCount = 2;
    dsi.pDynamicStates = dyn;
    VkPipelineRenderingCreateInfo rc{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rc.colorAttachmentCount = 1;
    rc.pColorAttachmentFormats = &colorFormat;
    rc.depthAttachmentFormat = kDepthFormat;
    VkGraphicsPipelineCreateInfo gi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gi.pNext = &rc;
    gi.stageCount = 2;
    gi.pStages = stages;
    gi.pVertexInputState = &vin;
    gi.pInputAssemblyState = &ia;
    gi.pViewportState = &vp;
    gi.pRasterizationState = &rs;
    gi.pMultisampleState = &ms;
    gi.pDepthStencilState = &ds;
    gi.pColorBlendState = &cb;
    gi.pDynamicState = &dsi;
    gi.layout = layout;
    check(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gi, nullptr, &pipeline), "vkCreateGraphicsPipelines");
  }

  // Negative-height viewport (Y flip, core in 1.1) + scissor over `r`, own camera.
  void drawScene(VkCommandBuffer cmd, const Rect &r, unsigned frame, float aspect) const {
    const VkViewport vpt{static_cast<float>(r.x), static_cast<float>(r.y) + static_cast<float>(r.h),
                         static_cast<float>(r.w), -static_cast<float>(r.h), 0.0f, 1.0f};
    const VkRect2D sc{{r.x, r.y}, {r.w, r.h}};
    vkCmdSetViewport(cmd, 0, 1, &vpt);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    const auto cam = yard::camera(frame % 600u, aspect);
    vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 16, cam.data());
    vkCmdDrawIndexed(cmd, indexCount, 1, 0, 0, 0);
  }

  static VkClearRect clearRect(const Rect &r) { return {{{r.x, r.y}, {r.w, r.h}}, 0, 1}; }

  void clearColor(VkCommandBuffer cmd, const Rect &r, const float c[4]) const {
    VkClearAttachment a{};
    a.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    a.colorAttachment = 0;
    std::memcpy(a.clearValue.color.float32, c, sizeof(float) * 4);
    const VkClearRect cr = clearRect(r);
    vkCmdClearAttachments(cmd, 1, &a, 1, &cr);
  }

  void record(VkCommandBuffer cmd, VkImageView target, unsigned frame, bool pip) const {
    // Shared depth: order against earlier depth writes (WAW) of previous frames.
    // oldLayout UNDEFINED is valid: contents are cleared below, never read across frames.
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = dstStageMask();
    b.srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    b.dstStageMask = dstStageMask();
    b.dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = depth;
    b.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &dep);

    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = target;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    std::memcpy(color.clearValue.color.float32, kClear, sizeof(kClear));
    VkRenderingAttachmentInfo dpt{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    dpt.imageView = depthView;
    dpt.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    dpt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    dpt.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    dpt.clearValue.depthStencil = {1.0f, 0};
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, extent};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &color;
    ri.pDepthAttachment = &dpt;
    vkCmdBeginRendering(cmd, &ri);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    const VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &buffer, &zero);
    vkCmdBindIndexBuffer(cmd, buffer, indexOffset, VK_INDEX_TYPE_UINT32);

    const float aspect = static_cast<float>(extent.width) / static_cast<float>(extent.height);
    drawScene(cmd, {0, 0, extent.width, extent.height}, frame, aspect);

    if (pip && extent.width >= 64 && extent.height >= 64) {
      // Inset: content keeps the main aspect; border b around it; margin m from top/right.
      const int32_t b2 = static_cast<int32_t>(std::max(3u, extent.height / 200u));
      const int32_t margin = static_cast<int32_t>(std::max(6u, extent.height / 72u));
      const int32_t available = static_cast<int32_t>(extent.width / 2u) - 2 * b2 - margin;
      if (available < 16) { vkCmdEndRendering(cmd); return; }
      const uint32_t cw = static_cast<uint32_t>(available);
      const uint32_t ch = std::max(16u, static_cast<uint32_t>(static_cast<uint64_t>(cw) * extent.height / extent.width));
      const Rect outer{static_cast<int32_t>(extent.width) - margin - static_cast<int32_t>(cw) - 2 * b2, margin,
                       cw + 2u * static_cast<uint32_t>(b2), ch + 2u * static_cast<uint32_t>(b2)};
      const Rect inner{outer.x + b2, outer.y + b2, cw, ch};
      clearColor(cmd, outer, kOutline);
      clearColor(cmd, inner, kClear);
      VkClearAttachment da{};
      da.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
      da.clearValue.depthStencil = {1.0f, 0};
      const VkClearRect cr = clearRect(inner);
      vkCmdClearAttachments(cmd, 1, &da, 1, &cr);
      drawScene(cmd, inner, (frame + 120u) % 600u, aspect);
    }
    vkCmdEndRendering(cmd);
  }

  static VkPipelineStageFlags2 dstStageMask() {
    return VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
  }
};

Draw::Draw(VkPhysicalDevice physical, VkDevice device, VkFormat colorFormat, VkExtent2D extent)
    : m(std::make_unique<Impl>()) {
  m->init(physical, device, colorFormat, extent); // throw -> ~Impl frees partial state
}

Draw::~Draw() = default;

void Draw::record(VkCommandBuffer cmd, VkImageView target, unsigned frame, bool pip) {
  m->record(cmd, target, frame, pip);
}

} // namespace yardvk
