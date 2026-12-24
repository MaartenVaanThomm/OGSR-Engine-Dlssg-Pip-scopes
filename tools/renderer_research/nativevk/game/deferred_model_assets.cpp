// deferred_model_assets.cpp — N7 M1 deferred animated-surface asset
// residency implementation.
//
// Author: GLM 5.3 Flash (Z.AI, model ID glm-5.3-flash, T3 Code), 14 December
// 2026. AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// Corrections (coord-model-fixes.md): Gemini 4 Hydrogen (Medium), 15 December
// 2026.
// Unreferenced packet.modelImages enforcement: Gemini 4 Hydrogen (Medium), 15
// December 2026.
// Same credits as deferred_model_assets.h: coordination brief coord-model-gpu.md
// by GPT-6.3 Astra (Codex); DX12 provenance from the DX12 ModelCache and the
// rigid/skin/model-bind units of Muse Spark (Meta, T3 Code) at the pinned DX12
// M1 baseline fcef15e26, read via git show only; ABI 12 staged from
// workers/N71ProducerFix (packet authors as listed in deferred_model_assets.h);
// vkwsi, flat UI slot count and shared buffer helper credits as listed there.
//
// Vulkan 1.3 core only (synchronization2 barriers, buffer and buffer-image
// copy version 2 entry points); CPU-recorded work only: the class records on
// the caller's retired frame.cmd during prepare() and never submits, waits or
// owns queue objects. Validation is pure CPU and mirrors
// level_model_surface::validateBinding bit-for-bit on the non-owning packet
// words, including the exact float bounds and the non-PN zero fields. Cache
// identity is content-only: geometry by FNV-1a 64 over the full little-endian
// 32-byte stream, images by normalized name plus texel hash; a key hit with a
// different shape is an alias conflict and throws. Ordinary frames copy
// nothing: prepare() stages and uploads exactly the not-yet-resident entries.

#include "deferred_model_assets.h"

