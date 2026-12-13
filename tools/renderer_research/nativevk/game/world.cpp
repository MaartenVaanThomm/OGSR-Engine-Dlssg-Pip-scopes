// GPT-6.3 Astra (Codex). Native indexed level diagnostic. One graphics queue.
// Test label hook (OGSR_VK_TEST_LABEL) by glm-5.3-flash (Z.ai, T3 Code sub-agent), 13 December 2026.
#include "world.h"
#include "ui.h"
#include "buffers.h"
#include "game_world_spv.h"
#include "level_view.h"
#if defined(OGSR_VK_TEST_LABEL)
#include "test_label.h"
#endif
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat idFormat = VK_FORMAT_R32_UINT;
constexpr VkFormat colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat depthFormat = VK_FORMAT_D32_SFLOAT;
struct Constants { float vp[16]; uint32_t visual, material; };
static_assert(sizeof(Constants) == 72 && sizeof(level_view::Draw) == 40);

void check(bool valid, const char* message)
{
    if (!valid) throw std::runtime_error(message);
}

struct Target
{
    VkDevice device{};
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    VkImageAspectFlags aspect{};
    VkImageLayout layout{};

    ~Target()
    {
        if (view) vkDestroyImageView(device, view, nullptr);
        if (image) vkDestroyImage(device, image, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }

    void create(VkDevice dev, const VkPhysicalDeviceMemoryProperties& properties, VkExtent2D extent, VkFormat format)
    {
        device = dev;
        const bool depth = format == depthFormat;
        aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
        layout = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = format;
        ci.extent = {extent.width, extent.height, 1};
        ci.mipLevels = ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
            (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        require(vkCreateImage(device, &ci, nullptr, &image), "create world target");
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(device, image, &req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = memoryType(properties, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &alloc, nullptr, &memory), "allocate world target");
        require(vkBindImageMemory(device, image, memory, 0), "bind world target");
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = format;
        vi.subresourceRange = {aspect, 0, 1, 0, 1};
        require(vkCreateImageView(device, &vi, nullptr, &view), "create world view");
    }

    void transition(VkCommandBuffer cmd, bool readback) const
    {
        const bool depth = aspect == VK_IMAGE_ASPECT_DEPTH_BIT;
        const auto stages = depth ? VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT
                                  : VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        const auto write = depth ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = readback ? stages : VK_PIPELINE_STAGE_2_NONE;
        b.srcAccessMask = readback ? write : VK_ACCESS_2_NONE;
        b.dstStageMask = readback ? VK_PIPELINE_STAGE_2_COPY_BIT : stages;
        b.dstAccessMask = readback ? VK_ACCESS_2_TRANSFER_READ_BIT : write | (depth ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT : 0);
        b.oldLayout = readback ? layout : VK_IMAGE_LAYOUT_UNDEFINED;
        b.newLayout = readback ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : layout;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {aspect, 0, 1, 0, 1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &dependency);
    }
};

struct Slot
{
    explicit Slot(VkDevice device) : readback(device) {}
    VkExtent2D extent{};
    Target targets[3];
    MappedBuffer readback;
    std::string issued;
};

struct Shader
{
    VkDevice device;
    VkShaderModule module{};
    ~Shader() { if (module) vkDestroyShaderModule(device, module, nullptr); }
    template<size_t N>
    VkPipelineShaderStageCreateInfo stage(VkShaderStageFlagBits type, const uint32_t (&words)[N])
    {
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = sizeof(words);
        ci.pCode = words;
        require(vkCreateShaderModule(device, &ci, nullptr, &module), "create world shader");
        VkPipelineShaderStageCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        info.stage = type;
        info.module = module;
        info.pName = "main";
        return info;
    }
};

void writeNew(const std::filesystem::path& path, const void* data, size_t bytes)
{
    FILE* file = nullptr;
    check(_wfopen_s(&file, path.c_str(), L"wbx") == 0 && file, "cannot create new world capture");
    const auto written = std::fwrite(data, 1, bytes, file);
    check(std::fclose(file) == 0 && written == bytes, "incomplete world capture");
}
}

struct World::State
{
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    vk_game::Log log;
    uint32_t generation;
    VkPipelineLayout layout{};
    std::map<std::pair<VkFormat, uint32_t>, VkPipeline> pipelines;
    std::array<std::unique_ptr<Slot>, Ui::slotCount> slots;
    struct Range { VkDeviceSize offset; uint32_t count, stride; };
    std::vector<Range> vertices, indices;
    MappedBuffer upload;
    VkBuffer geometry{};
    VkDeviceMemory allocation{};
    bool transferPending = true;
    uint32_t transferSlot = UINT32_MAX;
    std::filesystem::path captureRoot, capture;

