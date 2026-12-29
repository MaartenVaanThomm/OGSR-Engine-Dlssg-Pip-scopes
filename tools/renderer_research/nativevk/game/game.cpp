// GPT-6.2 Sol (Codex), December 2026.
// N4.1 generation-checked texture streaming by Amazon Ergo 1.0 (Bedrock US).
// N4.2 unlit surface bindings by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N42Bias level sampler mip-bias probe by Mistral Large 4 (mistral-large-4-0).
// N4.3 instanced static-tree frames by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.4 lit static/tree frames and atmosphere sky by Amazon Ergo 1.0 (Bedrock US).
// Author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026. AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
// N4.4 author: Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0; provider: amazon-bedrock),
// 14 December 2026. AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0, amazon-bedrock).
// N5.2 bounded per-cycle UI retirement by Gemini 4 Hydrogen (Medium), December 2026.
// N6.1 rigid-body draw stream ABI 8 by Gemini 4 Hydrogen (Medium), December 2026.
// N6.2 skinned draw stream ABI 9 by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 first-person hands draw stream ABI 10 by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 flat UI host ABI 11 by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 flat reticle Bresenham opt-in by Gemini 4 Hydrogen (Medium), December 2026.
// N7 M1 deferred main-view host ABI 12 (createDeferred/deferredFrame) by
// mistral-large-4-0 (Mistral Vibe, T3 Code sub-agent), 15 December 2026.
// N71Host2 deferred boot/generation gating & state-tracking fixes by
// Gemini 4 Hydrogen (Medium), 15 December 2026.
#include "display_chain.h"
#include "display_stage.h"
#include "planted.h"
#include "flat.h"
#include "ui.h"
#include "level_gpu.h"
#include "submit_check.h"
#include "world.h"
#include "textures.h"
#include "deferred_model_assets.h"
#include "mip_probe.h"
#include "bias_log.h"

#include "level_atmosphere.h"
#include "level_surface.h"
#include "level_texture.h"
#include "level_ui.h"
#include "vk_deferred_packet.h"
#include "vk_frame.h"

#if defined(OGSR_VK_TEST_LABEL)
#include "test_label.h"
#endif

#include "vkwsi.h"
#include "vkwsi_context.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
// Last on purpose: it includes windows.h, whose macros must not reach the headers above.
#include "../../../../ogsr_engine/Include/vk_frame_log.h"

namespace
{
constexpr uint32_t frameSlots = gamevk::Ui::slotCount;
constexpr uint32_t maxSurfaceMaterials = 65536;
static_assert(vk_game::version == 17, "N7 M1 deferred host requires Vulkan game ABI 17");
static_assert(offsetof(vk_game::Api, treeFrame) + sizeof(void*) == offsetof(vk_game::Api, litFrame),
    "litFrame must directly follow treeFrame");
static_assert(offsetof(vk_game::Api, litFrame) + sizeof(void*) == offsetof(vk_game::Api, rigidFrame),
    "rigidFrame must directly follow litFrame");
static_assert(offsetof(vk_game::Api, rigidFrame) + sizeof(void*) == offsetof(vk_game::Api, skinFrame),
    "skinFrame must directly follow rigidFrame");
static_assert(offsetof(vk_game::Api, skinFrame) + sizeof(void*) == offsetof(vk_game::Api, handsFrame),
    "handsFrame must directly follow skinFrame");
static_assert(offsetof(vk_game::Api, handsFrame) + sizeof(void*) == offsetof(vk_game::Api, createFlat),
    "createFlat must directly follow handsFrame");
static_assert(offsetof(vk_game::Api, createFlat) + sizeof(void*) == offsetof(vk_game::Api, flatFrame),
    "flatFrame must directly follow createFlat");
static_assert(offsetof(vk_game::Api, flatFrame) + sizeof(void*) == offsetof(vk_game::Api, createDeferred),
    "createDeferred must directly follow flatFrame");
static_assert(offsetof(vk_game::Api, createDeferred) + sizeof(void*) == offsetof(vk_game::Api, deferredFrame),
    "deferredFrame must directly follow createDeferred");
static_assert(offsetof(vk_game::Api, deferredFrame) + sizeof(void*) == offsetof(vk_game::Api, frameLayout),
    "frameLayout must directly follow deferredFrame");
static_assert(offsetof(vk_game::Api, frameLayout) + sizeof(uint64_t) == offsetof(vk_game::Api, uploadLevel),
    "uploadLevel must directly follow frameLayout");
static_assert(offsetof(vk_game::Api, uploadLevel) + sizeof(void*) == offsetof(vk_game::Api, submitFrame),
    "submitFrame must directly follow uploadLevel");
static_assert(offsetof(vk_game::Api, submitFrame) + sizeof(void*) == sizeof(vk_game::Api),
    "submitFrame must be the final appended ABI member");

struct Renderer
{
    vk_game::Log log;
    vkwsi::Context context;
    std::unique_ptr<gamevk::Ui> ui;
    std::unique_ptr<gamevk::Flat> flat;
    // uploadLevel route. World borrows the level's buffers, so level is
    // declared first and world is always released first.
    std::unique_ptr<gamevk::LevelGpu> level;
    // Frame::images of alpha model casters and cookies, per frame slot, kept
    // while the frame's image set is unchanged.
    struct CasterImages
    {
        std::vector<gamevk::ImageKey> keys;
        std::unique_ptr<gamevk::Textures> textures;
        bool levelSampler = false; // built with the level textures' sampler
    } casterImages[gamevk::Ui::slotCount];
    // Light images of this level, whether or not a slot's set still holds them.
    // Emptied with the level (retireTextures), after the sets, with the GPU idle.
    gamevk::TexturePool imagePool;
    uint64_t poolPeakModelBytes = 0, poolPeakDeviceBytes = 0;
    bool memoryBudget = false; // VK_EXT_memory_budget
    bool verifyUploads = true; // light images only; OGSR_VK_NO_UPLOAD_VERIFY=1
    // ABI 14 display route. The chain holds the exposure history, so it lives
    // as long as the device, not the level; a mip bias change also restarts it.
    std::unique_ptr<gamevk::DisplayChain> displayChain;
    float displayBias = 0.f;
    VkExtent2D displayExtent{};
    std::unique_ptr<gamevk::DisplayStage> displayStages[gamevk::Ui::slotCount];
    struct CubeImages
    {
        std::vector<uint64_t> hashes;
        std::unique_ptr<gamevk::Textures> textures;
    } cubeImages[gamevk::Ui::slotCount];
    level_texture::Sampler surfaceSampler{};
    std::unique_ptr<gamevk::World> world;
    std::unique_ptr<gamevk::Textures> textures;
    std::chrono::steady_clock::time_point textureStart{}; // textureBegin of this set
    uint32_t textureGeneration = 0;
    uint32_t textureCount = 0;
    uint32_t textureUploaded = 0;
    bool textureOpen = false;
    bool textureSealed = false;
    bool surfaceMode = false;
    float surfaceMipBias = 0.f;
    bool worldFrameStarted = false;
    uint32_t lastGeneration = 0;
    vkwsi::Presenter presenter;
    vkwsi::Frame frame{};

    uint64_t firstPresentedGeneration = UINT64_MAX;

    // The first presented world frame of a level generation is always written; the others are per-frame rows.
    void worldPresented(uint32_t generation, unsigned long long serial)
    {
        if (!log)
            return;
        endDropRun();
        if (vk_frame_log::on())
            log("R5VK world presented generation=%u serial=%llu", generation, serial);
        // After the per-frame row: check_live_cordon.py wants "recorded" and "presented" adjacent.
        if (firstPresentedGeneration != generation)
        {
            firstPresentedGeneration = generation;
            log("R5VK world first presented generation=%u serial=%llu", generation, serial);
        }
    }

    // A dropped present is an event. A closed or minimised window may drop frame after frame, so only the
    // first of a run is written, then the length of the run when it ends.
    uint64_t dropRun = 0;

    void worldDropped(uint32_t generation, unsigned long long serial)
    {
        if (!dropRun++ && log)
            log("R5VK world dropped generation=%u serial=%llu", generation, serial);
    }

    void endDropRun()
    {
        if (dropRun > 1 && log)
            log("R5VK world drop run ended count=%llu", static_cast<unsigned long long>(dropRun));
        dropRun = 0;
    }

    uint64_t reportedPresents = 0;
    VkExtent2D reportedExtent{};
    VkExtent2D presentedWorldExtent{};
    bool open = false;
    bool failed = false;
    bool flatEnabled = false;
    // N7 M1: armed by createDeferred only. The deferred device also arms
    // World::enableDeferred exactly once per generation on the surface path and
    // rejects every legacy world submission except the single unsampled
    // handsFrame boot on the first world submission of each generation.
    bool deferredEnabled = false;
    uint32_t deferredArmedGeneration = 0;
    HWND window = nullptr;
    // ABI 13: surface bindings for the StaticExtra checks, and whether this
    // level's ignored static wind was already logged.
    std::vector<level_surface::Binding> surfaceBindings;
    bool windLogged = false;
    // frame_world_generation repeats every frame while uploads are declined.
    bool worldGenerationLogged = false;
    std::filesystem::path outputRoot; // OGSR_VK_OUTPUT of a deferred device
    // Test only (OGSR_VK_INJECT_OUT_OF_DATE, deferred device with validation):
    // the 1-based submitFrame recordings before which to inject.
    std::vector<std::pair<uint64_t, vkwsi::Inject>> injections;
    std::vector<uint64_t> resizes; // grow the window to 800x450 after the size check
    uint64_t submitRecordings = 0;

    bool validWorld(uint32_t generation) const
    {
        return world && world->generation() == generation;
    }

    // The texture calls and unloadWorld serve either route.
    bool validGeometry(uint32_t generation) const
    {
        return validWorld(generation) || (level && level->generation() == generation);
    }

