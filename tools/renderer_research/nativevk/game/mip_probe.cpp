// Qwen4 35B-A3B UD-Q6_K_XL (Modal) via T3 Code, worker D.
// Mip sampler probe (N4.1 evidence): builds the synthetic 4x4 RGBA8 full
// chain (4x4, 2x2, 1x1), uploads it as id0 RGBA8 and id1 RGBA8_SRGB through
// gamevk::Textures, verifies both upload hashes against level_texture::inspect,
// seals the set and then samples every (fmt, lod, tap) from a compute shader
// (mip_probe.comp, embedded by compile_mip.py as game_mip_spv.h).
// The GPU writes floats to a host-visible SSBO; a Synchronization2 barrier
// orders the dispatch, an explicit compute-storage-write to host-read barrier
// after the dispatch publishes the results for the host, the submit fence
// orders completion and the mapped memory is invalidated before host
// readback. Exactly 12 VKMIP lines are logged (fmt outer: rgba8 then srgb;
// lod 0..2; tap 0..1) for the Python oracle. All errors throw
// std::runtime_error; every Vulkan handle is owned by ProbeScope and released
// on any exit path, exceptions included.
//
// Textures contract (game/textures.cpp): upload() returns the verified
// FNV-1a 64 hash of the uploaded bytes, not an image id; view() and
// sampler() throw until seal() has run, and view() takes the image id from
// level_texture::Image. Views are therefore queried only after seal().
//
// Assumptions:
// - Textures::seal() leaves the uploaded images ready for shader reads
//   (VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) on the given queue.
// - The device enables synchronization2 (vkwsi_context requires Vulkan 1.3
//   with it), so vkCmdPipelineBarrier2 is valid here.
// - vk_game::Log may be null; the 12 lines are only emitted through it.
#include "mip_probe.h"

#include "buffers.h"
#include "game_mip_spv.h"
#include "textures.h"

#include "level_texture.h"

#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
constexpr uint32_t chainTop = 4;                 // synthetic source edge
constexpr uint32_t mipLevels = 3;                // 4x4 -> 2x2 -> 1x1
constexpr uint32_t imageCount = 2;               // upload order: id0 rgba8, id1 rgba8_srgb
constexpr uint32_t lodCount = 3;
constexpr uint32_t tapCount = 2;
constexpr uint32_t sampleCount = imageCount * lodCount * tapCount;
constexpr uint64_t fenceTimeoutNs = 10000000000ull; // 10 s

// Synthetic bytes: texel (x, y) of level lod is
// (32 + 48*lod + 16*x, 64 + 32*lod + 16*y, 192 - 32*lod - 8*x, 224 - 24*lod - 8*y)
// in RGBA order, tightly packed per level. Both images share these planes.
struct SyntheticChain
{
    std::vector<std::vector<uint8_t>> pixels;
    std::vector<level_texture::Image> images;
};

SyntheticChain buildChain()
{
    SyntheticChain chain;
    chain.pixels.resize(mipLevels);
    for (uint32_t lod = 0; lod < mipLevels; ++lod)
    {
        const uint32_t edge = chainTop >> lod;
        const size_t rowPitch = static_cast<size_t>(edge) * 4u;
        std::vector<uint8_t>& plane = chain.pixels[lod];
        plane.assign(rowPitch * edge, 0);
        for (uint32_t y = 0; y < edge; ++y)
        {
            uint8_t* row = plane.data() + static_cast<size_t>(y) * rowPitch;
            for (uint32_t x = 0; x < edge; ++x)
            {
                row[x * 4u + 0u] = static_cast<uint8_t>(32 + 48 * lod + 16 * x);
                row[x * 4u + 1u] = static_cast<uint8_t>(64 + 32 * lod + 16 * y);
                row[x * 4u + 2u] = static_cast<uint8_t>(192 - 32 * lod - 8 * x);
                row[x * 4u + 3u] = static_cast<uint8_t>(224 - 24 * lod - 8 * y);
            }
        }
    }
    for (uint32_t id = 0; id < imageCount; ++id)
    {
        level_texture::Image image;
        image.id = id;
        image.width = chainTop;
        image.height = chainTop;
        image.format = id == 0u ? level_texture::Format::RGBA8 : level_texture::Format::RGBA8_SRGB;
        for (uint32_t lod = 0; lod < mipLevels; ++lod)
        {
            const uint32_t edge = chainTop >> lod;
            level_texture::Mip mip;
            mip.width = edge;
            mip.height = edge;
            mip.data = chain.pixels[lod].data();
            mip.rowPitch = static_cast<size_t>(edge) * 4u;
            mip.slicePitch = mip.rowPitch * edge;
            image.mips.push_back(mip);
        }
        chain.images.push_back(image);
    }
    return chain;
}

// Owns every Vulkan object the probe creates and releases them in reverse
// creation order from the destructor, so an exception mid-probe still cleans
// up. Textures and the SSBO carry their own RAII and are released last.
struct ProbeScope
{
    VkDevice device = VK_NULL_HANDLE;
    std::unique_ptr<Textures> textures;
    MappedBuffer results;
    VkShaderModule module = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorLayout = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;

