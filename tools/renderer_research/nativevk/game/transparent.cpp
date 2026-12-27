// Transparent pass. Bindings: n7_shaders.manifest.json, transparent*. Constants
// as r5_native_forward.h at d1c6ee9f0 fills them, from vk_frame.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "transparent.h"
#include "bias_log.h"

#include "buffers.h"
#include "gpu_pass.h"
#include "n7_spv.h"
#include "transparent_constants.h"

#include <map>
#include <array>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace gamevk
{
namespace
{
constexpr uint32_t kFamilies = 6, kLightmap = 5, kGlass = 6;
constexpr uint32_t kConstantsStride = 512, kPaletteBytes = 6144;
constexpr uint32_t kModelStride = 44, kNormalStride = 12, kLevelStride = 32;

void check(bool ok, const char* what)
{
    if (!ok)
        throw std::runtime_error(std::string("transparent: ") + what);
}
}

// Which influence counts each family has a vertex shader for (bit per count).
constexpr uint32_t kInfluences[kFamilies]{3, 3, 1, 3, 1, 3};

struct Transparent::State
{
    struct Draw
    {
        uint32_t family = 0, bones = 0;
        VkBuffer vertex[2]{}, index{};
        VkDeviceSize offset[2]{}, indexOffset = 0;
        uint32_t indexCount = 0, firstIndex = 0;
        int32_t baseVertex = 0;
        VkDescriptorSet set{};
        VkPipeline pipeline{};
        bool hud{};
    };
    VkExtent2D extent{};
    float hudDepth{};

    explicit State(VkDevice device) : device(device), geometry(device), uniforms(device) {}
    ~State()
    {
        for (const auto& [key, pipeline] : pipelines)
            vkDestroyPipeline(device, pipeline, nullptr);
        if (pool)
            vkDestroyDescriptorPool(device, pool, nullptr);
        if (layout)
            vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout)
            vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        for (VkSampler sampler : {pointMip, trilinear})
            if (sampler)
                vkDestroySampler(device, sampler, nullptr);
    }

    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkDescriptorSetLayout setLayout{};
    VkPipelineLayout layout{};
    std::map<uint32_t, VkPipeline> pipelines; // by family, bone influences and state
    VkFormat scene{}, mask{}, depth{};
    VkCullModeFlags cull{};
    VkSampler pointMip{}, trilinear{};
    VkDescriptorPool pool{};
    MappedBuffer geometry, uniforms;
    std::vector<Draw> draws; // by TransparentDraw index
    const vk_frame::Blended* blended = nullptr;

    // Built on first use; the blend is the draw's ABI 14 state, never its family.
    VkPipeline pipeline(uint32_t family, uint32_t bones, uint32_t state)
    {
        const uint32_t key = family << 16 | bones << 12 | state;
        if (const auto found = pipelines.find(key); found != pipelines.end())
            return found->second;
        const Shader pixels[kFamilies]{{n7_spv::transparent1_PSMain, "PSMain"}, {n7_spv::transparent2_PSMain, "PSMain"},
            {n7_spv::transparent3_PSMain, "PSMain"}, {n7_spv::transparent4_PSMain, "PSMain"},
            {n7_spv::transparent5_PSMain, "PSMain"}, {n7_spv::transparent6_PSMain, "PSMain"}};
        const Shader vertices[kFamilies][2]{
            {{n7_spv::transparent1_bone0_VSMain, "VSMain"}, {n7_spv::transparent1_bone1_VSMain, "VSMain"}},
            {{n7_spv::transparent2_bone0_VSMain, "VSMain"}, {n7_spv::transparent2_bone1_VSMain, "VSMain"}},
            {{n7_spv::transparent3_bone0_VSMain, "VSMain"}, {}},
            {{n7_spv::transparent4_bone0_VSMain, "VSMain"}, {n7_spv::transparent4_bone1_VSMain, "VSMain"}},
            {{n7_spv::transparent5_bone0_VSMain, "VSMain"}, {}},
            {{n7_spv::transparent6_bone0_VSMain, "VSMain"}, {n7_spv::transparent6_bone1_VSMain, "VSMain"}}};

        const VkVertexInputBindingDescription model[2]{
            {0, kModelStride, VK_VERTEX_INPUT_RATE_VERTEX}, {1, kNormalStride, VK_VERTEX_INPUT_RATE_VERTEX}};
        const VkVertexInputAttributeDescription rigid[3]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32_SFLOAT, 12}, {2, 1, VK_FORMAT_R32G32B32_SFLOAT, 0}};
        const VkVertexInputAttributeDescription skinned[4]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32_SFLOAT, 12}, {2, 0, VK_FORMAT_R16G16B16A16_UINT, 20},
            {3, 1, VK_FORMAT_R32G32B32_SFLOAT, 0}};
        const VkVertexInputBindingDescription levelBinding{0, kLevelStride, VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription levelAttributes[6]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16},
            {3, 0, VK_FORMAT_R8G8B8A8_UNORM, 20}, {4, 0, VK_FORMAT_R16G16_SINT, 24}, {5, 0, VK_FORMAT_R16G16_SINT, 28}};

        check(!vertices[family - 1][bones].code.empty(), "family without a shader for this influence count");
        const uint32_t mode = state & 0xffu;
        check(mode >= 1 && mode <= 3 && !(state >> 9), "unknown blend state");
        const VkBlendFactor source = mode == 2 ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_SRC_ALPHA;
        const VkBlendFactor destination = mode == 1 ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
        const VkPipelineColorBlendAttachmentState blend{VK_TRUE, source, destination, VK_BLEND_OP_ADD, source,
            destination, VK_BLEND_OP_ADD,
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                VK_COLOR_COMPONENT_A_BIT};
        const VkFormat color = family == kGlass ? mask : scene;
        PipelineDesc desc;
        desc.vertex = vertices[family - 1][bones];
        desc.pixel = pixels[family - 1];
        desc.layout = layout;
        if (family == kLightmap)
        {
            desc.bindings = {&levelBinding, 1};
            desc.attributes = levelAttributes;
        }
        else
        {
            desc.bindings = model;
            if (bones)
                desc.attributes = skinned;
            else
                desc.attributes = rigid;
        }
        desc.colors = {&color, 1};
        desc.depth = depth;
        desc.depthWrite = (state >> 8) & 1u;
        desc.blend = {&blend, 1};
        desc.cull = cull;
        const VkPipeline built = graphicsPipeline(device, desc);
        pipelines.emplace(key, built);
        return built;
    }
};

