// deferred_weather.cpp - N7 M1 native weather pass implementation.
//
// Author: GLM 5.3 Flash (Z.AI, T3 Code), 14 December 2026.
// AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// N71WeatherPass2 revision by Gemini 4 Hydrogen (gemini-4-hydrogen, Google
// Antigravity in T3 Code), 14 December 2026: preflighted staging arena and
// cache capacity, rehash on cache hits, 16-byte/BC-aligned staging slices,
// pin-before-evict, optional-backed serial 0 / max-serial tracking,
// exception-safe upload/cache cleanup, and VSSky module + cache destruction
// fixes.
// N71LightJoint revision by Gemini 4 Hydrogen (Medium) (gemini-4-hydrogen,
// Google Antigravity in T3 Code), 15 December 2026: remove unused vertex
// attribute location 1 from VSCloud pipeline state per shader reflection.
// N71Preflight revision by GLM 5.3 Flash (glm-5.3-flash, Z.AI, T3 Code),
// 15 December 2026: one internal validateWeatherPacket() helper runs every
// structural packet check (shapes, generations, geometry, image array
// coverage, borrowed-byte rehash) for record(), and the new CPU-only
// DeferredWeather::validate() exposes the same guards before acquire; the
// compact image array is range-checked before any image indexing.
// DX12 provenance preserved: constants, sampler state, blending, upload
// shape and graph follow r5_native_weather.h (Muse Spark 1.3, T3 Code
// harness; dx12-native-level pin 062853b05) reached through git show only;
// the shader entry names, bindings and 256-byte WeatherConstants layout
// follow compile_deferred.py and the generated game_deferred_spv.h.

#include "deferred_weather.h"

#include "buffers.h"
#include "gpu_pass.h"
#include "game_deferred_spv.h"
#include "level_weather_shader.h"
#include "n7_spv.h"

#include <cmath>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
// Last on purpose: it includes windows.h, whose macros must not reach the headers above.
#include "../../../../ogsr_engine/Include/vk_frame_log.h"

static_assert(vk_game::version == 17, "Vulkan DeferredWeather requires deferred packet ABI 17");
static_assert(2 * sizeof(level_weather::Constants) == 512,
    "Vulkan DeferredWeather constants pair must mirror the frozen 256-byte WeatherConstants");

namespace gamevk
{
namespace
{
constexpr VkFormat kAccumFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkImageUsageFlags kWeatherImageUsage =
    VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
constexpr VkImageSubresourceRange kColorRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
constexpr uint32_t kSkyVertices = 12;
constexpr uint32_t kSkyIndices = 60;
constexpr uint64_t kLayerConstantsBytes = 256;
constexpr uint64_t kConstantsBytes = 512;
// Bounds that keep retained texture state and the per-record staging arena
// finite even under hostile packet streams.
constexpr size_t kMaxImages = 128;
constexpr uint64_t kMaxCacheBytes = 256ull * 1024ull * 1024ull;
constexpr uint64_t kMaxStagingBytes = 256ull * 1024ull * 1024ull;
constexpr uint64_t kMaxVertexBytes =
    static_cast<uint64_t>(kSkyVertices) * sizeof(level_weather::Vertex) +
    static_cast<uint64_t>(65535u) * sizeof(level_weather::Vertex);
constexpr uint64_t kMaxIndexBytes =
    static_cast<uint64_t>(kSkyIndices) * sizeof(uint16_t) +
    static_cast<uint64_t>(393216u) * sizeof(uint16_t);

[[noreturn]] void fail(const char* message)
{
    throw std::runtime_error(message);
}

void check(bool ok, const char* message)
{
    if (!ok)
        fail(message);
}

// B's level_weather::Format to the Vulkan UNORM view the shaders sample.
// Every value of the frozen enum is covered; unknown words fail closed.
VkFormat weatherFormat(uint32_t word)
{
    switch (static_cast<level_weather::Format>(word))
    {
    case level_weather::Format::BC1: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case level_weather::Format::BC2: return VK_FORMAT_BC2_UNORM_BLOCK;
    case level_weather::Format::BC3: return VK_FORMAT_BC3_UNORM_BLOCK;
    case level_weather::Format::BGRA8: return VK_FORMAT_B8G8R8A8_UNORM;
    case level_weather::Format::RGBA8: return VK_FORMAT_R8G8B8A8_UNORM;
    default: fail("Vulkan DeferredWeather unknown weather format word");
    }
}

bool compressedFormat(uint32_t word)
{
    const level_weather::Format format = static_cast<level_weather::Format>(word);
    return format == level_weather::Format::BC1 || format == level_weather::Format::BC2 ||
        format == level_weather::Format::BC3;
}

uint64_t blockAlignment(uint32_t word)
{
    switch (static_cast<level_weather::Format>(word))
    {
    case level_weather::Format::BC1: return 8ull;
    case level_weather::Format::BC2:
    case level_weather::Format::BC3: return 16ull;
    case level_weather::Format::BGRA8:
    case level_weather::Format::RGBA8: return 4ull;
    default: fail("Vulkan DeferredWeather unknown weather format word");
    }
}

// Tight mip0 byte count of one face; mirrors level_weather::detail::
// tightByteCount for a single face with fail-closed 0 for illegal shapes.
uint64_t tightFaceBytes(uint32_t word, uint32_t edge)
{
    if (edge == 0u || edge > level_weather::detail::kMaxEdge)
        return 0;
    if (compressedFormat(word))
    {
        if (edge % 4u != 0u)
            return 0;
        const uint64_t blocks = static_cast<uint64_t>(edge / 4u) * static_cast<uint64_t>(edge / 4u);
        return blocks * (word == static_cast<uint32_t>(level_weather::Format::BC1) ? 8u : 16u);
    }
    if (word == static_cast<uint32_t>(level_weather::Format::BGRA8) ||
        word == static_cast<uint32_t>(level_weather::Format::RGBA8))
    {
        return static_cast<uint64_t>(edge) * static_cast<uint64_t>(edge) * 4u;
    }
    return 0;
}

// Content-addressed cache key: never the borrowed pointer (coord contract).
struct ImageKey
{
    std::string name;
    uint64_t hash = 0;
    uint32_t format = 0;
    uint32_t edge = 0;
    bool cube = false;
    uint32_t extraLevels = 0;

    bool operator==(const ImageKey& other) const
    {
        return extraLevels == other.extraLevels && hash == other.hash && format == other.format && edge == other.edge &&
            cube == other.cube && name == other.name;
    }
};

struct ImageKeyHash
{
    size_t operator()(const ImageKey& key) const
    {
        size_t seed = std::hash<std::string>{}(key.name);
        seed ^= std::hash<uint64_t>{}(key.hash) + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2);
        seed ^= std::hash<uint32_t>{}(key.format) + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2);
        seed ^= std::hash<uint32_t>{}(key.edge) + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2);
        seed ^= std::hash<uint32_t>{}(key.cube ? 1u : 0u) + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2);
        return seed;
    }
};
} // namespace

struct DeferredWeather::State
{
    // One independently retired frame slot of mutable state. Buffers are
    // host-visible, growable with bounds and flushed after every write;
    // descriptors are only ever written while this exact slot is retired.
    struct Slot
    {
        explicit Slot(VkDevice dev)
            : device(dev), constants(dev), vertex(dev), index(dev), staging(dev)
        {
        }
        ~Slot() { destroy(); }
        Slot(const Slot&) = delete;
        Slot& operator=(const Slot&) = delete;

        void destroy() noexcept
        {
            if (pool != VK_NULL_HANDLE)
                vkDestroyDescriptorPool(device, pool, nullptr);
            pool = VK_NULL_HANDLE;
            sets.fill(VK_NULL_HANDLE);
        }

        VkDevice device = VK_NULL_HANDLE;
        // WeatherConstants pair: sky layer at +0, dome layer at +256.
        MappedBuffer constants;
        // Sky vertices then dome vertices; sky indices then dome indices,
        // exactly in the DX12 record draw order.
        MappedBuffer vertex;
        MappedBuffer index;
        // Per-slot upload arena: each image upload of one record owns a
        // distinct offset, so no copy's source rows can be overwritten
        // before the submission executes; the arena resets only when this
        // slot records again, after the caller's fence wait.
        MappedBuffer staging;
        uint64_t stagingUsed = 0;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        // Sky, cloud and composite sets. The cloud set stays untouched
        // while no clouds are present and is never bound then.
        std::array<VkDescriptorSet, 3> sets{};
        MappedBuffer discConstants{device};
        VkDescriptorSet discSet = VK_NULL_HANDLE;
    };

    // One content-addressed cached weather texture: device-local mip0
    // image plus one view of all its levels. pendingUse[s] holds the serial of
    // the last frame on slot s that referenced the texture, or nullopt
    // once that slot's caller-side fence wait retired the reference.
    struct Entry
    {
        Entry() = default;
        ~Entry() = default;
        Entry(const Entry&) = delete;
        Entry& operator=(const Entry&) = delete;
        Entry(Entry&& other) noexcept
            : image(other.image), memory(other.memory), view(other.view), bytes(other.bytes),
              lastSerial(other.lastSerial), lastUseOrder(other.lastUseOrder),
              pendingUse(other.pendingUse)
        {
            other.image = VK_NULL_HANDLE;
            other.memory = VK_NULL_HANDLE;
            other.view = VK_NULL_HANDLE;
            other.bytes = 0;
        }
        Entry& operator=(Entry&& other) noexcept
        {
            if (this != &other)
            {
                image = other.image;
                memory = other.memory;
                view = other.view;
                bytes = other.bytes;
                lastSerial = other.lastSerial;
                lastUseOrder = other.lastUseOrder;
                pendingUse = other.pendingUse;
                other.image = VK_NULL_HANDLE;
                other.memory = VK_NULL_HANDLE;
                other.view = VK_NULL_HANDLE;
                other.bytes = 0;
            }
            return *this;
        }

        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        uint64_t bytes = 0;
        uint64_t lastSerial = 0;
        uint64_t lastUseOrder = 0;
        std::array<std::optional<uint64_t>, DeferredWeather::slotCount> pendingUse{};