    void retireTextures()
    {
        textures.reset();
        for (CasterImages& cache : casterImages)
            cache = {};
        if (imagePool.peakImages && log)
            log("R5VK light image pool peak_mb=%.1f images=%zu dropped=%zu model_texture_mb=%.1f "
                "device_local_mb=%.1f source=%s",
                imagePool.peakBytes / 1048576.0, imagePool.peakImages, imagePool.dropped,
                poolPeakModelBytes / 1048576.0, poolPeakDeviceBytes / 1048576.0,
                memoryBudget ? "memory_budget" : "module_sums");
        imagePool = {};
        textureGeneration = 0;
        textureCount = 0;
        textureUploaded = 0;
        textureOpen = false;
        textureSealed = false;
        surfaceMode = false;
        worldFrameStarted = false;
        deferredArmedGeneration = 0;
        surfaceBindings.clear();
        windLogged = false;
        worldGenerationLogged = false;
    }

    // Null unless a caster graph has an alpha model or a volume a cookie. The
    // frame passed vk_frame::validate, and the slot's previous frame has
    // finished.
    const gamevk::Textures* lightImages(const vk_frame::Frame& input, const vk_frame::SunShadows* sun,
        const vk_frame::LocalShadows* local, const vk_frame::Meadow* meadow,
        const vk_frame::Emissive* emissive, uint32_t slot, bool display, bool runtimeMarks)
    {
        // The display route samples its sprites as smp_base does.
        bool needed = display || runtimeMarks || (meadow && (meadow->grassCount || meadow->lodCount));
        for (uint32_t i = 0; emissive && i < emissive->count; ++i)
            needed |= emissive->draws[i].image != vk_frame::unused;
        const auto graph = [&](const vk_frame::CasterGraph& g) {
            for (uint32_t i = 0; i < g.modelCount; ++i)
                needed |= g.models[i].image != vk_frame::unused;
        };
        if (sun)
            for (const vk_frame::CasterGraph& cascade : sun->cascades)
                graph(cascade);
        if (local)
            for (uint32_t i = 0; i < local->count; ++i)
            {
                graph(local->volumes[i].graph);
                needed |= local->volumes[i].cookie != vk_frame::unused;
            }
        if (!needed)
            return nullptr;
        const auto setStart = std::chrono::steady_clock::now();
        CasterImages& cache = casterImages[slot];
        std::vector<gamevk::ImageKey> keys(input.imageCount);
        for (uint32_t i = 0; i < input.imageCount; ++i)
        {
            const vk_game::DeferredModelImage& source = input.images[i];
            keys[i] = {source.hash, source.byteCount, source.width, source.height, source.format, source.levels};
        }
        if (cache.textures && cache.keys == keys && cache.levelSampler == display)
            return cache.textures.get();
        auto built = std::make_unique<gamevk::Textures>(context.physical, context.device, context.queue,
            context.family, input.imageCount, display ? surfaceSampler : level_texture::Sampler{}, verifyUploads);
        // Only images the level's pool does not have are uploaded: an upload is
        // synchronous. The pool holds every image a slot's set holds.
        if (cache.textures)
            cache.textures->retain(imagePool); // in use until this moment
        uint32_t uploaded = 0;
        for (uint32_t i = 0; i < input.imageCount; ++i)
        {
            if (built->share(i, imagePool, keys[i]))
                continue;
            ++uploaded;
            const vk_game::DeferredModelImage& source = input.images[i];
            level_texture::Image image;
            image.id = i;
            image.width = source.width, image.height = source.height;
            image.format = static_cast<level_texture::Format>(source.format);
            size_t offset = 0;
            uint32_t width = source.width, height = source.height;
            for (uint32_t mip = 0; mip < source.levels; ++mip)
            {
                uint32_t rowBytes = 0, rows = 0;
                if (!level_texture::layout(image.format, width, height, rowBytes, rows) ||
                    offset + size_t(rowBytes) * rows > source.byteCount)
                    throw std::runtime_error("light image layout");
                image.mips.push_back({width, height, source.bytes + offset, rowBytes, size_t(rowBytes) * rows});
                offset += size_t(rowBytes) * rows;
                width = std::max(1u, width / 2), height = std::max(1u, height / 2);
            }
            built->upload(image);
        }
        built->seal();
        cache.textures = std::move(built);
        cache.keys = std::move(keys);
        cache.levelSampler = display;
        // The slot's old set is gone, and its destructor waited for the queue.
        cache.textures->retain(imagePool);
        if (imagePool.trim(vk_image_pool::capBytes))
            samplePoolPeak();
        if (log)
            log("R5VK light images slot=%u count=%u uploaded=%u shared=%u", slot, input.imageCount, uploaded,
                input.imageCount - uploaded);
        if (uploaded)
            logTextureStats("light", slot, *cache.textures, setStart);
        return cache.textures.get();
    }

    // The other memory in use when the pool is at its largest.
    void samplePoolPeak()
    {
        poolPeakModelBytes = gamevk::DeferredModelAssets::residentImageBytes();
        poolPeakDeviceBytes = poolPeakModelBytes + imagePool.peakBytes;
        if (!memoryBudget)
            return;
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        VkPhysicalDeviceMemoryProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, &budget};
        vkGetPhysicalDeviceMemoryProperties2(context.physical, &properties);
        poolPeakDeviceBytes = 0;
        for (uint32_t i = 0; i < properties.memoryProperties.memoryHeapCount; ++i)
            if (properties.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                poolPeakDeviceBytes += budget.heapUsage[i];
    }

    // Upload timing of a sealed set; wall_ms runs from its first call to here.
    void logTextureStats(const char* set, uint32_t slot, const gamevk::Textures& built,
        std::chrono::steady_clock::time_point start)
    {
        if (!log)
            return;
        const gamevk::TextureStats s = built.stats();
        log("R5VK texture timing set=%s slot=%u images=%u bytes=%llu copy_ms=%.1f submit_ms=%.1f verify_ms=%.1f "
            "upload_ms=%.1f wall_ms=%.1f readback_type=%u readback_flags=0x%x",
            set, slot, s.images, static_cast<unsigned long long>(s.bytes), s.copyMs, s.submitMs, s.verifyMs, s.totalMs,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
            s.readbackType, static_cast<unsigned>(s.readbackFlags));
    }

    // Frame::cubes as cube views, kept per slot while the hashes stay.
    std::vector<VkImageView> cubeViews(const vk_frame::Frame& input, uint32_t slot)
    {
        std::vector<VkImageView> views(input.cubeCount);
        if (!input.cubeCount)
            return views;
        CubeImages& cache = cubeImages[slot];
        std::vector<uint64_t> hashes(input.cubeCount);
        for (uint32_t i = 0; i < input.cubeCount; ++i)
            hashes[i] = input.cubes[i].hash;
        if (!cache.textures || cache.hashes != hashes)
        {
            auto built = std::make_unique<gamevk::Textures>(context.physical, context.device, context.queue,
                context.family, input.cubeCount, surfaceSampler);
            for (uint32_t i = 0; i < input.cubeCount; ++i)
            {
                const vk_game::DeferredModelImage& source = input.cubes[i];
                level_texture::Image image;
                image.id = i;
                image.width = source.width, image.height = source.height;
                image.format = static_cast<level_texture::Format>(source.format);
                size_t offset = 0;
                uint32_t width = source.width, height = source.height;
                for (uint32_t mip = 0; mip < source.levels; ++mip)
                {
                    uint32_t rowBytes = 0, rows = 0;
                    if (!level_texture::layout(image.format, width, height, rowBytes, rows) ||
                        offset + size_t(rowBytes) * rows * 6 > source.byteCount)
                        throw std::runtime_error("cube image layout");
                    image.mips.push_back({width, height, source.bytes + offset, rowBytes, size_t(rowBytes) * rows});
                    offset += size_t(rowBytes) * rows * 6;
                    width = std::max(1u, width / 2), height = std::max(1u, height / 2);
                }
                built->uploadCube(image);
            }
            built->seal();
            cache.textures = std::move(built);
            cache.hashes = std::move(hashes);
        }
        for (uint32_t i = 0; i < input.cubeCount; ++i)
            views[i] = cache.textures->view(i);
        return views;
    }

    bool textureBegin(uint32_t generation, uint32_t count, uint32_t anisotropy, float mipBias)
    {
        if (failed || open)
            return fail("invalid texture begin state");
        if (!validGeometry(generation))
            return fail("invalid texture begin generation");
        if (textures || textureOpen || textureSealed)
            return fail("texture sequence already active");
        if (!context.samplerAnisotropy || !context.textureCompressionBC || !context.computeQueue)
            return fail("native texture features unavailable (samplerAnisotropy, textureCompressionBC, compute queue)");
        level_texture::Sampler sampler;
        sampler.anisotropy = anisotropy;
        sampler.mipBias = mipBias;
        surfaceMipBias = mipBias;
        // N42Bias: empirical hypothesis for the level sampler only — TERRAIN.md 3.1 measured
        // 16x anisotropy with bias -0.5 -> -0.75 on this adapter. No driver bug is claimed and
        // every other adapter keeps the requested default.
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(context.physical, &props);
        if (props.vendorID == 0x10deu &&
            std::strcmp(props.deviceName, "NVIDIA GeForce RTX 3090") == 0 &&
            props.driverVersion == 2588573696u && anisotropy == 16 && mipBias == -0.5f)
            sampler.mipBias = mipBias - 0.25f;
        if (log)
            log("R5VK surface sampler vendor=%u deviceID=%u driverVersion=%u aniso=%u requested=%.3f effective=%.3f",
                props.vendorID, props.deviceID, props.driverVersion, anisotropy,
                static_cast<double>(mipBias), static_cast<double>(sampler.mipBias));
        surfaceSampler = sampler;
        textureStart = std::chrono::steady_clock::now();
        auto candidate = std::make_unique<gamevk::Textures>(context.physical, context.device,
            context.queue, context.family, count, sampler);
        textures = std::move(candidate);
        textureGeneration = generation;
        textureCount = count;
        textureUploaded = 0;
        textureOpen = true;
        textureSealed = false;
        if (log)
            log("R5VK textures begin generation=%u count=%u anisotropy=%u bias=%.3f",
                generation, count, anisotropy, static_cast<double>(mipBias));
        return true;
    }