#include "buffers.h"
#include "ui.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace gamevk
{
namespace
{
static_assert(vk_game::version == 13, "DeferredModelAssets requires the staged ABI 13 headers");
static_assert(sizeof(level_model_surface::Vertex) == 32,
    "the replica second stream must stay the fixed 32-byte vertex");
static_assert(Ui::slotCount == 2, "DeferredModelAssets expects the flat UI slot count");

// Fixed replica stride and the stream order of the packet arrays.
constexpr uint32_t kReplicaStride = 32;
constexpr uint32_t kStreamCount = 3; // 0 rigid, 1 skin, 2 hands
constexpr uint32_t kMaxModelImageSlots = 6;

// Vertex suballocation alignment; every staging entry is 16-aligned too,
// covering the 4/8/16-byte texel block sizes of all six allowed formats.
constexpr VkDeviceSize kSuballocAlignment = 16;
// Hard staging bound: the tight bytes of at most one full budget of new
// assets (images plus geometries), checked on every sum before allocation.
constexpr uint64_t kMaxStagingBytes =
    level_model_surface::maxTextureBytes + level_model_surface::maxGeometryBytes;

// The exact mip-chain bounds of level_model_surface::detail (16384, 15).
constexpr uint32_t kMaxMipLevels = 15;

[[noreturn]] void fail(const char* message)
{
    throw std::runtime_error(message);
}

void check(bool ok, const char* message)
{
    if (!ok)
        fail(message);
}

// Checked u64 addition for byte budgets; keeps every size and staging sum
// inside the bounds the level contract defines.
uint64_t checkedAdd(uint64_t a, uint64_t b, const char* message)
{
    check(a <= UINT64_MAX - b, message);
    return a + b;
}

// The six formats the model validator allows, mapped exactly like the DX12
// cache mapped them (UNORM only; the level contract allows no SRGB here).
struct FormatInfo
{
    VkFormat format;
    bool bc;
};

FormatInfo modelFormat(level_texture::Format format)
{
    switch (format)
    {
    case level_texture::Format::BC1:
        return {VK_FORMAT_BC1_RGBA_UNORM_BLOCK, true};
    case level_texture::Format::BC2:
        return {VK_FORMAT_BC2_UNORM_BLOCK, true};
    case level_texture::Format::BC3:
        return {VK_FORMAT_BC3_UNORM_BLOCK, true};
    case level_texture::Format::RGBA8:
        return {VK_FORMAT_R8G8B8A8_UNORM, false};
    case level_texture::Format::BGRA8:
        return {VK_FORMAT_B8G8R8A8_UNORM, false};
    case level_texture::Format::BGRX8:
        // Vulkan has no B8G8R8X8 format: the X byte samples as alpha through
        // a B8G8R8A8_UNORM view, so the view forces it to read as ONE.
        return {VK_FORMAT_B8G8R8A8_UNORM, false};
    default:
        fail("Vulkan DeferredModelAssets unsupported model image format");
    }
}

// One tight mip inside the staging bytes: buffer offset and byte length.
struct MipSpan
{
    uint64_t offset;
    uint64_t bytes;
};

// Tight mip-chain geometry from level_texture::layout; the non-owning mirror
// of level_model_surface::detail::tightChainBytes including the exact chain
// rules (prefix down to 1x1, no levels past 1x1, per-mip and total bounds).
// Spans (up to kMaxMipLevels) are written when non-null, only on success.
bool tightChain(level_texture::Format format, uint32_t width, uint32_t height,
    uint32_t levels, uint64_t& total, MipSpan* spans)
{
    if (width < 1u || width > level_texture::maxDimension ||
        height < 1u || height > level_texture::maxDimension)
        return false;
    if (levels < 1u || levels > kMaxMipLevels)
        return false;
    uint32_t w = width;
    uint32_t h = height;
    uint64_t sum = 0;
    for (uint32_t i = 0; i < levels; ++i)
    {
        uint32_t rowBytes = 0;
        uint32_t rows = 0;
        if (!level_texture::layout(format, w, h, rowBytes, rows))
            return false;
        const uint64_t mipBytes =
            static_cast<uint64_t>(rowBytes) * static_cast<uint64_t>(rows);
        if (mipBytes > level_model_surface::maxImageBytes - sum)
            return false;
        if (spans)
            spans[i] = MipSpan{sum, mipBytes};
        sum += mipBytes;
        if (w == 1u && h == 1u)
        {
            if (i + 1u < levels)
                return false; // levels past 1x1
            break;
        }
        w = w > 1u ? w >> 1 : 1u;
        h = h > 1u ? h >> 1 : 1u;
    }
    total = sum;
    return sum > 0u && sum <= level_model_surface::maxImageBytes;
}

// Full bit-equivalent of level_model_surface::validateGeometry on the
// non-owning replica words: finite floats and the exact little-endian 32-byte
// FNV-1a 64 hash over the whole stream.
bool replicaBytesValid(const level_model_surface::Vertex* vertices, uint32_t count,
    uint64_t hash)
{
    for (uint32_t i = 0; i < count; ++i)
    {
        if (!level_model_surface::detail::finiteVertex(vertices[i]))
            return false;
    }
    return level_model_surface::detail::hashVerticesLe(vertices,
        static_cast<std::size_t>(count)) == hash;
}

// The exact validateBinding scalar rules, on the non-owning packet words:
// known mode, hands pairing, material in [0, 4/3], finite non-negative
// hemisphere weights, scale, parallax and alphaRef per-mode rules with the
// exact zero fields elsewhere, PN tessellation words with the perspective
// contract, and the replica row-count bounds. Image-slot pattern and
// geometry-hash rules stay with the caller.
bool bindingScalarsValid(const vk_game::DeferredModelBinding& binding, bool hands,
    uint64_t replicaRows)
{
    const level_model_surface::Mode mode =
        static_cast<level_model_surface::Mode>(binding.mode);
    if (level_model_surface::stageCount(mode) == 0)
        return false; // unknown mode word
    const bool wantsHands =
        binding.mode == static_cast<uint32_t>(level_model_surface::Mode::Hud) ||
        binding.mode == static_cast<uint32_t>(level_model_surface::Mode::HudPN);
    if (hands != wantsHands)
        return false;
    if (!std::isfinite(binding.material) || binding.material < 0.0f ||
        binding.material > 4.0f / 3.0f)
        return false;
    for (uint32_t i = 0; i < 3u; ++i)
    {
        if (!std::isfinite(binding.positive[i]) || binding.positive[i] < 0.0f)
            return false;
        if (!std::isfinite(binding.negative[i]) || binding.negative[i] < 0.0f)
            return false;
    }
    if (binding.mode == static_cast<uint32_t>(level_model_surface::Mode::DetailClassic) ||
        binding.mode == static_cast<uint32_t>(level_model_surface::Mode::DetailPN))
    {
        if (!std::isfinite(binding.scale) || binding.scale <= 0.0f)
            return false;
    }
    else if (binding.scale != 0.0f)
    {
        return false;
    }
    if (binding.mode == static_cast<uint32_t>(level_model_surface::Mode::Classic) ||
        binding.mode == static_cast<uint32_t>(level_model_surface::Mode::DetailClassic))
    {
        if (!std::isfinite(binding.parallax) || binding.parallax < 0.0f ||
            binding.parallax > 0.5f)
            return false;
    }
    else if (binding.parallax != 0.0f)
    {
        return false;
    }
    if (binding.mode == static_cast<uint32_t>(level_model_surface::Mode::Aref))
    {
        if (!std::isfinite(binding.alphaRef) || binding.alphaRef < 0.0f ||
            binding.alphaRef > 1.0f)
            return false;
    }
    else if (binding.alphaRef != 0.0f)
    {
        return false;
    }
    if (level_model_surface::isPN(mode))
    {
        if (!std::isfinite(binding.tessLod) || binding.tessLod < 0.09f ||
            binding.tessLod > 1.0f)
            return false;
        for (uint32_t i = 0; i < 16u; ++i)
        {
            if (!std::isfinite(binding.tessProjection[i]))
                return false;
        }
        if (!(binding.tessProjection[0] > 0.0f) ||
            !(binding.tessProjection[5] > 0.0f))
            return false;
        if (!(std::fabs(static_cast<double>(binding.tessProjection[11]) - 1.0) <= 1e-4))
            return false;
        if (!(binding.tessProjection[14] < 0.0f))
            return false;
        if (!(binding.tessProjection[15] == 0.0f))
            return false;
    }
    else
    {
        if (binding.tessLod != 0.0f)
            return false;
        for (uint32_t i = 0; i < 16u; ++i)
        {
            if (binding.tessProjection[i] != 0.0f)
                return false;
        }
    }
    if (replicaRows < 1u || replicaRows > level_model_surface::maxVertices)
        return false;
    return true;
}

// The non-owning image shape and name rules of level_model_surface::validateImage:
// bounded valid normalized name, allowed format, tight chain byte count and a
// nonzero hash. Rehash stays with the caller (budget-aware policy).
bool imageShapeValid(const vk_game::DeferredModelImage& image)
{
    if (image.name == nullptr || image.nameBytes < 1u || image.nameBytes > 255u)
        return false;
    if (!level_model_surface::validName(
            std::string_view(image.name, static_cast<std::size_t>(image.nameBytes))))
        return false;
    const level_texture::Format format = static_cast<level_texture::Format>(image.format);
    if (!level_model_surface::detail::allowedFormat(format))
        return false;
    uint64_t total = 0;
    if (!tightChain(format, image.width, image.height, image.levels, total, nullptr))
        return false;
    if (static_cast<uint64_t>(image.byteCount) != total)
        return false;
    if (image.hash == 0u)
        return false;
    return true;
}

std::string imageName(const vk_game::DeferredModelImage& image)
{
    return std::string(image.name, static_cast<std::size_t>(image.nameBytes));
}
} // namespace

struct DeferredModelAssets::State
{
    bool equipmentHands = false;

    // One resident stage image; name is an owned bounded copy, everything
    // else is an owned Vulkan handle or a scalar shape word.
    struct ImageEntry
    {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        uint64_t hash = 0;
        std::string name;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t levels = 0;
        uint32_t byteCount = 0;
        level_texture::Format format = level_texture::Format::Invalid;
    };

    // One resident replica VB suballocation inside a pooled arena.
    struct GeometryEntry
    {
        uint64_t hash = 0;
        uint32_t vertexCount = 0;
        VkDeviceSize byteSize = 0;
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceSize offset = 0;
    };

    // One device-local replica arena with bump suballocation.
    struct Arena
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize capacity = 0;
        VkDeviceSize used = 0;
    };

    // Per retired frame slot: the only mutable state of this class. The
    // caller fences the slot before prepare() touches it, so reusing the
    // staging bytes and re-filling the ordinal tables never races an
    // in-flight submission.
    struct Slot
    {
        explicit Slot(VkDevice owner)
            : staging(owner)
        {
        }

        MappedBuffer staging; // bounded host-visible copy source
        std::vector<uint32_t> geometryOrdinals[kStreamCount]; // entry per ordinal
        std::vector<uint32_t> imageOrdinals; // entry per packet image index
        uint64_t lastSerial = 0;
        uint64_t preparedSerial = 0;
        bool used = false;
        bool prepared = false;
    };

    // Flat open-addressing index tables pre-allocated in the constructor so
    // post-record publish is noexcept and never allocates or copies strings.
    static constexpr uint32_t kInvalidIndex = UINT32_MAX;
    static constexpr size_t kImageMapSlots = 2048;    // >= 4 * maxImages (512)
    static constexpr size_t kGeometryMapSlots = 16384; // >= 4 * maxGeometries (4096)

    static uint64_t hashName(std::string_view name) noexcept
    {
        return level_model_surface::hashBytes(name.data(), name.size());
    }

    static uint64_t mixHash64(uint64_t x) noexcept
    {
        x ^= x >> 30;
        x *= 0xbf58476d1ce4e5b9ULL;
        x ^= x >> 27;
        x *= 0x94d049bb133111ebULL;
        x ^= x >> 31;
        return x;
    }

    uint32_t findImageId(std::string_view name) const noexcept
    {
        size_t pos = static_cast<size_t>(hashName(name)) & (kImageMapSlots - 1u);
        for (size_t probe = 0; probe < kImageMapSlots; ++probe)
        {
            const uint32_t idx = imageIdSlots[pos];
            if (idx == kInvalidIndex)
                return kInvalidIndex;
            if (images[idx].name == name)
                return idx;
            pos = (pos + 1u) & (kImageMapSlots - 1u);
        }
        return kInvalidIndex;
    }

    void insertImageId(std::string_view name, uint32_t entryIndex) noexcept
    {
        size_t pos = static_cast<size_t>(hashName(name)) & (kImageMapSlots - 1u);
        for (size_t probe = 0; probe < kImageMapSlots; ++probe)
        {
            const uint32_t idx = imageIdSlots[pos];
            if (idx == kInvalidIndex || images[idx].name == name)
            {
                imageIdSlots[pos] = entryIndex;
                return;
            }
            pos = (pos + 1u) & (kImageMapSlots - 1u);
        }
    }

    uint32_t findGeometryId(uint64_t hash) const noexcept
    {
        size_t pos = static_cast<size_t>(mixHash64(hash)) & (kGeometryMapSlots - 1u);
        for (size_t probe = 0; probe < kGeometryMapSlots; ++probe)
        {
            const uint32_t idx = geometryIdSlots[pos];
            if (idx == kInvalidIndex)
                return kInvalidIndex;
            if (geometries[idx].hash == hash)
                return idx;
            pos = (pos + 1u) & (kGeometryMapSlots - 1u);
        }
        return kInvalidIndex;
    }

    void insertGeometryId(uint64_t hash, uint32_t entryIndex) noexcept
    {
        size_t pos = static_cast<size_t>(mixHash64(hash)) & (kGeometryMapSlots - 1u);
        for (size_t probe = 0; probe < kGeometryMapSlots; ++probe)
        {
            const uint32_t idx = geometryIdSlots[pos];
            if (idx == kInvalidIndex || geometries[idx].hash == hash)
            {
                geometryIdSlots[pos] = entryIndex;
                return;
            }
            pos = (pos + 1u) & (kGeometryMapSlots - 1u);
        }
    }

    static std::array<Slot, Ui::slotCount> makeSlots(VkDevice device)
    {
        return std::array<Slot, Ui::slotCount>{Slot{device}, Slot{device}};
    }

    State(VkPhysicalDevice phys, VkDevice dev, vk_game::Log callback)
        : physical(phys)
        , device(dev)
        , log(callback)
        , slots(makeSlots(dev))
    {
        check(device != VK_NULL_HANDLE, "Vulkan DeferredModelAssets requires a valid device");
        check(physical != VK_NULL_HANDLE,
            "Vulkan DeferredModelAssets requires a valid physical device");
        vkGetPhysicalDeviceMemoryProperties(physical, &memoryProperties);
        vkGetPhysicalDeviceFeatures(physical, &features);
        // The model validator allows exactly BC1/BC2/BC3, RGBA8, BGRA8 and
        // BGRX8; every one must be sampled and transfer-destination capable,
        // and the BC family needs the compression feature. No downgrade.
        const level_texture::Format allowed[kMaxAllowedFormats] = {
            level_texture::Format::BC1, level_texture::Format::BC2,
            level_texture::Format::BC3, level_texture::Format::RGBA8,
            level_texture::Format::BGRA8, level_texture::Format::BGRX8};
        for (const level_texture::Format f : allowed)
        {
            const FormatInfo info = modelFormat(f);
            if (info.bc)
                check(features.textureCompressionBC == VK_TRUE,
                    "Vulkan DeferredModelAssets requires textureCompressionBC for BC1/2/3 stage images");
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physical, info.format, &properties);
            constexpr VkFormatFeatureFlags required =
                VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
            check((properties.optimalTilingFeatures & required) == required,
                "Vulkan DeferredModelAssets model image format lacks sampled or transfer support");
        }
        static_assert(std::is_nothrow_move_constructible_v<ImageEntry>,
            "ImageEntry must be nothrow-movable for noexcept publish");
        static_assert(std::is_nothrow_move_constructible_v<GeometryEntry>,
            "GeometryEntry must be nothrow-movable for noexcept publish");
        static_assert(std::is_nothrow_move_constructible_v<Arena>,
            "Arena must be nothrow-movable for noexcept publish");

        // Capacity is reserved once so publish can never throw after GPU
        // objects were created (both counts are frozen level limits; at most
        // one exact-sized arena is created per new-geometry prepare burst).
        images.reserve(level_model_surface::maxImages);
        geometries.reserve(level_model_surface::maxGeometries);
        arenas.reserve(level_model_surface::maxGeometries);
        imageIdSlots.assign(kImageMapSlots, kInvalidIndex);
        geometryIdSlots.assign(kGeometryMapSlots, kInvalidIndex);
    }

    ~State()
    {
        // Caller contract: the device is idle for this instance when the
        // last reference dies (same retirement discipline as the sibling
        // deferred passes).
        destroyAll();
    }

    void destroyAll() noexcept
    {
        for (ImageEntry& entry : images)
        {
            if (entry.view)
                vkDestroyImageView(device, entry.view, nullptr);
            if (entry.image)
                vkDestroyImage(device, entry.image, nullptr);
            if (entry.memory)
                vkFreeMemory(device, entry.memory, nullptr);
        }
        images.clear();
        std::fill(imageIdSlots.begin(), imageIdSlots.end(), kInvalidIndex);
        geometries.clear();
        std::fill(geometryIdSlots.begin(), geometryIdSlots.end(), kInvalidIndex);
        for (Arena& arena : arenas)
        {
            if (arena.buffer)
                vkDestroyBuffer(device, arena.buffer, nullptr);
            if (arena.memory)
                vkFreeMemory(device, arena.memory, nullptr);
        }
        arenas.clear();
        totalImageBytes = 0;
        totalGeometryBytes = 0;
    }

    // Local staging plan for one prepare: packet index and borrowed bytes
    // copied into the slot staging before any copy is recorded. No pointer
    // survives past the call.
    struct NewImage
    {
        uint32_t packetIndex = 0;
        const vk_game::DeferredModelImage* image = nullptr;
        uint64_t stagingOffset = 0;
    };

    struct NewGeometry
    {
        uint64_t hash = 0;
        const level_model_surface::Vertex* vertices = nullptr;
        uint32_t vertexCount = 0;
        VkDeviceSize byteSize = 0;
        uint32_t arenaIndex = 0;
        VkDeviceSize offset = 0;
        uint64_t stagingOffset = 0;
    };

    void validate(const vk_game::FlatScene& scene, const vk_game::DeferredPacket& packet) const
    {
        check(scene.generation != 0, "Vulkan DeferredModelAssets zero scene generation");
        check(packet.generation == scene.generation,
            "Vulkan DeferredModelAssets packet generation does not match the scene");
        const bool sampled = scene.capturePlay >= 0; // zero is sampled

        // Stream counts match the scene exactly; pointers exist exactly when
        // the counts are nonzero (borrowed, never retained).
        check(packet.rigidCount == scene.rigidCount && packet.skinCount == scene.skinCount &&
                packet.handCount == scene.handCount,
            "Vulkan DeferredModelAssets model stream counts do not match the scene");
        check(packet.rigid != nullptr || packet.rigidCount == 0,
            "Vulkan DeferredModelAssets missing rigid bindings");
        check(packet.skin != nullptr || packet.skinCount == 0,
            "Vulkan DeferredModelAssets missing skin bindings");
        check(packet.hands != nullptr || packet.handCount == 0,
            "Vulkan DeferredModelAssets missing hands bindings");
        check(scene.rigid != nullptr || scene.rigidCount == 0,
            "Vulkan DeferredModelAssets missing rigid draws");
        check(scene.skin != nullptr || scene.skinCount == 0,
            "Vulkan DeferredModelAssets missing skin draws");
        check(scene.hands != nullptr || scene.handCount == 0,
            "Vulkan DeferredModelAssets missing hands draws");
        check(packet.modelImageCount <= level_model_surface::maxImages,
            "Vulkan DeferredModelAssets model image count exceeds the level limit");
        check(packet.modelImages != nullptr || packet.modelImageCount == 0,
            "Vulkan DeferredModelAssets missing model images");

        // Image catalog: resident entries seeded first (they never conflict
        // with themselves), then every packet entry with conflict rejection.
        // The key is content (normalized name + texel hash), never a
        // borrowed address.
        struct ImageShape
        {
            uint64_t hash;
            uint32_t width;
            uint32_t height;
            uint32_t levels;
            uint32_t byteCount;
            uint32_t format;
        };
        std::unordered_map<std::string_view, ImageShape> imageShapes;
        imageShapes.reserve(packet.modelImageCount + images.size());
        for (const ImageEntry& entry : images)
            imageShapes.emplace(std::string_view(entry.name),
                ImageShape{entry.hash, entry.width, entry.height, entry.levels,
                    entry.byteCount, static_cast<uint32_t>(entry.format)});
        std::unordered_map<uint64_t, uint32_t> geometryShapes;
        geometryShapes.reserve(geometries.size() + packet.rigidCount + packet.skinCount + packet.handCount);
        for (const GeometryEntry& entry : geometries)
            geometryShapes.emplace(entry.hash, entry.vertexCount);

        uint64_t imageBytes = totalImageBytes;
        uint64_t geometryBytes = totalGeometryBytes;
        std::vector<uint8_t> imageReferenced(packet.modelImageCount, 0u);

        for (uint32_t i = 0; i < packet.modelImageCount; ++i)
        {
            const vk_game::DeferredModelImage& image = packet.modelImages[i];
            check(imageShapeValid(image),
                "Vulkan DeferredModelAssets invalid model image shape or name");
            check(image.bytes != nullptr,
                "Vulkan DeferredModelAssets model image without texels");
            const ImageShape shape{image.hash, image.width, image.height, image.levels,
                image.byteCount, image.format};
            const std::string_view nameView(image.name, static_cast<std::size_t>(image.nameBytes));
            const auto found = imageShapes.find(nameView);
            // Rehash texels at first cache fill and on all sampled views;
            // the shape above is proven on every call, hits included.
            const bool resident = findImageId(nameView) != kInvalidIndex;
            if (found == imageShapes.end())
            {
                imageShapes.emplace(nameView, shape);
                imageBytes = checkedAdd(imageBytes, image.byteCount,
                    "Vulkan DeferredModelAssets image byte budget overflow");
            }
            else
            {
                // Alias conflict: equal key with a different shape.
                check(found->second.hash == shape.hash && found->second.width == shape.width &&
                        found->second.height == shape.height &&
                        found->second.levels == shape.levels &&
                        found->second.byteCount == shape.byteCount &&
                        found->second.format == shape.format,
                    "Vulkan DeferredModelAssets model image alias conflict");
            }
            if (!resident || sampled)
            {
                check(level_model_surface::hashBytes(image.bytes,
                          static_cast<std::size_t>(image.byteCount)) == image.hash,
                    "Vulkan DeferredModelAssets model image texel hash drift");
            }
        }
        check(imageShapes.size() <= level_model_surface::maxImages,
            "Vulkan DeferredModelAssets unique image count exceeds the level limit");
        check(imageBytes <= level_model_surface::maxTextureBytes,
            "Vulkan DeferredModelAssets image bytes exceed the level budget");

        // The three streams: rigid, skin, hands. The hands flag is the
        // stream, exactly as the producer paired it.
        const auto validateStream = [&](const auto* draws, uint32_t count,
                                        const vk_game::DeferredModelBinding* bindings, bool hands)
        {
            for (uint32_t ordinal = 0; ordinal < count; ++ordinal)
            {
                const auto& draw = draws[ordinal];
                const vk_game::DeferredModelBinding& binding = bindings[ordinal];
                check(draw.vertexCount >= 1u && draw.vertexCount <= level_model_surface::maxVertices,
                    "Vulkan DeferredModelAssets draw replica row count out of range");
                check(draw.vertices != nullptr,
                    "Vulkan DeferredModelAssets draw without replica rows");
                const bool handsMaterial = hands && equipmentHands
                    ? binding.mode == static_cast<uint32_t>(level_model_surface::Mode::Hud)
                    : hands;
                if (!bindingScalarsValid(binding, handsMaterial,
                        static_cast<uint64_t>(binding.geometryVertexCount)))
                {
                    // Draw identity first, so a truncated log still names the mode.
                    const std::string message =
                        "Vulkan DeferredModelAssets invalid model binding words mode=" +
                        std::to_string(binding.mode) + " ordinal=" + std::to_string(ordinal) +
                        " stream=" + (hands ? "hands" : bindings == packet.skin ? "skin" : "rigid") +
                        " material=" + std::to_string(binding.material) +
                        " scale=" + std::to_string(binding.scale) +
                        " parallax=" + std::to_string(binding.parallax) +
                        " alphaRef=" + std::to_string(binding.alphaRef) +
                        " foliageGloss=" + std::to_string(binding.foliageGloss) +
                        " wetness=" + std::to_string(binding.wetness);
                    check(false, message.c_str());
                }
                // The binding geometry is the FULL original replica, the
                // same-ordinal draw's whole VB row count, never a
                // progressive window length.
                check(binding.geometryVertexCount == draw.vertexCount,
                    "Vulkan DeferredModelAssets binding replica rows do not match the full draw VB");
                check(binding.geometryHash != 0u,
                    "Vulkan DeferredModelAssets zero geometry hash");
                check(binding.geometryVertices != nullptr,
                    "Vulkan DeferredModelAssets binding without replica vertices");
                const uint64_t byteSize =
                    static_cast<uint64_t>(binding.geometryVertexCount) * kReplicaStride;
                check(byteSize <= level_model_surface::maxGeometryBytes,
                    "Vulkan DeferredModelAssets replica bytes exceed the level limit");
                // Stage images present in order, sentinel beyond the mode's
                // stage count.
                const uint32_t stages = level_model_surface::stageCount(
                    static_cast<level_model_surface::Mode>(binding.mode));
                for (uint32_t slot = 0; slot < kMaxModelImageSlots; ++slot)
                {
                    const uint32_t index = binding.images[slot];
                    if (slot < stages)
                    {
                        check(index != vk_game::deferredImageUnused &&
                                index < packet.modelImageCount,
                            "Vulkan DeferredModelAssets binding stage image out of range");
                        imageReferenced[index] = 1u;
                    }
                    else
                    {
                        check(index == vk_game::deferredImageUnused,
                            "Vulkan DeferredModelAssets unused binding stage is not the sentinel");
                    }
                }
                // Content identity for the replica: a hash hit with a
                // different row count is an alias conflict; rehash the full
                // 32-byte stream at first cache fill and on all sampled
                // views. Shape (the row count) is proven on hits too.
                const auto geoFound = geometryShapes.find(binding.geometryHash);
                const bool geoResident = findGeometryId(binding.geometryHash) != kInvalidIndex;
                if (geoFound == geometryShapes.end())
                {
                    geometryShapes.emplace(binding.geometryHash, binding.geometryVertexCount);
                    geometryBytes = checkedAdd(geometryBytes, byteSize,
                        "Vulkan DeferredModelAssets geometry byte budget overflow");
                }
                else
                {
                    check(geoFound->second == binding.geometryVertexCount,
                        "Vulkan DeferredModelAssets geometry alias conflict");
                }
                if (!geoResident || sampled)
                {
                    check(replicaBytesValid(binding.geometryVertices,
                              binding.geometryVertexCount, binding.geometryHash),
                        "Vulkan DeferredModelAssets replica hash or finite-vertex drift");
                }
            }
        };
        validateStream(scene.rigid, scene.rigidCount, packet.rigid, false);
        validateStream(scene.skin, scene.skinCount, packet.skin, false);
        validateStream(scene.hands, scene.handCount, packet.hands, true);

        for (uint32_t i = 0; i < packet.modelImageCount; ++i)
        {
            check(imageReferenced[i] != 0u,
                "Vulkan DeferredModelAssets unreferenced model image in packet");
        }

        check(geometryShapes.size() <= level_model_surface::maxGeometries,
            "Vulkan DeferredModelAssets unique geometry count exceeds the level limit");
        check(geometryBytes <= level_model_surface::maxGeometryBytes,
            "Vulkan DeferredModelAssets geometry bytes exceed the level budget");
    }

    // The per-prepare new-entry diff: which packet images and replica
    // geometries are not resident yet. Content keys only; the borrowed
    // pointers are used inside the same call.
    void diffNew(const vk_game::DeferredPacket& packet, std::vector<NewImage>& newImages,
        std::vector<NewGeometry>& newGeometries) const
    {
        std::unordered_set<std::string_view> imagePlanned;
        imagePlanned.reserve(packet.modelImageCount);
        for (uint32_t i = 0; i < packet.modelImageCount; ++i)
        {
            const vk_game::DeferredModelImage& img = packet.modelImages[i];
            const std::string_view name(img.name, static_cast<std::size_t>(img.nameBytes));
            if (findImageId(name) == kInvalidIndex && imagePlanned.insert(name).second)
            {
                NewImage plan{};
                plan.packetIndex = i;
                plan.image = &img;
                newImages.push_back(plan);
            }
        }

        std::unordered_set<uint64_t> geometryPlanned;
        geometryPlanned.reserve(static_cast<size_t>(packet.rigidCount) +
            static_cast<size_t>(packet.skinCount) + static_cast<size_t>(packet.handCount));
        const auto collect = [&](const vk_game::DeferredModelBinding* bindings, uint32_t count)
        {
            for (uint32_t ordinal = 0; ordinal < count; ++ordinal)
            {
                const vk_game::DeferredModelBinding& binding = bindings[ordinal];
                if (findGeometryId(binding.geometryHash) == kInvalidIndex &&
                    geometryPlanned.insert(binding.geometryHash).second)
                {
                    NewGeometry plan{};
                    plan.hash = binding.geometryHash;
                    plan.vertices = binding.geometryVertices;
                    plan.vertexCount = binding.geometryVertexCount;
                    plan.byteSize = static_cast<VkDeviceSize>(
                        static_cast<uint64_t>(binding.geometryVertexCount) * kReplicaStride);
                    newGeometries.push_back(plan);
                }
            }
        };
        collect(packet.rigid, packet.rigidCount);
        collect(packet.skin, packet.skinCount);
        collect(packet.hands, packet.handCount);
    }

    static void destroyArena(VkDevice dev, Arena& arena) noexcept
    {
        if (arena.buffer != VK_NULL_HANDLE)
            vkDestroyBuffer(dev, arena.buffer, nullptr);
        if (arena.memory != VK_NULL_HANDLE)
            vkFreeMemory(dev, arena.memory, nullptr);
        arena = Arena{};
    }

    Arena createArena(VkDeviceSize bytes)
    {
        check(bytes > 0, "Vulkan DeferredModelAssets empty arena");
        Arena arena;
        try
        {
            VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            info.size = bytes;
            info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
            VkBuffer buf = VK_NULL_HANDLE;
            require(vkCreateBuffer(device, &info, nullptr, &buf),
                "vkCreateBuffer(model arena)");
            arena.buffer = buf;
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device, arena.buffer, &requirements);
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocation.allocationSize = requirements.size;
            allocation.memoryTypeIndex = memoryType(memoryProperties,
                requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            VkDeviceMemory mem = VK_NULL_HANDLE;
            require(vkAllocateMemory(device, &allocation, nullptr, &mem),
                "vkAllocateMemory(model arena)");
            arena.memory = mem;
            require(vkBindBufferMemory(device, arena.buffer, arena.memory, 0),
                "vkBindBufferMemory(model arena)");
            arena.capacity = bytes;
            return arena;
        }
        catch (...)
        {
            destroyArena(device, arena);
            throw;
        }
    }

    // Creates one resident image plus its sampled view. Vulkan has no
    // B8G8R8X8 format, so BGRX8 texels sample through a B8G8R8A8_UNORM view
    // whose fourth component is swizzled to ONE — the Vulkan twin of the
    // DX12 B8G8R8X8 UNORM sampling behavior.
    ImageEntry createImage(const vk_game::DeferredModelImage& source)
    {
        const FormatInfo info = modelFormat(static_cast<level_texture::Format>(source.format));
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physical, info.format, &properties);
        constexpr VkFormatFeatureFlags required =
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        check((properties.optimalTilingFeatures & required) == required,
            "Vulkan DeferredModelAssets model image format lacks sampled or transfer support");
        VkPhysicalDeviceImageFormatInfo2 query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2};
        query.format = info.format;
        query.type = VK_IMAGE_TYPE_2D;
        query.tiling = VK_IMAGE_TILING_OPTIMAL;
        query.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        VkImageFormatProperties2 formatted{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2};
        require(vkGetPhysicalDeviceImageFormatProperties2(physical, &query, &formatted),
            "vkGetPhysicalDeviceImageFormatProperties2(model image)");
        check(formatted.imageFormatProperties.maxExtent.width >= source.width &&
                formatted.imageFormatProperties.maxExtent.height >= source.height,
            "Vulkan DeferredModelAssets model image exceeds the format extent limit");
        check(formatted.imageFormatProperties.maxMipLevels >= source.levels,
            "Vulkan DeferredModelAssets model image exceeds the format mip limit");

        ImageEntry entry;
        entry.hash = source.hash;
        entry.name = imageName(source);
        entry.width = source.width;
        entry.height = source.height;
        entry.levels = source.levels;
        entry.byteCount = source.byteCount;
        entry.format = static_cast<level_texture::Format>(source.format);

        try
        {
            VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            image.imageType = VK_IMAGE_TYPE_2D;
            image.format = info.format;
            image.extent = VkExtent3D{source.width, source.height, 1u};
            image.mipLevels = source.levels;
            image.arrayLayers = 1u;
            image.samples = VK_SAMPLE_COUNT_1_BIT;
            image.tiling = VK_IMAGE_TILING_OPTIMAL;
            image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            VkImage img = VK_NULL_HANDLE;
            require(vkCreateImage(device, &image, nullptr, &img),
                "vkCreateImage(model image)");
            entry.image = img;
            VkMemoryRequirements requirements{};
            vkGetImageMemoryRequirements(device, entry.image, &requirements);
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocation.allocationSize = requirements.size;
            allocation.memoryTypeIndex = memoryType(memoryProperties,
                requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            VkDeviceMemory mem = VK_NULL_HANDLE;
            require(vkAllocateMemory(device, &allocation, nullptr, &mem),
                "vkAllocateMemory(model image)");
            entry.memory = mem;
            require(vkBindImageMemory(device, entry.image, entry.memory, 0),
                "vkBindImageMemory(model image)");

            VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            view.image = entry.image;
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.format = info.format;
            view.components = source.format == static_cast<uint32_t>(level_texture::Format::BGRX8)
                ? VkComponentMapping{VK_COMPONENT_SWIZZLE_IDENTITY,
                      VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                      VK_COMPONENT_SWIZZLE_ONE}
                : VkComponentMapping{VK_COMPONENT_SWIZZLE_IDENTITY,
                      VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                      VK_COMPONENT_SWIZZLE_IDENTITY};
            view.subresourceRange =
                VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, source.levels, 0, 1};
            VkImageView iv = VK_NULL_HANDLE;
            require(vkCreateImageView(device, &view, nullptr, &iv),
                "vkCreateImageView(model image)");
            entry.view = iv;
            return entry;
        }
        catch (...)
        {
            destroyImage(device, entry);
            throw;
        }
    }

    static void destroyImage(VkDevice device, ImageEntry& entry) noexcept
    {
        if (entry.view)
            vkDestroyImageView(device, entry.view, nullptr);
        if (entry.image)
            vkDestroyImage(device, entry.image, nullptr);
        if (entry.memory)
            vkFreeMemory(device, entry.memory, nullptr);
        entry = ImageEntry{};
    }

    static void destroyArenas(VkDevice device, std::vector<Arena>& list) noexcept
    {
        for (Arena& arena : list)
        {
            if (arena.buffer)
                vkDestroyBuffer(device, arena.buffer, nullptr);
            if (arena.memory)
                vkFreeMemory(device, arena.memory, nullptr);
        }
        list.clear();
    }

    void prepare(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
        const vk_game::DeferredPacket& packet)
    {
        // ---- Validation: no GPU work before the complete frame passes. ----
        validate(scene, packet);
        check(frame.cmd != VK_NULL_HANDLE,
            "Vulkan DeferredModelAssets prepare without a command buffer");
        check(frame.slot < Ui::slotCount, "Vulkan DeferredModelAssets frame slot out of range");
        check(frame.extent.width != 0 && frame.extent.height != 0,
            "Vulkan DeferredModelAssets empty frame extent");
        Slot& slot = slots[frame.slot];
        check(!slot.used || frame.serial > slot.lastSerial,
            "Vulkan DeferredModelAssets serial already consumed by this slot");

        // ---- Invalidate prior prepared lookup before first slot mutation. ----
        slot.prepared = false;

        // ---- Per-frame ordinal tables (values only, no borrowed state). ----
        slot.geometryOrdinals[0].assign(scene.rigidCount, 0u);
        slot.geometryOrdinals[1].assign(scene.skinCount, 0u);
        slot.geometryOrdinals[2].assign(scene.handCount, 0u);
        slot.imageOrdinals.assign(packet.modelImageCount, 0u);

        // ---- New-entry diff (content keys; used inside this call). ----
        std::vector<NewImage> newImages;
        std::vector<NewGeometry> newGeometries;
        diffNew(packet, newImages, newGeometries);

        if (newImages.empty() && newGeometries.empty())
        {
            // Ordinary frame: nothing to upload, no copies, no barriers.
            resolveOrdinals(slot, packet, nullptr, nullptr);
            markPrepared(slot, frame);
            if (log)
            {
                log("R5VK deferred model assets prepared slot=%u serial=%llu newImages=0 newGeometries=0",
                    frame.slot, static_cast<unsigned long long>(frame.serial));
            }
            return;
        }

        // ---- Pre-compute budgets and ordinal mappings before GPU work. ----
        uint64_t nextTotalImageBytes = totalImageBytes;
        std::unordered_map<std::string_view, uint32_t> plannedImageIndices;
        plannedImageIndices.reserve(newImages.size());
        for (size_t i = 0; i < newImages.size(); ++i)
        {
            const vk_game::DeferredModelImage& img = *newImages[i].image;
            const std::string_view name(img.name, static_cast<std::size_t>(img.nameBytes));
            plannedImageIndices.emplace(name, static_cast<uint32_t>(images.size() + i));
            nextTotalImageBytes = checkedAdd(nextTotalImageBytes, img.byteCount,
                "Vulkan DeferredModelAssets image byte budget overflow");
        }
        check(nextTotalImageBytes <= level_model_surface::maxTextureBytes,
            "Vulkan DeferredModelAssets image bytes exceed the level budget");

        uint64_t nextTotalGeometryBytes = totalGeometryBytes;
        std::unordered_map<uint64_t, uint32_t> plannedGeometryIndices;
        plannedGeometryIndices.reserve(newGeometries.size());
        for (size_t i = 0; i < newGeometries.size(); ++i)
        {
            plannedGeometryIndices.emplace(newGeometries[i].hash,
                static_cast<uint32_t>(geometries.size() + i));
            nextTotalGeometryBytes = checkedAdd(nextTotalGeometryBytes,
                static_cast<uint64_t>(newGeometries[i].byteSize),
                "Vulkan DeferredModelAssets geometry byte budget overflow");
        }
        check(nextTotalGeometryBytes <= level_model_surface::maxGeometryBytes,
            "Vulkan DeferredModelAssets geometry bytes exceed the level budget");

        resolveOrdinals(slot, packet, &plannedImageIndices, &plannedGeometryIndices);

        // ---- Ensure ALL memory once, before recording any copy. ----
        // Bounded staging: exactly this prepare's new bytes, 16-aligned per
        // entry (covers every texel block size of the six formats).
        uint64_t stagingBytes = 0;
        for (const NewImage& plan : newImages)
        {
            const uint64_t bytes = plan.image->byteCount +
                (kSuballocAlignment - static_cast<uint64_t>(plan.image->byteCount) %
                        kSuballocAlignment) % kSuballocAlignment;
            stagingBytes = checkedAdd(stagingBytes, bytes,
                "Vulkan DeferredModelAssets staging budget overflow");
        }
        for (const NewGeometry& plan : newGeometries)
        {
            const uint64_t bytes = static_cast<uint64_t>(plan.byteSize) +
                (static_cast<uint64_t>(kSuballocAlignment) -
                    static_cast<uint64_t>(plan.byteSize) % kSuballocAlignment) %
                    kSuballocAlignment;
            stagingBytes = checkedAdd(stagingBytes, bytes,
                "Vulkan DeferredModelAssets staging budget overflow");
        }
        check(stagingBytes <= kMaxStagingBytes,
            "Vulkan DeferredModelAssets staging bytes exceed the hard bound");

        // Exact-sized burst arena for all new geometries in this prepare():
        // no 16 MiB slack per small addition, no writes into any in-flight
        // arena range, and total arena capacity stays bounded by maxGeometryBytes.
        std::vector<VkDeviceSize> arenaCapacities;
        if (!newGeometries.empty())
        {
            VkDeviceSize burstBytes = 0;
            for (NewGeometry& plan : newGeometries)
            {
                plan.arenaIndex = 0;
                plan.offset = burstBytes;
                burstBytes += plan.byteSize;
            }
            arenaCapacities.push_back(burstBytes);
        }

        // New images: created into a staging list; publish appends only
        // after everything succeeded, so a failure leaves no partial state.
        std::vector<ImageEntry> createdImages;
        std::vector<Arena> createdArenas;
        createdImages.reserve(newImages.size());
        createdArenas.reserve(arenaCapacities.size());
        try
        {
            for (const NewImage& plan : newImages)
                createdImages.push_back(createImage(*plan.image));
            for (const VkDeviceSize capacity : arenaCapacities)
            {
                Arena arena = createArena(capacity);
                arena.used = capacity;
                createdArenas.push_back(arena);
            }

            // ---- Bounded staging fill from the borrowed bytes. ----
            slot.staging.ensure(memoryProperties,
                static_cast<VkDeviceSize>(stagingBytes), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
            check(slot.staging.capacity >= static_cast<VkDeviceSize>(stagingBytes),
                "Vulkan DeferredModelAssets staging capacity below the new bytes");
            uint64_t cursor = 0;
            uint8_t* mapped = slot.staging.mapped;
            check(mapped != nullptr || stagingBytes == 0,
                "Vulkan DeferredModelAssets staging buffer is not mapped");
            for (NewImage& plan : newImages)
            {
                plan.stagingOffset = cursor;
                std::memcpy(mapped + static_cast<std::size_t>(cursor), plan.image->bytes,
                    static_cast<std::size_t>(plan.image->byteCount));
                cursor += plan.image->byteCount +
                    (kSuballocAlignment -
                        static_cast<uint64_t>(plan.image->byteCount) % kSuballocAlignment) %
                        kSuballocAlignment;
            }
            for (NewGeometry& plan : newGeometries)
            {
                plan.stagingOffset = cursor;
                std::memcpy(mapped + static_cast<std::size_t>(cursor), plan.vertices,
                    static_cast<std::size_t>(plan.byteSize));
                cursor += static_cast<uint64_t>(plan.byteSize) +
                    (static_cast<uint64_t>(kSuballocAlignment) -
                        static_cast<uint64_t>(plan.byteSize) % kSuballocAlignment) %
                        kSuballocAlignment;
            }
            check(cursor <= stagingBytes,
                "Vulkan DeferredModelAssets staging cursor diverged from the plan");
            slot.staging.flush();
        }
        catch (...)
        {
            destroyArenas(device, createdArenas);
            for (ImageEntry& entry : createdImages)
                destroyImage(device, entry);
            throw;
        }

        // ---- Record copies and readability barriers on the caller's cmd. ----
        // A failure here discards the caller's frame recording (the command
        // buffer is reset without submission), so the not-yet-published
        // handles are destroyed before the throw propagates.
        try
        {
            recordUploads(frame, slot, newImages, newGeometries, createdImages, createdArenas);
        }
        catch (...)
        {
            destroyArenas(device, createdArenas);
            for (ImageEntry& entry : createdImages)
                destroyImage(device, entry);
            throw;
        }

        // ---- Publish (noexcept: all capacities and maps pre-allocated). ----
        for (size_t i = 0; i < createdImages.size(); ++i)
        {
            const uint32_t index = static_cast<uint32_t>(images.size());
            images.push_back(std::move(createdImages[i]));
            insertImageId(images.back().name, index);
        }
        for (const NewGeometry& plan : newGeometries)
        {
            GeometryEntry entry;
            entry.hash = plan.hash;
            entry.vertexCount = plan.vertexCount;
            entry.byteSize = plan.byteSize;
            entry.buffer = createdArenas[plan.arenaIndex].buffer;
            entry.offset = plan.offset;
            const uint32_t index = static_cast<uint32_t>(geometries.size());
            geometries.push_back(entry);
            insertGeometryId(entry.hash, index);
        }
        for (Arena& arena : createdArenas)
            arenas.push_back(std::move(arena));

        totalImageBytes = nextTotalImageBytes;
        totalGeometryBytes = nextTotalGeometryBytes;
        markPrepared(slot, frame);
        if (log)
        {
            log("R5VK deferred model assets prepared slot=%u serial=%llu newImages=%llu newGeometries=%llu",
                frame.slot, static_cast<unsigned long long>(frame.serial),
                static_cast<unsigned long long>(newImages.size()),
                static_cast<unsigned long long>(newGeometries.size()));
        }
    }

    // Records, in order: discard-to-copy layout transitions for every new
    // image, all buffer->image mip copies and the buffer->buffer replica
    // copies, then the transfer->shader-read image barriers and the
    // transfer->vertex-input arena barriers that make everything readable
    // for the later draw recording. Every handle is live and owned by this
    // instance; the command buffer was validated non-null.
    void recordUploads(const vkwsi::Frame& frame, Slot& slot,
        const std::vector<NewImage>& newImages, const std::vector<NewGeometry>& newGeometries,
        const std::vector<ImageEntry>& createdImages, const std::vector<Arena>& createdArenas)
    {
        std::vector<VkImageMemoryBarrier2> toCopy;
        toCopy.reserve(newImages.size());
        for (size_t i = 0; i < newImages.size(); ++i)
        {
            const NewImage& plan = newImages[i];
            VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            barrier.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
            barrier.srcAccessMask = VK_ACCESS_2_NONE;
            barrier.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = createdImages[i].image;
            barrier.subresourceRange =
                VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, plan.image->levels, 0, 1};
            toCopy.push_back(barrier);
        }

        // All mip regions first (stable storage), then the per-image copies
        // that reference ranges of the same vector.
        std::vector<VkBufferImageCopy2> imageRegions;
        std::vector<VkCopyBufferToImageInfo2> imageCopies;
        imageRegions.reserve(newImages.size() * kMaxMipLevels);
        imageCopies.reserve(newImages.size());
        for (size_t imageIndex = 0; imageIndex < newImages.size(); ++imageIndex)
        {
            const NewImage& plan = newImages[imageIndex];
            const uint32_t regionBegin = static_cast<uint32_t>(imageRegions.size());
            MipSpan spans[kMaxMipLevels] = {};
            uint64_t total = 0;
            const level_texture::Format format =
                static_cast<level_texture::Format>(plan.image->format);
            const bool ok = tightChain(format, plan.image->width, plan.image->height,
                plan.image->levels, total, spans);
            check(ok && total == plan.image->byteCount,
                "Vulkan DeferredModelAssets staging mip sizes diverge from the image bytes");
            uint32_t w = plan.image->width;
            uint32_t h = plan.image->height;
            for (uint32_t mip = 0; mip < plan.image->levels; ++mip)
            {
                if (mip != 0u)
                {
                    w = w > 1u ? w >> 1 : 1u;
                    h = h > 1u ? h >> 1 : 1u;
                }
                const uint64_t endOffset =
                    plan.stagingOffset + spans[mip].offset + spans[mip].bytes;
                check(endOffset <= slot.staging.capacity,
                    "Vulkan DeferredModelAssets image copy exceeds staging capacity");
                VkBufferImageCopy2 region{VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2};
                region.bufferOffset =
                    static_cast<VkDeviceSize>(plan.stagingOffset + spans[mip].offset);
                region.bufferRowLength = 0; // tightly packed, level_texture sizes
                region.bufferImageHeight = 0;
                region.imageSubresource = VkImageSubresourceLayers{
                    VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1};
                region.imageOffset = VkOffset3D{0, 0, 0};
                region.imageExtent = VkExtent3D{w, h, 1u};
                imageRegions.push_back(region);
            }
            VkCopyBufferToImageInfo2 copy{VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2};
            copy.srcBuffer = slot.staging.buffer;
            copy.dstImage = createdImages[imageIndex].image;
            copy.dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            copy.regionCount = static_cast<uint32_t>(imageRegions.size()) - regionBegin;
            copy.pRegions = imageRegions.data() + regionBegin;
            imageCopies.push_back(copy);
        }

        // Replica copies grouped into one region per geometry, contiguous
        // runs sharing one arena buffer per copy call.
        std::vector<VkBufferCopy2> geometryRegions;
        geometryRegions.reserve(newGeometries.size());
        for (const NewGeometry& plan : newGeometries)
        {
            check(plan.arenaIndex < createdArenas.size(),
                "Vulkan DeferredModelAssets arena index out of range");
            check(plan.stagingOffset + static_cast<uint64_t>(plan.byteSize) <=
                    slot.staging.capacity,
                "Vulkan DeferredModelAssets geometry copy exceeds staging capacity");
            check(plan.offset + plan.byteSize <= createdArenas[plan.arenaIndex].capacity,
                "Vulkan DeferredModelAssets geometry copy exceeds arena capacity");
            VkBufferCopy2 region{VK_STRUCTURE_TYPE_BUFFER_COPY_2};
            region.srcOffset = static_cast<VkDeviceSize>(plan.stagingOffset);
            region.dstOffset = plan.offset;
            region.size = plan.byteSize;
            geometryRegions.push_back(region);
        }
        std::vector<VkCopyBufferInfo2> geometryCopies;
        {
            size_t begin = 0;
            while (begin < newGeometries.size())
            {
                size_t end = begin + 1;
                while (end < newGeometries.size() &&
                    newGeometries[end].arenaIndex == newGeometries[begin].arenaIndex)
                    ++end;
                check(newGeometries[begin].arenaIndex < createdArenas.size(),
                    "Vulkan DeferredModelAssets arena index out of range");
                VkCopyBufferInfo2 copy{VK_STRUCTURE_TYPE_COPY_BUFFER_INFO_2};
                copy.srcBuffer = slot.staging.buffer;
                copy.dstBuffer = createdArenas[newGeometries[begin].arenaIndex].buffer;
                copy.regionCount = static_cast<uint32_t>(end - begin);
                copy.pRegions = geometryRegions.data() + begin;
                geometryCopies.push_back(copy);
                begin = end;
            }
        }

        std::vector<VkImageMemoryBarrier2> toRead;
        toRead.reserve(newImages.size());
        for (size_t i = 0; i < newImages.size(); ++i)
        {
            const NewImage& plan = newImages[i];
            VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
            barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = createdImages[i].image;
            barrier.subresourceRange =
                VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, plan.image->levels, 0, 1};
            toRead.push_back(barrier);
        }
        std::vector<VkBufferMemoryBarrier2> arenaReads;
        {
            std::vector<uint32_t> touched;
            for (const NewGeometry& plan : newGeometries)
            {
                bool seen = false;
                for (const uint32_t index : touched)
                    seen = seen || index == plan.arenaIndex;
                if (!seen)
                    touched.push_back(plan.arenaIndex);
            }
            arenaReads.reserve(touched.size());
            for (const uint32_t index : touched)
            {
                VkBufferMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
                barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
                barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                barrier.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT;
                barrier.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.buffer = createdArenas[index].buffer;
                barrier.offset = 0;
                barrier.size = VK_WHOLE_SIZE;
                arenaReads.push_back(barrier);
            }
        }

        // Record: transitions, copies, readability.
        if (!toCopy.empty())
        {
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dep.imageMemoryBarrierCount = static_cast<uint32_t>(toCopy.size());
            dep.pImageMemoryBarriers = toCopy.data();
            vkCmdPipelineBarrier2(frame.cmd, &dep);
        }
        for (const VkCopyBufferToImageInfo2& copy : imageCopies)
            vkCmdCopyBufferToImage2(frame.cmd, &copy);
        for (const VkCopyBufferInfo2& copy : geometryCopies)
            vkCmdCopyBuffer2(frame.cmd, &copy);
        {
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            if (!toRead.empty())
            {
                dep.imageMemoryBarrierCount = static_cast<uint32_t>(toRead.size());
                dep.pImageMemoryBarriers = toRead.data();
            }
            if (!arenaReads.empty())
            {
                dep.bufferMemoryBarrierCount = static_cast<uint32_t>(arenaReads.size());
                dep.pBufferMemoryBarriers = arenaReads.data();
            }
            if (dep.imageMemoryBarrierCount != 0u || dep.bufferMemoryBarrierCount != 0u)
                vkCmdPipelineBarrier2(frame.cmd, &dep);
        }
    }

    void resolveOrdinals(Slot& slot, const vk_game::DeferredPacket& packet,
        const std::unordered_map<std::string_view, uint32_t>* plannedImages,
        const std::unordered_map<uint64_t, uint32_t>* plannedGeometries) const
    {
        const auto fill = [&](const vk_game::DeferredModelBinding* bindings, uint32_t count,
                              uint32_t stream)
        {
            for (uint32_t ordinal = 0; ordinal < count; ++ordinal)
            {
                uint32_t idx = findGeometryId(bindings[ordinal].geometryHash);
                if (idx == kInvalidIndex && plannedGeometries != nullptr)
                {
                    const auto found = plannedGeometries->find(bindings[ordinal].geometryHash);
                    if (found != plannedGeometries->end())
                        idx = found->second;
                }
                check(idx != kInvalidIndex,
                    "Vulkan DeferredModelAssets prepared geometry missing");
                slot.geometryOrdinals[stream][ordinal] = idx;
            }
        };
        fill(packet.rigid, packet.rigidCount, 0u);
        fill(packet.skin, packet.skinCount, 1u);
        fill(packet.hands, packet.handCount, 2u);
        for (uint32_t i = 0; i < packet.modelImageCount; ++i)
        {
            const std::string_view name(packet.modelImages[i].name,
                static_cast<std::size_t>(packet.modelImages[i].nameBytes));
            uint32_t idx = findImageId(name);
            if (idx == kInvalidIndex && plannedImages != nullptr)
            {
                const auto found = plannedImages->find(name);
                if (found != plannedImages->end())
                    idx = found->second;
            }
            check(idx != kInvalidIndex,
                "Vulkan DeferredModelAssets prepared image missing");
            slot.imageOrdinals[i] = idx;
        }
    }

    void markPrepared(Slot& slot, const vkwsi::Frame& frame) noexcept
    {
        slot.preparedSerial = frame.serial;
        slot.lastSerial = frame.serial;
        slot.used = true;
        slot.prepared = true;
    }

    static constexpr uint32_t kMaxAllowedFormats = 6;

    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    VkPhysicalDeviceFeatures features{};
    vk_game::Log log = nullptr;
    std::vector<ImageEntry> images;
    std::vector<GeometryEntry> geometries;
    std::vector<Arena> arenas;
    uint64_t totalImageBytes = 0;
    uint64_t totalGeometryBytes = 0;
    std::vector<uint32_t> imageIdSlots;
    std::vector<uint32_t> geometryIdSlots;
    std::array<Slot, Ui::slotCount> slots;
};

