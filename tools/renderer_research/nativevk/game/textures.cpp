// Author: Amazon Ergo 1.0 (Bedrock US), approved Ergo worker A2.
// Cube support: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "textures.h"

#include "buffers.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace gamevk
{
namespace
{

using Clock = std::chrono::steady_clock;

double since(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

struct FormatInfo
{
    VkFormat format;
    uint32_t blockBytes;
    uint32_t blockWidth;
    uint32_t blockHeight;
    bool compressed;
    bool requiresBC;
};

void check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

FormatInfo describeFormat(level_texture::Format format)
{
    using level_texture::Format;
    switch (format)
    {
    case Format::BC1:
        return {VK_FORMAT_BC1_RGBA_UNORM_BLOCK, 8, 4, 4, true, true};
    case Format::BC1_SRGB:
        return {VK_FORMAT_BC1_RGBA_SRGB_BLOCK, 8, 4, 4, true, true};
    case Format::BC2:
        return {VK_FORMAT_BC2_UNORM_BLOCK, 16, 4, 4, true, true};
    case Format::BC2_SRGB:
        return {VK_FORMAT_BC2_SRGB_BLOCK, 16, 4, 4, true, true};
    case Format::BC3:
        return {VK_FORMAT_BC3_UNORM_BLOCK, 16, 4, 4, true, true};
    case Format::BC3_SRGB:
        return {VK_FORMAT_BC3_SRGB_BLOCK, 16, 4, 4, true, true};
    case Format::RGBA8:
        return {VK_FORMAT_R8G8B8A8_UNORM, 4, 1, 1, false, false};
    case Format::RGBA8_SRGB:
        return {VK_FORMAT_R8G8B8A8_SRGB, 4, 1, 1, false, false};
    case Format::BGRA8:
        return {VK_FORMAT_B8G8R8A8_UNORM, 4, 1, 1, false, false};
    case Format::BGRA8_SRGB:
        return {VK_FORMAT_B8G8R8A8_SRGB, 4, 1, 1, false, false};
    // No B8G8R8X8 in Vulkan: a B8G8R8A8 image whose view reads alpha as one.
    case Format::BGRX8:
        return {VK_FORMAT_B8G8R8A8_UNORM, 4, 1, 1, false, false};
    case Format::BGRX8_SRGB:
        return {VK_FORMAT_B8G8R8A8_SRGB, 4, 1, 1, false, false};
    default:
        throw std::runtime_error(std::string("unsupported level texture format: ") +
            level_texture::formatName(format));
    }
}

bool powerOfTwo(VkDeviceSize value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

VkDeviceSize alignUp(VkDeviceSize value, VkDeviceSize alignment)
{
    check(alignment != 0, "zero Vulkan copy alignment");
    const VkDeviceSize remainder = value % alignment;
    if (remainder == 0)
        return value;
    const VkDeviceSize padding = alignment - remainder;
    check(value <= (std::numeric_limits<VkDeviceSize>::max)() - padding,
        "Vulkan texture staging size overflow");
    return value + padding;
}

struct SamplerOwner
{
    SamplerOwner(VkDevice device, const VkSamplerCreateInfo& info) : device(device), info(info)
    {
        require(vkCreateSampler(device, &info, nullptr, &handle), "vkCreateSampler(level textures)");
    }
    ~SamplerOwner()
    {
        if (handle) vkDestroySampler(device, handle, nullptr);
    }

    SamplerOwner(const SamplerOwner&) = delete;
    SamplerOwner& operator=(const SamplerOwner&) = delete;

    VkDevice device;
    VkSamplerCreateInfo info;
    VkSampler handle = VK_NULL_HANDLE;
};

struct CommandPoolOwner
{
    CommandPoolOwner(VkDevice device, uint32_t family) : device(device)
    {
        VkCommandPoolCreateInfo info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        info.queueFamilyIndex = family;
        require(vkCreateCommandPool(device, &info, nullptr, &handle),
            "vkCreateCommandPool(level textures)");
    }
    ~CommandPoolOwner()
    {
        if (handle) vkDestroyCommandPool(device, handle, nullptr);
    }

    CommandPoolOwner(const CommandPoolOwner&) = delete;
    CommandPoolOwner& operator=(const CommandPoolOwner&) = delete;

    VkDevice device;
    VkCommandPool handle = VK_NULL_HANDLE;
};

struct FenceOwner
{
    explicit FenceOwner(VkDevice device) : device(device)
    {
        VkFenceCreateInfo info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        require(vkCreateFence(device, &info, nullptr, &handle), "vkCreateFence(level textures)");
    }
    ~FenceOwner()
    {
        if (handle) vkDestroyFence(device, handle, nullptr);
    }

    FenceOwner(const FenceOwner&) = delete;
    FenceOwner& operator=(const FenceOwner&) = delete;

    VkDevice device;
    VkFence handle = VK_NULL_HANDLE;
};

struct CommandBufferLease
{
    CommandBufferLease(VkDevice device, VkCommandPool pool) : device(device), pool(pool)
    {
        VkCommandBufferAllocateInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        info.commandPool = pool;
        info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        info.commandBufferCount = 1;
        require(vkAllocateCommandBuffers(device, &info, &command),
            "vkAllocateCommandBuffers(level textures)");
    }
    ~CommandBufferLease()
    {
        if (command) vkFreeCommandBuffers(device, pool, 1, &command);
    }

    CommandBufferLease(const CommandBufferLease&) = delete;
    CommandBufferLease& operator=(const CommandBufferLease&) = delete;

    VkDevice device;
    VkCommandPool pool;
    VkCommandBuffer command = VK_NULL_HANDLE;
};

struct Entry
{
    explicit Entry(VkDevice device) : device(device) {}
    ~Entry()
    {
        if (view) vkDestroyImageView(device, view, nullptr);
        if (image) vkDestroyImage(device, image, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }

    Entry(const Entry&) = delete;
    Entry& operator=(const Entry&) = delete;

    VkDevice device;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    ImageKey key;
};

struct MipPlacement
{
    VkDeviceSize offset = 0;
    VkDeviceSize rowPitch = 0;
    uint32_t rowBytes = 0;
    uint32_t rows = 0;
    uint32_t bufferRowLength = 0;
};

struct PackedLayout
{
    std::vector<MipPlacement> mips;
    VkDeviceSize bytes = 0;
};

void imageBarrier(VkCommandBuffer command, VkImage image, uint32_t mipCount,
    uint32_t layers, VkImageLayout oldLayout, VkImageLayout newLayout,
    VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
    VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess)
{
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = srcStage;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipCount, 0, layers};

    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(command, &dependency);
}

level_texture::detail::Fnv1a64 makeFnv()
{
    return {};
}

} // namespace

struct Textures::State
{
    State(VkPhysicalDevice physical, VkDevice device, VkQueue queue, uint32_t family,
        uint32_t count, const level_texture::Sampler& sampler);
    ~State();

    uint64_t upload(const level_texture::Image& image, uint32_t layers);
    void seal();
    VkImageView view(uint32_t id) const;
    VkSampler samplerHandle() const;
    VkSampler clampedHandle() const;

    void validateDevice(VkPhysicalDevice physical);
    void validateImage(const level_texture::Image& image, const FormatInfo& format,
        uint32_t layers) const;
    PackedLayout pack(const level_texture::Image& image, const FormatInfo& format,
        uint32_t layers) const;
    std::unique_ptr<Entry> createEntry(const level_texture::Image& image,
        const FormatInfo& format, uint32_t layers) const;
    void submitAndWait(VkCommandBuffer command);
    // The verified (or unchecked) upload becomes the set's next entry.
    uint64_t keep(std::unique_ptr<Entry> entry, uint64_t hash, uint64_t bytes, const level_texture::Image& image,
        Clock::time_point start);

    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t family_ = 0;
    uint32_t count_ = 0;
    bool sealed_ = false;
    bool verify_ = true;

    VkPhysicalDeviceProperties properties_{};
    VkPhysicalDeviceFeatures features_{};
    VkPhysicalDeviceMemoryProperties memory_{};
    VkDeviceSize rowPitchAlignment_ = 1;
    VkDeviceSize offsetAlignment_ = 1;

    SamplerOwner sampler_;
    SamplerOwner clamped_;
    CommandPoolOwner commandPool_;
    FenceOwner fence_;
    MappedBuffer upload_;
    MappedBuffer readback_;
    TextureStats stats_;
    std::vector<std::shared_ptr<Entry>> entries_;
};

Textures::State::State(VkPhysicalDevice physical, VkDevice device, VkQueue queue,
    uint32_t family, uint32_t count, const level_texture::Sampler& sampler)
    : physical_(physical)
    , device_(device)
    , queue_(queue)
    , family_(family)
    , count_(count)
    , sampler_(device, [&]() {
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = VK_FILTER_LINEAR;
        info.minFilter = VK_FILTER_LINEAR;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.mipLodBias = sampler.mipBias;
        info.compareEnable = VK_FALSE;
        info.minLod = 0.0f;
        info.maxLod = VK_LOD_CLAMP_NONE;
        info.maxAnisotropy = 1.0f;
        info.anisotropyEnable = VK_FALSE;

        check(sampler.anisotropy >= 1 && sampler.anisotropy <= 16,
            "level sampler anisotropy must be in [1, 16]");
        check(std::isfinite(sampler.mipBias), "level sampler mip bias is not finite");

        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        check(properties.limits.maxSamplerAnisotropy >= 1.0f,
            "Vulkan device reports an invalid sampler anisotropy limit");
        check(std::fabs(sampler.mipBias) <= properties.limits.maxSamplerLodBias,
            "level sampler mip bias exceeds the Vulkan device limit");
        if (sampler.anisotropy > 1)
        {
            VkPhysicalDeviceFeatures features{};
            vkGetPhysicalDeviceFeatures(physical, &features);
            check(features.samplerAnisotropy == VK_TRUE,
                "level sampler anisotropy requires samplerAnisotropy");
            check(static_cast<float>(sampler.anisotropy) <= properties.limits.maxSamplerAnisotropy,
                "level sampler anisotropy exceeds the Vulkan device limit");
            info.anisotropyEnable = VK_TRUE;
            info.maxAnisotropy = static_cast<float>(sampler.anisotropy);
        }
        return info;
    }())
    , clamped_(device, [this]() {
        VkSamplerCreateInfo info = sampler_.info;
        info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        return info;
    }())
    , commandPool_(device, family)
    , fence_(device)
    , upload_(device)
    , readback_(device)
{
    check(physical != VK_NULL_HANDLE && device != VK_NULL_HANDLE && queue != VK_NULL_HANDLE,
        "null Vulkan handle for level textures");
    check(count != 0, "level texture count must be nonzero");

    validateDevice(physical);
}

Textures::State::~State()
{
    if (queue_) vkQueueWaitIdle(queue_);
}

void Textures::State::validateDevice(VkPhysicalDevice physical)
{
    vkGetPhysicalDeviceProperties(physical, &properties_);
    check(properties_.apiVersion >= VK_API_VERSION_1_3,
        "level textures require Vulkan 1.3 synchronization2");
    check(properties_.limits.maxImageDimension2D != 0,
        "Vulkan device reports an invalid image dimension limit");
    check(powerOfTwo(properties_.limits.optimalBufferCopyRowPitchAlignment),
        "Vulkan device reports an invalid buffer copy row-pitch alignment");
    check(powerOfTwo(properties_.limits.optimalBufferCopyOffsetAlignment),
        "Vulkan device reports an invalid buffer copy offset alignment");

    rowPitchAlignment_ = properties_.limits.optimalBufferCopyRowPitchAlignment;
    offsetAlignment_ = properties_.limits.optimalBufferCopyOffsetAlignment;

    vkGetPhysicalDeviceFeatures(physical, &features_);
    vkGetPhysicalDeviceMemoryProperties(physical, &memory_);
    check(memory_.memoryTypeCount != 0, "Vulkan device exposes no memory types");

    uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, nullptr);
    check(familyCount != 0 && family_ < familyCount, "Vulkan queue family is out of range");
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, families.data());
    const VkQueueFlags requiredQueues = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
    check((families[family_].queueFlags & requiredQueues) == requiredQueues,
        "level textures require a graphics and compute queue for fragment and compute reads");
}

void Textures::State::validateImage(const level_texture::Image& image,
    const FormatInfo& format, uint32_t layers) const
{
    if (layers == 6)
    {
        check(image.width == image.height, "level cube faces must be square");
        check(image.width <= properties_.limits.maxImageDimensionCube,
            "level cube exceeds the Vulkan cube dimension limit");
    }
    check(format.compressed == (level_texture::detail::formatCompressed(image.format)),
        "level texture format metadata mismatch");
    check(image.width <= properties_.limits.maxImageDimension2D &&
        image.height <= properties_.limits.maxImageDimension2D,
        "level texture exceeds the Vulkan 2D image dimension limit");
    check(format.requiresBC == false || features_.textureCompressionBC == VK_TRUE,
        "level texture BC format requires textureCompressionBC");

    VkFormatProperties formatProperties{};
    vkGetPhysicalDeviceFormatProperties(physical_, format.format, &formatProperties);
    constexpr VkFormatFeatureFlags requiredFeatures =
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
        VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    check((formatProperties.optimalTilingFeatures & requiredFeatures) == requiredFeatures,
        "level texture format lacks sampled-linear, transfer-source or transfer-destination support");

    const VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    VkImageFormatProperties imageProperties{};
    require(vkGetPhysicalDeviceImageFormatProperties(physical_, format.format,
        VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage,
        layers == 6 ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0, &imageProperties),
        "vkGetPhysicalDeviceImageFormatProperties(level texture)");
    check(imageProperties.maxExtent.width >= image.width &&
        imageProperties.maxExtent.height >= image.height && imageProperties.maxExtent.depth >= 1,
        "level texture exceeds the Vulkan image format extent limit");
    check(imageProperties.maxMipLevels >= image.mips.size(),
        "level texture exceeds the Vulkan image format mip limit");
    check(imageProperties.maxArrayLayers >= layers,
        "level texture requires more array layers than the format offers");
    check((imageProperties.sampleCounts & VK_SAMPLE_COUNT_1_BIT) != 0,
        "level texture format does not support single-sampled images");
}

PackedLayout Textures::State::pack(const level_texture::Image& image,
    const FormatInfo& format, uint32_t layers) const
{
    const VkDeviceSize rowAlignment = std::lcm(rowPitchAlignment_,
        static_cast<VkDeviceSize>(format.blockBytes));
    const VkDeviceSize mipAlignment = std::lcm(rowAlignment, offsetAlignment_);
    check(rowAlignment != 0 && mipAlignment != 0, "invalid Vulkan copy alignment");

    PackedLayout packed;
    packed.mips.reserve(image.mips.size());
    VkDeviceSize cursor = 0;
    const VkDeviceSize maxDeviceSize = (std::numeric_limits<VkDeviceSize>::max)();
    for (size_t i = 0; i < image.mips.size(); ++i)
    {
        const level_texture::Mip& mip = image.mips[i];
        MipPlacement placement;
        check(level_texture::layout(image.format, mip.width, mip.height,
            placement.rowBytes, placement.rows), "invalid level texture mip layout");
        check(placement.rowBytes != 0 && placement.rows != 0,
            "empty level texture mip layout");

        placement.offset = alignUp(cursor, mipAlignment);
        placement.rowPitch = alignUp(placement.rowBytes, rowAlignment);
        check(placement.rowPitch % format.blockBytes == 0,
            "Vulkan texture row pitch is not block aligned");

        const uint64_t rowLength = static_cast<uint64_t>(placement.rowPitch / format.blockBytes) *
            format.blockWidth;
        check(rowLength <= (std::numeric_limits<uint32_t>::max)(),
            "level texture row pitch exceeds the Vulkan copy field limit");
        placement.bufferRowLength = static_cast<uint32_t>(rowLength);
        check(placement.bufferRowLength >= mip.width,
            "packed level texture row is narrower than the logical mip");

        check(placement.rows <= maxDeviceSize / placement.rowPitch / layers,
            "Vulkan texture staging size overflow");
        const VkDeviceSize mipBytes = placement.rowPitch * placement.rows * layers;
        check(placement.offset <= maxDeviceSize - mipBytes,
            "Vulkan texture staging size overflow");
        cursor = placement.offset + mipBytes;
        packed.mips.push_back(placement);
    }
    packed.bytes = cursor;
    check(packed.bytes != 0 && packed.bytes <= static_cast<uint64_t>(
        (std::numeric_limits<size_t>::max)()), "level texture staging is too large");
    return packed;
}

std::unique_ptr<Entry> Textures::State::createEntry(const level_texture::Image& image,
    const FormatInfo& format, uint32_t layers) const
{
    auto entry = std::make_unique<Entry>(device_);
    const uint32_t mipCount = static_cast<uint32_t>(image.mips.size());

    VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format.format;
    imageInfo.extent = {image.width, image.height, 1};
    imageInfo.mipLevels = mipCount;
    imageInfo.arrayLayers = layers;
    if (layers == 6)
        imageInfo.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    require(vkCreateImage(device_, &imageInfo, nullptr, &entry->image),
        "vkCreateImage(level texture)");

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, entry->image, &requirements);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = memoryType(memory_, requirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    require(vkAllocateMemory(device_, &allocation, nullptr, &entry->memory),
        "vkAllocateMemory(level texture)");
    require(vkBindImageMemory(device_, entry->image, entry->memory, 0),
        "vkBindImageMemory(level texture)");

    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = entry->image;
    view.viewType = layers == 6 ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
    view.format = format.format;
    if (image.format == level_texture::Format::BGRX8 || image.format == level_texture::Format::BGRX8_SRGB)
        view.components.a = VK_COMPONENT_SWIZZLE_ONE;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipCount, 0, layers};
    require(vkCreateImageView(device_, &view, nullptr, &entry->view),
        "vkCreateImageView(level texture)");
    return entry;
}