    bool textureUpload(uint32_t generation, uint32_t id, uint32_t width, uint32_t height,
        uint32_t format, const level_texture::Mip* mips, uint32_t mipCount, uint64_t* verifiedHash)
    {
        if (verifiedHash) *verifiedHash = 0;
        if (failed || open)
            return fail("invalid texture upload state");
        if (!verifiedHash || !mips || !mipCount || mipCount > 16)
            return fail("invalid texture upload arguments");
        if (!validGeometry(generation) || generation != textureGeneration || !textures ||
            !textureOpen || textureSealed)
            return fail("invalid texture upload generation or sequence");
        if (id >= textureCount)
            return fail("texture upload id exceeds declared count");
        level_texture::Image image;
        image.id = id;
        image.width = width;
        image.height = height;
        image.format = static_cast<level_texture::Format>(format);
        image.mips.assign(mips, mips + mipCount);
        uint64_t sourceBytes = 0, sourceHash = 0;
        if (!level_texture::inspect(image, sourceBytes, sourceHash) || !sourceBytes)
            return fail("invalid texture upload image");
        const uint64_t verified = textures->upload(image);
        if (verified != sourceHash)
            return fail("texture upload verification hash mismatch");
        ++textureUploaded;
        if (textureUploaded > textureCount)
            return fail("texture upload count exceeded");
        *verifiedHash = verified;
        return true;
    }

    bool textureEnd(uint32_t generation)
    {
        if (failed || open)
            return fail("invalid texture end state");
        if (!validGeometry(generation) || generation != textureGeneration || !textures ||
            !textureOpen || textureSealed)
            return fail("invalid texture end generation or sequence");
        if (textureUploaded != textureCount)
            return fail("incomplete texture upload sequence");
        textures->seal();
        logTextureStats("level", 0, *textures, textureStart);
        // D's independent mip/readback oracle runs only after the complete
        // upload set is sealed; it throws on any mismatch.
        gamevk::probeMips(context.physical, context.device, context.queue, context.family, log);
        textureSealed = true;
        textureOpen = false;
        if (log)
            log("R5VK textures ready generation=%u count=%u", generation, textureCount);
        return true;
    }

    bool surfaceBegin(uint32_t generation, const level_surface::Binding* bindings,
        uint32_t count, const uint32_t* uvOffsets, uint32_t vbCount)
    {
        if (failed || open)
            return fail("invalid surface begin state");
        if (!validWorld(generation) || generation != textureGeneration || !textures ||
            !textureSealed || textureOpen)
            return fail("invalid surface begin generation or sequence");
        if (surfaceMode || worldFrameStarted)
            return fail("surface bindings already active or world frames already issued");
        if (!bindings)
            return fail("invalid surface bindings");
        if (count < 2 || count > maxSurfaceMaterials)
            return fail("invalid surface binding count");
        if (!uvOffsets)
            return fail("invalid surface uv table");
        if (vbCount == 0 || vbCount > maxSurfaceMaterials ||
            vbCount != world->vertexBufferCount())
            return fail("invalid surface vertex buffer count");
        for (uint32_t vb = 0; vb < vbCount; ++vb)
        {
            const uint32_t offset = uvOffsets[vb];
            if (offset != 0 && offset != 24 && offset != 28 && offset != vk_game::treeLayout)
                return fail("invalid surface uv offset");
        }
        for (uint32_t material = 1; material < count; ++material)
        {
            const level_surface::Binding& binding = bindings[material];
            const uint32_t kind = static_cast<uint32_t>(binding.kind);
            if (kind > static_cast<uint32_t>(level_surface::Kind::Cutout))
                return fail("invalid surface material kind");
            if (!std::isfinite(binding.scale) || binding.scale <= 0.f)
                return fail("invalid surface material scale");
            if (!std::isfinite(binding.alphaRef) || binding.alphaRef < 0.f || binding.alphaRef > 1.f)
                return fail("invalid surface material alpha");
            for (uint32_t id : binding.images)
                if (id >= textureCount)
                    return fail("invalid surface texture id");
        }
        world->enableSurface(bindings, count, uvOffsets, vbCount, *textures, textureCount);
        // N7 M1: on the armed deferred device, enableDeferred runs exactly once
        // for this generation, directly after the surface is enabled.
        if (deferredEnabled && deferredArmedGeneration != generation)
        {
            world->enableDeferred();
            deferredArmedGeneration = generation;
        }
        surfaceBindings.assign(bindings, bindings + count);
        surfaceMode = true;
        if (log)
            log("R5VK surface begin generation=%u bindings=%u vbs=%u", generation, count, vbCount);
        return true;
    }

    // Shared N3/N4.1/N4.2/N4.3/N6.1/N6.2/N6.3 frame path. tree selects the N4.3
    // instanced static-tree submission; atmosphere != nullptr selects the N4.4
    // lit path; rigidMode selects N6.1 rigid-body draws on top of the lit
    // frame; skinMode selects N6.2 skinned draws on top of the rigid frame;
    // handsMode selects N6.3 first-person hands on top of the skin frame.
    bool submitFrame(bool tree, uint32_t generation, const float* vp,
        const level_view::Draw* draws, uint32_t count, int32_t capturePlay,
        const vk_game::TreeBatch* batches, uint32_t batchCount,
        const level_view::Atmosphere* atmosphere = nullptr,
        bool rigidMode = false, const vk_game::RigidDraw* rigid = nullptr,
        uint32_t rigidCount = 0,
        bool skinMode = false, const vk_game::SkinDraw* skin = nullptr,
        uint32_t skinCount = 0,
        bool handsMode = false, const vk_game::SkinDraw* hands = nullptr,
        uint32_t handCount = 0, const float* handsProjection = nullptr)
    {
        const bool lit = atmosphere != nullptr;
        if (lit && !tree)
            return fail("lit frame requires tree framing");
        if (rigidMode && !lit)
            return fail("rigid frame requires lit framing");
        if (skinMode && !rigidMode)
            return fail("skin frame requires rigid framing");
        if (handsMode && !skinMode)
            return fail("hands frame requires skin framing");
        // N7 M1: on a deferred device every legacy world submission fails
        // closed except the single unsampled (capturePlay == -1) handsFrame
        // boot on the first world submission of an armed, sealed surface
        // generation.
        const bool legacyBoot = deferredEnabled &&
            tree && lit && rigidMode && skinMode && handsMode &&
            capturePlay == -1 &&
            !worldFrameStarted &&
            generation != 0 &&
            deferredArmedGeneration == generation &&
            validWorld(generation) &&
            surfaceMode &&
            textureSealed &&
            !textureOpen;
        if (deferredEnabled && !legacyBoot)
            return fail("legacy world submission rejected on deferred device");
        if (tree)
        {
            if (failed || open || textureOpen || !validWorld(generation))
                return fail("invalid tree frame generation or state");
            if (!surfaceMode)
                return fail("tree frame requires surface bindings");
            if (!vp)
                return fail("invalid tree view");
            for (uint32_t i = 0; i < 16; ++i)
                if (!std::isfinite(vp[i]))
                    return fail("invalid tree camera");
            // Validate all borrowed tree/draw data before opening a presenter
            // frame; recordTrees repeats the same check after acquisition.
            world->validateTreeFrame(draws, count, batches, batchCount);
            if (skinMode)
            {
                if (!rigid)
                    return fail("skin frame requires active rigid stream");
                if (!skin)
                    return fail("skin frame requires active skin stream");
            }
            if (handsMode)
            {
                if (!hands)
                    return fail("hands frame requires active hands stream");
                if (!handsProjection)
                    return fail("hands frame requires valid hands projection");
            }
            if (rigidMode)
                world->validateRigidFrame(generation, rigid, rigidCount);
            if (skinMode)
                world->validateSkinFrame(generation, skin, skinCount);
            if (handsMode)
                world->validateHandsFrame(generation, vp, hands, handCount, handsProjection);
        }
        else if (failed || open || textureOpen || !validWorld(generation))
        {
            return fail("invalid world frame generation or state");
        }
        worldFrameStarted = true;
        vkwsi::Frame worldFrame{};
        const auto acquired = presenter.beginFrame(worldFrame);
        if (acquired.status != vkwsi::Status::Ok && acquired.status != vkwsi::Status::Suboptimal)
            return fail(tree ? "tree frame could not acquire" : "world diagnostic could not acquire");
        open = true;
        if (handsMode)
            world->recordHands(worldFrame, vp, draws, count, capturePlay, batches, batchCount, atmosphere, rigid, rigidCount, skin, skinCount, hands, handCount, handsProjection);
        else if (skinMode)
            world->recordSkin(worldFrame, vp, draws, count, capturePlay, batches, batchCount, atmosphere, rigid, rigidCount, skin, skinCount);
        else if (rigidMode)
            world->recordRigid(worldFrame, vp, draws, count, capturePlay, batches, batchCount, atmosphere, rigid, rigidCount);
        else if (lit)
            world->recordLit(worldFrame, vp, draws, count, capturePlay, batches, batchCount, atmosphere);
        else if (tree)
            world->recordTrees(worldFrame, vp, draws, count, capturePlay, batches, batchCount);
        else
            world->record(worldFrame, vp, draws, count, capturePlay);
        const auto result = presenter.endFrame(worldFrame);
        open = false;
        if (result.status != vkwsi::Status::Ok && result.status != vkwsi::Status::Suboptimal)
            return fail(tree ? "tree frame did not present" : "world diagnostic did not present");
        world->submitted(worldFrame);
        worldPresented(generation, worldFrame.serial);
        return true;
    }

    // N4.4 litFrame is treeFrame plus a mandatory atmosphere. Validate it
    // before any generation, tree/batch, or presenter acquisition check so a
    // bad atmosphere fails closed without opening or consuming a frame slot.
    bool litFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount, const level_view::Atmosphere* atmosphere)
    {
        if (!atmosphere)
            return fail("invalid lit atmosphere");
        if (!level_atmosphere::validate(*atmosphere))
            return fail("invalid lit atmosphere");
        return submitFrame(true, generation, vp, draws, count, capturePlay,
            batches, batchCount, atmosphere);
    }