    State(VkDevice dev, vk_game::Log callback, uint32_t id)
        : device(dev), log(callback), generation(id), upload(dev) {}

    ~State()
    {
        for (auto& pair : pipelines)
            if (pair.second) vkDestroyPipeline(device, pair.second, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (geometry) vkDestroyBuffer(device, geometry, nullptr);
        if (allocation) vkFreeMemory(device, allocation, nullptr);
    }

    void create(VkPhysicalDevice physical, const vk_game::WorldBuffers& src)
    {
        check(generation && src.vertices && src.indices && src.vbCount && src.ibCount, "invalid world sources");
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        wchar_t path[32768];
        const DWORD length = GetEnvironmentVariableW(L"OGSR_VK_WORLD_CAPTURE", path, static_cast<DWORD>(std::size(path)));
        check(length < std::size(path), "world capture path too long");
        if (length)
        {
            captureRoot = path;
            const auto& captureDir = captureRoot;
            check(captureDir.is_absolute() && std::filesystem::is_directory(captureDir) && std::filesystem::is_empty(captureDir),
                "world capture requires an empty absolute directory");
        }
        VkDeviceSize bytes = 0;
        auto append = [&](auto& ranges, const void* data, uint32_t count, uint32_t stride) {
            const uint64_t size = uint64_t(count) * stride;
            check(data && size && size <= UINT32_MAX && bytes + size <= UINT32_MAX - 3, "invalid world buffer size");
            ranges.push_back({bytes, count, stride});
            bytes = (bytes + size + 3) & ~VkDeviceSize(3);
        };
        for (uint32_t i = 0; i < src.vbCount; ++i)
            append(vertices, src.vertices[i].data, src.vertices[i].count, src.vertices[i].stride);
        for (uint32_t i = 0; i < src.ibCount; ++i)
            append(indices, src.indices[i].data, src.indices[i].count, 2);
        upload.ensure(memory, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        for (size_t i = 0; i < vertices.size(); ++i)
            std::memcpy(upload.mapped + vertices[i].offset, src.vertices[i].data, size_t(vertices[i].count) * vertices[i].stride);
        for (size_t i = 0; i < indices.size(); ++i)
            std::memcpy(upload.mapped + indices[i].offset, src.indices[i].data, size_t(indices[i].count) * 2);
        upload.flush();
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = bytes;
        info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        require(vkCreateBuffer(device, &info, nullptr, &geometry), "create geometry");
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device, geometry, &req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = memoryType(memory, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &alloc, nullptr, &allocation), "allocate geometry");
        require(vkBindBufferMemory(device, geometry, allocation, 0), "bind geometry");
        VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Constants)};
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.pushConstantRangeCount = 1;
        li.pPushConstantRanges = &pc;
        require(vkCreatePipelineLayout(device, &li, nullptr, &layout), "create world layout");
        if (log) log("R5VK world staged generation=%u vbs=%u ibs=%u bytes=%llu", generation, src.vbCount, src.ibCount, bytes);
    }