Transparent::Transparent(VkPhysicalDevice physical, VkDevice device, float mipBias, VkFormat scene, VkFormat mask, VkFormat depth,
    VkCullModeFlags cull)
    : state_(std::make_unique<State>(device))
{
    State& s = *state_;
    vkGetPhysicalDeviceMemoryProperties(physical, &s.memory);

    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    sampler.mipLodBias = mipBias; // r__tf_mipbias, which R4 gives every main sampler
    logBias("transparent", mipBias);
    require(vkCreateSampler(device, &sampler, nullptr, &s.pointMip), "transparent sampler");
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    require(vkCreateSampler(device, &sampler, nullptr, &s.trilinear), "transparent sampler");

    constexpr VkShaderStageFlags both = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                 fragment = VK_SHADER_STAGE_FRAGMENT_BIT;
    const VkDescriptorSetLayoutBinding bindings[]{
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, both},
        {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT},
        {16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment},
        {17, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment},
        {18, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment},
        {19, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, fragment},
        {48, VK_DESCRIPTOR_TYPE_SAMPLER, 1, fragment},
        {49, VK_DESCRIPTOR_TYPE_SAMPLER, 1, fragment},
        {50, VK_DESCRIPTOR_TYPE_SAMPLER, 1, fragment}};
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = static_cast<uint32_t>(std::size(bindings));
    setInfo.pBindings = bindings;
    require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &s.setLayout), "transparent set layout");
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &s.setLayout;
    require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &s.layout), "transparent pipeline layout");

    s.scene = scene, s.mask = mask, s.depth = depth, s.cull = cull;
}