    // N6.1 rigidFrame is litFrame plus an optional rigid-body draw stream.
    // Validate atmosphere and all rigid data before presenter acquisition.
    bool rigidFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount, const level_view::Atmosphere* atmosphere,
        const vk_game::RigidDraw* rigid, uint32_t rigidCount)
    {
        if (!atmosphere)
            return fail("invalid lit atmosphere");
        if (!level_atmosphere::validate(*atmosphere))
            return fail("invalid lit atmosphere");
        return submitFrame(true, generation, vp, draws, count, capturePlay,
            batches, batchCount, atmosphere, true, rigid, rigidCount);
    }

    // N6.2 skinFrame is rigidFrame plus a required active skinned draw stream.
    // Validate atmosphere, rigid (non-null) and skin (non-null) before
    // presenter acquisition.
    bool skinFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount, const level_view::Atmosphere* atmosphere,
        const vk_game::RigidDraw* rigid, uint32_t rigidCount,
        const vk_game::SkinDraw* skin, uint32_t skinCount)
    {
        if (!atmosphere)
            return fail("invalid lit atmosphere");
        if (!level_atmosphere::validate(*atmosphere))
            return fail("invalid lit atmosphere");
        return submitFrame(true, generation, vp, draws, count, capturePlay,
            batches, batchCount, atmosphere, true, rigid, rigidCount,
            true, skin, skinCount);
    }

    // N6.3 handsFrame is skinFrame plus a required active first-person hands
    // draw stream and HUD projection. Validate atmosphere, rigid, skin, hands
    // and handsProjection before presenter acquisition.
    bool handsFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
        uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
        uint32_t batchCount, const level_view::Atmosphere* atmosphere,
        const vk_game::RigidDraw* rigid, uint32_t rigidCount,
        const vk_game::SkinDraw* skin, uint32_t skinCount,
        const vk_game::SkinDraw* hands, uint32_t handCount,
        const float* handsProjection)
    {
        if (!atmosphere)
            return fail("invalid lit atmosphere");
        if (!level_atmosphere::validate(*atmosphere))
            return fail("invalid lit atmosphere");
        return submitFrame(true, generation, vp, draws, count, capturePlay,
            batches, batchCount, atmosphere, true, rigid, rigidCount,
            true, skin, skinCount, true, hands, handCount, handsProjection);
    }

    // N7 M1 deferred main view. A null packet is the inactive form: it records
    // nothing and fails closed so it can never continue an active deferred
    // main view; a non-null packet requires a non-null scene. All borrowed
    // data is validated before the presenter is opened and nothing is retained
    // past this synchronous call.
    bool deferredFrame(const vk_game::FlatScene* scene, const vk_game::DeferredPacket* deferred)
    {
        if (!deferred)
            return fail("inactive deferred packet records nothing");
        if (!scene)
            return fail("deferred frame requires a scene with an active packet");
        if (failed || open || textureOpen)
            return fail("invalid deferred frame state");
        if (!deferredEnabled)
            return fail("deferredFrame requires createDeferred");
        if (!validWorld(scene->generation) || scene->generation == 0 ||
            deferredArmedGeneration != scene->generation || !surfaceMode || !textureSealed)
            return fail("invalid deferred frame generation or state");
        if (deferred->generation != scene->generation)
            return fail("deferred packet generation mismatch");
        if (!scene->atmosphere || !level_atmosphere::validate(*scene->atmosphere))
            return fail("invalid deferred atmosphere");
        if (!scene->vp)
            return fail("invalid deferred view");
        for (uint32_t i = 0; i < 16; ++i)
            if (!std::isfinite(scene->vp[i]))
                return fail("invalid deferred camera");
        if (!scene->rigid || !scene->skin || !scene->hands || !scene->handsProjection)
            return fail("deferred scene requires the complete N6 stream set");
        world->validateDeferred(*scene, *deferred);
        worldFrameStarted = true;
        vkwsi::Frame worldFrame{};
        const auto acquired = presenter.beginFrame(worldFrame);
        if (acquired.status != vkwsi::Status::Ok && acquired.status != vkwsi::Status::Suboptimal)
            return fail("deferred frame could not acquire");
        open = true;
        world->recordDeferred(worldFrame, *scene, *deferred);
        const auto result = presenter.endFrame(worldFrame);
        open = false;
        if (result.status != vkwsi::Status::Ok && result.status != vkwsi::Status::Suboptimal)
            return fail("deferred frame did not present");
        world->submitted(worldFrame);
        worldPresented(scene->generation, worldFrame.serial);
        return true;
    }

    // Checks a borrowed ABI flat frame and copies it into the portable form.
    // Returns null or the reason.
    static const char* convertUi(const vk_game::FlatFrame& input, level_ui::Frame& uiFrame)
    {
        if (input.deviceFrame == 0u)
            return "invalid flat deviceFrame";
        if (input.width == 0u || input.width > level_ui::detail::kMaxExtent ||
            input.height == 0u || input.height > level_ui::detail::kMaxExtent)
            return "invalid flat frame extent";
        if (input.count > level_ui::detail::kMaxDraws)
            return "flat draw count exceeds limit";
        if (input.count > 0u && !input.draws)
            return "invalid flat draws pointer";
        // Validate all borrowed pointers, lengths, and cumulative portable limits
        // before allocating any level_ui buffers.
        uint64_t totalVertices = 0;
        uint64_t totalImageBytes = 0;
        std::unordered_set<const vk_game::FlatImage*> seenImages;
        for (uint32_t i = 0; i < input.count; ++i)
        {
            const vk_game::FlatDraw& fd = input.draws[i];
            if (fd.role < static_cast<uint32_t>(level_ui::Role::Artwork) ||
                fd.role > static_cast<uint32_t>(level_ui::Role::TintedGlyph))
                return "invalid flat draw role";
            const bool reticle = fd.role == static_cast<uint32_t>(level_ui::Role::Reticle);
            const bool font = fd.role == static_cast<uint32_t>(level_ui::Role::Glyph) ||
                fd.role == static_cast<uint32_t>(level_ui::Role::Inverse) ||
                fd.role == static_cast<uint32_t>(level_ui::Role::TintedGlyph);
            if (fd.shadow && !font)
                return "invalid flat draw shadow flag";
            if (reticle)
            {
                if (fd.vertexCount == 0u || (fd.vertexCount & 1u) != 0u)
                    return "invalid flat reticle vertex count";
                if (fd.name != nullptr || fd.nameBytes != 0u || fd.image != nullptr)
                    return "flat reticle must not have name or image";
            }
            else
            {
                if (fd.vertexCount == 0u || (fd.vertexCount % 3u) != 0u ||
                    (font && (fd.vertexCount % 6u) != 0u))
                    return "invalid flat draw vertex count";
                if (!fd.name || fd.nameBytes == 0u ||
                    fd.nameBytes > level_ui::detail::kMaxNameBytes || !fd.image)
                    return "invalid flat draw name or image";
                for (uint32_t b = 0; b < fd.nameBytes; ++b)
                {
                    const char c = fd.name[b];
                    if (c == '\0' || c == '/' || (c >= 'A' && c <= 'Z'))
                        return "invalid flat draw name character";
                }
            }
            if (!fd.vertices)
                return "invalid flat draw vertices pointer";
            totalVertices += fd.vertexCount;
            if (totalVertices > level_ui::detail::kMaxVertices)
                return "flat vertex count exceeds limit";

            const int32_t l = fd.clip[0], t = fd.clip[1], r = fd.clip[2], b = fd.clip[3];
            if (l < 0 || t < 0 || r < 0 || b < 0 || l > r || t > b ||
                r > static_cast<int32_t>(input.width) ||
                b > static_cast<int32_t>(input.height))
                return "invalid flat draw clip";

            for (uint32_t v = 0; v < fd.vertexCount; ++v)
            {
                const level_ui::Vertex& vert = fd.vertices[v];
                if (!std::isfinite(vert.x) || !std::isfinite(vert.y) ||
                    !std::isfinite(vert.u) || !std::isfinite(vert.v))
                    return "non-finite flat vertex";
            }

            if (fd.image && seenImages.insert(fd.image).second)
            {
                const vk_game::FlatImage& img = *fd.image;
                if (img.width == 0u || img.width > level_ui::detail::kMaxExtent ||
                    img.height == 0u || img.height > level_ui::detail::kMaxExtent)
                    return "invalid flat image extent";
                const uint64_t len = static_cast<uint64_t>(img.width) * static_cast<uint64_t>(img.height) * 4ull;
                if (len > level_ui::detail::kMaxImageBytes ||
                    static_cast<uint64_t>(img.bytes) != len || !img.rgba || img.hash == 0ull)
                    return "invalid flat image payload";
                if (input.sample && img.hash != level_ui::hashBytes(img.rgba, img.bytes))
                    return "flat image hash mismatch";
                totalImageBytes += len;
                if (totalImageBytes > level_ui::detail::kMaxFrameImageBytes)
                    return "flat frame image payload exceeds limit";
            }
        }

        // Translate into owned internal level_ui::Frame, deduplicating shared FlatImage pointers.
        std::unordered_map<const vk_game::FlatImage*, std::shared_ptr<const level_ui::Image>> imageMap;
        imageMap.reserve(seenImages.size());
        for (const vk_game::FlatImage* srcImg : seenImages)
        {
            auto dstImg = std::make_shared<level_ui::Image>();
            dstImg->width = srcImg->width;
            dstImg->height = srcImg->height;
            dstImg->hash = srcImg->hash;
            dstImg->rgba.assign(srcImg->rgba, srcImg->rgba + srcImg->bytes);
            imageMap.emplace(srcImg, std::move(dstImg));
        }

        uiFrame.deviceFrame = input.deviceFrame;
        uiFrame.width = input.width;
        uiFrame.height = input.height;
        uiFrame.menu = input.menu;
        uiFrame.sample = input.sample;
        uiFrame.draws.reserve(input.count);
        for (uint32_t i = 0; i < input.count; ++i)
        {
            const vk_game::FlatDraw& fd = input.draws[i];
            level_ui::Draw d;
            d.role = static_cast<level_ui::Role>(fd.role);
            d.shadow = fd.shadow;
            std::memcpy(d.clip, fd.clip, sizeof(d.clip));
            if (d.role != level_ui::Role::Reticle)
            {
                d.name.assign(fd.name, fd.nameBytes);
                d.image = imageMap.at(fd.image);
            }
            d.vertices.assign(fd.vertices, fd.vertices + fd.vertexCount);
            uiFrame.draws.push_back(std::move(d));
        }
        if (!level_ui::validate(uiFrame))
            return "flat frame failed portable validation";
        return nullptr;
    }

    bool flatFrame(const vk_game::FlatScene* scene, const vk_game::FlatFrame* flatInput,
        vk_game::FlatResult* flatOutput)
    {
        if (flatOutput)
        {
            flatOutput->issued = 0;
            flatOutput->digest = 0;
        }
        if (failed || open || textureOpen)
            return fail("invalid flat frame state");
        // A deferred device draws menu frames too (interactive play): no scene,
        // so no world state is read or written, with a level loaded or not.
        const bool deferredMenu = deferredEnabled && !scene && flatInput && flatInput->menu;
        if (!flatEnabled && !deferredMenu)
            return fail("flatFrame requires createFlat");
        if (!flatInput || !flatOutput)
            return fail("invalid flatFrame arguments");
        if (flatInput->menu != (scene == nullptr))
            return fail("flatFrame menu/scene mismatch");

        const uint64_t expectedReadbackBytes =
            static_cast<uint64_t>(flatInput->width) * static_cast<uint64_t>(flatInput->height) * 4ull;
        if (flatInput->sample)
        {
            if (!flatOutput->before || !flatOutput->after ||
                static_cast<uint64_t>(flatOutput->bytes) != expectedReadbackBytes)
                return fail("invalid flat sample readback buffers");
        }
        else if (flatOutput->before != nullptr || flatOutput->after != nullptr || flatOutput->bytes != 0u)
        {
            return fail("unexpected flat non-sample readback buffers");
        }

        level_ui::Frame uiFrame;
        if (const char* error = convertUi(*flatInput, uiFrame))
            return fail(error);

        if (scene)
        {
            if (!scene->atmosphere || !level_atmosphere::validate(*scene->atmosphere))
                return fail("invalid lit atmosphere");
            if (!validWorld(scene->generation))
                return fail("invalid tree frame generation or state");
            if (!surfaceMode)
                return fail("tree frame requires surface bindings");
            if (!scene->vp)
                return fail("invalid tree view");
            for (uint32_t i = 0; i < 16; ++i)
                if (!std::isfinite(scene->vp[i]))
                    return fail("invalid tree camera");
            world->validateTreeFrame(scene->draws, scene->count, scene->batches, scene->batchCount);
            if (!scene->rigid)
                return fail("skin frame requires active rigid stream");
            if (!scene->skin)
                return fail("skin frame requires active skin stream");
            if (!scene->hands)
                return fail("hands frame requires active hands stream");
            if (!scene->handsProjection)
                return fail("hands frame requires valid hands projection");
            world->validateRigidFrame(scene->generation, scene->rigid, scene->rigidCount);
            world->validateSkinFrame(scene->generation, scene->skin, scene->skinCount);
            world->validateHandsFrame(scene->generation, scene->vp, scene->hands, scene->handCount, scene->handsProjection);
        }

        if (!flat)
            flat = std::make_unique<gamevk::Flat>(context.physical, context.device, log, context.bresenhamLines,
                context.samplerAnisotropy);

        if (scene)
            worldFrameStarted = true;
        vkwsi::Frame vkFrame{};
#ifdef R5VK_PLANTED
        // The menu path touching the exposure history.
        if (deferredMenu && displayChain && gamevk::planted::v5("menu_resets_exposure"))
        {
            vkDeviceWaitIdle(context.device);
            displayChain.reset();
        }
#endif
        // A menu frame of interactive play may meet a minimised or resized
        // window: that frame is not drawn (issued 0) and nothing fails.
        const VkExtent2D menuExtent{uiFrame.width, uiFrame.height};
        const auto acquired = presenter.beginFrame(vkFrame, deferredMenu ? &menuExtent : nullptr);
        if (deferredMenu && !acquired.fatal() && acquired.status != vkwsi::Status::Ok &&
            acquired.status != vkwsi::Status::Suboptimal)
        {
            if (log) log("R5VK menu frame skipped dev=%u", uiFrame.deviceFrame);
            return true;
        }
        if (acquired.status != vkwsi::Status::Ok && acquired.status != vkwsi::Status::Suboptimal)
            return fail(scene ? "tree frame could not acquire" : "flat menu frame could not acquire");
        open = true;

        level_ui::Result uiResult{};
        if (scene)
        {
            world->recordHands(vkFrame, scene->vp, scene->draws, scene->count, scene->capturePlay,
                scene->batches, scene->batchCount, scene->atmosphere,
                scene->rigid, scene->rigidCount, scene->skin, scene->skinCount,
                scene->hands, scene->handCount, scene->handsProjection,
                flat.get(), &uiFrame, &uiResult);
        }
        else
        {
            flat->record(vkFrame, uiFrame, uiResult);
#if defined(OGSR_VK_TEST_LABEL)
            gamevk::testlabel::record(vkFrame.cmd, vkFrame.image, vkFrame.view, vkFrame.extent);
#endif
        }

        const auto endRes = presenter.endFrame(vkFrame);
        open = false;
        // OutOfDate: the commands reached the queue, the present was dropped.
        if (endRes.status != vkwsi::Status::Ok && endRes.status != vkwsi::Status::Suboptimal &&
            !(deferredMenu && endRes.status == vkwsi::Status::OutOfDate))
            return fail(scene ? "tree frame did not present" : "flat menu frame did not present");

        bool waited = false;
        if (scene)
            waited = world->submitted(vkFrame);

        if (uiFrame.sample)
        {
            if (!waited && vkDeviceWaitIdle(context.device) != VK_SUCCESS)
                return fail("flat sample wait failed");
            flat->finishAfterWait(vkFrame, uiResult);
            if (uiResult.before.size() != flatOutput->bytes || uiResult.after.size() != flatOutput->bytes)
                return fail("flat sample readback size mismatch");
            std::memcpy(flatOutput->before, uiResult.before.data(), flatOutput->bytes);
            std::memcpy(flatOutput->after, uiResult.after.data(), flatOutput->bytes);
        }

        if (uiResult.issued != uiFrame.draws.size())
            return fail("flat issued draw count mismatch");
        flatOutput->issued = uiResult.issued;
        flatOutput->digest = uiResult.digest;

        if (scene)
            worldPresented(scene->generation, vkFrame.serial);
        if (log && vk_frame_log::on())
            log("R5VK flat presented dev=%u serial=%llu menu=%u count=%u",
                uiFrame.deviceFrame, vkFrame.serial, uiFrame.menu ? 1u : 0u, uiResult.issued);
        return true;
    }

    // The old route's layout (vk_flat_bridge.inl): flat/d<deviceFrame>/ with
    // draws.bin, before.raw and after.raw, and the images under flat/images.
    static bool writeUiCapture(const std::filesystem::path& directory, const level_ui::Frame& frame,
        const level_ui::Result& result)
    {
        const size_t bytes = size_t(frame.width) * frame.height * 4u;
        if (result.before.size() != bytes || result.after.size() != bytes)
            return false;
        const std::filesystem::path images = directory.parent_path() / "images";
        std::filesystem::create_directories(images);
        if (!std::filesystem::create_directory(directory))
            return false;
        const auto write = [](const std::filesystem::path& path, const void* data, size_t size) {
            std::ofstream out(path, std::ios::binary);
            out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
            out.close();
            return !out.fail();
        };
        const std::vector<uint32_t> receipt = level_ui::receipt(frame);
        bool ok = write(directory / "draws.bin", receipt.data(), receipt.size() * sizeof(uint32_t)) &&
            write(directory / "before.raw", result.before.data(), bytes) &&
            write(directory / "after.raw", result.after.data(), bytes);
        for (const level_ui::Draw& draw : frame.draws)
        {
            if (!draw.image)
                continue;
            char name[24];
            std::snprintf(name, sizeof(name), "%016llx.rgba", static_cast<unsigned long long>(draw.image->hash));
            if (!std::filesystem::exists(images / name))
                ok = write(images / name, draw.image->rgba.data(), draw.image->rgba.size()) && ok;
        }
        return ok;
    }

    // ABI 13 submitFrame on an uploadLevel level. A rejected frame records
    // nothing and leaves the device usable; a failure after acquisition does
    // not.
    bool submit(const vk_frame::Frame& input, vk_frame::Result& result)
    {
        const auto report = [&](vk_frame::Status status, const char* token) {
            result = {sizeof(vk_frame::Result), static_cast<uint32_t>(status), vk_frame::unused, vk_frame::unused,
                vk_frame::unused, 0, {}};
            std::strncpy(result.token, token, sizeof(result.token) - 1);
        };
        const auto logged = [&] {
            if (log) log("! R5VK submitFrame: %s", result.token);
            return false;
        };
        const auto reject = [&](const char* token) {
            report(vk_frame::Status::Rejected, token);
            return logged();
        };
        const auto broken = [&](const char* token) {
            report(vk_frame::Status::Failed, token);
            failed = true;
            return logged();
        };
        if (failed)
        {
            report(vk_frame::Status::Failed, "device_failed");
            return logged();
        }
        if (open || textureOpen)
            return reject("frame_state");
        if (!level)
            return reject("level_not_uploaded");
        if (!deferredEnabled)
            return reject("requires_createDeferred");
        if (!surfaceMode || !textureSealed || deferredArmedGeneration != level->generation())
            return reject("surface_not_armed");

        uint32_t viewIndex = 0, section = 0;
        if (const char* token = gamevk::submit::undrawn(input, viewIndex, section))
        {
            reject(token);
            result.view = viewIndex;
            result.section = section;
            return false;
        }
        RECT client{};
        if (!GetClientRect(window, &client))
            return broken("window_lost");
        const vk_frame::Resident resident{level->generation(), textureCount,
            static_cast<uint32_t>(client.right), static_cast<uint32_t>(client.bottom), &level->resident()};
        if (!vk_frame::validate(input, resident, result))
        {
            if (std::strcmp(result.token, "frame_world_generation"))
                return logged();
            if (worldGenerationLogged)
                return false;
            worldGenerationLogged = true;
            return logged();
        }
        level_ui::Frame uiFrame;
        std::filesystem::path uiCapture;
        if (input.ui)
        {
            if (const char* error = convertUi(*input.ui, uiFrame))
            {
                if (log) log("! R5VK submitFrame ui: %s", error);
                return reject("ui_invalid");
            }
            if (uiFrame.menu)
                return reject("ui_menu_on_level");
            // A minimised window has no client size; the presenter skips it.
            if (resident.width && resident.height &&
                (uiFrame.width != resident.width || uiFrame.height != resident.height))
                return reject("ui_extent");
            if (uiFrame.sample)
            {
                if (outputRoot.empty())
                    return reject("ui_capture_without_OGSR_VK_OUTPUT");
                if (!context.bresenhamLines)
                    return reject("ui_capture_without_bresenham_lines");
                uiCapture = outputRoot / "flat" / ("d" + std::to_string(uiFrame.deviceFrame));
                std::error_code error;
                if (std::filesystem::exists(uiCapture, error) || error)
                    return reject("ui_capture_exists");
            }
        }

        const vk_frame::View& view = input.views[0];
        if (!view.scene || !view.deferred)
            return reject("view_without_scene");
        if (view.staticExtraCount && view.staticExtraCount != view.scene->count)
            return reject("static_extra_count");
        const vk_frame::StaticExtra* extra = view.staticExtraCount ? view.staticExtra : nullptr;
        const vk_frame::Wind* wind = view.sections & vk_frame::Section::wind ? view.wind : nullptr;
        uint32_t ordinal = vk_frame::unused;
        const vk_frame::LocalShadows* local = view.sections & vk_frame::Section::local ? view.local : nullptr;
        if (const char* token = gamevk::submit::localLights(*view.deferred, local, ordinal))
        {
            reject(token);
            result.ordinal = ordinal;
            return false;
        }
        if (extra)
            if (const char* token = gamevk::submit::staticExtra(view, surfaceBindings.data(),
                    static_cast<uint32_t>(surfaceBindings.size()), ordinal))
            {
                reject(token);
                result.ordinal = ordinal;
                return false;
            }
        if (!view.scene->atmosphere || !level_atmosphere::validate(*view.scene->atmosphere))
            return reject("atmosphere");

        gamevk::submit::Compact compact;
        const vk_game::FlatScene scene = gamevk::submit::completeScene(*view.scene);
        try
        {
            compact.build(*view.deferred);
            world->validateDeferred(scene, compact.packet);
        }
        catch (const std::exception& error)
        {
            if (log) log("! R5VK submitFrame validation: %s", error.what());
            return reject("module_validate");
        }

        if (input.ui && !flat)
            flat = std::make_unique<gamevk::Flat>(context.physical, context.device, log, context.bresenhamLines,
                context.samplerAnisotropy);

        worldFrameStarted = true;
        ++submitRecordings;
        for (const auto& [at, where] : injections)
            if (at == submitRecordings)
            {
                presenter.injectOutOfDate(where);
                if (log) log("R5VK test inject out_of_date %s recording=%llu",
                    where == vkwsi::Inject::Acquire ? "acquire" : "present", submitRecordings);
            }
        for (const uint64_t at : resizes)
            if (at == submitRecordings)
            {
                SetWindowPos(window, nullptr, 0, 0, 800, 450, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                if (log) log("R5VK test inject resize recording=%llu", submitRecordings);
            }
        vkwsi::Frame target{};
        // The frame was checked against the client size; a zero size is left to
        // the presenter, which reports Minimized.
        const VkExtent2D expected{resident.width, resident.height};
        const auto acquired = presenter.beginFrame(target, &expected);
        if (acquired.status == vkwsi::Status::ExtentChanged)
        {
            report(vk_frame::Status::Skipped, "extent_changed");
            return true;
        }
        if (acquired.fatal())
            return broken("acquire");
        if (acquired.status != vkwsi::Status::Ok && acquired.status != vkwsi::Status::Suboptimal)
        {
            report(vk_frame::Status::Skipped, "not_acquired");
            return true;
        }
        open = true;
        // A dropped present: the commands reached the queue, so the frame is
        // finished like any other and only the status differs.
        bool dropped = false;
        try
        {
            level_ui::Result uiResult{};
            gamevk::FrameSections sections;
            sections.wind = wind;
            if (view.sections & vk_frame::Section::sun)
                sections.sun = view.sun;
            if (view.sections & vk_frame::Section::local)
                sections.local = view.local;
            if (view.sections & vk_frame::Section::meadow)
                sections.meadow = view.meadow;
            sections.mipBias = surfaceMipBias;
            if (view.sections & vk_frame::Section::wallmarks)
                sections.wallmarks = view.wallmarks;
            if (view.sections & vk_frame::Section::emissive)
                sections.emissive = view.emissive;
            if (view.scene)
                sections.handsProjection = view.scene->handsProjection;
            if (view.sections & vk_frame::Section::equipment)
                sections.equipment = view.equipment;
            sections.images = input.images;
            sections.imageCount = input.imageCount;
            sections.sceneGeneration = input.sceneGeneration;
            sections.meshes = input.meshes;
            sections.meshCount = input.meshCount;
            const bool display = view.sections & vk_frame::Section::display && view.display;
            sections.frameImages = lightImages(input, sections.sun, sections.local, sections.meadow,
                sections.emissive, target.slot, display,
                sections.wallmarks && sections.wallmarks->runtimeCount);
            std::vector<VkImageView> cubes;
            if (display)
            {
                if (!displayChain || displayBias != surfaceMipBias || displayExtent.width != target.extent.width ||
                    displayExtent.height != target.extent.height)
                {
                    if (vkDeviceWaitIdle(context.device) != VK_SUCCESS)
                        return broken("display_wait");
                    if (displayBias != surfaceMipBias)
                        for (auto& old : displayStages) // their samplers carry the bias
                            old.reset();
                    if (!displayChain || displayBias != surfaceMipBias)
                        displayChain = std::make_unique<gamevk::DisplayChain>(
                            context.physical, context.device, surfaceMipBias);
                    displayBias = surfaceMipBias;
                    displayChain->resize(target.extent);
                    displayExtent = target.extent;
                }
                auto& stage = displayStages[target.slot];
                if (!stage)
                    stage = std::make_unique<gamevk::DisplayStage>(context.physical, context.device, surfaceMipBias);
                cubes = cubeViews(input, target.slot);
                sections.display = stage.get();
                sections.chain = displayChain.get();
                sections.frame = &input;
                sections.cubes = cubes.data();
                sections.cubeCount = static_cast<uint32_t>(cubes.size());
            }
            world->recordDeferred(target, scene, compact.packet, extra,
                input.ui ? flat.get() : nullptr, &uiFrame, &uiResult, &sections);
            const auto presented = presenter.endFrame(target);
            open = false;
            dropped = presented.status == vkwsi::Status::OutOfDate;
            if (!dropped && presented.status != vkwsi::Status::Ok && presented.status != vkwsi::Status::Suboptimal)
                return broken("present");
            // The commands reached the queue: the exposure history moves on.
            if (sections.chain)
                sections.chain->submitted();
            const bool waited = world->submitted(target);
            if (input.ui && uiResult.issued != uiFrame.draws.size())
                return broken("ui_issued_count");
            if (!uiCapture.empty())
            {
                if (!waited && vkDeviceWaitIdle(context.device) != VK_SUCCESS)
                    return broken("ui_capture_wait");
                flat->finishAfterWait(target, uiResult);
                if (!writeUiCapture(uiCapture, uiFrame, uiResult))
                    return broken("ui_capture_write");
            }
        }
        catch (const std::exception& error)
        {
            if (log) log("! R5VK submitFrame: %s", error.what());
            return broken("record");
        }

        if (!windLogged && extra && !wind)
        {
            uint32_t windy = 0;
            for (uint32_t i = 0; i < view.staticExtraCount; ++i)
                windy += extra[i].wind != 0;
            if (windy && log)
                log("R5VK wind section inactive, static wind ignored draws=%u", windy);
            windLogged = windy != 0;
        }
        if (dropped)
            report(vk_frame::Status::Skipped, "present_out_of_date");
        else
            report(vk_frame::Status::Submitted, "");
        if (!dropped)
        {
            worldPresented(scene.generation, target.serial);
            // Only a successful world present proves the new swapchain size.
            if (log && vk_frame_log::on() && (presentedWorldExtent.width != target.extent.width ||
                presentedWorldExtent.height != target.extent.height))
            {
                presentedWorldExtent = target.extent;
                log("R5VK world extent=%ux%u generation=%u serial=%llu",
                    target.extent.width, target.extent.height, scene.generation, static_cast<unsigned long long>(target.serial));
            }
        }
        else
            worldDropped(scene.generation, target.serial);
        return true;
    }

    bool create(HWND window, bool validation, bool withFlat = false, bool deferred = false)
    {
        if (!IsWindow(window))
            return fail("invalid engine HWND");
        this->window = window;

        vkwsi::Context::Options options;
        options.validation = validation;
        options.bresenhamLines = withFlat || deferred;
        // N7 M1: only the deferred route requests tessellationShader; the
        // Bresenham opt-in and the flat state stay off on this route.
        options.tessellationShader = deferred;
        options.log = [callback = log](const std::string& line) {
            if (callback) callback("R5VK game %s", line.c_str());
        };
        if (!context.create(options))
            return fail(context.error().c_str());

        if (validation && !context.validationActive)
            return fail("requested validation could not be activated");
        uint32_t extensions = 0;
        vkEnumerateDeviceExtensionProperties(context.physical, nullptr, &extensions, nullptr);
        std::vector<VkExtensionProperties> supported(extensions);
        vkEnumerateDeviceExtensionProperties(context.physical, nullptr, &extensions, supported.data());
        for (const VkExtensionProperties& extension : supported)
            memoryBudget |= !std::strcmp(extension.extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
        // Diagnostic only: a scored run must keep the check (check_run.py).
        char off[2];
        verifyUploads = !(GetEnvironmentVariableA("OGSR_VK_NO_UPLOAD_VERIFY", off, sizeof(off)) == 1 && off[0] == '1');
        if (log)
            log("R5VK light image upload verify=%s", verifyUploads ? "on" : "off");
        if (deferred && (!context.tessellationShader || !context.samplerAnisotropy ||
            !context.textureCompressionBC))
            return fail("deferred device features unavailable (tessellationShader, samplerAnisotropy, textureCompressionBC)");
        flatEnabled = withFlat;
        deferredEnabled = deferred;
        if ((flatEnabled || deferred) && !context.bresenhamLines && log)
            log("R5VK flat line rasterization fallback: VK_EXT_line_rasterization/bresenhamLines unavailable; "
                "reticle uses default line rasterization");
        ui = std::make_unique<gamevk::Ui>(context.physical, context.device, log, context.samplerAnisotropy);

        vkwsi::CreateInfo info;
        info.instance = context.instance;
        info.physical = context.physical;
        info.device = context.device;
        info.queue = context.queue;
        info.queueFamily = context.family;
        info.hwnd = window;
        info.framesInFlight = frameSlots;
        // UI captures of the ABI 13 route need the swapchain readback.
        if (deferred)
        {
            wchar_t path[32768];
            const DWORD length = GetEnvironmentVariableW(L"OGSR_VK_OUTPUT", path, static_cast<DWORD>(std::size(path)));
            if (length >= std::size(path))
                return fail("OGSR_VK_OUTPUT too long");
            outputRoot.assign(path, path + length);
        }
        info.readback = ui->readbackRequested() || flatEnabled || !outputRoot.empty();
        info.presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
        info.log = options.log;
        if (presenter.create(info).fatal())
            return fail(presenter.lastError().c_str());

        if (deferred && !readInjections(validation))
            return false;

        if (log) {
            log("R5VK game ready hwnd=%p slots=%u validation=%u", static_cast<void*>(window), frameSlots,
                static_cast<unsigned>(context.validationActive));
            log("R5VK frame log %s", vk_frame_log::on() ? "on" : "off");
        }
        return true;
    }

    // "present:2,acquire:5,resize_:7": inject before those recordings.
    bool readInjections(bool validation)
    {
        char text[256];
        const DWORD length = GetEnvironmentVariableA("OGSR_VK_INJECT_OUT_OF_DATE", text, sizeof(text));
        if (!length)
            return true;
        if (length >= sizeof(text))
            return fail("OGSR_VK_INJECT_OUT_OF_DATE too long");
        if (!validation)
        {
            if (log) log("! R5VK test inject ignored without validation");
            return true;
        }
        for (const char* at = text; *at;)
        {
            const bool acquire = !std::strncmp(at, "acquire:", 8);
            const bool resize = !std::strncmp(at, "resize_:", 8);
            if (!acquire && !resize && std::strncmp(at, "present:", 8))
                return fail("OGSR_VK_INJECT_OUT_OF_DATE malformed");
            char* end = nullptr;
            const uint64_t number = std::strtoull(at + 8, &end, 10);
            if (!number || (*end && *end != ','))
                return fail("OGSR_VK_INJECT_OUT_OF_DATE malformed");
            if (resize)
                resizes.push_back(number);
            else
                injections.emplace_back(number, acquire ? vkwsi::Inject::Acquire : vkwsi::Inject::Present);
            at = *end ? end + 1 : end;
        }
        if (log) log("R5VK test inject armed %s", text);
        return true;
    }

    bool fail(const char* reason)
    {
        failed = true;
        if (log) log("! R5VK game failed: %s", reason);
        return false;
    }

    bool begin(uint32_t* width, uint32_t* height)
    {
        if (width) *width = 0;
        if (height) *height = 0;
        if (failed) return false;
        if (!width || !height || open) return fail("invalid begin arguments or frame already open");

        const auto result = presenter.beginFrame(frame);
        if (result.fatal())
            return fail(presenter.lastError().c_str());
        if (result.status != vkwsi::Status::Ok && result.status != vkwsi::Status::Suboptimal)
            return true;

        ui->begin(frame);
        if (frame.extent.width != reportedExtent.width || frame.extent.height != reportedExtent.height)
        {
            reportedExtent = frame.extent;
            if (log) log("R5VK game extent=%ux%u format=%d", reportedExtent.width, reportedExtent.height, static_cast<int>(frame.format));
        }

        *width = frame.extent.width;
        *height = frame.extent.height;
        open = true;
        return true;
    }

    bool end()
    {
        if (failed) return false;
        if (!open) return fail("end without an acquired frame");

        ui->record(frame);
        open = false;
        const auto result = presenter.endFrame(frame);
        if (result.fatal()) return fail(presenter.lastError().c_str());

        ui->submitted(result.vk, frame);
        const uint64_t presents = presenter.stats().framesPresented;
        if (!reportedPresents && presents && log)
            log("R5VK game first present extent=%ux%u format=%d slot=%u",
                frame.extent.width, frame.extent.height, static_cast<int>(frame.format), frame.slot);
        reportedPresents = presents;
        return true;
    }

    bool destroy()
    {
        const VkResult idle = vkDeviceWaitIdle(context.device);
        if (idle != VK_SUCCESS && log) log("! R5VK game vkDeviceWaitIdle during teardown returned %d", static_cast<int>(idle));
        presenter.destroy();
        flat.reset();
        if (world) fail("unreleased world at shutdown");
        world.reset();
        if (level) fail("unreleased level at shutdown");
        level.reset();
        if (textures) fail("unreleased textures at shutdown");
        retireTextures();
        // Everything that holds device objects goes before context.destroy().
        // These outlive a level, so no level call releases them.
        for (auto& stage : displayStages)
            stage.reset();
        displayChain.reset();
        for (CubeImages& cache : cubeImages)
            cache = {};
        const bool resourcesClean = ui->shutdown();
        ui.reset();
        context.destroy();
        endDropRun();
        const auto& stats = presenter.stats();
        const unsigned errors = context.validationErrors.load();
        const unsigned warnings = context.validationWarnings.load();
        if (log)
            log("R5VK game warnings other=%u loader=%u", context.otherWarnings.load(), context.loaderWarnings.load());
        if (log)
            log("R5VK game teardown begun=%llu presented=%llu minimize=%llu notReady=%llu "
                "resizeExtent=%llu resizeRequested=%llu acquireOutOfDate=%llu presentOutOfDate=%llu "
                "swapchainsCreated=%llu swapchainsDestroyed=%llu validationErrors=%u validationWarnings=%u",
                stats.framesBegun, stats.framesPresented, stats.minimizedSkips, stats.notReady,
                stats.extentRecreate, stats.requestedRecreate, stats.acquireOutOfDate, stats.presentOutOfDate,
                stats.swapchainsCreated, stats.swapchainsDestroyed, errors, warnings);
        return !failed && !open && idle == VK_SUCCESS && resourcesClean && errors == 0 && warnings == 0 && stats.swapchainsCreated == stats.swapchainsDestroyed;
    }
};

std::unique_ptr<Renderer> renderer;

bool __cdecl createImpl(void* window, vk_game::Log log, bool validation, bool withFlat, bool deferred) noexcept
{
    if (renderer)
    {
        if (log) log("! R5VK game device already exists");
        return false;
    }

    try
    {
        auto candidate = std::make_unique<Renderer>();
        candidate->log = log;
        gamevk::biasLog = log;
        if (!candidate->create(static_cast<HWND>(window), validation, withFlat, deferred))
            return false;
        renderer = std::move(candidate);
        return true;
    }
    catch (const std::exception& error)
    {
        if (log) log("! R5VK game create: %s", error.what());
        return false;
    }
    catch (...)
    {
        if (log) log("! R5VK game create: unexpected exception");
        return false;
    }
}

bool __cdecl create(void* window, vk_game::Log log, bool validation) noexcept
{
    return createImpl(window, log, validation, false, false);
}

bool __cdecl createFlat(void* window, vk_game::Log log, bool validation) noexcept
{
    return createImpl(window, log, validation, true, false);
}

// N7 M1 deferred device ABI 12. Arms the tessellationShader-only deferred
// route with no flat state; every other create route is unchanged.
bool __cdecl createDeferred(void* window, vk_game::Log log, bool validation) noexcept
{
    return createImpl(window, log, validation, false, true);
}

template<class Result, class Operation>
Result call(Operation operation) noexcept
{
    if (!renderer) return Result{};
    try
    {
        return operation(*renderer);
    }
    catch (const std::exception& error)
    {
        renderer->fail(error.what());
    }
    catch (...)
    {
        renderer->fail("unexpected module exception");
    }
    return Result{};
}

void __cdecl resize() noexcept
{
    if (renderer) renderer->presenter.requestRecreate();
}

bool __cdecl begin(uint32_t* width, uint32_t* height) noexcept
{
    return call<bool>([&](Renderer& state) { return state.begin(width, height); });
}

vk_game::Texture __cdecl texture(const uint8_t* pixels, uint32_t width, uint32_t height) noexcept
{
    return call<vk_game::Texture>([&](Renderer& state) { return state.failed ? 0 : state.ui->texture(pixels, width, height); });
}

void __cdecl release(vk_game::Texture handle) noexcept
{
    call<bool>([&](Renderer& state) {
        state.ui->release(handle);
        return true;
    });
}

bool __cdecl draw(vk_game::Texture handle, const vk_game::Vertex* stream, uint32_t count, const vk_game::Rect* clip) noexcept
{
    return call<bool>([&](Renderer& state) { return !state.failed && state.ui->draw(handle, stream, count, clip); });
}

bool __cdecl end() noexcept
{
    return call<bool>([](Renderer& state) { return state.end(); });
}

bool __cdecl destroy() noexcept
{
    if (!renderer) return true;
    const bool success = call<bool>([](Renderer& state) { return state.destroy(); });
    renderer.reset();
    return success;
}

bool __cdecl controls() noexcept
{
    return call<bool>([](Renderer& state) { return !state.failed && !state.open && state.ui->controls(); });
}

// N3 live geometry callbacks. GPT-6.3 Astra (Codex).
bool __cdecl uploadWorld(const vk_game::WorldBuffers* src) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (state.failed || state.open || state.world || state.level || state.textures || !src || src->generation <= state.lastGeneration)
            return state.fail("invalid world upload generation or state");
        state.world = std::make_unique<gamevk::World>(state.context.physical, state.context.device, state.log, *src);
        if (state.lastGeneration)
        {
            // Exercise the same admission check as frame and unload, before
            // acquiring a swapchain image or consuming any draw pointers.
            if (state.validWorld(state.lastGeneration) || !state.validWorld(src->generation))
                return state.fail("world generation alias");
            if (state.log) state.log("R5VK world staleRejected=%u current=%u", state.lastGeneration, src->generation);
        }
        state.lastGeneration = src->generation;
        return true;
    });
}

