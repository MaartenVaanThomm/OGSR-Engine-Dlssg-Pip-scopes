// State sources. DX12 = d1c6ee9f0:ogsr_engine/Layers/xrRenderDX10,
// R4 = ogsr_engine/Layers in this tree.
//  depth format  D24S8: DX12 r5_native_shadow_targets.h:333,421;
//                R4 xrRenderPC_R4/r4_rendertarget.cpp:345-348.
//  clear         1.0: DX12 r5_native_shadow_pass.h:237;
//                R4 xrRenderPC_R4/r4_rendertarget_phase_smap_D.cpp:15.
//  depth test    LESS_EQUAL with writes, no stencil: DX12
//                r5_native_shadow_pipeline.h:511-516.
//  bias          none, depth clip on: DX12 r5_native_shadow_pipeline.h:502-505
//                (the cascade matrices already carry it, level_shadow_bridge.h).
//  front face    clockwise on screen: R4 FrontCounterClockwise FALSE,
//                xrRenderDX10/dx10StateUtils.cpp:120; DX12
//                r5_native_shadow_pipeline.h:501. setViewport flips y, so the
//                framebuffer equals D3D's and VK_FRONT_FACE_CLOCKWISE holds.
//  culling       R4's default is back (xrRenderDX10/dx10StateUtils.cpp:119);
//                a shadow element changes it only with D3DRS_CULLMODE. Per draw:
//                opaque level: none under r_smap_2side, on by default
//                  (xrRenderPC_R4/blender_deffer_flat.cpp:83-92,
//                  xrRender/Blender_BmmD.cpp:137-146,
//                  xrRender/xrRender_console.cpp:256), else back;
//                cutout level: back (xrRenderPC_R4/blender_deffer_aref.cpp:117);
//                trees: back (xrRender/Blender_tree.cpp:111);
//                models: back (xrRenderPC_R4/blender_deffer_model.cpp:145,
//                  xrRender/Blender_Model_EbB.cpp:120).
//                Local lights pass back: the same elements test
//                R2FLAG_SMAP_LIGHTS_2SIDE, off by default (console command
//                r_smap_lights_2side, xrRender/xrRender_console.cpp:934).
//                Mirrored transforms do not flip the state. LevelDraw names no
//                blender, so every opaque level caster follows the terrain and
//                flat blenders. DX12 agrees (r5_native_shadow_pipeline.h:498-500,
//                tree :583-584, model :570-571).
//  sampler       linear min/mag/mip, wrap, no bias:
//                r5_native_shadow_pipeline.h:376-389.
//  vertex input  r5_native_shadow_pipeline.h:433-459, tree :520-546, model
//                :497-531.
//  constants     r5_native_shadow_pass.h:495-520 (cascade transform, alphaRef
//                for cutouts only), r5_native_shadow_models.h:229-281 (models
//                use their own wvp).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "caster_recorder.h"

#include "buffers.h"
#include "gpu_pass.h"
#include "level_gpu.h"
#include "n7_spv.h"
#include "textures.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat kDepth = VK_FORMAT_D24_UNORM_S8_UINT;
constexpr uint32_t kPaletteBytes = 6144, kInstanceBytes = 64;

enum Kind : uint32_t
{
    OpaqueStatic,
    OpaqueStaticCulled, // back faces
    Cutout24,
    Cutout28,
    TreeTrunk,
    TreeStill,
    TreeBranch,
    Model0, // Model0 + influences * 2 + (alpha image ? 1 : 0)
    KindCount = Model0 + 10
};

VkVertexInputAttributeDescription attribute(uint32_t location, uint32_t binding, VkFormat format, uint32_t offset)
{
    return {location, binding, format, offset};
}
}