void Textures::State::submitAndWait(VkCommandBuffer command)
{
    require(vkResetFences(device_, 1, &fence_.handle), "vkResetFences(level textures)");

    VkCommandBufferSubmitInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    commandInfo.commandBuffer = command;
    VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commandInfo;

    bool submitted = false;
    try
    {
        require(vkQueueSubmit2(queue_, 1, &submit, fence_.handle),
            "vkQueueSubmit2(level texture upload)");
        submitted = true;
        require(vkWaitForFences(device_, 1, &fence_.handle, VK_TRUE,
            (std::numeric_limits<uint64_t>::max)()), "vkWaitForFences(level texture upload)");
    }
    catch (...)
    {
        // Do not return a command buffer or its images to the allocator while a
        // successful submit might still be using them. Device loss makes the
        // wait best-effort; the original exception is the useful diagnostic.
        if (submitted) vkQueueWaitIdle(queue_);
        throw;
    }
}

uint64_t Textures::State::upload(const level_texture::Image& image, uint32_t layers)
{
    const Clock::time_point uploadStart = Clock::now();
    check(!sealed_, "level textures are already sealed");
    check(image.id == entries_.size() && image.id < count_,
        "level texture ids must be dense, ordered and start at zero");

    const FormatInfo format = describeFormat(image.format);
    uint64_t activeBytes = 0;
    uint64_t sourceHash = 0;
    check(level_texture::inspect(image, activeBytes, sourceHash) && activeBytes != 0,
        "invalid level texture image or mip chain");
    if (layers > 1)
    {
        // inspect() covered face 0; the expected hash covers every face, mip-major.
        auto expected = makeFnv();
        for (const level_texture::Mip& mip : image.mips)
        {
            uint32_t rowBytes = 0, rows = 0;
            check(level_texture::layout(image.format, mip.width, mip.height, rowBytes, rows),
                "invalid level cube mip layout");
            check(mip.slicePitch >= static_cast<size_t>(rows - 1) * mip.rowPitch + rowBytes,
                "level cube face pitch is too small");
            for (uint32_t face = 0; face < layers; ++face)
                for (uint32_t row = 0; row < rows; ++row)
                    expected.updateBytes(mip.data + face * mip.slicePitch + row * mip.rowPitch, rowBytes);
        }
        sourceHash = expected.state;
        activeBytes *= layers;
    }
    check(image.mips.size() <= (std::numeric_limits<uint32_t>::max)(),
        "too many level texture mip levels");
    validateImage(image, format, layers);
    const PackedLayout packed = pack(image, format, layers);

    std::unique_ptr<Entry> entry = createEntry(image, format, layers);
    upload_.ensure(memory_, packed.bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    if (verify_)
        readback_.ensure(memory_, packed.bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);

    const Clock::time_point copyStart = Clock::now();
    for (size_t i = 0; i < image.mips.size(); ++i)
    {
        const level_texture::Mip& mip = image.mips[i];
        const MipPlacement& placement = packed.mips[i];
        for (uint32_t face = 0; face < layers; ++face)
            for (uint32_t row = 0; row < placement.rows; ++row)
            {
                const uint8_t* source = mip.data + face * mip.slicePitch +
                    static_cast<size_t>(row) * mip.rowPitch;
                uint8_t* destination = upload_.mapped + static_cast<size_t>(placement.offset) +
                    static_cast<size_t>(face * placement.rows + row) * static_cast<size_t>(placement.rowPitch);
                std::memcpy(destination, source, placement.rowBytes);
            }
    }
    upload_.flush();
    stats_.copyMs += since(copyStart);

    std::vector<VkBufferImageCopy> copies;
    copies.reserve(image.mips.size());
    for (size_t i = 0; i < image.mips.size(); ++i)
    {
        const level_texture::Mip& mip = image.mips[i];
        const MipPlacement& placement = packed.mips[i];
        VkBufferImageCopy copy{};
        copy.bufferOffset = placement.offset;
        copy.bufferRowLength = placement.bufferRowLength;
        copy.bufferImageHeight = 0; // logical height; compressed blocks stay logical
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,
            static_cast<uint32_t>(i), 0, layers};
        copy.imageOffset = {0, 0, 0};
        copy.imageExtent = {mip.width, mip.height, 1};
        copies.push_back(copy);
    }

    const uint32_t mipCount = static_cast<uint32_t>(image.mips.size());
    CommandBufferLease command(device_, commandPool_.handle);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    require(vkBeginCommandBuffer(command.command, &begin),
        "vkBeginCommandBuffer(level texture upload)");

    // Host-flushed staging writes become visible to the transfer reads.
    VkBufferMemoryBarrier2 uploadBarrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
    uploadBarrier.srcStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    uploadBarrier.srcAccessMask = VK_ACCESS_2_HOST_WRITE_BIT;
    uploadBarrier.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    uploadBarrier.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
    uploadBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    uploadBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    uploadBarrier.buffer = upload_.buffer;
    uploadBarrier.offset = 0;
    uploadBarrier.size = VK_WHOLE_SIZE;
    VkDependencyInfo uploadDependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    uploadDependency.bufferMemoryBarrierCount = 1;
    uploadDependency.pBufferMemoryBarriers = &uploadBarrier;
    vkCmdPipelineBarrier2(command.command, &uploadDependency);

    imageBarrier(command.command, entry->image, mipCount, layers,
        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

    vkCmdCopyBufferToImage(command.command, upload_.buffer, entry->image,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, static_cast<uint32_t>(copies.size()),
        copies.data());

    const VkImageLayout copied = verify_ ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    if (verify_)
    {
        imageBarrier(command.command, entry->image, mipCount, layers,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);

        vkCmdCopyImageToBuffer(command.command, entry->image,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer,
            static_cast<uint32_t>(copies.size()), copies.data());
    }

    // Publish the verified image to sampled reads from fragment and compute.
    VkImageMemoryBarrier2 shaderBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    shaderBarrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    shaderBarrier.srcAccessMask = verify_ ? VK_ACCESS_2_TRANSFER_READ_BIT : VK_ACCESS_2_TRANSFER_WRITE_BIT;
    shaderBarrier.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    shaderBarrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    shaderBarrier.oldLayout = copied;
    shaderBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    shaderBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    shaderBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    shaderBarrier.image = entry->image;
    shaderBarrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, mipCount, 0, layers};

    VkBufferMemoryBarrier2 hostBarrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
    hostBarrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    hostBarrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    hostBarrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    hostBarrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    hostBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    hostBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    hostBarrier.buffer = readback_.buffer;
    hostBarrier.offset = 0;
    hostBarrier.size = VK_WHOLE_SIZE;

    VkDependencyInfo finalDependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    finalDependency.bufferMemoryBarrierCount = verify_ ? 1u : 0u;
    finalDependency.pBufferMemoryBarriers = &hostBarrier;
    finalDependency.imageMemoryBarrierCount = 1;
    finalDependency.pImageMemoryBarriers = &shaderBarrier;
    vkCmdPipelineBarrier2(command.command, &finalDependency);

    require(vkEndCommandBuffer(command.command),
        "vkEndCommandBuffer(level texture upload)");
    const Clock::time_point submitStart = Clock::now();
    submitAndWait(command.command);
    stats_.submitMs += since(submitStart);
    const Clock::time_point verifyStart = Clock::now();
    if (!verify_)
        return keep(std::move(entry), sourceHash, activeBytes, image, uploadStart);
    readback_.invalidate();

    auto fnv = makeFnv();
    uint64_t verifiedBytes = 0;
    for (size_t i = 0; i < image.mips.size(); ++i)
    {
        const level_texture::Mip& mip = image.mips[i];
        const MipPlacement& placement = packed.mips[i];
        for (uint32_t at = 0; at < placement.rows * layers; ++at)
        {
            const uint32_t face = at / placement.rows, row = at % placement.rows;
            const uint8_t* source = mip.data + face * mip.slicePitch +
                static_cast<size_t>(row) * mip.rowPitch;
            const uint8_t* actual = readback_.mapped +
                static_cast<size_t>(placement.offset) +
                static_cast<size_t>(at) * static_cast<size_t>(placement.rowPitch);
            if (std::memcmp(source, actual, placement.rowBytes) != 0)
            {
                throw std::runtime_error("level texture readback mismatch at id " +
                    std::to_string(image.id) + ", mip " + std::to_string(i) +
                    ", row " + std::to_string(row));
            }
            fnv.updateBytes(actual, placement.rowBytes);
            verifiedBytes += placement.rowBytes;
        }
    }
    check(verifiedBytes == activeBytes, "level texture readback byte count mismatch");
    check(fnv.state == sourceHash, "level texture readback FNV mismatch");
    stats_.verifyMs += since(verifyStart);
    stats_.readbackType = readback_.typeIndex;
    stats_.readbackFlags = readback_.typeFlags;
    return keep(std::move(entry), sourceHash, activeBytes, image, uploadStart);
}

