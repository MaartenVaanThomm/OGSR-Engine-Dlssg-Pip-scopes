// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "grass.h"
#include "bias_log.h"

#include "buffers.h"
#include "n7_spv.h"
#include "textures.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat kColors[3]{VK_FORMAT_R32_UINT, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT};
constexpr VkFormat kDepth = VK_FORMAT_D32_SFLOAT;
constexpr uint32_t kVertexStride = 24, kInstanceStride = 80, kDrawIdStride = 256;
constexpr uint32_t kLodStride = sizeof(level_meadow::LodVertex);

// level_meadow_shader::Constants; the modules declare the matrices row_major.
struct Constants
{
    float vp[16], view[16], projection[16];
    float grass[4], setup[4], params[4], wind[4], anim[4], screen[4];
    float benders[32][4];
};
static_assert(sizeof(Constants) == 800);
}

struct GrassPass::State
{
    VkPhysicalDevice physical;
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkSampler linearWrap{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkPipeline none{}, back{}, lodNone{}, lodBack{};
    MappedBuffer constants, drawIds, vertices, indices, instances, lodVertices, lodIndices;

    State(VkPhysicalDevice physical, VkDevice device)
        : physical(physical), device(device), constants(device), drawIds(device), vertices(device), indices(device),
          instances(device), lodVertices(device), lodIndices(device)
    {
    }
    ~State()
    {
        if (none) vkDestroyPipeline(device, none, nullptr);
        if (back) vkDestroyPipeline(device, back, nullptr);
        if (lodNone) vkDestroyPipeline(device, lodNone, nullptr);
        if (lodBack) vkDestroyPipeline(device, lodBack, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (linearWrap) vkDestroySampler(device, linearWrap, nullptr);
    }

    VkPipeline createPipeline(VkCullModeFlags cull) const
    {
        const VkVertexInputBindingDescription bindings[2]{
            {0, kVertexStride, VK_VERTEX_INPUT_RATE_VERTEX}, {1, kInstanceStride, VK_VERTEX_INPUT_RATE_INSTANCE}};
        std::array<VkVertexInputAttributeDescription, 7> attributes{
            {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12}}};
        for (uint32_t i = 0; i < 5; ++i)
            attributes[2 + i] = {2 + i, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16 * i};
        PipelineDesc desc;
        desc.vertex = {n7_spv::meadow_VSGrass, "VSGrass"};
        desc.pixel = {n7_spv::meadow_PSGrass, "PSGrass"};
        desc.layout = layout;
        desc.bindings = bindings;
        desc.attributes = attributes;
        desc.colors = kColors;
        desc.depth = kDepth;
        desc.cull = cull;
        return graphicsPipeline(device, desc);
    }

    VkPipeline createLodPipeline(VkCullModeFlags cull) const
    {
        const VkVertexInputBindingDescription bindings[1]{{0, kLodStride, VK_VERTEX_INPUT_RATE_VERTEX}};
        // The two normals of the vertex are not read (locations 2 and 3).
        const VkVertexInputAttributeDescription attributes[7]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12}, {4, 0, VK_FORMAT_R8G8B8A8_UNORM, 48},
            {5, 0, VK_FORMAT_R32G32_SFLOAT, 52}, {6, 0, VK_FORMAT_R32G32_SFLOAT, 60},
            {7, 0, VK_FORMAT_R8G8B8A8_UNORM, 68}, {8, 0, VK_FORMAT_R8G8B8A8_UNORM, 72}};
        PipelineDesc desc;
        desc.vertex = {n7_spv::meadow_VSLod, "VSLod"};
        desc.pixel = {n7_spv::meadow_PSLod, "PSLod"};
        desc.layout = layout;
        desc.bindings = bindings;
        desc.attributes = attributes;
        desc.colors = kColors;
        desc.depth = kDepth;
        desc.cull = cull;
        return graphicsPipeline(device, desc);
    }

    void create(float mipBias)
    {
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sampler.maxLod = VK_LOD_CLAMP_NONE;
        sampler.mipLodBias = mipBias;
        require(vkCreateSampler(device, &sampler, nullptr, &linearWrap), "grass sampler");

        constexpr VkShaderStageFlags vs = VK_SHADER_STAGE_VERTEX_BIT, ps = VK_SHADER_STAGE_FRAGMENT_BIT;
        const VkDescriptorSetLayoutBinding bindings[7]{{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, vs | ps},
            {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, ps}, {16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, ps},
            {18, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, vs}, {48, VK_DESCRIPTOR_TYPE_SAMPLER, 1, ps},
            {49, VK_DESCRIPTOR_TYPE_SAMPLER, 1, vs | ps}, {17, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, ps}};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 7;
        setInfo.pBindings = bindings;
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout), "grass set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout), "grass pipeline layout");
        none = createPipeline(VK_CULL_MODE_NONE);
        back = createPipeline(VK_CULL_MODE_BACK_BIT);
        lodNone = createLodPipeline(VK_CULL_MODE_NONE);
        lodBack = createLodPipeline(VK_CULL_MODE_BACK_BIT);
        constants.ensure(memory, sizeof(Constants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    }

    // Uploads every batch and LOD group and writes one descriptor set each:
    // the grass batches' sets first.
    std::vector<VkDescriptorSet> fill(const GrassInputs& in, VkExtent2D extent)
    {
        const vk_frame::Meadow& m = *in.meadow;
        const vk_frame::Wind& w = *in.wind;
        Constants c{};
        std::memcpy(c.vp, in.viewProjection, 64);
        std::memcpy(c.view, in.view, 64);
        std::memcpy(c.projection, in.projection, 64);
        std::memcpy(c.grass, m.params, 16); // Meadow::params is R4's ssfx_wsetup_grass
        std::memcpy(c.setup, m.setup, 16);
        const float params[4]{m.alphaRef, m.gloss, m.align, 0.f};
        std::memcpy(c.params, params, 16);
        const float wind[4]{w.direction, w.velocity, w.setup[3], 0.f};
        std::memcpy(c.wind, wind, 16);
        std::memcpy(c.anim, w.anim, 12);
        c.screen[0] = static_cast<float>(extent.width);
        c.screen[1] = static_cast<float>(extent.height);
        std::memcpy(c.benders, m.benders, sizeof(c.benders));
        std::memcpy(constants.mapped, &c, sizeof(c));
        constants.flush();

        size_t vertexBytes = 0, indexBytes = 0, instanceBytes = 0;
        for (uint32_t i = 0; i < m.grassCount; ++i)
        {
            const vk_frame::GrassBatch& b = m.grass[i];
            if (b.mesh >= in.meshCount)
                throw std::runtime_error("grass: mesh index");
            vertexBytes += size_t{in.meshes[b.mesh].vertexCount} * kVertexStride;
            indexBytes += size_t{in.meshes[b.mesh].indexCount} * 2;
            instanceBytes += size_t{b.count} * kInstanceStride;
        }
        vertices.ensure(memory, vertexBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        indices.ensure(memory, indexBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        instances.ensure(memory, instanceBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        const uint32_t total = m.grassCount + m.lodCount;
        drawIds.ensure(memory, size_t{total} * kDrawIdStride, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);

        size_t lodBytes = 0;
        uint32_t mostQuads = 0;
        for (uint32_t i = 0; i < m.lodCount; ++i)
        {
            lodBytes += size_t{m.lods[i].count} * kLodStride;
            mostQuads = std::max(mostQuads, m.lods[i].count / 4u);
        }
        // level_meadow::kMaxLodQuads quads of four vertices fit 16-bit indices.
        lodVertices.ensure(memory, lodBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        lodIndices.ensure(memory, size_t{mostQuads} * 12, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        for (uint32_t q = 0; q < mostQuads; ++q)
        {
            static constexpr uint16_t kQuad[6]{0, 1, 2, 3, 2, 1}; // R4's QuadIB
            uint16_t six[6];
            for (int k = 0; k < 6; ++k)
                six[k] = static_cast<uint16_t>(q * 4 + kQuad[k]);
            std::memcpy(lodIndices.mapped + size_t{q} * 12, six, 12);
        }

        if (pool)
            vkDestroyDescriptorPool(device, pool, nullptr);
        pool = VK_NULL_HANDLE;
        const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, total * 2},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, total * 3}, {VK_DESCRIPTOR_TYPE_SAMPLER, total * 2}}; // per setLayout
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = total;
        poolInfo.poolSizeCount = 3;
        poolInfo.pPoolSizes = sizes;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool), "grass pool");
        const std::vector<VkDescriptorSetLayout> layouts(total, setLayout);
        std::vector<VkDescriptorSet> sets(total);
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool;
        allocate.descriptorSetCount = total;
        allocate.pSetLayouts = layouts.data();
        require(vkAllocateDescriptorSets(device, &allocate, sets.data()), "grass sets");

        size_t vertexAt = 0, indexAt = 0, instanceAt = 0;
        for (uint32_t i = 0; i < m.grassCount; ++i)
        {
            const vk_frame::GrassBatch& b = m.grass[i];
            const vk_frame::Mesh& mesh = in.meshes[b.mesh];
            std::memcpy(vertices.mapped + vertexAt, mesh.vertices, size_t{mesh.vertexCount} * kVertexStride);
            std::memcpy(indices.mapped + indexAt, mesh.indices, size_t{mesh.indexCount} * 2);
            std::memcpy(instances.mapped + instanceAt, b.instances, size_t{b.count} * kInstanceStride);
            vertexAt += size_t{mesh.vertexCount} * kVertexStride;
            indexAt += size_t{mesh.indexCount} * 2;
            instanceAt += size_t{b.count} * kInstanceStride;
            const uint32_t drawId = kGrassDrawId | i;
            std::memcpy(drawIds.mapped + size_t{i} * kDrawIdStride, &drawId, 4);

            const VkDescriptorBufferInfo buffers[2]{{constants.buffer, 0, sizeof(Constants)},
                {drawIds.buffer, VkDeviceSize{i} * kDrawIdStride, 16}};
            const VkDescriptorImageInfo images[4]{
                {VK_NULL_HANDLE, in.frameImages->view(b.image), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {VK_NULL_HANDLE, in.levelTextures->view(w.image), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {(in.sampler ? in.sampler : in.frameImages->sampler()), VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED},
                {linearWrap, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}};
            write(sets[i], 18, buffers, images);
        }
        size_t lodAt = 0;
        for (uint32_t i = 0; i < m.lodCount; ++i)
        {
            const vk_frame::LodGroup& g = m.lods[i];
            std::memcpy(lodVertices.mapped + lodAt, g.vertices, size_t{g.count} * kLodStride);
            lodAt += size_t{g.count} * kLodStride;
            const uint32_t set = m.grassCount + i;
            const uint32_t drawId = kLodDrawId | i;
            std::memcpy(drawIds.mapped + size_t{set} * kDrawIdStride, &drawId, 4);

            const VkDescriptorBufferInfo buffers[2]{{constants.buffer, 0, sizeof(Constants)},
                {drawIds.buffer, VkDeviceSize{set} * kDrawIdStride, 16}};
            const VkDescriptorImageInfo images[4]{
                {VK_NULL_HANDLE, in.frameImages->view(g.baseImage), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {VK_NULL_HANDLE, in.frameImages->view(g.hemiImage), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {(in.sampler ? in.sampler : in.frameImages->sampler()), VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED},
                {linearWrap, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}};
            write(sets[set], 17, buffers, images);
        }
        lodVertices.flush();
        lodIndices.flush();
        vertices.flush();
        indices.flush();
        instances.flush();
        drawIds.flush();
        return sets;
    }

    // second: the binding of images[1] (18: flow map, 17: LOD hemi image).
    void write(VkDescriptorSet set, uint32_t second, const VkDescriptorBufferInfo (&buffers)[2],
        const VkDescriptorImageInfo (&images)[4]) const
    {
        std::array<VkWriteDescriptorSet, 6> writes{};
        const uint32_t slots[6]{0, 1, 16, second, 48, 49};
        for (uint32_t s = 0; s < 6; ++s)
        {
            VkWriteDescriptorSet& w = writes[s];
            w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set;
            w.dstBinding = slots[s];
            w.descriptorCount = 1;
            w.descriptorType = s < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                : s < 4              ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                     : VK_DESCRIPTOR_TYPE_SAMPLER;
            if (s < 2)
                w.pBufferInfo = &buffers[s];
            else
                w.pImageInfo = &images[s - 2];
        }
        vkUpdateDescriptorSets(device, 6, writes.data(), 0, nullptr);
    }

    uint32_t record(VkCommandBuffer command, const GrassInputs& in, const GrassTargets& targets, VkAttachmentLoadOp load,
        uint32_t* lodDraws)
    {
        uint32_t grassDraws = 0, lods = 0;
        const Target* colors[3]{targets.id, targets.albedoGloss, targets.position};
        for (int i = 0; i < 3; ++i)
            if (!colors[i] || colors[i]->format() != kColors[i])
                throw std::runtime_error("grass: colour target format");
        if (!targets.depth || targets.depth->format() != kDepth)
            throw std::runtime_error("grass: depth target format");
        if (!in.meadow || !in.wind || !in.view || !in.projection || !in.viewProjection)
            throw std::runtime_error("grass: missing inputs");
        const vk_frame::Meadow& m = *in.meadow;
        const VkExtent2D extent = targets.depth->extent();
        if (m.grassCount && (!in.meshes || !in.levelTextures || !in.frameImages))
            throw std::runtime_error("grass: missing mesh or textures");
        if (m.lodCount && !in.frameImages)
            throw std::runtime_error("grass: missing LOD images");
        const std::vector<VkDescriptorSet> sets =
            m.grassCount || m.lodCount ? fill(in, extent) : std::vector<VkDescriptorSet>{};

        std::array<VkRenderingAttachmentInfo, 3> attachments{};
        for (int i = 0; i < 3; ++i)
        {
            attachments[i] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            attachments[i].imageView = colors[i]->view();
            attachments[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            attachments[i].loadOp = load;
            attachments[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        }
        VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        depth.imageView = targets.depth->view();
        depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depth.loadOp = load;
        depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depth.clearValue.depthStencil = {1.f, 0};
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = extent;
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 3;
        rendering.pColorAttachments = attachments.data();
        rendering.pDepthAttachment = &depth;
        vkCmdBeginRendering(command, &rendering);
        setViewport(command, extent);
        if (m.lodCount)
        {
            vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
                in.lodCull == VK_CULL_MODE_NONE ? lodNone : lodBack);
            const VkDeviceSize start = 0;
            vkCmdBindVertexBuffers(command, 0, 1, &lodVertices.buffer, &start);
            vkCmdBindIndexBuffer(command, lodIndices.buffer, 0, VK_INDEX_TYPE_UINT16);
            int32_t first = 0;
            for (uint32_t i = 0; i < m.lodCount; ++i)
            {
                vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1,
                    &sets[m.grassCount + i], 0, nullptr);
                vkCmdDrawIndexed(command, m.lods[i].count / 4u * 6u, 1, 0, first, 0);
                first += static_cast<int32_t>(m.lods[i].count);
                ++lods;
            }
        }
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, in.cull == VK_CULL_MODE_BACK_BIT ? back : none);
        VkDeviceSize vertexAt = 0, indexAt = 0, instanceAt = 0;
        for (uint32_t i = 0; i < m.grassCount; ++i)
        {
            const vk_frame::GrassBatch& b = m.grass[i];
            const vk_frame::Mesh& mesh = in.meshes[b.mesh];
            const VkBuffer buffers[2]{vertices.buffer, instances.buffer};
            const VkDeviceSize offsets[2]{vertexAt, instanceAt};
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &sets[i], 0, nullptr);
            vkCmdBindVertexBuffers(command, 0, 2, buffers, offsets);
            vkCmdBindIndexBuffer(command, indices.buffer, indexAt, VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(command, mesh.indexCount, b.count, 0, 0, 0);
            ++grassDraws;
            vertexAt += VkDeviceSize{mesh.vertexCount} * kVertexStride;
            indexAt += VkDeviceSize{mesh.indexCount} * 2;
            instanceAt += VkDeviceSize{b.count} * kInstanceStride;
        }
        vkCmdEndRendering(command);
        if (lodDraws)
            *lodDraws = lods;
        return grassDraws;
    }
};

GrassPass::GrassPass(VkPhysicalDevice physical, VkDevice device, float mipBias)
    : state_(std::make_unique<State>(physical, device))
{
    logBias("grass", mipBias);
    state_->create(mipBias);
}
GrassPass::~GrassPass() = default;
uint32_t GrassPass::record(
    VkCommandBuffer command, const GrassInputs& inputs, const GrassTargets& targets, VkAttachmentLoadOp load,
    uint32_t* lodDraws)
{
    return state_->record(command, inputs, targets, load, lodDraws);
}
}