    VkPipeline pipeline(VkFormat display, uint32_t stride)
    {
        auto& handle = pipelines[{display, stride}];
        if (handle) return handle;
        Shader vertex{device}, fragment{device};
        VkPipelineShaderStageCreateInfo stages[] = {
            vertex.stage(VK_SHADER_STAGE_VERTEX_BIT, world_spv::vertex),
            fragment.stage(VK_SHADER_STAGE_FRAGMENT_BIT, world_spv::fragment)};
        const VkVertexInputBindingDescription binding{0, stride, VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attr{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = vi.vertexAttributeDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.pVertexAttributeDescriptions = &attr;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState blends[3]{};
        for (auto& blend : blends) blend.colorWriteMask = 15;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 3;
        cb.pAttachments = blends;
        const VkDynamicState states[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = states;
        const VkFormat formats[]{idFormat, colorFormat, display};
        VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        ri.colorAttachmentCount = 3;
        ri.pColorAttachmentFormats = formats;
        ri.depthAttachmentFormat = depthFormat;
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri};
        ci.stageCount = 2;
        ci.pStages = stages;
        ci.pVertexInputState = &vi;
        ci.pInputAssemblyState = &ia;
        ci.pViewportState = &viewport;
        ci.pRasterizationState = &rs;
        ci.pMultisampleState = &ms;
        ci.pDepthStencilState = &ds;
        ci.pColorBlendState = &cb;
        ci.pDynamicState = &dyn;
        ci.layout = layout;
        require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &handle), "create world pipeline");
        return handle;
    }

    void transfer(const vkwsi::Frame& frame)
    {
        if (!transferPending)
        {
            if (frame.slot == transferSlot) upload.clear(); // presenter waited for the upload slot fence
            return;
        }
        const auto& last = indices.back();
        VkBufferCopy copy{0, 0, (last.offset + VkDeviceSize(last.count) * 2 + 3) & ~VkDeviceSize(3)};
        vkCmdCopyBuffer(frame.cmd, upload.buffer, geometry, 1, &copy);
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
        b.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &b;
        vkCmdPipelineBarrier2(frame.cmd, &dep);
        transferPending = false;
        transferSlot = frame.slot;
    }