uint64_t Textures::State::keep(std::unique_ptr<Entry> entry, uint64_t hash, uint64_t bytes,
    const level_texture::Image& image, Clock::time_point start)
{
    ++stats_.images;
    stats_.bytes += bytes;
    entry->key = {hash, bytes, image.width, image.height, static_cast<uint32_t>(image.format),
        static_cast<uint32_t>(image.mips.size())};
    entries_.push_back(std::move(entry));
    stats_.totalMs += since(start);
    return hash;
}

void Textures::State::seal()
{
    check(!sealed_, "level textures are already sealed");
    check(entries_.size() == count_, "cannot seal a partial level texture set");
    for (const auto& entry : entries_)
        check(entry && entry->view != VK_NULL_HANDLE, "cannot seal an incomplete level texture");
    sealed_ = true;
}

VkImageView Textures::State::view(uint32_t id) const
{
    check(sealed_, "level textures are not sealed");
    check(id < entries_.size(), "level texture id is out of range");
    const auto& entry = entries_[id];
    check(entry && entry->view != VK_NULL_HANDLE, "level texture id has no image view");
    return entry->view;
}

VkSampler Textures::State::clampedHandle() const
{
    check(sealed_, "level textures are not sealed");
    return clamped_.handle;
}

VkSampler Textures::State::samplerHandle() const
{
    check(sealed_, "level textures are not sealed");
    return sampler_.handle;
}