struct CasterRecorder::State
{
    VkPhysicalDevice physical;
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkDeviceSize alignment = 256;
    VkSampler sampler{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    uint32_t poolSets = 0;
    std::array<VkPipeline, KindCount> pipelines{};
    MappedBuffer constants, instances, geometry;
    VkDeviceSize constantsUsed = 0, instancesUsed = 0;
    struct Mesh
    {
        VkDeviceSize vertices, indices;
    };
    std::vector<Mesh> meshes;

    State(VkPhysicalDevice physicalDevice, VkDevice dev)
        : physical(physicalDevice), device(dev), constants(dev), instances(dev), geometry(dev) {}

    ~State()
    {
        for (VkPipeline pipeline : pipelines)
            if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (sampler) vkDestroySampler(device, sampler, nullptr);
    }

    void create()
    {
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        alignment = std::max<VkDeviceSize>(16, properties.limits.minUniformBufferOffsetAlignment);
        VkFormatProperties format{};
        vkGetPhysicalDeviceFormatProperties(physical, kDepth, &format);
        constexpr VkFormatFeatureFlags needed =
            VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        if ((format.optimalTilingFeatures & needed) != needed)
            throw std::runtime_error("caster recorder: D24_UNORM_S8_UINT unsupported");

        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = info.minFilter = VK_FILTER_LINEAR;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.maxLod = VK_LOD_CLAMP_NONE;
        require(vkCreateSampler(device, &info, nullptr, &sampler), "caster sampler");

        constexpr VkShaderStageFlags vs = VK_SHADER_STAGE_VERTEX_BIT, ps = VK_SHADER_STAGE_FRAGMENT_BIT;
        const VkDescriptorSetLayoutBinding bindings[5]{
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, vs | ps},
            {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, vs},
            {16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, ps},
            {17, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, vs},
            {48, VK_DESCRIPTOR_TYPE_SAMPLER, 1, vs | ps}};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 5;
        setInfo.pBindings = bindings;
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout), "caster set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout), "caster pipeline layout");
        createPipelines();
    }

    VkPipeline pipeline(Shader vertex, Shader pixel, std::span<const VkVertexInputBindingDescription> bindings,
        std::span<const VkVertexInputAttributeDescription> attributes, VkCullModeFlags cull)
    {
        PipelineDesc desc;
        desc.vertex = vertex;
        desc.pixel = pixel;
        desc.layout = layout;
        desc.bindings = bindings;
        desc.attributes = attributes;
        desc.dynamicStride = true;
        desc.depth = kDepth;
        desc.cull = cull;
        return graphicsPipeline(device, desc);
    }

    void createPipelines()
    {
        constexpr VkFormat float2 = VK_FORMAT_R32G32_SFLOAT, float3 = VK_FORMAT_R32G32B32_SFLOAT,
                           float4 = VK_FORMAT_R32G32B32A32_SFLOAT;
        constexpr VkCullModeFlags none = VK_CULL_MODE_NONE, back = VK_CULL_MODE_BACK_BIT;
        // Strides are set at bind time.
        const VkVertexInputBindingDescription perVertex{0, 0, VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputBindingDescription tree[2]{perVertex, {1, 0, VK_VERTEX_INPUT_RATE_INSTANCE}};
        const VkVertexInputAttributeDescription position = attribute(0, 0, float3, 0);

        pipelines[OpaqueStatic] = pipeline({n7_spv::shadow_opaque_VSMain, "VSMain"}, {},
            {&perVertex, 1}, {&position, 1}, none);
        pipelines[OpaqueStaticCulled] = pipeline({n7_spv::shadow_opaque_VSMain, "VSMain"}, {},
            {&perVertex, 1}, {&position, 1}, back);
        for (const uint32_t uvOffset : {24u, 28u})
        {
            const VkVertexInputAttributeDescription cutout[4]{position,
                attribute(1, 0, VK_FORMAT_R8G8B8A8_UNORM, 16), attribute(2, 0, VK_FORMAT_R8G8B8A8_UNORM, 20),
                attribute(3, 0, VK_FORMAT_R16G16_SINT, uvOffset)};
            pipelines[uvOffset == 24 ? Cutout24 : Cutout28] = pipeline({n7_spv::shadow_cutout_vs_VSMain, "VSMain"},
                {n7_spv::shadow_cutout_ps_PSMain, "PSMain"}, {&perVertex, 1}, cutout, back);
        }

        const VkVertexInputAttributeDescription branch[6]{position,
            attribute(1, 0, VK_FORMAT_R16G16B16A16_SINT, 24), attribute(2, 1, float4, 0), attribute(3, 1, float4, 16),
            attribute(4, 1, float4, 32), attribute(5, 1, float4, 48)};
        const VkVertexInputAttributeDescription plain[4]{position, branch[2], branch[3], branch[4]};
        pipelines[TreeTrunk] = pipeline({n7_spv::shadow_tree_trunk_VSMain, "VSMain"}, {}, tree, plain, back);
        pipelines[TreeStill] = pipeline({n7_spv::shadow_tree_still_VSMain, "VSMain"}, {}, tree, plain, back);
        pipelines[TreeBranch] = pipeline({n7_spv::shadow_tree_branch_VSMain, "VSMain"},
            {n7_spv::shadow_tree_branch_PSMain, "PSMain"}, tree, branch, back);

        const std::span<const uint32_t> models[10]{n7_spv::shadow_model0_VSMain, n7_spv::shadow_model0_aref_VSMain,
            n7_spv::shadow_model1_VSMain, n7_spv::shadow_model1_aref_VSMain, n7_spv::shadow_model2_VSMain,
            n7_spv::shadow_model2_aref_VSMain, n7_spv::shadow_model3_VSMain, n7_spv::shadow_model3_aref_VSMain,
            n7_spv::shadow_model4_VSMain, n7_spv::shadow_model4_aref_VSMain};
        for (uint32_t variant = 0; variant < 10; ++variant)
        {
            const uint32_t influences = variant / 2;
            const bool alpha = variant & 1;
            // level_shadow_model::Vertex; locations are dense in this order.
            std::array<VkVertexInputAttributeDescription, 4> inputs{position};
            uint32_t count = 1;
            const auto add = [&](VkFormat format, uint32_t offset) {
                inputs[count] = attribute(count, 0, format, offset);
                ++count;
            };
            if (alpha) add(float2, 12);
            if (influences >= 1) add(VK_FORMAT_R16G16B16A16_UINT, 20);
            if (influences >= 2) add(float4, 28);
            pipelines[Model0 + variant] = pipeline({models[variant], "VSMain"},
                alpha ? Shader{n7_spv::shadow_model_aref_PSMain, "PSMain"} : Shader{}, {&perVertex, 1},
                {inputs.data(), count}, back);
        }
    }

    VkDeviceSize aligned(VkDeviceSize value) const { return (value + alignment - 1) / alignment * alignment; }

    VkDescriptorBufferInfo uniform(const void* data, VkDeviceSize bytes, VkDeviceSize range)
    {
        const VkDescriptorBufferInfo info{constants.buffer, constantsUsed, range};
        std::memset(constants.mapped + constantsUsed, 0, static_cast<size_t>(range));
        std::memcpy(constants.mapped + constantsUsed, data, static_cast<size_t>(bytes));
        constantsUsed += aligned(range);
        return info;
    }

    VkDescriptorSet descriptors(const float* transform, float alphaRef, const void* second, VkDeviceSize secondBytes,
        VkDeviceSize secondRange, VkImageView alpha, VkImageView waves)
    {
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &setLayout;
        VkDescriptorSet set{};
        require(vkAllocateDescriptorSets(device, &allocate, &set), "caster set");

        float words[17];
        std::memcpy(words, transform, 64);
        words[16] = alphaRef;
        const VkDescriptorBufferInfo b0 = uniform(words, sizeof(words), sizeof(words));
        VkDescriptorBufferInfo b1{};
        const VkDescriptorImageInfo t0{VK_NULL_HANDLE, alpha, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo t1{VK_NULL_HANDLE, waves, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo s0{sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};

        std::array<VkWriteDescriptorSet, 5> writes{};
        uint32_t count = 0;
        const auto write = [&](uint32_t binding, VkDescriptorType type, const VkDescriptorBufferInfo* buffer,
            const VkDescriptorImageInfo* image) {
            VkWriteDescriptorSet& w = writes[count++];
            w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set;
            w.dstBinding = binding;
            w.descriptorCount = 1;
            w.descriptorType = type;
            w.pBufferInfo = buffer;
            w.pImageInfo = image;
        };
        write(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &b0, nullptr);
        if (second)
        {
            b1 = uniform(second, secondBytes, secondRange);
            write(1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &b1, nullptr);
        }
        if (alpha) write(16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &t0);
        if (waves) write(17, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, nullptr, &t1);
        write(48, VK_DESCRIPTOR_TYPE_SAMPLER, nullptr, &s0);
        vkUpdateDescriptorSets(device, count, writes.data(), 0, nullptr);
        return set;
    }

    // Sizes and fills everything the draws of one record read.
    void prepare(const CasterInputs& in, std::span<const CasterTarget> targets)
    {
        VkDeviceSize uniformBytes = 0, instanceBytes = 0;
        uint32_t draws = 0;
        for (const CasterTarget& target : targets)
        {
            const vk_frame::CasterGraph& graph = *target.graph;
            draws += graph.order.count;
            uniformBytes += graph.order.count * aligned(68);
            uniformBytes += graph.treeCount * aligned(48) + graph.modelCount * aligned(kPaletteBytes);
            instanceBytes += VkDeviceSize(graph.treeInstances) * kInstanceBytes;
        }
        if (uniformBytes)
            constants.ensure(memory, uniformBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        if (instanceBytes)
            instances.ensure(memory, instanceBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        constantsUsed = instancesUsed = 0;

        meshes.assign(in.meshCount, {});
        VkDeviceSize meshBytes = 0;
        for (uint32_t i = 0; i < in.meshCount; ++i)
        {
            const vk_frame::Mesh& mesh = in.meshes[i];
            if (mesh.kind != static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel))
                continue;
            meshes[i].vertices = meshBytes;
            meshBytes += VkDeviceSize(mesh.vertexCount) * mesh.stride;
            meshes[i].indices = meshBytes;
            meshBytes += (VkDeviceSize(mesh.indexCount) * 2 + 3) & ~VkDeviceSize(3);
        }
        if (meshBytes)
        {
            geometry.ensure(memory, meshBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
            for (uint32_t i = 0; i < in.meshCount; ++i)
            {
                const vk_frame::Mesh& mesh = in.meshes[i];
                if (mesh.kind != static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel))
                    continue;
                std::memcpy(geometry.mapped + meshes[i].vertices, mesh.vertices,
                    size_t(mesh.vertexCount) * mesh.stride);
                std::memcpy(geometry.mapped + meshes[i].indices, mesh.indices, size_t(mesh.indexCount) * 2);
            }
            geometry.flush();
        }

        if (draws > poolSets)
        {
            if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
            pool = VK_NULL_HANDLE;
            poolSets = 0;
            const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, draws * 2},
                {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, draws * 2}, {VK_DESCRIPTOR_TYPE_SAMPLER, draws}};
            VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            info.maxSets = draws;
            info.poolSizeCount = 3;
            info.pPoolSizes = sizes;
            require(vkCreateDescriptorPool(device, &info, nullptr, &pool), "caster pool");
            poolSets = draws;
        }
        else if (pool)
            require(vkResetDescriptorPool(device, pool, 0), "caster pool reset");
    }

    void bind(VkCommandBuffer command, Kind kind, VkDescriptorSet set)
    {
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines[kind]);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
    }

    void bindLevel(VkCommandBuffer command, const LevelGpu& level, const vk_frame::LevelDraw& d)
    {
        const vk_level::SetPlan& plan = level.layout(d.set);
        const VkBuffer buffer = level.buffer(d.set);
        const VkDeviceSize offset = plan.vertices[d.vb].offset, stride = d.stride;
        vkCmdBindVertexBuffers2(command, 0, 1, &buffer, &offset, nullptr, &stride);
        vkCmdBindIndexBuffer(command, buffer, plan.indices[d.ib].offset, VK_INDEX_TYPE_UINT16);
    }

    void drawLevel(VkCommandBuffer command, const CasterInputs& in, const vk_frame::CasterGraph& graph,
        const vk_frame::LevelDraw& d, Kind opaque)
    {
        const bool cutout = d.mode == static_cast<uint32_t>(level_shadow::Mode::Cutout);
        const VkDescriptorSet set = descriptors(graph.transform, cutout ? d.alphaRef : 0.f, nullptr, 0, 0,
            cutout ? in.levelTextures->view(d.image) : VK_NULL_HANDLE, VK_NULL_HANDLE);
        bind(command, !cutout ? opaque : d.uvOffset == 24 ? Cutout24 : Cutout28, set);
        bindLevel(command, *in.level, d);
        vkCmdDrawIndexed(command, d.indexCount, 1, d.firstIndex, static_cast<int32_t>(d.baseVertex), 0);
    }

    void drawTree(VkCommandBuffer command, const CasterInputs& in, const vk_frame::CasterGraph& graph,
        const vk_frame::TreeDraw& tree)
    {
        const vk_frame::LevelDraw& d = tree.level;
        const auto mode = static_cast<level_shadow::TreeMode>(tree.kind);
        const bool branch = mode == level_shadow::TreeMode::Branch;
        const Kind kind = branch ? TreeBranch : mode == level_shadow::TreeMode::Trunk ? TreeTrunk : TreeStill;

        const vk_frame::Wind& w = *in.wind;
        const float wind[12]{w.direction, w.velocity, 0.f, 0.f, w.anim[0], w.anim[1], w.anim[2], 0.f,
            w.setup[0], w.setup[1], w.setup[2], w.setup[3]};
        const VkDescriptorSet set = descriptors(graph.transform, branch ? d.alphaRef : 0.f,
            kind == TreeStill ? nullptr : wind, sizeof(wind), sizeof(wind),
            branch ? in.levelTextures->view(d.image) : VK_NULL_HANDLE,
            branch ? in.levelTextures->view(w.image) : VK_NULL_HANDLE);
        bind(command, kind, set);
        bindLevel(command, *in.level, d);
        const VkDeviceSize offset = instancesUsed, stride = kInstanceBytes;
        const size_t bytes = size_t(tree.instanceCount) * kInstanceBytes;
        std::memcpy(instances.mapped + instancesUsed, tree.instances, bytes);
        instancesUsed += bytes;
        vkCmdBindVertexBuffers2(command, 1, 1, &instances.buffer, &offset, nullptr, &stride);
        vkCmdDrawIndexed(command, d.indexCount, tree.instanceCount, d.firstIndex,
            static_cast<int32_t>(d.baseVertex), 0);
    }

    void drawModel(VkCommandBuffer command, const CasterInputs& in, const vk_frame::ModelDraw& d)
    {
        const vk_frame::Mesh& mesh = in.meshes[d.mesh];
        const bool alpha = d.image != vk_frame::unused;
        const VkDescriptorSet set = descriptors(d.wvp, alpha ? d.alphaRef : 0.f, mesh.influences ? d.palette : nullptr,
            VkDeviceSize(d.boneCount) * 48, kPaletteBytes, alpha ? in.frameImages->view(d.image) : VK_NULL_HANDLE,
            VK_NULL_HANDLE);
        bind(command, static_cast<Kind>(Model0 + mesh.influences * 2 + (alpha ? 1 : 0)), set);
        const VkDeviceSize offset = meshes[d.mesh].vertices, stride = mesh.stride;
        vkCmdBindVertexBuffers2(command, 0, 1, &geometry.buffer, &offset, nullptr, &stride);
        vkCmdBindIndexBuffer(command, geometry.buffer, meshes[d.mesh].indices, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(command, d.indexCount, 1, d.firstIndex, 0, 0);
    }

    void record(VkCommandBuffer command, const CasterInputs& in, std::span<const CasterTarget> targets,
        VkCullModeFlags opaqueCull)
    {
        if (!in.level || !in.levelTextures)
            throw std::runtime_error("caster recorder: missing inputs");
        if (opaqueCull != VK_CULL_MODE_NONE && opaqueCull != VK_CULL_MODE_BACK_BIT)
            throw std::runtime_error("caster recorder: opaque cull mode must be none or back");
        const Kind opaque = opaqueCull == VK_CULL_MODE_NONE ? OpaqueStatic : OpaqueStaticCulled;
        for (const CasterTarget& target : targets)
        {
            if (!target.graph || !target.depth || !target.edge)
                throw std::runtime_error("caster recorder: incomplete target");
            const vk_frame::CasterGraph& graph = *target.graph;
            if (graph.treeCount && !in.wind)
                throw std::runtime_error("caster recorder: trees without wind");
            for (uint32_t i = 0; i < graph.modelCount; ++i)
                if (graph.models[i].image != vk_frame::unused && !in.frameImages)
                    throw std::runtime_error("caster recorder: alpha model without frame images");
        }
        prepare(in, targets);

        // Texture uploads end at the fragment stage; branches sample in the vertex stage.
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(command, &dependency);

        for (const CasterTarget& target : targets)
        {
            const vk_frame::CasterGraph& graph = *target.graph;
            const uint32_t edge = target.edge;
            VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            depth.imageView = target.depth;
            depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            depth.clearValue.depthStencil = {1.f, 0};
            VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
            rendering.renderArea.extent = {edge, edge};
            rendering.layerCount = 1;
            rendering.pDepthAttachment = &depth;
            vkCmdBeginRendering(command, &rendering);
            setViewport(command, {edge, edge});
            for (uint32_t i = 0; i < graph.order.count; ++i)
            {
                const vk_frame::PassItem& item = graph.order.items[i];
                switch (static_cast<vk_frame::ItemKind>(item.kind))
                {
                case vk_frame::ItemKind::Level: drawLevel(command, in, graph, graph.statics[item.index], opaque); break;
                case vk_frame::ItemKind::Tree: drawTree(command, in, graph, graph.trees[item.index]); break;
                case vk_frame::ItemKind::Model: drawModel(command, in, graph.models[item.index]); break;
                default: throw std::runtime_error("caster recorder: item kind");
                }
            }
            vkCmdEndRendering(command);
        }
        if (constantsUsed)
            constants.flush();
        if (instancesUsed)
            instances.flush();
    }
};

CasterRecorder::CasterRecorder(VkPhysicalDevice physical, VkDevice device)
    : state_(std::make_unique<State>(physical, device))
{
    state_->create();
}
CasterRecorder::~CasterRecorder() = default;
void CasterRecorder::record(VkCommandBuffer command, const CasterInputs& inputs,
    std::span<const CasterTarget> targets, VkCullModeFlags opaqueCull)
{
    state_->record(command, inputs, targets, opaqueCull);
}
}