bool __cdecl worldFrame(uint32_t generation, const float* vp, const level_view::Draw* draws, uint32_t count, int32_t capturePlay) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (state.level) return state.fail("worldFrame_rejected_on_uploadLevel_level");
        return state.submitFrame(false, generation, vp, draws, count, capturePlay, nullptr, 0);
    });
}

// N4.3 instanced static-tree frame. All arrays are borrowed for this call only.
bool __cdecl treeFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
    uint32_t batchCount) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (state.level) return state.fail("treeFrame_rejected_on_uploadLevel_level");
        return state.submitFrame(true, generation, vp, draws, count, capturePlay, batches, batchCount);
    });
}

// N4.4 lit static/tree frame: identical to treeFrame plus the required
// atmosphere. Validation happens in Renderer::litFrame before any generation,
// tree/batch, or acquisition work.
bool __cdecl litFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
    uint32_t batchCount, const level_view::Atmosphere* atmosphere) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (state.level) return state.fail("litFrame_rejected_on_uploadLevel_level");
        return state.litFrame(generation, vp, draws, count, capturePlay,
            batches, batchCount, atmosphere);
    });
}

// N6.1 lit static/tree + rigid-body frame.
bool __cdecl rigidFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
    uint32_t batchCount, const level_view::Atmosphere* atmosphere,
    const vk_game::RigidDraw* rigid, uint32_t rigidCount) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (state.level) return state.fail("rigidFrame_rejected_on_uploadLevel_level");
        return state.rigidFrame(generation, vp, draws, count, capturePlay,
            batches, batchCount, atmosphere, rigid, rigidCount);
    });
}