    Slot& prepare(const vkwsi::Frame& frame)
    {
        auto& slot = slots.at(frame.slot);
        if (!slot || slot->extent.width != frame.extent.width || slot->extent.height != frame.extent.height)
        {
            slot = std::make_unique<Slot>(device);
            slot->extent = frame.extent;
            slot->targets[0].create(device, memory, frame.extent, idFormat);
            slot->targets[1].create(device, memory, frame.extent, colorFormat);
            slot->targets[2].create(device, memory, frame.extent, depthFormat);
        }
        slot->issued.clear();
        if (!capture.empty())
            slot->readback.ensure(memory, VkDeviceSize(frame.extent.width) * frame.extent.height * 12,
                VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        for (auto& t : slot->targets) t.transition(frame.cmd, false);
        return *slot;
    }

    static void copyPlanes(const vkwsi::Frame& frame, Slot& slot)
    {
        const VkDeviceSize size = VkDeviceSize(frame.extent.width) * frame.extent.height * 4;
        for (uint32_t i = 0; i < 3; ++i)
        {
            auto& target = slot.targets[i];
            target.transition(frame.cmd, true);
            VkBufferImageCopy copy{};
            copy.bufferOffset = size * i;
            copy.imageSubresource = {target.aspect, 0, 0, 1};
            copy.imageExtent = {frame.extent.width, frame.extent.height, 1};
            vkCmdCopyImageToBuffer(frame.cmd, target.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, slot.readback.buffer, 1, &copy);
        }
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(frame.cmd, &dep);
    }
};

World::World(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, const vk_game::WorldBuffers& sources)
    : state_(std::make_unique<State>(device, log, sources.generation))
{
    state_->create(physical, sources);
}
World::~World() = default;
uint32_t World::generation() const { return state_->generation; }

void World::record(const vkwsi::Frame& frame, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay)
{
    auto& s = *state_;
    check(vp && (draws || !count), "invalid world view");
    // -2 is the fixed camera, -1 disables readback, otherwise use the replay play index.
    if (!s.captureRoot.empty() && capturePlay != -1)
    {
        s.capture = s.captureRoot;
        if (capturePlay >= 0)
        {
            s.capture /= L"f" + std::to_wstring(capturePlay);
            check(std::filesystem::create_directory(s.capture), "duplicate world sample");
        }
    }
    Constants pc{};
    std::memcpy(pc.vp, vp, sizeof(pc.vp));
    for (float v : pc.vp) check(std::isfinite(v), "invalid camera");
    s.transfer(frame);
    auto& slot = s.prepare(frame);
    const auto cmd = frame.cmd;
    auto attachment = [](VkImageView view, VkImageLayout layout) {
        VkRenderingAttachmentInfo info{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        info.imageView = view;
        info.imageLayout = layout;
        info.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        info.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        return info;
    };
    VkRenderingAttachmentInfo colors[]{attachment(slot.targets[0].view, slot.targets[0].layout),
        attachment(slot.targets[1].view, slot.targets[1].layout), attachment(frame.view, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)};
    colors[2].clearValue.color = {{0.04f, 0.06f, 0.09f, 1.0f}};
    auto depth = attachment(slot.targets[2].view, slot.targets[2].layout);
    depth.clearValue.depthStencil = {1.f, 0};
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea.extent = frame.extent;
    ri.layerCount = 1;
    ri.colorAttachmentCount = 3;
    ri.pColorAttachments = colors;
    ri.pDepthAttachment = &depth;
    vkCmdBeginRendering(cmd, &ri);
    const float h = static_cast<float>(frame.extent.height);
    const VkViewport vpRect{0.f, h, static_cast<float>(frame.extent.width), -h, 0.f, 1.f};
    vkCmdSetViewport(cmd, 0, 1, &vpRect);
    vkCmdSetScissor(cmd, 0, 1, &ri.renderArea);
    uint64_t triangles = 0;
    uint32_t stride = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto& d = draws[i];
        const auto& vb = s.vertices.at(d.vb);
        const auto& ib = s.indices.at(d.ib);
        check(d.ordinal == i && d.visual != UINT32_MAX && d.material < 0x1000000 && d.stride == vb.stride && d.stride >= 12 &&
            d.baseVertex <= INT32_MAX && d.vertexCount && d.indexCount && d.indexCount % 3 == 0 &&
            uint64_t(d.baseVertex) + d.vertexCount <= vb.count && uint64_t(d.firstIndex) + d.indexCount <= ib.count,
            "invalid world draw");
        if (stride != d.stride)
        {
            stride = d.stride;
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline(frame.format, stride));
        }
        vkCmdBindVertexBuffers(cmd, 0, 1, &s.geometry, &vb.offset);
        vkCmdBindIndexBuffer(cmd, s.geometry, ib.offset, VK_INDEX_TYPE_UINT16);
        pc.visual = d.visual;
        pc.material = d.material;
        vkCmdPushConstants(cmd, s.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
        vkCmdDrawIndexed(cmd, d.indexCount, 1, d.firstIndex, static_cast<int32_t>(d.baseVertex), 0);
        triangles += d.indexCount / 3;
        if (!s.capture.empty())
        {
            char line[160];
            const int len = std::snprintf(line, sizeof(line), "%u %u %u %u %u %u %u %u %u %u\n",
                d.ordinal, d.visual, d.material, d.vb, d.ib, d.stride, d.baseVertex, d.vertexCount, d.firstIndex, d.indexCount);
            check(len > 0 && size_t(len) < sizeof(line), "invalid world receipt");
            slot.issued.append(line, len);
        }
    }
    vkCmdEndRendering(cmd);
    if (!s.capture.empty()) State::copyPlanes(frame, slot);
#if defined(OGSR_VK_TEST_LABEL)
    testlabel::record(cmd, frame.image, frame.view, frame.extent);
#endif
    if (s.log) s.log("R5VK world recorded generation=%u extent=%ux%u draws=%u triangles=%llu slot=%u serial=%llu",
        s.generation, frame.extent.width, frame.extent.height, count, triangles, frame.slot, frame.serial);
}

void World::submitted(const vkwsi::Frame& frame)
{
    auto& s = *state_;
    if (s.capture.empty()) return;
    // Explicit diagnostic readback only. Gameplay never waits here.
    require(vkDeviceWaitIdle(s.device), "complete world readback");
    auto& slot = *s.slots.at(frame.slot);
    slot.readback.invalidate();
    const size_t size = size_t(frame.extent.width) * frame.extent.height * 4;
    writeNew(s.capture / "main.id.raw", slot.readback.mapped, size);
    writeNew(s.capture / "main.color.raw", slot.readback.mapped + size, size);
    writeNew(s.capture / "main.depth.raw", slot.readback.mapped + size * 2, size);
    writeNew(s.capture / "main.issued", slot.issued.data(), slot.issued.size());
    s.capture.clear();
}
}