Transparent::~Transparent() = default;

void Transparent::prepare(const vk_frame::Frame& frame, uint32_t view, const LevelGpu& level, const Textures& images,
    const Textures& levelTextures, std::span<const VkImageView> cubes, VkImageView environment,
    VkExtent2D extent, float hudDepth)
{
    State& s = *state_;
    s.extent = extent;
    s.hudDepth = hudDepth;
    check(view < frame.viewCount, "view out of range");
    const vk_frame::View& v = frame.views[view];
    s.blended = nullptr; // a rejected frame cannot be recorded
    s.draws.clear();
    check(v.blended, "view lacks the blended section");
    const vk_frame::Blended& blended = *v.blended;
    if (blended.transparentCount)
        if (const char* section = gamevk::transparent::missingSection(v))
            throw std::runtime_error(std::string("transparent: draws need the view's ") + section + " section");
    s.draws.assign(blended.transparentCount, {});

    // Validate, and size the two host-visible buffers.
    VkDeviceSize geometryBytes = 0, uniformBytes = 0;
    const auto reserve = [&](VkDeviceSize bytes) {
        const VkDeviceSize at = geometryBytes;
        geometryBytes += (bytes + 3) & ~VkDeviceSize(3);
        return at;
    };
    std::vector<VkDeviceSize> constantsAt(blended.transparentCount);
    for (uint32_t i = 0; i < blended.transparentCount; ++i)
    {
        const vk_frame::TransparentDraw& d = blended.transparent[i];
        State::Draw& out = s.draws[i];
        check(d.family >= 1 && d.family <= kFamilies, "unknown family");
        out.family = d.family;
        if (d.family == kLightmap)
        {
            const vk_frame::LevelDraw& l = d.level;
            check(l.set < 2 && level.buffer(l.set), "level set");
            const vk_level::SetPlan& plan = level.layout(l.set);
            check(l.vb < plan.vertices.size() && l.ib < plan.indices.size(), "level buffer index");
            const vk_level::Range &vb = plan.vertices[l.vb], &ib = plan.indices[l.ib];
            check(l.stride == kLevelStride && vb.stride == kLevelStride && ib.stride == 2, "level stride");
            check(l.baseVertex <= vb.count && l.vertexCount <= vb.count - l.baseVertex && l.firstIndex <= ib.count &&
                      l.indexCount <= ib.count - l.firstIndex,
                "level range");
            out.vertex[0] = out.index = level.buffer(l.set);
            out.offset[0] = vb.offset;
            out.indexOffset = ib.offset;
            out.indexCount = l.indexCount;
            out.firstIndex = l.firstIndex;
            out.baseVertex = static_cast<int32_t>(l.baseVertex);
        }
        else
        {
            const vk_frame::ModelDraw& m = d.model;
            check(m.mesh < frame.meshCount && d.normals < frame.meshCount, "mesh index");
            const vk_frame::Mesh &mesh = frame.meshes[m.mesh], &normals = frame.meshes[d.normals];
            check(mesh.kind == static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel) && mesh.stride == kModelStride &&
                      normals.kind == static_cast<uint32_t>(vk_frame::MeshKind::Normals) &&
                      normals.stride == kNormalStride && normals.vertexCount >= mesh.vertexCount,
                "mesh layout");
            check(m.firstIndex <= mesh.indexCount && m.indexCount <= mesh.indexCount - m.firstIndex, "mesh range");
            check(mesh.influences < 2 && (kInfluences[d.family - 1] >> mesh.influences & 1u), "family and influences");
            out.bones = mesh.influences;
            check(!out.bones || (m.palette && m.boneCount && m.boneCount * 48ull <= kPaletteBytes &&
                                    mesh.maxJoint < m.boneCount),
                "palette");
            out.offset[0] = reserve(VkDeviceSize(mesh.vertexCount) * kModelStride);
            out.offset[1] = reserve(VkDeviceSize(mesh.vertexCount) * kNormalStride);
            out.indexOffset = reserve(VkDeviceSize(mesh.indexCount) * 2);
            out.indexCount = m.indexCount;
            out.firstIndex = m.firstIndex;
        }
        constantsAt[i] = uniformBytes;
        uniformBytes += kConstantsStride + (out.bones ? kPaletteBytes : 0);
    }
    if (s.draws.empty())
    {
        s.blended = &blended;
        return;
    }
    if (geometryBytes)
        s.geometry.ensure(s.memory, geometryBytes,
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    s.uniforms.ensure(s.memory, uniformBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);

    const uint32_t count = blended.transparentCount;
    if (s.pool)
        vkDestroyDescriptorPool(s.device, s.pool, nullptr);
    s.pool = VK_NULL_HANDLE;
    const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, count * 2},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, count * 4}, {VK_DESCRIPTOR_TYPE_SAMPLER, count * 3}};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = count;
    pool.poolSizeCount = 3;
    pool.pPoolSizes = sizes;
    require(vkCreateDescriptorPool(s.device, &pool, nullptr, &s.pool), "transparent descriptor pool");

    for (uint32_t i = 0; i < count; ++i)
    {
        const vk_frame::TransparentDraw& d = blended.transparent[i];
        State::Draw& out = s.draws[i];

        const level_transparent_shader::Constants c =
            gamevk::transparent::constants(v, d, d.family == kLightmap);
        uint8_t* uniform = s.uniforms.mapped + constantsAt[i];
        std::memcpy(uniform, &c, sizeof(c));

        if (d.family != kLightmap)
        {
            const vk_frame::Mesh &mesh = frame.meshes[d.model.mesh], &normals = frame.meshes[d.normals];
            std::memcpy(s.geometry.mapped + out.offset[0], mesh.vertices, size_t(mesh.vertexCount) * kModelStride);
            std::memcpy(s.geometry.mapped + out.offset[1], normals.vertices, size_t(mesh.vertexCount) * kNormalStride);
            std::memcpy(s.geometry.mapped + out.indexOffset, mesh.indices, size_t(mesh.indexCount) * 2);
            out.vertex[0] = out.vertex[1] = out.index = s.geometry.buffer;
            if (out.bones)
            {
                std::memset(uniform + kConstantsStride, 0, kPaletteBytes);
                std::memcpy(uniform + kConstantsStride, d.model.palette, size_t(d.model.boneCount) * 48);
            }
        }

        out.pipeline = s.pipeline(d.family, out.bones, d.state & ~vk_frame::kHudState);
        out.hud = (d.state & vk_frame::kHudState) != 0u;
        check(!out.hud || (extent.width && extent.height), "HUD draw without an extent");
        check(!out.hud || (v.scene && v.scene->handsProjection), "HUD draw without its projection");

        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = s.pool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &s.setLayout;
        require(vkAllocateDescriptorSets(s.device, &allocate, &out.set), "transparent descriptor set");

        // Only what the family's shaders declare is written.
        std::array<VkDescriptorImageInfo, 7> infos{};
        std::array<VkDescriptorBufferInfo, 2> buffers{};
        std::array<VkWriteDescriptorSet, 9> writes{};
        uint32_t writeCount = 0, infoCount = 0, bufferCount = 0;
        const auto next = [&](uint32_t binding, VkDescriptorType type) -> VkWriteDescriptorSet& {
            VkWriteDescriptorSet& w = writes[writeCount++];
            w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = out.set;
            w.dstBinding = binding;
            w.descriptorCount = 1;
            w.descriptorType = type;
            return w;
        };
        const auto uniformAt = [&](uint32_t binding, VkDeviceSize offset, VkDeviceSize range) {
            buffers[bufferCount] = {s.uniforms.buffer, offset, range};
            next(binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER).pBufferInfo = &buffers[bufferCount++];
        };
        const auto image = [&](uint32_t binding, VkImageView imageView) {
            check(imageView != VK_NULL_HANDLE, "missing image view");
            infos[infoCount] = {VK_NULL_HANDLE, imageView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            next(binding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE).pImageInfo = &infos[infoCount++];
        };
        const auto sampler = [&](uint32_t binding, VkSampler value) {
            infos[infoCount] = {value};
            next(binding, VK_DESCRIPTOR_TYPE_SAMPLER).pImageInfo = &infos[infoCount++];
        };
        uniformAt(0, constantsAt[i], sizeof(c));
        if (out.bones)
            uniformAt(1, constantsAt[i] + kConstantsStride, kPaletteBytes);
        if (d.family == kLightmap)
        {
            image(16, levelTextures.view(d.level.image));
            image(17, levelTextures.view(d.hemiImage));
            image(18, levelTextures.view(d.lightImage));
            image(19, environment);
            sampler(48, levelTextures.sampler());
            sampler(49, s.pointMip);
        }
        else
        {
            check(d.image < frame.imageCount, "image index");
            image(16, images.view(d.image));
            if (d.family == 2)
            {
                check(d.cube < frame.cubeCount && d.cube < cubes.size(), "cube index");
                image(19, cubes[d.cube]);
                sampler(49, s.pointMip);
            }
            if (d.family == kGlass)
                sampler(50, s.trilinear);
            else
                sampler(48, images.sampler());
        }
        vkUpdateDescriptorSets(s.device, writeCount, writes.data(), 0, nullptr);
    }
    if (geometryBytes)
        s.geometry.flush();
    s.uniforms.flush();
    s.blended = &blended;
}