    explicit ProbeScope(VkDevice dev) : device(dev), results(dev) {}
    ~ProbeScope() { release(); }
    ProbeScope(const ProbeScope&) = delete;
    ProbeScope& operator=(const ProbeScope&) = delete;

    void release()
    {
        if (fence) vkDestroyFence(device, fence, nullptr);
        fence = VK_NULL_HANDLE;
        if (commandPool) vkDestroyCommandPool(device, commandPool, nullptr); // frees the command buffer
        commandPool = VK_NULL_HANDLE;
        if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        pipeline = VK_NULL_HANDLE;
        if (pipelineLayout) vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
        pipelineLayout = VK_NULL_HANDLE;
        if (descriptorPool) vkDestroyDescriptorPool(device, descriptorPool, nullptr);
        descriptorPool = VK_NULL_HANDLE;
        if (descriptorLayout) vkDestroyDescriptorSetLayout(device, descriptorLayout, nullptr);
        descriptorLayout = VK_NULL_HANDLE;
        if (module) vkDestroyShaderModule(device, module, nullptr);
        module = VK_NULL_HANDLE;
        results.clear();
        textures.reset();
    }
};

} // namespace

void probeMips(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family, vk_game::Log log)
{
    if (!physical || !device || !queue)
        throw std::runtime_error("probeMips: null Vulkan handle");

    ProbeScope scope(device);

    // Synthetic chain uploaded as id0 RGBA8 (linear) and id1 RGBA8_SRGB.
    const SyntheticChain chain = buildChain();
    scope.textures = std::make_unique<Textures>(physical, device, queue, family, imageCount,
        level_texture::Sampler{1, 0.0f});
    // upload() returns the verified FNV-1a 64 hash of the uploaded bytes, not
    // an image id. Upload both images first and cross-check each hash against
    // level_texture::inspect; view() and sampler() stay invalid until seal().
    for (uint32_t id = 0; id < imageCount; ++id)
    {
        const uint64_t verified = scope.textures->upload(chain.images[id]);
        uint64_t activeBytes = 0;
        uint64_t sourceHash = 0;
        if (!level_texture::inspect(chain.images[id], activeBytes, sourceHash))
            throw std::runtime_error("probeMips: synthetic image failed level_texture::inspect");
        if (verified != sourceHash || activeBytes == 0)
            throw std::runtime_error("probeMips: upload hash does not match level_texture::inspect");
    }
    scope.textures->seal();
    // Views are queried from the image ids (0, 1) only after the set is sealed.
    std::array<VkImageView, imageCount> views{};
    for (uint32_t id = 0; id < imageCount; ++id)
        views[id] = scope.textures->view(id);

    // Host-visible SSBO for the 12 float4 results.
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    scope.results.ensure(memory, sizeof(float) * sampleCount * 4u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);

    // Descriptor set: rgba8, srgb, wrap sampler, results buffer (all set 0).
    const VkDescriptorSetLayoutBinding bindings[4] = {
        {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
    };
    VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layoutInfo.bindingCount = 4;
    layoutInfo.pBindings = bindings;
    require(vkCreateDescriptorSetLayout(device, &layoutInfo, nullptr, &scope.descriptorLayout),
        "vkCreateDescriptorSetLayout");

    const VkDescriptorSetLayout layouts[1] = {scope.descriptorLayout};
    VkPipelineLayoutCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pipelineInfo.setLayoutCount = 1;
    pipelineInfo.pSetLayouts = layouts;
    require(vkCreatePipelineLayout(device, &pipelineInfo, nullptr, &scope.pipelineLayout), "vkCreatePipelineLayout");

    const VkDescriptorPoolSize poolSizes[3] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, imageCount},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 1},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
    };
    VkDescriptorPoolCreateInfo poolCreateInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolCreateInfo.maxSets = 1;
    poolCreateInfo.poolSizeCount = 3;
    poolCreateInfo.pPoolSizes = poolSizes;
    require(vkCreateDescriptorPool(device, &poolCreateInfo, nullptr, &scope.descriptorPool), "vkCreateDescriptorPool");

    VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    setInfo.descriptorPool = scope.descriptorPool;
    setInfo.descriptorSetCount = 1;
    setInfo.pSetLayouts = &scope.descriptorLayout;
    require(vkAllocateDescriptorSets(device, &setInfo, &descriptorSet), "vkAllocateDescriptorSets");

    const VkDescriptorImageInfo imageInfos[2] = {
        {VK_NULL_HANDLE, views[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {VK_NULL_HANDLE, views[1], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    };
    const VkDescriptorImageInfo samplerInfo{scope.textures->sampler(), VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    const VkDescriptorBufferInfo bufferInfo{scope.results.buffer, 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet writes[4];
    for (uint32_t i = 0; i < 4u; ++i)
        writes[i] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    writes[0].dstSet = descriptorSet;
    writes[0].dstBinding = 0;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    writes[0].descriptorCount = 1;
    writes[0].pImageInfo = &imageInfos[0];
    writes[1].dstSet = descriptorSet;
    writes[1].dstBinding = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    writes[1].descriptorCount = 1;
    writes[1].pImageInfo = &imageInfos[1];
    writes[2].dstSet = descriptorSet;
    writes[2].dstBinding = 2;
    writes[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    writes[2].descriptorCount = 1;
    writes[2].pImageInfo = &samplerInfo;
    writes[3].dstSet = descriptorSet;
    writes[3].dstBinding = 3;
    writes[3].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[3].descriptorCount = 1;
    writes[3].pBufferInfo = &bufferInfo;
    vkUpdateDescriptorSets(device, 4, writes, 0, nullptr);

    // Compute pipeline from the SPIR-V embedded by compile_mip.py.
    VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    moduleInfo.codeSize = sizeof(mip_spv::compute);
    moduleInfo.pCode = mip_spv::compute;
    require(vkCreateShaderModule(device, &moduleInfo, nullptr, &scope.module), "vkCreateShaderModule");
    VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    stage.module = scope.module;
    stage.pName = "main";
    VkComputePipelineCreateInfo computeInfo{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    computeInfo.stage = stage;
    computeInfo.layout = scope.pipelineLayout;
    require(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &computeInfo, nullptr, &scope.pipeline),
        "vkCreateComputePipelines");

    VkCommandPoolCreateInfo commandPoolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    commandPoolInfo.queueFamilyIndex = family;
    require(vkCreateCommandPool(device, &commandPoolInfo, nullptr, &scope.commandPool), "vkCreateCommandPool");

    VkCommandBufferAllocateInfo allocateInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocateInfo.commandPool = scope.commandPool;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = 1;
    VkCommandBuffer command = VK_NULL_HANDLE;
    require(vkAllocateCommandBuffers(device, &allocateInfo, &command), "vkAllocateCommandBuffers");

    VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    require(vkBeginCommandBuffer(command, &beginInfo), "vkBeginCommandBuffer");

    // Synchronization2: order the start of the command buffer against the
    // compute stage. Image readiness after Textures::seal() is the uploader's
    // contract; the same queue orders the upload submissions before this one.
    VkMemoryBarrier2 memoryBarrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    memoryBarrier.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    memoryBarrier.srcAccessMask = 0;
    memoryBarrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    memoryBarrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &memoryBarrier;
    vkCmdPipelineBarrier2(command, &dependency);

    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, scope.pipeline);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE, scope.pipelineLayout, 0, 1, &descriptorSet, 0,
        nullptr);
    vkCmdDispatch(command, 1, 1, 1);

    // Synchronization2: publish the compute shader's storage writes to the
    // results buffer for the host read. A HOST destination stage inside a
    // command buffer makes the writes available when this submission
    // completes (the fence below); the same pattern Textures::upload uses
    // for its readback barrier.
    VkBufferMemoryBarrier2 readbackBarrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
    readbackBarrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    readbackBarrier.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    readbackBarrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    readbackBarrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    readbackBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    readbackBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    readbackBarrier.buffer = scope.results.buffer;
    readbackBarrier.offset = 0;
    readbackBarrier.size = VK_WHOLE_SIZE;
    VkDependencyInfo readbackDependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    readbackDependency.bufferMemoryBarrierCount = 1;
    readbackDependency.pBufferMemoryBarriers = &readbackBarrier;
    vkCmdPipelineBarrier2(command, &readbackDependency);
    require(vkEndCommandBuffer(command), "vkEndCommandBuffer");

    // Submit, fence-wait for completion, then invalidate and read back.
    VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    require(vkCreateFence(device, &fenceInfo, nullptr, &scope.fence), "vkCreateFence");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &command;
    require(vkQueueSubmit(queue, 1, &submit, scope.fence), "vkQueueSubmit");
    const VkResult waited = vkWaitForFences(device, 1, &scope.fence, VK_TRUE, fenceTimeoutNs);
    if (waited != VK_SUCCESS)
    {
        // The dispatch may still be executing: drain the queue before the
        // ProbeScope destructor destroys the fence, buffers and memory while
        // the device could still use them. On device loss the drain is
        // best-effort; the original VkResult is the diagnostic.
        vkQueueWaitIdle(queue);
        if (waited == VK_TIMEOUT)
            throw std::runtime_error("probeMips: mip probe fence timed out");
        require(waited, "vkWaitForFences");
    }

    scope.results.invalidate();
    if (!scope.results.mapped)
        throw std::runtime_error("probeMips: results buffer is not mapped");
    const float* values = reinterpret_cast<const float*>(scope.results.mapped);

    if (log)
    {
        for (uint32_t image = 0; image < imageCount; ++image)
        {
            for (uint32_t lod = 0; lod < lodCount; ++lod)
            {
                for (uint32_t tap = 0; tap < tapCount; ++tap)
                {
                    const float* row = values + (image * lodCount + lod) * tapCount * 4u + tap * 4u;
                    log("VKMIP fmt=%s lod=%u tap=%u r=%.8f g=%.8f b=%.8f a=%.8f", image == 0u ? "rgba8" : "srgb",
                        lod, tap, row[0], row[1], row[2], row[3]);
                }
            }
        }
    }
}

} // namespace gamevk