        bool retired() const noexcept
        {
            for (const std::optional<uint64_t>& serial : pendingUse)
            {
                if (serial.has_value())
                    return false;
            }
            return true;
        }

        bool inUseByOtherSlot(uint32_t slot) const noexcept
        {
            for (uint32_t s = 0; s < DeferredWeather::slotCount; ++s)
            {
                if (s != slot && pendingUse[s].has_value())
                    return true;
            }
            return false;
        }

        void destroy(VkDevice owner) noexcept
        {
            if (owner != VK_NULL_HANDLE)
            {
                if (view != VK_NULL_HANDLE)
                    vkDestroyImageView(owner, view, nullptr);
                if (image != VK_NULL_HANDLE)
                    vkDestroyImage(owner, image, nullptr);
                if (memory != VK_NULL_HANDLE)
                    vkFreeMemory(owner, memory, nullptr);
            }
            view = VK_NULL_HANDLE;
            image = VK_NULL_HANDLE;
            memory = VK_NULL_HANDLE;
            bytes = 0;
        }
    };

    struct ModuleSpec
    {
        const std::uint32_t* words;
        size_t count;
        const char* entry;
        VkShaderStageFlagBits stage;
    };

    // ------------------------------------------------------------------
    // Construction: fail-closed capability checks, then all-or-nothing
    // creation of every compiled state. Any throw releases what was built.
    // ------------------------------------------------------------------
    State(VkPhysicalDevice phys, VkDevice dev, const VkSamplerCreateInfo& levelSampler, vk_game::Log callback)
        : physical(phys), device(dev), log(callback), cloudInfo(levelSampler)
    {
        check(device != VK_NULL_HANDLE, "Vulkan DeferredWeather requires a valid device");
        check(physical != VK_NULL_HANDLE, "Vulkan DeferredWeather requires a valid physical device");
        vkGetPhysicalDeviceMemoryProperties(physical, &memoryProperties);
        try
        {
            checkFeatures();
            checkWeatherFormats();
            createSamplers();
            createModules();
            createLayouts();
            createPipelines();
            createSlots();
            createDisc();
        }
        catch (...)
        {
            destroySession();
            throw;
        }
        if (log)
            log("R5VK weather constructed");
    }

    ~State()
    {
        // Caller contract: the device is idle for this instance before the
        // last reference dies (same retirement discipline as the targets).
        destroySession();
    }

    void destroySession() noexcept
    {
        for (auto& pair : cache)
            pair.second.destroy(device);
        cache.clear();
        cacheBytes = 0;
        slots.clear();
        if (device != VK_NULL_HANDLE)
        {
            if (discPipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device, discPipeline, nullptr);
            if (moonPipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device, moonPipeline, nullptr);
            if (discLayout != VK_NULL_HANDLE)
                vkDestroyPipelineLayout(device, discLayout, nullptr);
            if (discSetLayout != VK_NULL_HANDLE)
                vkDestroyDescriptorSetLayout(device, discSetLayout, nullptr);
            if (discPool != VK_NULL_HANDLE)
                vkDestroyDescriptorPool(device, discPool, nullptr);
            discPipeline = VK_NULL_HANDLE, moonPipeline = VK_NULL_HANDLE, discLayout = VK_NULL_HANDLE;
            discSetLayout = VK_NULL_HANDLE, discPool = VK_NULL_HANDLE;
            if (cloudSampler != VK_NULL_HANDLE)
                vkDestroySampler(device, cloudSampler, nullptr);
            if (skySampler != VK_NULL_HANDLE)
                vkDestroySampler(device, skySampler, nullptr);
            for (VkPipeline pipeline : pipelines)
            {
                if (pipeline != VK_NULL_HANDLE)
                    vkDestroyPipeline(device, pipeline, nullptr);
            }
            for (VkPipelineLayout layout : pipelineLayouts)
            {
                if (layout != VK_NULL_HANDLE)
                    vkDestroyPipelineLayout(device, layout, nullptr);
            }
            for (VkDescriptorSetLayout layout : setLayouts)
            {
                if (layout != VK_NULL_HANDLE)
                    vkDestroyDescriptorSetLayout(device, layout, nullptr);
            }
            for (VkShaderModule module : modules)
            {
                if (module != VK_NULL_HANDLE)
                    vkDestroyShaderModule(device, module, nullptr);
            }
        }
        skySampler = VK_NULL_HANDLE;
        cloudSampler = VK_NULL_HANDLE;
        pipelines.fill(VK_NULL_HANDLE);
        pipelineLayouts.fill(VK_NULL_HANDLE);
        setLayouts.fill(VK_NULL_HANDLE);
        modules.fill(VK_NULL_HANDLE);
    }

    void checkFeatures() const
    {
        VkPhysicalDeviceFeatures features{};
        vkGetPhysicalDeviceFeatures(physical, &features);
        check(features.samplerAnisotropy == VK_TRUE,
            "Vulkan DeferredWeather requires samplerAnisotropy");
        check(features.textureCompressionBC == VK_TRUE,
            "Vulkan DeferredWeather requires textureCompressionBC");
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        check(properties.limits.maxSamplerAnisotropy >= 16.0f,
            "Vulkan DeferredWeather requires maxSamplerAnisotropy >= 16");
        check(properties.limits.maxImageDimension2D >= DeferredWeather::maxDimension,
            "Vulkan DeferredWeather requires maxImageDimension2D >= 4096");
        check(properties.limits.maxImageDimensionCube >= DeferredWeather::maxDimension,
            "Vulkan DeferredWeather requires maxImageDimensionCube >= 4096");
        check(properties.limits.minUniformBufferOffsetAlignment == 0u ||
                (kLayerConstantsBytes % properties.limits.minUniformBufferOffsetAlignment) == 0u,
            "Vulkan DeferredWeather requires minUniformBufferOffsetAlignment to divide 256");
    }

    // Every weather format must sample and take transfers as 2D and as a
    // six-layer cube, mip0, optimal tiling, at the frozen extent bounds.
    void checkWeatherFormats() const
    {
        constexpr VkFormatFeatureFlags required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
            VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        const uint32_t words[5] = {
            static_cast<uint32_t>(level_weather::Format::BC1),
            static_cast<uint32_t>(level_weather::Format::BC2),
            static_cast<uint32_t>(level_weather::Format::BC3),
            static_cast<uint32_t>(level_weather::Format::BGRA8),
            static_cast<uint32_t>(level_weather::Format::RGBA8),
        };
        for (uint32_t word : words)
        {
            const VkFormat format = weatherFormat(word);
            VkFormatProperties props{};
            vkGetPhysicalDeviceFormatProperties(physical, format, &props);
            check((props.optimalTilingFeatures & required) == required,
                "Vulkan DeferredWeather format lacks required features");
            VkImageFormatProperties limits{};
            VkResult result = vkGetPhysicalDeviceImageFormatProperties(physical, format,
                VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, kWeatherImageUsage, 0, &limits);
            check(result != VK_ERROR_FORMAT_NOT_SUPPORTED,
                "Vulkan DeferredWeather format lacks required features");
            require(result, "query weather image limits");
            check(static_cast<uint64_t>(DeferredWeather::maxDimension) <=
                    static_cast<uint64_t>(limits.maxExtent.width),
                "Vulkan DeferredWeather extent exceeds device image limits");
            check((limits.sampleCounts & VK_SAMPLE_COUNT_1_BIT) != 0,
                "Vulkan DeferredWeather format lacks single-sample support");
            VkPhysicalDeviceImageFormatInfo2 cubeInfo{
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2};
            cubeInfo.format = format;
            cubeInfo.type = VK_IMAGE_TYPE_2D;
            cubeInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
            cubeInfo.usage = kWeatherImageUsage;
            cubeInfo.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
            VkImageFormatProperties2 cubeLimits{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2};
            result = vkGetPhysicalDeviceImageFormatProperties2(physical, &cubeInfo, &cubeLimits);
            check(result != VK_ERROR_FORMAT_NOT_SUPPORTED,
                "Vulkan DeferredWeather cube format lacks required features");
            require(result, "query weather cube image limits");
            check(cubeLimits.imageFormatProperties.maxArrayLayers >= 6u,
                "Vulkan DeferredWeather device cannot hold six cube faces");
        }
    }