// N6.2 lit static/tree + rigid-body + skinned frame.
bool __cdecl skinFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
    uint32_t batchCount, const level_view::Atmosphere* atmosphere,
    const vk_game::RigidDraw* rigid, uint32_t rigidCount,
    const vk_game::SkinDraw* skin, uint32_t skinCount) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (state.level) return state.fail("skinFrame_rejected_on_uploadLevel_level");
        return state.skinFrame(generation, vp, draws, count, capturePlay,
            batches, batchCount, atmosphere, rigid, rigidCount, skin, skinCount);
    });
}

// N6.3 lit static/tree + rigid-body + skinned + first-person hands frame.
bool __cdecl handsFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
    uint32_t batchCount, const level_view::Atmosphere* atmosphere,
    const vk_game::RigidDraw* rigid, uint32_t rigidCount,
    const vk_game::SkinDraw* skin, uint32_t skinCount,
    const vk_game::SkinDraw* hands, uint32_t handCount,
    const float* handsProjection) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (state.level) return state.fail("handsFrame_rejected_on_uploadLevel_level");
        return state.handsFrame(generation, vp, draws, count, capturePlay,
            batches, batchCount, atmosphere, rigid, rigidCount, skin, skinCount,
            hands, handCount, handsProjection);
    });
}

bool __cdecl flatFrame(const vk_game::FlatScene* scene, const vk_game::FlatFrame* frame,
    vk_game::FlatResult* result) noexcept
{
    return call<bool>([&](Renderer& state) {
        const bool menu = state.deferredEnabled && !scene && frame && frame->menu;
        if (state.level && !menu) return state.fail("flatFrame_rejected_on_uploadLevel_level");
        return state.flatFrame(scene, frame, result);
    });
}