Textures::Textures(VkPhysicalDevice physical, VkDevice device, VkQueue queue,
    uint32_t family, uint32_t count, const level_texture::Sampler& sampler, bool verify)
{
    check(physical != VK_NULL_HANDLE && device != VK_NULL_HANDLE && queue != VK_NULL_HANDLE,
        "null Vulkan handle for level textures");
    state_ = std::make_unique<State>(physical, device, queue, family, count, sampler);
    state_->verify_ = verify;
}

Textures::~Textures() = default;

TextureStats Textures::stats() const
{
    return state_->stats_;
}

uint64_t Textures::upload(const level_texture::Image& image)
{
    return state_->upload(image, 1);
}

uint64_t Textures::uploadCube(const level_texture::Image& cube)
{
    return state_->upload(cube, 6);
}

bool Textures::share(uint32_t id, const Textures& other, const ImageKey& key)
{
    check(!state_->sealed_, "level textures are already sealed");
    check(id == state_->entries_.size() && id < state_->count_,
        "level texture ids must be dense, ordered and start at zero");
    check(state_->device_ == other.state_->device_, "level textures of another device");
    for (const auto& entry : other.state_->entries_)
        if (entry->key == key)
        {
            state_->entries_.push_back(entry);
            return true;
        }
    return false;
}

bool Textures::share(uint32_t id, const TexturePool& pool, const ImageKey& key)
{
    check(!state_->sealed_, "level textures are already sealed");
    check(id == state_->entries_.size() && id < state_->count_,
        "level texture ids must be dense, ordered and start at zero");
    const std::shared_ptr<void> entry = pool.find(key);
    if (!entry)
        return false;
    state_->entries_.push_back(std::static_pointer_cast<Entry>(entry));
    check(state_->entries_.back()->device == state_->device_, "level textures of another device");
    return true;
}

void Textures::retain(TexturePool& pool) const
{
    for (const auto& entry : state_->entries_)
        pool.use(entry->key, entry->key.bytes, entry);
}

void Textures::seal()
{
    state_->seal();
}

VkImageView Textures::view(uint32_t id) const
{
    return state_->view(id);
}

const VkSamplerCreateInfo& Textures::samplerInfo() const
{
    return state_->sampler_.info;
}

VkSampler Textures::sampler() const
{
    return state_->samplerHandle();
}

VkSampler Textures::clampedSampler() const
{
    return state_->clampedHandle();
}

} // namespace gamevk