    // s0: linear clamp pinned to mip0 (the sky shader samples level 0); s1: R4's
    // smp_base for the clouds, which is the level textures' sampler: anisotropic,
    // trilinear, repeat, the setting's mip bias, every level.
    void createSamplers()
    {
        VkSamplerCreateInfo sky{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sky.magFilter = VK_FILTER_LINEAR;
        sky.minFilter = VK_FILTER_LINEAR;
        sky.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sky.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sky.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sky.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sky.anisotropyEnable = VK_FALSE;
        sky.maxAnisotropy = 1.0f;
        sky.compareOp = VK_COMPARE_OP_NEVER;
        sky.minLod = 0.0f;
        sky.maxLod = 0.0f;
        require(vkCreateSampler(device, &sky, nullptr, &skySampler), "create weather sky sampler");

        require(vkCreateSampler(device, &cloudInfo, nullptr, &cloudSampler), "create weather cloud sampler");
    }

    void createModules()
    {
        const ModuleSpec specs[6] = {
            {deferred_spv::weatherVSSky,
                sizeof(deferred_spv::weatherVSSky) / sizeof(std::uint32_t), "VSSky",
                VK_SHADER_STAGE_VERTEX_BIT},
            {deferred_spv::weatherPSSky,
                sizeof(deferred_spv::weatherPSSky) / sizeof(std::uint32_t), "PSSky",
                VK_SHADER_STAGE_FRAGMENT_BIT},
            {deferred_spv::weatherVSCloud,
                sizeof(deferred_spv::weatherVSCloud) / sizeof(std::uint32_t), "VSCloud",
                VK_SHADER_STAGE_VERTEX_BIT},
            {deferred_spv::weatherPSCloud,
                sizeof(deferred_spv::weatherPSCloud) / sizeof(std::uint32_t), "PSCloud",
                VK_SHADER_STAGE_FRAGMENT_BIT},
            {deferred_spv::weatherVSFull,
                sizeof(deferred_spv::weatherVSFull) / sizeof(std::uint32_t), "VSFull",
                VK_SHADER_STAGE_VERTEX_BIT},
            {deferred_spv::weatherPSFull,
                sizeof(deferred_spv::weatherPSFull) / sizeof(std::uint32_t), "PSFull",
                VK_SHADER_STAGE_FRAGMENT_BIT},
        };
        for (size_t i = 0; i < modules.size(); ++i)
        {
            check(specs[i].count != 0, "Vulkan DeferredWeather empty weather SPIR-V module");
            VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            info.codeSize = specs[i].count * sizeof(std::uint32_t);
            info.pCode = specs[i].words;
            VkShaderModule module = VK_NULL_HANDLE;
            require(vkCreateShaderModule(device, &info, nullptr, &module),
                "create weather shader module");
            modules[i] = module;
        }
    }

    // One set layout per pass with exactly the bindings that pass uses
    // (weatherVSSky b0->0; PSSky t0/t1/s0->4/5/16; PSCloud t2/t3/s1->6/7/17;
    // VSFull none; PSFull t4->8), matching compile_deferred.py CONTRACTS.
    void createLayouts()
    {
        const VkDescriptorSetLayoutBinding skyBindings[4] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {16, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        };
        // The dome constants reach the cloud draw through VSCloud only; the
        // reflected contract thins the cbuffer from PSCloud, so binding 0
        // is vertex-visible here.
        const VkDescriptorSetLayoutBinding cloudBindings[4] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
            {6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {17, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        };
        const VkDescriptorSetLayoutBinding fullBindings[1] = {
            {8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        };
        const VkDescriptorSetLayoutBinding* bindings[3] = {
            skyBindings, cloudBindings, fullBindings};
        const uint32_t counts[3] = {4, 4, 1};
        for (size_t i = 0; i < setLayouts.size(); ++i)
        {
            VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            info.bindingCount = counts[i];
            info.pBindings = bindings[i];
            VkDescriptorSetLayout layout = VK_NULL_HANDLE;
            require(vkCreateDescriptorSetLayout(device, &info, nullptr, &layout),
                "create weather descriptor set layout");
            setLayouts[i] = layout;

            VkPipelineLayoutCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            pipelineInfo.setLayoutCount = 1;
            pipelineInfo.pSetLayouts = &setLayouts[i];
            VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
            require(vkCreatePipelineLayout(device, &pipelineInfo, nullptr, &pipelineLayout),
                "create weather pipeline layout");
            pipelineLayouts[i] = pipelineLayout;
        }
    }

    // Sky and cloud draw the level_weather::Vertex stream (POSITION at 0,
    // TEXCOORD0 at 12, 24 bytes); the composite pass is a fullscreen
    // triangle from SV_VertexID. Clouds blend SRC_ALPHA / ONE_MINUS_SRC_ALPHA
    // on RGB with ONE / ZERO on alpha; sky and composite write unblended.
    // Depth disabled, cull none, dynamic full negative-height viewport.
    void createPipelines()
    {
        const VkDynamicState dynamics[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamicInfo{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamicInfo.dynamicStateCount = 2;
        dynamicInfo.pDynamicStates = dynamics;

        VkPipelineVertexInputStateCreateInfo vertexInput{
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        const VkVertexInputBindingDescription vertexBinding{
            0, sizeof(level_weather::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription vertexAttributes[2] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
        };

        VkPipelineInputAssemblyStateCreateInfo inputAssembly{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo viewportState{
            VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewportState.viewportCount = 1;
        viewportState.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rasterization{
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rasterization.polygonMode = VK_POLYGON_MODE_FILL;
        rasterization.cullMode = VK_CULL_MODE_NONE;
        rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rasterization.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo multisample{
            VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo depthStencil{
            VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        depthStencil.depthTestEnable = VK_FALSE;
        depthStencil.depthWriteEnable = VK_FALSE;
        depthStencil.stencilTestEnable = VK_FALSE;

        const VkPipelineColorBlendAttachmentState attachment = []()
        {
            VkPipelineColorBlendAttachmentState state{};
            state.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            return state;
        }();

        VkPipelineColorBlendStateCreateInfo blend{
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount = 1;

        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkFormat colorFormat = kAccumFormat;
        VkPipelineRenderingCreateInfo renderingInfo{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        renderingInfo.colorAttachmentCount = 1;
        renderingInfo.pColorAttachmentFormats = &colorFormat;

        struct PipelineSpec
        {
            size_t vsModule;
            const char* vsEntry;
            size_t psModule;
            const char* psEntry;
            size_t layout;
            uint32_t vertexAttributeCount;
            bool blended;
        };
        const PipelineSpec specs[3] = {
            {0, "VSSky", 1, "PSSky", 0, 2u, false},
            {2, "VSCloud", 3, "PSCloud", 1, 1u, true},
            {4, "VSFull", 5, "PSFull", 2, 0u, false},
        };
        for (size_t i = 0; i < pipelines.size(); ++i)
        {
            const PipelineSpec& spec = specs[i];
            stages[0].module = modules[spec.vsModule];
            stages[0].pName = spec.vsEntry;
            stages[1].module = modules[spec.psModule];
            stages[1].pName = spec.psEntry;

            if (spec.vertexAttributeCount > 0u)
            {
                vertexInput.vertexBindingDescriptionCount = 1;
                vertexInput.pVertexBindingDescriptions = &vertexBinding;
                vertexInput.vertexAttributeDescriptionCount = spec.vertexAttributeCount;
                vertexInput.pVertexAttributeDescriptions = vertexAttributes;
            }
            else
            {
                vertexInput.vertexBindingDescriptionCount = 0;
                vertexInput.pVertexBindingDescriptions = nullptr;
                vertexInput.vertexAttributeDescriptionCount = 0;
                vertexInput.pVertexAttributeDescriptions = nullptr;
            }

            VkPipelineColorBlendAttachmentState pipelineAttachment = attachment;
            if (spec.blended)
            {
                pipelineAttachment.blendEnable = VK_TRUE;
                pipelineAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
                pipelineAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                pipelineAttachment.colorBlendOp = VK_BLEND_OP_ADD;
                pipelineAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
                pipelineAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
                pipelineAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
            }
            blend.pAttachments = &pipelineAttachment;

            VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
            info.pNext = &renderingInfo;
            info.stageCount = 2;
            info.pStages = stages;
            info.pVertexInputState = &vertexInput;
            info.pInputAssemblyState = &inputAssembly;
            info.pViewportState = &viewportState;
            info.pRasterizationState = &rasterization;
            info.pMultisampleState = &multisample;
            info.pDepthStencilState = &depthStencil;
            info.pColorBlendState = &blend;
            info.pDynamicState = &dynamicInfo;
            info.layout = pipelineLayouts[spec.layout];

            VkPipeline pipeline = VK_NULL_HANDLE;
            require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline),
                "create weather pipeline");
            pipelines[i] = pipeline;
        }
    }

    // SpriteConstants of the display sprite (level_flare_shader.h, b0).
    struct DiscConstants
    {
        float viewProjection[16], corners[4][4], color[4];
    };
    static_assert(sizeof(DiscConstants) == 144);
    VkDescriptorSetLayout discSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout discLayout = VK_NULL_HANDLE;
    VkPipeline discPipeline = VK_NULL_HANDLE, moonPipeline = VK_NULL_HANDLE;
    VkDescriptorPool discPool = VK_NULL_HANDLE;

    void createDisc()
    {
        const VkDescriptorSetLayoutBinding bindings[3] = {
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT},
            {16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT},
            {48, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT}};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 3;
        setInfo.pBindings = bindings;
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &discSetLayout), "sun disc set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &discSetLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &discLayout), "sun disc pipeline layout");
        const VkFormat colors[1]{kAccumFormat};
        const VkPipelineColorBlendAttachmentState add[1]{{VK_TRUE, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE,
            VK_BLEND_OP_ADD, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, 0xf}};
        PipelineDesc desc;
        desc.vertex = {n7_spv::flare_VSMain, "VSMain"};
        desc.pixel = {n7_spv::flare_PSDisc, "PSDisc"};
        desc.layout = discLayout;
        desc.colors = colors;
        desc.blend = add;
        desc.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; // four corners, no index buffer
        discPipeline = graphicsPipeline(device, desc);
        desc.blend = {}; // effects_moon: no blending, the texel replaces the sky
        moonPipeline = graphicsPipeline(device, desc);
        const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, DeferredWeather::slotCount},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, DeferredWeather::slotCount},
            {VK_DESCRIPTOR_TYPE_SAMPLER, DeferredWeather::slotCount}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = DeferredWeather::slotCount;
        poolInfo.poolSizeCount = 3;
        poolInfo.pPoolSizes = sizes;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &discPool), "sun disc descriptor pool");
        for (std::unique_ptr<Slot>& slot : slots)
        {
            VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            allocate.descriptorPool = discPool;
            allocate.descriptorSetCount = 1;
            allocate.pSetLayouts = &discSetLayout;
            require(vkAllocateDescriptorSets(device, &allocate, &slot->discSet), "sun disc descriptor set");
        }
    }

    void drawSunDisc(VkCommandBuffer cmd, uint32_t slot, VkImageView target, VkExtent2D extent,
        const SunDisc& disc)
    {
        check(slot < DeferredWeather::slotCount, "Vulkan DeferredWeather invalid sun disc slot");
        check(disc.image != VK_NULL_HANDLE && disc.sampler != VK_NULL_HANDLE,
            "Vulkan DeferredWeather sun disc without an image or a sampler");
        Slot& slotState = *slots[slot];
        DiscConstants c{};
        std::memcpy(c.viewProjection, disc.viewProjection, sizeof(c.viewProjection));
        std::memcpy(c.corners, disc.corners, sizeof(c.corners));
        std::memcpy(c.color, disc.color, sizeof(c.color));
        slotState.discConstants.ensure(memoryProperties, sizeof(c), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        std::memcpy(slotState.discConstants.mapped, &c, sizeof(c));
        slotState.discConstants.flush();
        const VkDescriptorBufferInfo constants{slotState.discConstants.buffer, 0, sizeof(c)};
        const VkDescriptorImageInfo image = sampledImage(disc.image);
        VkDescriptorImageInfo sampler{};
        sampler.sampler = disc.sampler;
        const VkWriteDescriptorSet writes[3] = {
            writeSet(slotState.discSet, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &constants),
            writeSet(slotState.discSet, 16, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &image, nullptr),
            writeSet(slotState.discSet, 48, VK_DESCRIPTOR_TYPE_SAMPLER, &sampler, nullptr)};
        vkUpdateDescriptorSets(device, 3, writes, 0, nullptr);
        beginRendering(cmd, target, extent, VK_ATTACHMENT_LOAD_OP_LOAD, nullptr);
        setViewport(cmd, extent);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, disc.blend == 1u ? moonPipeline : discPipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, discLayout, 0, 1, &slotState.discSet, 0, nullptr);
        vkCmdDraw(cmd, 4, 1, 0, 0);
        vkCmdEndRendering(cmd);
    }

    void createSlots()
    {
        // Indirect storage: Slot owns device handles and is non-movable,
        // so the slots live behind unique_ptrs for the fixed lifetime of
        // the level generation.
        for (uint32_t i = 0; i < DeferredWeather::slotCount; ++i)
            slots.push_back(std::make_unique<Slot>(device));
        VkDescriptorPoolSize sizes[3] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 6},
            {VK_DESCRIPTOR_TYPE_SAMPLER, 2},
        };
        for (std::unique_ptr<Slot>& slotPointer : slots)
        {
            Slot& slot = *slotPointer;
            VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            info.maxSets = 3;
            info.poolSizeCount = 3;
            info.pPoolSizes = sizes;
            require(vkCreateDescriptorPool(device, &info, nullptr, &slot.pool),
                "create weather descriptor pool");
            VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            allocate.descriptorPool = slot.pool;
            allocate.descriptorSetCount = 3;
            allocate.pSetLayouts = setLayouts.data();
            require(vkAllocateDescriptorSets(device, &allocate, slot.sets.data()),
                "allocate weather descriptor sets");
        }
    }

    // ------------------------------------------------------------------
    // Packet validation: fail-closed level_weather semantics over the
    // borrowed packet, before any slot state is touched.
    // ------------------------------------------------------------------
    static bool finite16(const float* values)
    {
        for (uint32_t i = 0; i < 16u; ++i)
        {
            if (!std::isfinite(values[i]))
                return false;
        }
        return true;
    }

    static const vk_game::DeferredWeatherImage& imageRef(
        const vk_game::DeferredPacket& weatherPacket, uint32_t index, bool cube)
    {
        check(index != vk_game::deferredImageUnused,
            "Vulkan DeferredWeather weather layer references the unused image sentinel");
        check(weatherPacket.weatherImages != nullptr && index < weatherPacket.weatherImageCount,
            "Vulkan DeferredWeather weather layer references an out-of-range image index");
        const vk_game::DeferredWeatherImage& image = weatherPacket.weatherImages[index];
        check(image.cube == cube,
            "Vulkan DeferredWeather weather image cube flag does not match its layer role");
        checkImageShape(image);
        return image;
    }

    // Structural check shared by every referenced image, every frame:
    // name, format word, extent, byte span and nonzero claimed hash. The
    // FNV rehash over the borrowed bytes runs only for new cache entries.
    static void checkImageShape(const vk_game::DeferredWeatherImage& image)
    {
        check(image.name != nullptr && image.bytes != nullptr,
            "Vulkan DeferredWeather weather image carries null pointers");
        check(image.nameBytes >= 1u && image.nameBytes <= level_weather::detail::kMaxNameBytes,
            "Vulkan DeferredWeather weather image name length is out of range");
        check(std::memchr(image.name, 0, image.nameBytes) == nullptr,
            "Vulkan DeferredWeather weather image name contains an embedded NUL");
        check(image.hash != 0u, "Vulkan DeferredWeather weather image hash is zero");
        const uint64_t face = tightFaceBytes(image.format, image.edge);
        check(face != 0, "Vulkan DeferredWeather weather image shape is illegal");
        const uint32_t faces = image.cube ? 6u : 1u;
        check(face <= UINT64_MAX / faces, "Vulkan DeferredWeather weather image byte span overflows");
        check(static_cast<uint64_t>(image.byteCount) == face * faces,
            "Vulkan DeferredWeather weather image byte span does not match its frozen shape");
        check(static_cast<uint64_t>(image.byteCount) <= level_weather::detail::kMaxImageBytes,
            "Vulkan DeferredWeather weather image exceeds the frozen byte bound");
        const size_t extra = level_weather::detail::extraByteCount(
            static_cast<level_weather::Format>(image.format), image.edge, image.cube, image.extraLevels);
        check(extra != SIZE_MAX && image.mipByteCount == extra && (extra == 0u || image.mips != nullptr) &&
                static_cast<uint64_t>(image.byteCount) + extra <= level_weather::detail::kMaxImageBytes,
            "Vulkan DeferredWeather weather image mip chain does not match its level count");
    }

    static void validatePacket(const vk_game::DeferredPacket& weatherPacket)
    {
        check(weatherPacket.weatherActive, "Vulkan DeferredWeather packet weather is inactive");
        check(weatherPacket.weatherGeneration != 0u,
            "Vulkan DeferredWeather weather generation is zero");
        check(weatherPacket.generation == weatherPacket.weatherGeneration,
            "Vulkan DeferredWeather packet generation disagrees with the weather generation");
        check(std::isfinite(weatherPacket.weatherTime) && weatherPacket.weatherTime >= 0.0f,
            "Vulkan DeferredWeather weather time is not finite nonnegative");
        check(weatherPacket.weatherImages != nullptr || weatherPacket.weatherImageCount == 0u,
            "Vulkan DeferredWeather packet carries an image count without the image array");
        // The image array is compact over exactly the referenced entries:
        // two sky plus two environment cubes without clouds, plus two dome
        // maps with. The range is checked before any image indexing below.
        const uint32_t referencedImageLimit = weatherPacket.weatherClouds ? 6u : 4u;
        check(weatherPacket.weatherImages != nullptr &&
                weatherPacket.weatherImageCount >= 1u &&
                weatherPacket.weatherImageCount <= referencedImageLimit,
            "Vulkan DeferredWeather weather image count is out of range");

        // Sky layer: finite matrices, fixed hbox shape, nonzero-length
        // directions, in-bounds indices, two real cube references. The
        // packed color word is unchecked, exactly like level_weather.
        check(finite16(weatherPacket.weatherSky.wvp),
            "Vulkan DeferredWeather sky matrix carries a non-finite word");
        check(weatherPacket.weatherSky.vertexCount == kSkyVertices &&
                weatherPacket.weatherSky.vertices != nullptr,
            "Vulkan DeferredWeather sky vertex stream must carry exactly 12 vertices");
        check(weatherPacket.weatherSky.indexCount == kSkyIndices &&
                weatherPacket.weatherSky.indices != nullptr,
            "Vulkan DeferredWeather sky index stream must carry exactly 60 indices");
        for (uint32_t i = 0; i < weatherPacket.weatherSky.vertexCount; ++i)
        {
            const level_weather::Vertex& vertex = weatherPacket.weatherSky.vertices[i];
            check(std::isfinite(vertex.position[0]) && std::isfinite(vertex.position[1]) &&
                    std::isfinite(vertex.position[2]),
                "Vulkan DeferredWeather sky vertex position is not finite");
            check(std::isfinite(vertex.direction[0]) && std::isfinite(vertex.direction[1]) &&
                    std::isfinite(vertex.direction[2]),
                "Vulkan DeferredWeather sky vertex direction is not finite");
            const double x = vertex.direction[0];
            const double y = vertex.direction[1];
            const double z = vertex.direction[2];
            check(x * x + y * y + z * z > 0.0,
                "Vulkan DeferredWeather sky vertex direction is zero-length");
        }
        for (uint32_t i = 0; i < weatherPacket.weatherSky.indexCount; ++i)
        {
            check(weatherPacket.weatherSky.indices[i] < weatherPacket.weatherSky.vertexCount,
                "Vulkan DeferredWeather sky index is out of bounds");
        }
        imageRef(weatherPacket, weatherPacket.weatherSky.images[0], true);
        imageRef(weatherPacket, weatherPacket.weatherSky.images[1], true);

        // Dome layer and cloud flag consistency, exactly level_weather
        // semantics: no clouds means no dome geometry, no dome images and
        // zero wind; clouds means 3..65535 vertices with zero directions
        // and nonnegative y, 3..393216 indices (multiple of three) and
        // two real 2D references.
        check(finite16(weatherPacket.weatherDome.wvp),
            "Vulkan DeferredWeather dome matrix carries a non-finite word");
        if (!weatherPacket.weatherClouds)
        {
            check(weatherPacket.weatherWind == 0u,
                "Vulkan DeferredWeather wind word must be zero without clouds");
            check(weatherPacket.weatherDome.vertexCount == 0u &&
                    weatherPacket.weatherDome.indexCount == 0u,
                "Vulkan DeferredWeather dome must be empty without clouds");
            check(weatherPacket.weatherDome.images[0] == vk_game::deferredImageUnused &&
                    weatherPacket.weatherDome.images[1] == vk_game::deferredImageUnused,
                "Vulkan DeferredWeather dome images must be unused without clouds");
        }
        else
        {
            check(weatherPacket.weatherDome.vertexCount >= 3u &&
                    weatherPacket.weatherDome.vertexCount <= 65535u &&
                    weatherPacket.weatherDome.vertices != nullptr,
                "Vulkan DeferredWeather dome vertex count is out of range");
            check(weatherPacket.weatherDome.indexCount >= 3u &&
                    weatherPacket.weatherDome.indexCount <= 393216u &&
                    weatherPacket.weatherDome.indexCount % 3u == 0u &&
                    weatherPacket.weatherDome.indices != nullptr,
                "Vulkan DeferredWeather dome index count is out of range");
            for (uint32_t i = 0; i < weatherPacket.weatherDome.vertexCount; ++i)
            {
                const level_weather::Vertex& vertex = weatherPacket.weatherDome.vertices[i];
                check(std::isfinite(vertex.position[0]) && std::isfinite(vertex.position[1]) &&
                        std::isfinite(vertex.position[2]),
                    "Vulkan DeferredWeather dome vertex position is not finite");
                check(vertex.direction[0] == 0.0f && vertex.direction[1] == 0.0f &&
                        vertex.direction[2] == 0.0f,
                    "Vulkan DeferredWeather dome vertex direction must be zero");
                check(vertex.position[1] >= 0.0f,
                    "Vulkan DeferredWeather dome vertex must sit above the horizon");
            }
            for (uint32_t i = 0; i < weatherPacket.weatherDome.indexCount; ++i)
            {
                check(weatherPacket.weatherDome.indices[i] < weatherPacket.weatherDome.vertexCount,
                    "Vulkan DeferredWeather dome index is out of bounds");
            }
            imageRef(weatherPacket, weatherPacket.weatherDome.images[0], false);
            imageRef(weatherPacket, weatherPacket.weatherDome.images[1], false);
        }

        // Both environment cubes are required on every active view; sharing
        // one image entry is allowed (content-addressed cache).
        imageRef(weatherPacket, weatherPacket.weatherEnvironment[0], true);
        imageRef(weatherPacket, weatherPacket.weatherEnvironment[1], true);
    }

    // One shared pass over every frame-independent structural check, called
    // by record() and by the CPU-only DeferredWeather::validate(): the full
    // packet validation, the vertex/index stream bounds, the compact image
    // array coverage (aliasing allowed), and the borrowed-byte rehash
    // including stale hits. The ordered 4-or-6 image references come back
    // for the record() staging preflight; format/edge/face arithmetic is
    // guarded by the shape checks before any hash runs.
    static void validateWeatherPacket(const vk_game::DeferredPacket& weatherPacket,
        uint32_t (&orderedIndices)[6], size_t& refCount)
    {
        validatePacket(weatherPacket);

        const uint64_t skyVertexBytes =
            static_cast<uint64_t>(weatherPacket.weatherSky.vertexCount) *
            sizeof(level_weather::Vertex);
        const uint64_t domeVertexBytes =
            static_cast<uint64_t>(weatherPacket.weatherDome.vertexCount) *
            sizeof(level_weather::Vertex);
        const uint64_t skyIndexBytes =
            static_cast<uint64_t>(weatherPacket.weatherSky.indexCount) * sizeof(uint16_t);
        const uint64_t domeIndexBytes =
            static_cast<uint64_t>(weatherPacket.weatherDome.indexCount) * sizeof(uint16_t);
        check(skyVertexBytes + domeVertexBytes <= kMaxVertexBytes,
            "Vulkan DeferredWeather vertex stream exceeds its bound");
        check(skyIndexBytes + domeIndexBytes <= kMaxIndexBytes,
            "Vulkan DeferredWeather index stream exceeds its bound");

        refCount = 0;
        orderedIndices[refCount++] = weatherPacket.weatherSky.images[0];
        orderedIndices[refCount++] = weatherPacket.weatherSky.images[1];
        if (weatherPacket.weatherClouds)
        {
            orderedIndices[refCount++] = weatherPacket.weatherDome.images[0];
            orderedIndices[refCount++] = weatherPacket.weatherDome.images[1];
        }
        orderedIndices[refCount++] = weatherPacket.weatherEnvironment[0];
        orderedIndices[refCount++] = weatherPacket.weatherEnvironment[1];

        // Every compact array entry must be referenced by some layer;
        // aliasing (several roles naming one entry) stays allowed. All
        // ordered indices are already in range through imageRef above.
        bool referenced[6] = {};
        for (size_t i = 0; i < refCount; ++i)
            referenced[orderedIndices[i]] = true;
        for (uint32_t i = 0; i < weatherPacket.weatherImageCount; ++i)
        {
            check(referenced[i],
                "Vulkan DeferredWeather packet carries unreferenced weather images");
        }

        // Borrowed bytes are rehashed even on cache hits (stale bytes under
        // an unchanged name and hash word fail closed), once per unique
        // index and only after the format/edge/face arithmetic above has
        // been guarded.
        uint32_t verifiedIndices[6]{};
        size_t verifiedCount = 0;
        for (size_t i = 0; i < refCount; ++i)
        {
            const uint32_t idx = orderedIndices[i];
            bool seen = false;
            for (size_t v = 0; v < verifiedCount; ++v)
            {
                if (verifiedIndices[v] == idx)
                {
                    seen = true;
                    break;
                }
            }
            if (seen)
                continue;
            const vk_game::DeferredWeatherImage& img = weatherPacket.weatherImages[idx];
            const uint64_t hashed = level_weather::hashBytes(
                reinterpret_cast<const uint8_t*>(img.bytes), img.byteCount);
            check(hashed == img.hash,
                "Vulkan DeferredWeather weather image bytes do not hash to the packet hash");
            verifiedIndices[verifiedCount++] = idx;
        }
    }

    // ------------------------------------------------------------------
    // Texture cache: content-addressed retention with per-slot retire
    // tracking and bounded eviction.
    // ------------------------------------------------------------------
    // The caller's fence wait before this slot's epoch retired every
    // earlier submission of this slot, so its outstanding references can
    // be released before the eviction scan.
    void retireSlot(uint32_t slot) noexcept
    {
        for (auto& pair : cache)
            pair.second.pendingUse[slot].reset();
    }

    void evictToBoundsForIncoming(size_t incomingCount, uint64_t incomingBytes)
    {
        while (cache.size() + incomingCount > kMaxImages ||
            cacheBytes + incomingBytes > kMaxCacheBytes)
        {
            auto victim = cache.end();
            for (auto it = cache.begin(); it != cache.end(); ++it)
            {
                if (!it->second.retired())
                    continue;
                if (victim == cache.end() ||
                    it->second.lastSerial < victim->second.lastSerial ||
                    (it->second.lastSerial == victim->second.lastSerial &&
                        it->second.lastUseOrder < victim->second.lastUseOrder))
                {
                    victim = it;
                }
            }
            check(victim != cache.end(),
                "Vulkan DeferredWeather texture cache exceeds bounds with every entry in flight");
            cacheBytes -= victim->second.bytes;
            victim->second.destroy(device);
            cache.erase(victim);
        }
    }

    // Creates one device-local image with the file's levels (six faces for
    // cubes, one for cloud maps) plus its view. A throw releases everything
    // this call created; the cache never holds a partial entry.
    Entry createEntry(const vk_game::DeferredWeatherImage& image)
    {
        const VkFormat format = weatherFormat(image.format);
        const uint32_t faces = image.cube ? 6u : 1u;
        const uint64_t bytes = static_cast<uint64_t>(image.byteCount) + image.mipByteCount;

        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {image.edge, image.edge, 1};
        info.mipLevels = 1u + image.extraLevels;
        info.arrayLayers = faces;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = kWeatherImageUsage;
        info.flags = image.cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkImage newImage = VK_NULL_HANDLE;
        require(vkCreateImage(device, &info, nullptr, &newImage), "create weather texture");

        VkDeviceMemory newMemory = VK_NULL_HANDLE;
        VkImageView newView = VK_NULL_HANDLE;
        try
        {
            VkMemoryRequirements requirements{};
            vkGetImageMemoryRequirements(device, newImage, &requirements);
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocation.allocationSize = requirements.size;
            allocation.memoryTypeIndex = memoryType(memoryProperties, requirements.memoryTypeBits,
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            require(vkAllocateMemory(device, &allocation, nullptr, &newMemory),
                "allocate weather texture");
            require(vkBindImageMemory(device, newImage, newMemory, 0), "bind weather texture");

            VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            viewInfo.image = newImage;
            viewInfo.viewType = image.cube ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_2D;
            viewInfo.format = format;
            viewInfo.subresourceRange = kColorRange;
            viewInfo.subresourceRange.layerCount = faces;
            viewInfo.subresourceRange.levelCount = 1u + image.extraLevels;
            require(vkCreateImageView(device, &viewInfo, nullptr, &newView),
                "create weather texture view");
        }
        catch (...)
        {
            if (newView != VK_NULL_HANDLE)
                vkDestroyImageView(device, newView, nullptr);
            if (newMemory != VK_NULL_HANDLE)
                vkFreeMemory(device, newMemory, nullptr);
            vkDestroyImage(device, newImage, nullptr);
            throw;
        }

        Entry entry;
        entry.image = newImage;
        entry.memory = newMemory;
        entry.view = newView;
        entry.bytes = bytes;
        return entry;
    }

    // Records one tight upload of every level through the slot's pre-ensured staging
    // arena at its precomputed 16-byte / BC-block-aligned offset.
    void uploadImage(const Entry& entry, const vk_game::DeferredWeatherImage& image,
        const vkwsi::Frame& frame, uint32_t slot, uint64_t stagingOffset, uint64_t total)
    {
        Slot& slotState = *slots[slot];
        const uint32_t faces = image.cube ? 6u : 1u;
        const uint64_t face = tightFaceBytes(image.format, image.edge);
        check(face != 0u && total == face * faces + image.mipByteCount,
            "Vulkan DeferredWeather upload size mismatch");
        check(stagingOffset <= static_cast<uint64_t>(slotState.staging.capacity) &&
                total <= static_cast<uint64_t>(slotState.staging.capacity) - stagingOffset,
            "Vulkan DeferredWeather staging arena capacity exceeded");

        uint8_t* destination = slotState.staging.mapped + stagingOffset;
        std::memcpy(destination, image.bytes, static_cast<size_t>(image.byteCount));
        if (image.mipByteCount != 0u)
            std::memcpy(destination + image.byteCount, image.mips, static_cast<size_t>(image.mipByteCount));

        const VkDeviceSize base = static_cast<VkDeviceSize>(stagingOffset);
        VkCommandBuffer cmd = frame.cmd;

        // Fresh image: UNDEFINED -> transfer destination before the face
        // copies (all uploads stay outside rendering scopes).
        VkImageMemoryBarrier2 toTransfer{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        toTransfer.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
        toTransfer.srcAccessMask = VK_ACCESS_2_NONE;
        toTransfer.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        toTransfer.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.image = entry.image;
        toTransfer.subresourceRange = kColorRange;
        toTransfer.subresourceRange.layerCount = faces;
        toTransfer.subresourceRange.levelCount = 1u + image.extraLevels;
        VkDependencyInfo toTransferDependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        toTransferDependency.imageMemoryBarrierCount = 1;
        toTransferDependency.pImageMemoryBarriers = &toTransfer;
        vkCmdPipelineBarrier2(cmd, &toTransferDependency);

        for (uint32_t faceIndex = 0; faceIndex < faces; ++faceIndex)
        {
            VkBufferImageCopy copy{};
            copy.bufferOffset =
                base + static_cast<VkDeviceSize>(faceIndex) * static_cast<VkDeviceSize>(face);
            copy.bufferRowLength = 0; // tightly packed rows, block rows for BC
            copy.bufferImageHeight = 0;
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, faceIndex, 1};
            copy.imageExtent = {image.edge, image.edge, 1};
            vkCmdCopyBufferToImage(cmd, slotState.staging.buffer, entry.image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        }
        // The further levels follow all the level-0 faces, face by face.
        uint64_t at = face * faces;
        for (uint32_t faceIndex = 0; faceIndex < faces; ++faceIndex)
        {
            for (uint32_t level = 1; level <= image.extraLevels; ++level)
            {
                const uint32_t side = image.edge >> level;
                VkBufferImageCopy copy{};
                copy.bufferOffset = base + static_cast<VkDeviceSize>(at);
                copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, faceIndex, 1};
                copy.imageExtent = {side, side, 1};
                vkCmdCopyBufferToImage(cmd, slotState.staging.buffer, entry.image,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
                at += level_weather::detail::extraByteCount(static_cast<level_weather::Format>(image.format),
                          image.edge, false, level) -
                    level_weather::detail::extraByteCount(
                        static_cast<level_weather::Format>(image.format), image.edge, false, level - 1);
            }
        }

        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = entry.image;
        barrier.subresourceRange = kColorRange;
        barrier.subresourceRange.layerCount = faces;
        barrier.subresourceRange.levelCount = 1u + image.extraLevels;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(cmd, &dependency);
    }

    // ------------------------------------------------------------------
    // Slot buffers and descriptors.
    // ------------------------------------------------------------------
    void fillConstants(const vk_game::DeferredPacket& weatherPacket, uint32_t slot)
    {
        Slot& slotState = *slots[slot];
        slotState.constants.ensure(memoryProperties, static_cast<VkDeviceSize>(kConstantsBytes),
            VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        level_weather::Constants layers[2]{};
        std::memcpy(layers[0].wvp, weatherPacket.weatherSky.wvp, sizeof(layers[0].wvp));
        layers[0].color = weatherPacket.weatherSky.color;
        layers[0].wind = 0;
        layers[0].time = 0.0f;
        std::memcpy(layers[1].wvp, weatherPacket.weatherDome.wvp, sizeof(layers[1].wvp));
        layers[1].color = weatherPacket.weatherDome.color;
        layers[1].wind = weatherPacket.weatherWind;
        layers[1].time = weatherPacket.weatherTime;
        std::memcpy(slotState.constants.mapped, layers, sizeof(layers));
        slotState.constants.flush();
    }

    void fillGeometry(const vk_game::DeferredPacket& weatherPacket, uint32_t slot)
    {
        Slot& slotState = *slots[slot];
        const uint64_t skyVertexBytes =
            static_cast<uint64_t>(weatherPacket.weatherSky.vertexCount) *
            sizeof(level_weather::Vertex);
        const uint64_t domeVertexBytes =
            static_cast<uint64_t>(weatherPacket.weatherDome.vertexCount) *
            sizeof(level_weather::Vertex);
        const uint64_t skyIndexBytes =
            static_cast<uint64_t>(weatherPacket.weatherSky.indexCount) * sizeof(uint16_t);
        const uint64_t domeIndexBytes =
            static_cast<uint64_t>(weatherPacket.weatherDome.indexCount) * sizeof(uint16_t);
        check(skyVertexBytes + domeVertexBytes <= kMaxVertexBytes,
            "Vulkan DeferredWeather vertex stream exceeds its bound");
        check(skyIndexBytes + domeIndexBytes <= kMaxIndexBytes,
            "Vulkan DeferredWeather index stream exceeds its bound");

        slotState.vertex.ensure(memoryProperties,
            static_cast<VkDeviceSize>(skyVertexBytes + domeVertexBytes),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        std::memcpy(slotState.vertex.mapped, weatherPacket.weatherSky.vertices,
            static_cast<size_t>(skyVertexBytes));
        if (domeVertexBytes != 0u)
        {
            std::memcpy(slotState.vertex.mapped + skyVertexBytes, weatherPacket.weatherDome.vertices,
                static_cast<size_t>(domeVertexBytes));
        }
        slotState.vertex.flush();

        slotState.index.ensure(memoryProperties,
            static_cast<VkDeviceSize>(skyIndexBytes + domeIndexBytes),
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        std::memcpy(slotState.index.mapped, weatherPacket.weatherSky.indices,
            static_cast<size_t>(skyIndexBytes));
        if (domeIndexBytes != 0u)
        {
            std::memcpy(slotState.index.mapped + skyIndexBytes, weatherPacket.weatherDome.indices,
                static_cast<size_t>(domeIndexBytes));
        }
        slotState.index.flush();
    }

    static VkWriteDescriptorSet writeSet(VkDescriptorSet set, uint32_t binding,
        VkDescriptorType type, const VkDescriptorImageInfo* image,
        const VkDescriptorBufferInfo* buffer)
    {
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set;
        write.dstBinding = binding;
        write.descriptorCount = 1;
        write.descriptorType = type;
        write.pImageInfo = image;
        write.pBufferInfo = buffer;
        return write;
    }

    static VkDescriptorImageInfo sampledImage(VkImageView view)
    {
        VkDescriptorImageInfo info{};
        info.imageView = view;
        info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        return info;
    }

    // Separate descriptors for exactly the bindings each pass uses; the
    // slot is retired, so its sets are free to be rewritten here.
    void fillDescriptors(uint32_t slot, const VkImageView* skyViews, const VkImageView* cloudViews,
        VkImageView accumView)
    {
        Slot& slotState = *slots[slot];

        VkDescriptorBufferInfo skyConstants{slotState.constants.buffer, 0, kLayerConstantsBytes};
        VkDescriptorImageInfo skyImages[2] = {sampledImage(skyViews[0]), sampledImage(skyViews[1])};
        VkDescriptorImageInfo skySamplerInfo{};
        skySamplerInfo.sampler = skySampler;
        const VkWriteDescriptorSet skyWrites[4] = {
            writeSet(slotState.sets[0], 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &skyConstants),
            writeSet(slotState.sets[0], 4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &skyImages[0], nullptr),
            writeSet(slotState.sets[0], 5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &skyImages[1], nullptr),
            writeSet(slotState.sets[0], 16, VK_DESCRIPTOR_TYPE_SAMPLER, &skySamplerInfo, nullptr),
        };
        vkUpdateDescriptorSets(device, 4, skyWrites, 0, nullptr);

        if (cloudViews != nullptr)
        {
            VkDescriptorBufferInfo domeConstants{slotState.constants.buffer, kLayerConstantsBytes,
                kLayerConstantsBytes};
            VkDescriptorImageInfo cloudImages[2] = {sampledImage(cloudViews[0]),
                sampledImage(cloudViews[1])};
            VkDescriptorImageInfo cloudSamplerInfo{};
            cloudSamplerInfo.sampler = cloudSampler;
            const VkWriteDescriptorSet cloudWrites[4] = {
                writeSet(slotState.sets[1], 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr,
                    &domeConstants),
                writeSet(slotState.sets[1], 6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &cloudImages[0],
                    nullptr),
                writeSet(slotState.sets[1], 7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &cloudImages[1],
                    nullptr),
                writeSet(slotState.sets[1], 17, VK_DESCRIPTOR_TYPE_SAMPLER, &cloudSamplerInfo,
                    nullptr),
            };
            vkUpdateDescriptorSets(device, 4, cloudWrites, 0, nullptr);
        }

        VkDescriptorImageInfo accumImage = sampledImage(accumView);
        const VkWriteDescriptorSet fullWrites[1] = {
            writeSet(slotState.sets[2], 8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &accumImage, nullptr),
        };
        vkUpdateDescriptorSets(device, 1, fullWrites, 0, nullptr);
    }

    // ------------------------------------------------------------------
    // Rendering: three dynamic rendering scopes, barriers outside
    // rendering, full negative-height viewport and scissor.
    // ------------------------------------------------------------------
    static void beginRendering(VkCommandBuffer cmd, VkImageView attachment,
        VkExtent2D extent, VkAttachmentLoadOp load, const VkClearValue* clear)
    {
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = attachment;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = load;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        if (clear != nullptr)
            color.clearValue = *clear;
        VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
        info.renderArea.extent = extent;
        info.layerCount = 1;
        info.colorAttachmentCount = 1;
        info.pColorAttachments = &color;
        vkCmdBeginRendering(cmd, &info);
    }

    void render(const vkwsi::Frame& frame, uint32_t slot, LightTargets& targets, bool clouds,
        uint32_t domeIndices, const SunDisc* disc)
    {
        Slot& slotState = *slots[slot];
        VkCommandBuffer cmd = frame.cmd;

        const VkImageView accumView = targets.view(LightTargets::Plane::Accum);
        const VkImageView sceneView = targets.view(LightTargets::Plane::Scene);
        VkDeviceSize vertexOffset = 0;

        const float height = static_cast<float>(frame.extent.height);
        const float width = static_cast<float>(frame.extent.width);
        const VkViewport viewport{0.0f, height, width, -height, 0.0f, 1.0f};
        const VkRect2D scissor{{0, 0}, {frame.extent.width, frame.extent.height}};

        VkClearValue clearBlack{};
        clearBlack.color = {{0.0f, 0.0f, 0.0f, 0.0f}};

        // Sky into Accum. The load-op clear mirrors the DX12 scratch
        // zero-clear so uncovered pixels composite as black; the hbox
        // draw itself follows the DX12 record order.
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        beginRendering(cmd, accumView, frame.extent, VK_ATTACHMENT_LOAD_OP_CLEAR, &clearBlack);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines[0]);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayouts[0], 0, 1,
            &slotState.sets[0], 0, nullptr);
        vkCmdBindVertexBuffers(cmd, 0, 1, &slotState.vertex.buffer, &vertexOffset);
        vkCmdBindIndexBuffer(cmd, slotState.index.buffer, 0, VK_INDEX_TYPE_UINT16);
        vkCmdDrawIndexed(cmd, kSkyIndices, 1, 0, 0, 0);
        vkCmdEndRendering(cmd);

        if (disc)
        {
            targets.toAttachment(cmd, LightTargets::Plane::Accum); // after the sky's writes
            drawSunDisc(cmd, slot, accumView, frame.extent, *disc);
        }

        if (targets.sampled())
            targets.snapshot(cmd, LightTargets::Snapshot::Sky);

        // Explicit colour->colour WAW ordering before the cloud LOAD,
        // recorded even when unsampled or when no clouds are present.
        targets.toAttachment(cmd, LightTargets::Plane::Accum);

        if (clouds)
        {
            beginRendering(cmd, accumView, frame.extent, VK_ATTACHMENT_LOAD_OP_LOAD, nullptr);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines[1]);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayouts[1], 0, 1,
                &slotState.sets[1], 0, nullptr);
            vkCmdBindVertexBuffers(cmd, 0, 1, &slotState.vertex.buffer, &vertexOffset);
            vkCmdBindIndexBuffer(cmd, slotState.index.buffer, 0, VK_INDEX_TYPE_UINT16);
            // Dome indices follow the sky block; dome vertices follow the
            // 12 hbox rows, exactly like the DX12 record offsets.
            vkCmdDrawIndexed(cmd, domeIndices, 1, kSkyIndices,
                static_cast<int32_t>(kSkyVertices), 0);
            vkCmdEndRendering(cmd);
        }

        if (targets.sampled())
            targets.snapshot(cmd, LightTargets::Snapshot::Weather);

        // Scratch to sampled, then composite into Scene. Scene is never
        // cleared; PSFull overwrites every pixel and discards nothing.
        targets.toSampled(cmd, LightTargets::Plane::Accum);
        beginRendering(cmd, sceneView, frame.extent, VK_ATTACHMENT_LOAD_OP_LOAD, nullptr);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines[2]);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayouts[2], 0, 1,
            &slotState.sets[2], 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
    }

    // ------------------------------------------------------------------
    // record: validation first, then mutation, then rendering.
    // ------------------------------------------------------------------
    std::array<VkImageView, 2> record(const vkwsi::Frame& frame, LightTargets& targets,
        const vk_game::DeferredPacket& weatherPacket, const SunDisc* disc)
    {
        const uint32_t slot = frame.slot;

        check(frame.cmd != VK_NULL_HANDLE, "Vulkan DeferredWeather record without a command buffer");
        check(slot < DeferredWeather::slotCount, "Vulkan DeferredWeather invalid frame slot");
        check(frame.extent.width != 0u && frame.extent.height != 0u &&
                frame.extent.width <= DeferredWeather::maxDimension &&
                frame.extent.height <= DeferredWeather::maxDimension &&
                static_cast<uint64_t>(frame.extent.width) * frame.extent.height <=
                    DeferredWeather::maxPixels,
            "Vulkan DeferredWeather invalid frame extent");
        check(targets.slot() == frame.slot,
            "Vulkan DeferredWeather frame slot does not match the light targets epoch");
        check(targets.width() == frame.extent.width && targets.height() == frame.extent.height,
            "Vulkan DeferredWeather frame extent does not match the light targets epoch");
        check(targets.serial() == frame.serial,
            "Vulkan DeferredWeather frame serial does not match the light targets epoch");
        check(!targets.pending(),
            "Vulkan DeferredWeather light targets still hold a pending drain");
        check(!lastSerial[slot].has_value() || frame.serial > *lastSerial[slot],
            "Vulkan DeferredWeather frame serial is not strictly increasing for this slot");
        // Binding the views validates the targets epoch and fails closed
        // when the caller skipped prepare/beginFrame.
        check(targets.view(LightTargets::Plane::Accum) != VK_NULL_HANDLE,
            "Vulkan DeferredWeather accum view is missing");
        check(targets.view(LightTargets::Plane::Scene) != VK_NULL_HANDLE,
            "Vulkan DeferredWeather scene view is missing");

        // Full structural packet validation before any mutation: shapes,
        // generations, geometry bounds, compact image array coverage and
        // the borrowed-byte rehash including stale hits — the same checks
        // DeferredWeather::validate exposes before acquire. The ordered
        // references come back for the staging and cache preflight below.
        uint32_t orderedIndices[6]{};
        size_t refCount = 0;
        validateWeatherPacket(weatherPacket, orderedIndices, refCount);
        const bool clouds = weatherPacket.weatherClouds;

        const uint64_t skyVertexBytes =
            static_cast<uint64_t>(weatherPacket.weatherSky.vertexCount) *
            sizeof(level_weather::Vertex);
        const uint64_t domeVertexBytes =
            static_cast<uint64_t>(weatherPacket.weatherDome.vertexCount) *
            sizeof(level_weather::Vertex);
        const uint64_t skyIndexBytes =
            static_cast<uint64_t>(weatherPacket.weatherSky.indexCount) * sizeof(uint16_t);
        const uint64_t domeIndexBytes =
            static_cast<uint64_t>(weatherPacket.weatherDome.indexCount) * sizeof(uint16_t);

        // Preflight the 16-byte/BC-aligned staging slices and the cache
        // capacity before any mutation: deduplicate references by key and
        // resolve cache hits.
        struct UniqueRef
        {
            ImageKey key;
            uint32_t packetIndex = 0;
            bool isHit = false;
            std::unordered_map<ImageKey, Entry, ImageKeyHash>::iterator hitIt{};
            uint64_t stagingOffset = 0;
            uint64_t stagingBytes = 0;
            VkImageView resolvedView = VK_NULL_HANDLE;
        };
        std::vector<UniqueRef> uniqueRefs;
        uniqueRefs.reserve(refCount);
        size_t refToUnique[6]{};

        for (size_t i = 0; i < refCount; ++i)
        {
            const uint32_t idx = orderedIndices[i];
            const vk_game::DeferredWeatherImage& img = weatherPacket.weatherImages[idx];
            ImageKey key;
            key.name.assign(img.name, img.nameBytes);
            key.hash = img.hash;
            key.format = img.format;
            key.edge = img.edge;
            key.cube = img.cube;
            key.extraLevels = img.extraLevels;

            size_t foundUnique = uniqueRefs.size();
            for (size_t u = 0; u < uniqueRefs.size(); ++u)
            {
                if (uniqueRefs[u].key == key)
                {
                    foundUnique = u;
                    break;
                }
            }
            if (foundUnique == uniqueRefs.size())
            {
                UniqueRef uref;
                uref.key = std::move(key);
                uref.packetIndex = idx;
                const auto it = cache.find(uref.key);
                if (it != cache.end())
                {
                    uref.isHit = true;
                    uref.hitIt = it;
                    uref.resolvedView = it->second.view;
                }
                uniqueRefs.push_back(std::move(uref));
            }
            refToUnique[i] = foundUnique;
        }

        uint64_t stagingNeeded = 0;
        size_t missCount = 0;
        uint64_t missBytes = 0;
        for (UniqueRef& uref : uniqueRefs)
        {
            if (uref.isHit)
                continue;
            const vk_game::DeferredWeatherImage& img =
                weatherPacket.weatherImages[uref.packetIndex];
            const uint64_t face = tightFaceBytes(img.format, img.edge);
            const uint32_t faces = img.cube ? 6u : 1u;
            const uint64_t total = face * faces + img.mipByteCount;
            const uint64_t blockAlign = blockAlignment(img.format);

            const uint64_t rem = stagingNeeded % 16ull;
            const uint64_t pad = (rem == 0ull) ? 0ull : (16ull - rem);
            check(stagingNeeded <= kMaxStagingBytes - pad,
                "Vulkan DeferredWeather staging arena exceeds its bound");
            const uint64_t offset = stagingNeeded + pad;
            check((offset % 16ull) == 0ull && (offset % blockAlign) == 0ull &&
                    (face % blockAlign) == 0ull,
                "Vulkan DeferredWeather staging alignment invalid");
            check(total <= kMaxStagingBytes && offset <= kMaxStagingBytes - total,
                "Vulkan DeferredWeather staging arena exceeds its bound");
            uref.stagingOffset = offset;
            uref.stagingBytes = total;
            stagingNeeded = offset + total;

            ++missCount;
            check(missBytes <= kMaxCacheBytes - total,
                "Vulkan DeferredWeather texture cache exceeds bounds with every entry in flight");
            missBytes += total;
        }

        size_t pinnedCount = 0;
        uint64_t pinnedBytes = 0;
        for (auto it = cache.begin(); it != cache.end(); ++it)
        {
            bool hitInFrame = false;
            for (const UniqueRef& uref : uniqueRefs)
            {
                if (uref.isHit && uref.hitIt == it)
                {
                    hitInFrame = true;
                    break;
                }
            }
            if (hitInFrame || it->second.inUseByOtherSlot(slot))
            {
                ++pinnedCount;
                pinnedBytes += it->second.bytes;
            }
        }
        check(pinnedCount <= kMaxImages && missCount <= kMaxImages - pinnedCount,
            "Vulkan DeferredWeather texture cache exceeds bounds with every entry in flight");
        check(pinnedBytes <= kMaxCacheBytes && missBytes <= kMaxCacheBytes - pinnedBytes,
            "Vulkan DeferredWeather texture cache exceeds bounds with every entry in flight");

        // ---- mutation starts here: ensure slot buffers and allocate GPU images ----
        Slot& slotState = *slots[slot];
        if (stagingNeeded > 0u)
        {
            slotState.staging.ensure(memoryProperties, static_cast<VkDeviceSize>(stagingNeeded),
                VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        }
        slotState.constants.ensure(memoryProperties, static_cast<VkDeviceSize>(kConstantsBytes),
            VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        slotState.vertex.ensure(memoryProperties,
            static_cast<VkDeviceSize>(skyVertexBytes + domeVertexBytes),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        slotState.index.ensure(memoryProperties,
            static_cast<VkDeviceSize>(skyIndexBytes + domeIndexBytes),
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT);

        struct PendingMiss
        {
            size_t uniqueIndex = 0;
            ImageKey key;
            Entry entry;
        };
        struct PendingMissGuard
        {
            VkDevice owner = VK_NULL_HANDLE;
            std::vector<PendingMiss>& items;
            ~PendingMissGuard() noexcept
            {
                for (PendingMiss& item : items)
                    item.entry.destroy(owner);
            }
        };
        std::vector<PendingMiss> pendingMisses;
        pendingMisses.reserve(missCount);
        PendingMissGuard missGuard{device, pendingMisses};
        for (size_t u = 0; u < uniqueRefs.size(); ++u)
        {
            if (uniqueRefs[u].isHit)
                continue;
            const vk_game::DeferredWeatherImage& img =
                weatherPacket.weatherImages[uniqueRefs[u].packetIndex];
            PendingMiss miss;
            miss.uniqueIndex = u;
            miss.key = uniqueRefs[u].key;
            miss.entry = createEntry(img);
            pendingMisses.push_back(std::move(miss));
        }

        // Commit cache state: retire this slot, pin hits BEFORE eviction,
        // evict only safe retired victims, then insert misses already pinned.
        retireSlot(slot);
        for (UniqueRef& uref : uniqueRefs)
        {
            if (uref.isHit)
            {
                uref.hitIt->second.pendingUse[slot] = frame.serial;
                uref.hitIt->second.lastSerial = frame.serial;
                uref.hitIt->second.lastUseOrder = ++useSequence;
            }
        }
        evictToBoundsForIncoming(missCount, missBytes);

        for (PendingMiss& miss : pendingMisses)
        {
            miss.entry.pendingUse[slot] = frame.serial;
            miss.entry.lastSerial = frame.serial;
            miss.entry.lastUseOrder = ++useSequence;
            const uint64_t bytes = miss.entry.bytes;
            const auto inserted = cache.emplace(std::move(miss.key), std::move(miss.entry));
            check(inserted.second, "Vulkan DeferredWeather texture cache insert failed");
            cacheBytes += bytes;
            uniqueRefs[miss.uniqueIndex].resolvedView = inserted.first->second.view;
        }

        // Record staging uploads once using the pre-ensured staging buffer.
        slotState.stagingUsed = 0;
        uint32_t uploads = 0;
        for (const UniqueRef& uref : uniqueRefs)
        {
            if (uref.isHit)
                continue;
            const auto it = cache.find(uref.key);
            check(it != cache.end(), "Vulkan DeferredWeather inserted cache entry missing");
            const vk_game::DeferredWeatherImage& img =
                weatherPacket.weatherImages[uref.packetIndex];
            uploadImage(it->second, img, frame, slot, uref.stagingOffset, uref.stagingBytes);
            ++uploads;
        }
        slotState.stagingUsed = stagingNeeded;
        if (stagingNeeded > 0u)
            slotState.staging.flush();

        const VkImageView skyViews[2] = {
            uniqueRefs[refToUnique[0]].resolvedView,
            uniqueRefs[refToUnique[1]].resolvedView,
        };
        VkImageView cloudViews[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
        const VkImageView* cloudViewsPointer = nullptr;
        size_t envBase = 2;
        if (clouds)
        {
            cloudViews[0] = uniqueRefs[refToUnique[2]].resolvedView;
            cloudViews[1] = uniqueRefs[refToUnique[3]].resolvedView;
            cloudViewsPointer = cloudViews;
            envBase = 4;
        }
        const VkImageView environmentViews[2] = {
            uniqueRefs[refToUnique[envBase]].resolvedView,
            uniqueRefs[refToUnique[envBase + 1]].resolvedView,
        };

        slotSky[slot] = {skyViews[0], skyViews[1]};
        fillConstants(weatherPacket, slot);
        fillGeometry(weatherPacket, slot);
        fillDescriptors(slot, skyViews, cloudViewsPointer,
            targets.view(LightTargets::Plane::Accum));
        render(frame, slot, targets, clouds, weatherPacket.weatherDome.indexCount, disc);

        lastSerial[slot] = frame.serial;
        // An upload is an event and is always written; ordinary frames are per-frame rows.
        if (log && (uploads || vk_frame_log::on()))
        {
            log("R5VK weather slot=%u serial=%llu extent=%ux%u sampled=%u clouds=%u uploads=%u",
                slot, static_cast<unsigned long long>(frame.serial), frame.extent.width,
                frame.extent.height, targets.sampled() ? 1u : 0u, clouds ? 1u : 0u, uploads);
        }
        return {environmentViews[0], environmentViews[1]};
    }

    std::array<std::array<VkImageView, 2>, DeferredWeather::slotCount> slotSky{};
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    vk_game::Log log = nullptr;
    VkSamplerCreateInfo cloudInfo{};
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    VkSampler skySampler = VK_NULL_HANDLE;
    VkSampler cloudSampler = VK_NULL_HANDLE;
    std::array<VkShaderModule, 6> modules{};
    std::array<VkDescriptorSetLayout, 3> setLayouts{};
    std::array<VkPipelineLayout, 3> pipelineLayouts{};
    std::array<VkPipeline, 3> pipelines{};
    std::vector<std::unique_ptr<Slot>> slots;
    std::unordered_map<ImageKey, Entry, ImageKeyHash> cache;
    uint64_t cacheBytes = 0;
    uint64_t useSequence = 0;
    std::array<std::optional<uint64_t>, DeferredWeather::slotCount> lastSerial{};
};

DeferredWeather::DeferredWeather(
    VkPhysicalDevice physical, VkDevice device, const VkSamplerCreateInfo& levelSampler, vk_game::Log log)
    : state_(std::make_unique<State>(physical, device, levelSampler, log))
{
}

DeferredWeather::~DeferredWeather() = default;

std::array<VkImageView, 2> DeferredWeather::record(const vkwsi::Frame& frame,
    LightTargets& targets, const vk_game::DeferredPacket& packet, const SunDisc* disc)
{
    return state_->record(frame, targets, packet, disc);
}

void DeferredWeather::drawSunDisc(VkCommandBuffer cmd, uint32_t slot, VkImageView target, VkExtent2D extent,
    const SunDisc& disc)
{
    state_->drawSunDisc(cmd, slot, target, extent, disc);
}

std::array<VkImageView, 2> DeferredWeather::skyViews(uint32_t slot) const
{
    return state_->slotSky.at(slot);
}

void DeferredWeather::validate(const vk_game::DeferredPacket& packet)
{
    // CPU-only pre-acquire validation: the full record() packet guard set
    // with no Vulkan call, no handles and no mutation. Throws
    // std::runtime_error with the exact record() messages on failure.
    uint32_t orderedIndices[6]{};
    size_t refCount = 0;
    State::validateWeatherPacket(packet, orderedIndices, refCount);
}

} // namespace gamevk