// N7 M1 deferred main view ABI 12. Records and submits one deferred frame;
// a null packet is inactive and records nothing.
bool __cdecl deferredFrame(const vk_game::FlatScene* scene, const vk_game::DeferredPacket* deferred) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (state.level) return state.fail("deferredFrame_rejected_on_uploadLevel_level");
        return state.deferredFrame(scene, deferred);
    });
}

// N7 ABI 13. uploadLevel replaces uploadWorld on the new route: both geometry
// sets, once per level. submitFrame checks its input and draws nothing yet.
bool __cdecl uploadLevel(const vk_frame::LevelBuffers* src) noexcept
{
    return call<bool>([&](Renderer& state) {
        // bytes guards the layout: check it before any other field is read.
        if (state.failed || state.open || state.world || state.level || state.textures || !src ||
            src->bytes != sizeof(vk_frame::LevelBuffers) || src->worldGeneration <= state.lastGeneration)
            return state.fail("invalid level upload generation or state");
        auto level = std::make_unique<gamevk::LevelGpu>(state.context.physical, state.context.device,
            state.context.queue, state.context.family, *src);
        auto world = std::make_unique<gamevk::World>(state.context.physical, state.context.device, state.log, *level);
        state.level = std::move(level);
        state.world = std::move(world);
        state.lastGeneration = src->worldGeneration;
        if (state.log)
            state.log("R5VK level uploaded generation=%u set0=%u set1=%u", src->worldGeneration,
                state.level->layout(0).bytes, state.level->layout(1).bytes);
        return true;
    });
}

