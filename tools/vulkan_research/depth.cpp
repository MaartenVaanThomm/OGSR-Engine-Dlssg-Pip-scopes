// Standalone Vulkan 1.3 depth/stencil R4 probe. Run in sweep.py's 2018 directory.
// Binding numbers and offsets below describe the pinned, unmodified SKIN_0 modules only.
#include <vulkan/vulkan.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

using namespace vk;
constexpr unsigned N = 32;
constexpr DeviceSize bytes = N * N * sizeof(float);
std::atomic<unsigned> errors{0};

static VKAPI_ATTR VkBool32 VKAPI_CALL report(VkDebugUtilsMessageSeverityFlagBitsEXT level,
    VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void*)
{
    if (level & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
        ++errors;
    std::fprintf(stderr, "%s\n", data->pMessage);
    return VK_FALSE;
}

static UniqueShaderModule load(Device device, const char* file)
{
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    auto n = static_cast<std::streamoff>(in.tellg());
    if (n <= 0 || n % 4)
        throw std::runtime_error(file);
    std::vector<uint32_t> words(size_t(n) / 4);
    if (!in.seekg(0).read(reinterpret_cast<char*>(words.data()), n))
        throw std::runtime_error(file);
    return device.createShaderModuleUnique(ShaderModuleCreateInfo({}, words));
}

// Report capability bits only. No handle is opened, imported or exported.
static void interop(PhysicalDevice gpu)
{
    using H = ExternalMemoryHandleTypeFlagBits;
    using U = ImageUsageFlagBits;
    for (auto handle : {H::eD3D11Texture, H::eD3D12Resource, H::eOpaqueWin32})
    {
        for (auto fmt : {Format::eR8G8B8A8Unorm, Format::eR32Sfloat, Format::eR16G16Sfloat})
        {
            PhysicalDeviceExternalImageFormatInfo ext(handle);
            PhysicalDeviceImageFormatInfo2 query(fmt, ImageType::e2D, ImageTiling::eOptimal,
                U::eSampled | U::eColorAttachment | U::eTransferSrc | U::eTransferDst);
            query.pNext = &ext;
            ExternalImageFormatProperties external;
            ImageFormatProperties2 response;
            response.pNext = &external;
            auto rc = gpu.getImageFormatProperties2(&query, &response);
            const auto& m = external.externalMemoryProperties;
            std::printf("  %s %s: %s %s, compatible %s\n", to_string(handle).c_str(), to_string(fmt).c_str(),
                to_string(rc).c_str(), to_string(m.externalMemoryFeatures).c_str(), to_string(m.compatibleHandleTypes).c_str());
        }
    }
    SemaphoreTypeCreateInfo timeline(SemaphoreType::eTimeline);
    PhysicalDeviceExternalSemaphoreInfo query(ExternalSemaphoreHandleTypeFlagBits::eD3D12Fence);
    query.pNext = &timeline;
    auto fence = gpu.getExternalSemaphoreProperties(query);
    std::printf("  D3D12 fence timeline: %s\n", to_string(fence.externalSemaphoreFeatures).c_str());
}

static bool test(PhysicalDevice gpu)
{
    auto props = gpu.getProperties();
    std::printf("%s (driver 0x%x)\n", props.deviceName.data(), props.driverVersion);
    interop(gpu);
    auto caps = gpu.getFeatures2<PhysicalDeviceFeatures2, PhysicalDeviceVulkan13Features>();
    auto families = gpu.getQueueFamilyProperties();
    uint32_t family = 0;
    while (family < families.size() && !(families[family].queueFlags & QueueFlagBits::eGraphics))
        ++family;
    if (family == families.size() || props.apiVersion < VK_API_VERSION_1_3 ||
        !caps.get<PhysicalDeviceFeatures2>().features.geometryShader ||
        !caps.get<PhysicalDeviceVulkan13Features>().dynamicRendering)
        throw std::runtime_error("Need graphics, Vulkan 1.3, geometry shaders and dynamic rendering");

    float priority = 1;
    DeviceQueueCreateInfo qinfo({}, family, 1, &priority);
    PhysicalDeviceFeatures features;
    features.geometryShader = true;
    PhysicalDeviceVulkan13Features f13;
    f13.dynamicRendering = true;
    DeviceCreateInfo info({}, qinfo);
    info.pEnabledFeatures = &features;
    info.pNext = &f13;
    auto d = gpu.createDeviceUnique(info);
    auto queue = d->getQueue(family, 0);
    auto allocate = [&](MemoryRequirements req, MemoryPropertyFlags flags) {
        auto mem = gpu.getMemoryProperties();
        for (uint32_t i = 0; i < mem.memoryTypeCount; ++i)
            if ((req.memoryTypeBits & (1u << i)) && (mem.memoryTypes[i].propertyFlags & flags) == flags)
                return d->allocateMemoryUnique({req.size, i});
        throw std::runtime_error("No suitable memory type");
    };

    // Unified host buffer. Keep data separate from resource objects and serialize cases.
    DeviceSize stride = std::max<DeviceSize>(bytes, props.limits.minUniformBufferOffsetAlignment);
    UniqueDeviceMemory host;
    auto buf = d->createBufferUnique({{}, 7 * stride, BufferUsageFlagBits::eVertexBuffer |
        BufferUsageFlagBits::eUniformBuffer | BufferUsageFlagBits::eTransferSrc | BufferUsageFlagBits::eTransferDst});
    host = allocate(d->getBufferMemoryRequirements(*buf),
        MemoryPropertyFlagBits::eHostVisible | MemoryPropertyFlagBits::eHostCoherent);
    d->bindBufferMemory(*buf, *host, 0);
    constexpr auto color = ImageAspectFlagBits::eColor;
    constexpr auto depth = ImageAspectFlagBits::eDepth;
    constexpr auto stencil = ImageAspectFlagBits::eStencil;
    constexpr auto both = depth | stencil;
    constexpr auto d32 = Format::eD32SfloatS8Uint;
    constexpr Extent3D extent(N, N, 1);
    struct Target { UniqueDeviceMemory memory; UniqueImage image; UniqueImageView view; };
    auto target = [&](Format fmt, ImageUsageFlags usage, ImageAspectFlags aspect) {
        Target t;
        t.image = d->createImageUnique({{}, ImageType::e2D, fmt, extent, 1, 1,
            SampleCountFlagBits::e1, ImageTiling::eOptimal, usage});
        t.memory = allocate(d->getImageMemoryRequirements(*t.image), MemoryPropertyFlagBits::eDeviceLocal);
        d->bindImageMemory(*t.image, *t.memory, 0);
        t.view = d->createImageViewUnique({{}, *t.image, ImageViewType::e2D, fmt, {}, {aspect, 0, 1, 0, 1}});
        return t;
    };
    auto src = target(Format::eR32Sfloat, ImageUsageFlagBits::eTransferDst | ImageUsageFlagBits::eSampled, color);
    auto dst = target(d32, ImageUsageFlagBits::eDepthStencilAttachment | ImageUsageFlagBits::eTransferSrc, both);

    using ST = ShaderStageFlagBits;
    constexpr auto ubo = DescriptorType::eUniformBuffer;
    constexpr auto image = DescriptorType::eSampledImage;
    std::array<DescriptorSetLayoutBinding, 4> bindings{{
        {0, ubo, 1, ST::eVertex}, {772, ubo, 1, ST::eGeometry},
        {1028, ubo, 1, ST::eFragment}, {1116, image, 1, ST::eFragment}}};
    auto setLayout = d->createDescriptorSetLayoutUnique({{}, bindings});
    auto layout = d->createPipelineLayoutUnique({{}, *setLayout});
    std::array<DescriptorPoolSize, 2> sizes{{{ubo, 3}, {image, 1}}};
    auto pool = d->createDescriptorPoolUnique({{}, 1, sizes});
    auto set = d->allocateDescriptorSets({*pool, *setLayout}).front();
    for (unsigned i = 0; i < 3; ++i)
    {
        DescriptorBufferInfo bufferInfo(*buf, i * stride, 512);
        WriteDescriptorSet write(set, bindings[i].binding, 0, 1, ubo, nullptr, &bufferInfo);
        d->updateDescriptorSets(write, {});
    }
    using L = ImageLayout;
    DescriptorImageInfo sampled({}, *src.view, L::eShaderReadOnlyOptimal);
    WriteDescriptorSet write(set, 1116, 0, 1, image, &sampled);
    d->updateDescriptorSets(write, {});

    auto vs = load(*d, "3dss_base.vs.spv");
    auto gs = load(*d, "3dss_base.gs.spv");
    auto ps = load(*d, "3dss_zwrite.ps.spv");
    std::array<PipelineShaderStageCreateInfo, 3> stages{{
        {{}, ST::eVertex, *vs, "main"}, {{}, ST::eGeometry, *gs, "main"}, {{}, ST::eFragment, *ps, "main"}}};
    struct Vertex { float pos[4], normal[3], uv[2]; };
    VertexInputBindingDescription vb(0, sizeof(Vertex));
    std::array<VertexInputAttributeDescription, 3> attrs{{
        {0, 0, Format::eR32G32B32A32Sfloat, 0}, {1, 0, Format::eR32G32B32Sfloat, 16},
        {4, 0, Format::eR32G32Sfloat, 28}}};
    PipelineVertexInputStateCreateInfo vi({}, vb, attrs);
    PipelineInputAssemblyStateCreateInfo ia({}, PrimitiveTopology::eTriangleList);
    Viewport viewport(0, N, N, -float(N), 0, 1);
    Rect2D rect({0, 0}, {N, N});
    PipelineViewportStateCreateInfo vp({}, viewport, rect);
    PipelineRasterizationStateCreateInfo rs;
    rs.lineWidth = 1;
    PipelineMultisampleStateCreateInfo ms;
    PipelineDepthStencilStateCreateInfo ds({}, true, true, CompareOp::eAlways);
    ds.stencilTestEnable = true;
    ds.front = ds.back = StencilOpState(StencilOp::eZero, StencilOp::eZero, StencilOp::eZero,
                                        CompareOp::eEqual, 2, 2, 2);
    PipelineColorBlendStateCreateInfo blend;
    PipelineRenderingCreateInfo dynamic;
    dynamic.depthAttachmentFormat = dynamic.stencilAttachmentFormat = d32;
    GraphicsPipelineCreateInfo p({}, stages, &vi, &ia, nullptr, &vp, &rs, &ms, &ds, &blend, nullptr, *layout);
    p.pNext = &dynamic;
    auto pipeline = d->createGraphicsPipelineUnique({}, p).value;
    auto commands = d->createCommandPoolUnique({CommandPoolCreateFlagBits::eResetCommandBuffer, family});
    auto cmd = d->allocateCommandBuffers({*commands, CommandBufferLevel::ePrimary, 1}).front();
    auto data = static_cast<char*>(d->mapMemory(*host, 0, stride * 7));
    std::memset(data, 0, size_t(stride * 7));
    auto matrix = reinterpret_cast<float*>(data);
    for (unsigned i = 0; i < 4; ++i)
        matrix[5 * i] = 1; // m_WVP
    auto pattern = reinterpret_cast<float*>(data + 4 * stride);
    auto result = reinterpret_cast<float*>(data + 5 * stride);
    for (unsigned i = 0; i < N * N; ++i)
        pattern[i] = float(i + 1) / (2 * N * N);

    enum Case { full, shifted, gsReject, psReject, enlarged, masked };
    bool pass = true;
    for (Case c : {full, shifted, gsReject, psReject, enlarged, masked})
    {
        auto vertices = reinterpret_cast<Vertex*>(data + 3 * stride);
        for (int corner : {0, 1, 2, 1, 3, 2})
        {
            float u = float(corner & 1), v = float(corner >> 1);
            *vertices++ = {{2 * u - 1, 1 - 2 * v, 0.75f, 1}, {1, 0.5f, 0.5f},
                           {u + (c == full || c == enlarged || c == masked ? 0.f : 2.f), v}};
        }
        // s3ds_pip_params is at different byte offsets in the two stage-local globals.
        for (int stage : {1, 2})
        {
            auto params = reinterpret_cast<float*>(data + stage * stride + (stage == 1 ? 144 : 0));
            params[0] = (stage == 1 ? c == gsReject : c == psReject) ? 1.f : 0.f;
            params[1] = c == enlarged ? 1.f : 0.f;
            params[3] = c == enlarged ? 1.2f : 1.f;
        }

        cmd.reset();
        cmd.begin(CommandBufferBeginInfo{});
        using A = AccessFlagBits;
        using S = PipelineStageFlagBits;
        auto barrier = [&](Image im, ImageAspectFlags aspect, L from, L to,
                           AccessFlags before, AccessFlags after, PipelineStageFlags start, PipelineStageFlags end) {
            ImageMemoryBarrier b(before, after, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
                                 im, {aspect, 0, 1, 0, 1});
            cmd.pipelineBarrier(start, end, {}, {}, {}, b);
        };
        barrier(*src.image, color, L::eUndefined, L::eTransferDstOptimal, {}, A::eTransferWrite,
                S::eTopOfPipe, S::eTransfer);
        BufferImageCopy upload(4 * stride, 0, 0, {color, 0, 0, 1}, {}, extent);
        cmd.copyBufferToImage(*buf, *src.image, L::eTransferDstOptimal, upload);
        barrier(*src.image, color, L::eTransferDstOptimal, L::eShaderReadOnlyOptimal,
                A::eTransferWrite, A::eShaderRead, S::eTransfer, S::eFragmentShader);
        auto tests = S::eEarlyFragmentTests | S::eLateFragmentTests;
        barrier(*dst.image, both, L::eUndefined, L::eDepthStencilAttachmentOptimal, {},
                A::eDepthStencilAttachmentWrite | A::eDepthStencilAttachmentRead, S::eTopOfPipe, tests);
        RenderingAttachmentInfo attachment(*dst.view, L::eDepthStencilAttachmentOptimal);
        attachment.loadOp = AttachmentLoadOp::eClear;
        attachment.storeOp = AttachmentStoreOp::eStore;
        attachment.clearValue = ClearDepthStencilValue(1, c == masked ? 0u : 2u);
        RenderingInfo draw({}, rect, 1);
        draw.pDepthAttachment = draw.pStencilAttachment = &attachment;
        cmd.beginRendering(draw);
        cmd.bindPipeline(PipelineBindPoint::eGraphics, *pipeline);
        cmd.bindDescriptorSets(PipelineBindPoint::eGraphics, *layout, 0, set, {});
        DeviceSize offset = 3 * stride;
        cmd.bindVertexBuffers(0, *buf, offset);
        cmd.draw(6, 1, 0, 0);
        cmd.endRendering();
        barrier(*dst.image, both, L::eDepthStencilAttachmentOptimal, L::eTransferSrcOptimal,
                A::eDepthStencilAttachmentWrite, A::eTransferRead, tests, S::eTransfer);
        BufferImageCopy download(5 * stride, 0, 0, {depth, 0, 0, 1}, {}, extent);
        cmd.copyImageToBuffer(*dst.image, L::eTransferSrcOptimal, *buf, download);
        BufferImageCopy maskCopy(6 * stride, 0, 0, {stencil, 0, 0, 1}, {}, extent);
        cmd.copyImageToBuffer(*dst.image, L::eTransferSrcOptimal, *buf, maskCopy);
        MemoryBarrier readable(A::eTransferWrite, A::eHostRead);
        cmd.pipelineBarrier(S::eTransfer, S::eHost, {}, readable, {}, {});
        cmd.end();
        SubmitInfo submit;
        submit.setCommandBuffers(cmd);
        queue.submit(submit);
        queue.waitIdle();

        unsigned written = 0, mismatches = 0, stencilErrors = 0;
        for (unsigned i = 0; i < N * N; ++i)
        {
            double x = ((i % N) + 0.5) / N - 0.5, y = ((i / N) + 0.5) / N - 0.5;
            constexpr double radius = 1.2 * 1.02 * 0.5;
            bool inside = c == full || c == shifted || (c == enlarged && x*x + y*y <= radius*radius);
            written += result[i] != 1.f;
            mismatches += result[i] != (inside ? pattern[i] : 1.f);
            stencilErrors += data[6 * stride + i] != (inside || c == masked ? 0 : 2);
        }
        std::printf("  case %d: %u written, %u depth and %u stencil mismatches\n",
                    int(c), written, mismatches, stencilErrors);
        pass &= mismatches == 0 && stencilErrors == 0;
    }
    d->unmapMemory(*host);
    return pass;
}

int main() try
{
    ApplicationInfo app("R4 depth probe", 1, nullptr, 0, VK_API_VERSION_1_3);
    const char* layer = "VK_LAYER_KHRONOS_validation";
    const char* ext = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    auto instance = createInstanceUnique({{}, &app, 1, &layer, 1, &ext});
    auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        instance->getProcAddr("vkCreateDebugUtilsMessengerEXT"));
    auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
        instance->getProcAddr("vkDestroyDebugUtilsMessengerEXT"));
    VkDebugUtilsMessengerCreateInfoEXT ci{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    ci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    ci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    ci.pfnUserCallback = report;
    VkDebugUtilsMessengerEXT messenger{};
    if (!create || !destroy || create(*instance, &ci, nullptr, &messenger) != VK_SUCCESS)
        throw std::runtime_error("Cannot enable diagnostics");
    auto devices = instance->enumeratePhysicalDevices();
    bool pass = !devices.empty();
    for (auto gpu : devices)
    {
        try { pass &= test(gpu); }
        catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); pass = false; }
    }
    destroy(*instance, messenger, nullptr);
    std::printf("Validation errors: %u\n", errors.load());
    return pass && !errors ? 0 : 1;
}
catch (const std::exception& e)
{
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