DeferredModelAssets::DeferredModelAssets(VkPhysicalDevice physical, VkDevice device,
    vk_game::Log log, bool equipmentHands)
    : state_(std::make_unique<State>(physical, device, log))
{
    state_->equipmentHands = equipmentHands;
}

DeferredModelAssets::~DeferredModelAssets() = default;

void DeferredModelAssets::validate(const vk_game::FlatScene& scene,
    const vk_game::DeferredPacket& packet) const
{
    state_->validate(scene, packet);
}

void DeferredModelAssets::prepare(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
    const vk_game::DeferredPacket& packet)
{
    state_->prepare(frame, scene, packet);
}

DeferredModelAssets::Replica DeferredModelAssets::geometry(const vkwsi::Frame& frame,
    uint32_t stream, uint32_t ordinal) const
{
    check(frame.cmd != VK_NULL_HANDLE,
        "Vulkan DeferredModelAssets geometry without a command buffer");
    check(frame.slot < Ui::slotCount, "Vulkan DeferredModelAssets frame slot out of range");
    check(stream < kStreamCount, "Vulkan DeferredModelAssets stream out of range");
    const State::Slot& slot = state_->slots[frame.slot];
    check(slot.prepared && slot.preparedSerial == frame.serial,
        "Vulkan DeferredModelAssets geometry without a prepare for this serial+slot");
    check(ordinal < slot.geometryOrdinals[stream].size(),
        "Vulkan DeferredModelAssets geometry ordinal out of range");
    const State::GeometryEntry& entry =
        state_->geometries[slot.geometryOrdinals[stream][ordinal]];
    check(entry.buffer != VK_NULL_HANDLE,
        "Vulkan DeferredModelAssets geometry entry without a buffer");
    return Replica{entry.buffer, entry.offset};
}

VkImageView DeferredModelAssets::image(const vkwsi::Frame& frame, uint32_t packetIndex) const
{
    check(frame.cmd != VK_NULL_HANDLE,
        "Vulkan DeferredModelAssets image without a command buffer");
    check(frame.slot < Ui::slotCount, "Vulkan DeferredModelAssets frame slot out of range");
    const State::Slot& slot = state_->slots[frame.slot];
    check(slot.prepared && slot.preparedSerial == frame.serial,
        "Vulkan DeferredModelAssets image without a prepare for this serial+slot");
    check(packetIndex < slot.imageOrdinals.size(),
        "Vulkan DeferredModelAssets image index out of range");
    const State::ImageEntry& entry = state_->images[slot.imageOrdinals[packetIndex]];
    check(entry.view != VK_NULL_HANDLE,
        "Vulkan DeferredModelAssets image entry without a view");
    return entry.view;
}

} // namespace gamevk