void Transparent::draw(VkCommandBuffer command, const vk_frame::PassItem& item) const
{
    const State& s = *state_;
    check(item.kind == static_cast<uint32_t>(vk_frame::ItemKind::Transparent) && item.index < s.draws.size(),
        "item out of range");
    const State::Draw& d = s.draws[item.index];
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, d.pipeline);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &d.set, 0, nullptr);
    vkCmdBindVertexBuffers(command, 0, d.family == kLightmap ? 1 : 2, d.vertex, d.offset);
    vkCmdBindIndexBuffer(command, d.index, d.indexOffset, VK_INDEX_TYPE_UINT16);
    if (d.hud)
    {
        const float height = static_cast<float>(s.extent.height);
        const VkViewport range{0.f, height, static_cast<float>(s.extent.width), -height, 0.f, s.hudDepth};
        vkCmdSetViewport(command, 0, 1, &range);
    }
    vkCmdDrawIndexed(command, d.indexCount, 1, d.firstIndex, d.baseVertex, 0);
    if (d.hud)
        setViewport(command, s.extent);
}

void Transparent::record(VkCommandBuffer command, Stage stage,
    const std::function<void(const vk_frame::PassItem&)>& other) const
{
    const State& s = *state_;
    check(s.blended, "record before prepare");
    const vk_frame::PassList& list = stage == Stage::Scene ? s.blended->sorted : s.blended->distort;
    for (uint32_t i = 0; i < list.count; ++i)
    {
        const vk_frame::PassItem& item = list.items[i];
        if (item.kind != static_cast<uint32_t>(vk_frame::ItemKind::Transparent))
        {
            check(static_cast<bool>(other), "unhandled particle item");
            other(item);
            continue;
        }
        check(item.index < s.draws.size() && (s.draws[item.index].family == kGlass) == (stage == Stage::Mask),
            "family in the wrong list");
        draw(command, item);
    }
}
}