bool __cdecl submitFrame(const vk_frame::Frame* frame, vk_frame::Result* result) noexcept
{
    // Nothing of the frame is read without a result to report into.
    if (!result || result->bytes != sizeof(vk_frame::Result))
        return false;
    const auto report = [result](vk_frame::Status status, const char* token) {
        *result = {sizeof(vk_frame::Result), static_cast<uint32_t>(status), vk_frame::unused, vk_frame::unused,
            vk_frame::unused, 0, {}};
        std::strncpy(result->token, token, sizeof(result->token) - 1);
    };
    if (!frame || !renderer)
    {
        report(vk_frame::Status::Rejected, !frame ? "frame_null" : "renderer_missing");
        return false;
    }
    try
    {
        return renderer->submit(*frame, *result);
    }
    catch (const std::exception& error)
    {
        renderer->fail(error.what());
    }
    catch (...)
    {
        renderer->fail("unexpected module exception");
    }
    report(vk_frame::Status::Failed, "exception");
    return false;
}

bool __cdecl unloadWorld(uint32_t generation) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (!state.validGeometry(generation))
            return state.fail("invalid world unload generation");
        if (vkDeviceWaitIdle(state.context.device) != VK_SUCCESS)
            return state.fail("world retirement failed");
        state.flat.reset();
        if (state.surfaceMode && state.ui)
            state.ui->retireAfterIdle();
        // A surface World owns descriptors that reference the sealed texture set,
        // so retire it first. With no surface, keep the N4.1 teardown order.
        const bool hadSurface = state.surfaceMode;
        if (hadSurface) state.world.reset();
        state.retireTextures();
        if (!hadSurface) state.world.reset();
        state.level.reset();
        if (state.log) state.log("R5VK world unloaded generation=%u", generation);
        return true;
    });
}

// N4.1 generation-checked level texture callbacks.
bool __cdecl textureBegin(uint32_t generation, uint32_t count, uint32_t anisotropy, float mipBias) noexcept
{
    return call<bool>([&](Renderer& state) {
        return state.textureBegin(generation, count, anisotropy, mipBias);
    });
}

bool __cdecl textureUpload(uint32_t generation, uint32_t id, uint32_t width, uint32_t height,
    uint32_t format, const level_texture::Mip* mips, uint32_t mipCount, uint64_t* verifiedHash) noexcept
{
    return call<bool>([&](Renderer& state) {
        return state.textureUpload(generation, id, width, height, format, mips, mipCount, verifiedHash);
    });
}

bool __cdecl textureEnd(uint32_t generation) noexcept
{
    return call<bool>([&](Renderer& state) { return state.textureEnd(generation); });
}

// N4.2 immutable surface bindings. Called once after textureEnd and before
// the first surface worldFrame. The engine retains ownership of both input
// arrays; World copies them before this call returns.
bool __cdecl surfaceBegin(uint32_t generation, const level_surface::Binding* bindings,
    uint32_t count, const uint32_t* uvOffsets, uint32_t vbCount) noexcept
{
    return call<bool>([&](Renderer& state) {
        return state.surfaceBegin(generation, bindings, count, uvOffsets, vbCount);
    });
}

constexpr vk_game::Api gameApi{vk_game::version, sizeof(vk_game::Api), create, resize, begin, texture, release, draw,
    end, destroy, controls, uploadWorld, worldFrame, unloadWorld, textureBegin, textureUpload, textureEnd,
    surfaceBegin, treeFrame, litFrame, rigidFrame, skinFrame, handsFrame, createFlat, flatFrame,
    createDeferred, deferredFrame, vk_frame::layout, uploadLevel, submitFrame};
}

#ifdef R5VK_PLANTED
// Marks a test build. The engine refuses r5vkPlanted; the scoring build has another name so the
// frozen engine loads it for control and fault runs. The launchers' text search matches both.
#ifdef R5VK_SCORING
extern "C" __declspec(dllexport) int __cdecl r5vkPlantedScoring() noexcept
#else
extern "C" __declspec(dllexport) int __cdecl r5vkPlanted() noexcept
#endif
{
    return 1;
}
#endif

extern "C" __declspec(dllexport) const vk_game::Api* __cdecl GetVkGameApi() noexcept
{
    return &gameApi;
}
