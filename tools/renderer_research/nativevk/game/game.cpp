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
#include "ui.h"
#include "world.h"
#include "textures.h"
#include "mip_probe.h"

#include "level_atmosphere.h"
#include "level_surface.h"
#include "level_texture.h"

#include "vkwsi.h"
#include "vkwsi_context.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>
#include <memory>

namespace
{
constexpr uint32_t frameSlots = gamevk::Ui::slotCount;
constexpr uint32_t maxSurfaceMaterials = 65536;
static_assert(vk_game::version == 10, "N6.3 requires Vulkan game ABI 10");
static_assert(offsetof(vk_game::Api, treeFrame) + sizeof(void*) == offsetof(vk_game::Api, litFrame),
    "litFrame must directly follow treeFrame");
static_assert(offsetof(vk_game::Api, litFrame) + sizeof(void*) == offsetof(vk_game::Api, rigidFrame),
    "rigidFrame must directly follow litFrame");
static_assert(offsetof(vk_game::Api, rigidFrame) + sizeof(void*) == offsetof(vk_game::Api, skinFrame),
    "skinFrame must directly follow rigidFrame");
static_assert(offsetof(vk_game::Api, skinFrame) + sizeof(void*) == offsetof(vk_game::Api, handsFrame),
    "handsFrame must directly follow skinFrame");
static_assert(offsetof(vk_game::Api, handsFrame) + sizeof(void*) == sizeof(vk_game::Api),
    "handsFrame must be the final appended ABI member");

struct Renderer
{
    vk_game::Log log;
    vkwsi::Context context;
    std::unique_ptr<gamevk::Ui> ui;
    std::unique_ptr<gamevk::World> world;
    std::unique_ptr<gamevk::Textures> textures;
    uint32_t textureGeneration = 0;
    uint32_t textureCount = 0;
    uint32_t textureUploaded = 0;
    bool textureOpen = false;
    bool textureSealed = false;
    bool surfaceMode = false;
    bool worldFrameStarted = false;
    uint32_t lastGeneration = 0;
    vkwsi::Presenter presenter;
    vkwsi::Frame frame{};
    uint64_t reportedPresents = 0;
    VkExtent2D reportedExtent{};
    bool open = false;
    bool failed = false;

    bool validWorld(uint32_t generation) const
    {
        return world && world->generation() == generation;
    }

    void retireTextures()
    {
        textures.reset();
        textureGeneration = 0;
        textureCount = 0;
        textureUploaded = 0;
        textureOpen = false;
        textureSealed = false;
        surfaceMode = false;
        worldFrameStarted = false;
    }

    bool textureBegin(uint32_t generation, uint32_t count, uint32_t anisotropy, float mipBias)
    {
        if (failed || open)
            return fail("invalid texture begin state");
        if (!validWorld(generation))
            return fail("invalid texture begin generation");
        if (textures || textureOpen || textureSealed)
            return fail("texture sequence already active");
        if (!context.samplerAnisotropy || !context.textureCompressionBC || !context.computeQueue)
            return fail("native texture features unavailable (samplerAnisotropy, textureCompressionBC, compute queue)");
        level_texture::Sampler sampler;
        sampler.anisotropy = anisotropy;
        sampler.mipBias = mipBias;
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
        if (!validWorld(generation) || generation != textureGeneration || !textures ||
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
        if (!validWorld(generation) || generation != textureGeneration || !textures ||
            !textureOpen || textureSealed)
            return fail("invalid texture end generation or sequence");
        if (textureUploaded != textureCount)
            return fail("incomplete texture upload sequence");
        textures->seal();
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
        if (log)
            log("R5VK world presented generation=%u serial=%llu", generation, worldFrame.serial);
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

    bool create(HWND window, bool validation)
    {
        if (!IsWindow(window))
            return fail("invalid engine HWND");

        vkwsi::Context::Options options;
        options.validation = validation;
        options.log = [callback = log](const std::string& line) {
            if (callback) callback("R5VK game %s", line.c_str());
        };
        if (!context.create(options))
            return fail(context.error().c_str());

        if (validation && !context.validationActive)
            return fail("requested validation could not be activated");
        ui = std::make_unique<gamevk::Ui>(context.physical, context.device, log);

        vkwsi::CreateInfo info;
        info.instance = context.instance;
        info.physical = context.physical;
        info.device = context.device;
        info.queue = context.queue;
        info.queueFamily = context.family;
        info.hwnd = window;
        info.framesInFlight = frameSlots;
        info.readback = ui->readbackRequested();
        info.presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
        info.log = options.log;
        if (presenter.create(info).fatal())
            return fail(presenter.lastError().c_str());

        if (log)
            log("R5VK game ready hwnd=%p slots=%u validation=%u", static_cast<void*>(window), frameSlots,
                static_cast<unsigned>(context.validationActive));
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
        if (world) fail("unreleased world at shutdown");
        world.reset();
        if (textures) fail("unreleased textures at shutdown");
        retireTextures();
        const bool resourcesClean = ui->shutdown();
        ui.reset();
        context.destroy();
        const auto& stats = presenter.stats();
        const unsigned errors = context.validationErrors.load();
        const unsigned warnings = context.validationWarnings.load();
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

bool __cdecl create(void* window, vk_game::Log log, bool validation) noexcept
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
        if (!candidate->create(static_cast<HWND>(window), validation))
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
        if (state.failed || state.open || state.world || state.textures || !src || src->generation <= state.lastGeneration)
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
        return state.submitFrame(false, generation, vp, draws, count, capturePlay, nullptr, 0);
    });
}

// N4.3 instanced static-tree frame. All arrays are borrowed for this call only.
bool __cdecl treeFrame(uint32_t generation, const float* vp, const level_view::Draw* draws,
    uint32_t count, int32_t capturePlay, const vk_game::TreeBatch* batches,
    uint32_t batchCount) noexcept
{
    return call<bool>([&](Renderer& state) {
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
        return state.handsFrame(generation, vp, draws, count, capturePlay,
            batches, batchCount, atmosphere, rigid, rigidCount, skin, skinCount,
            hands, handCount, handsProjection);
    });
}

bool __cdecl unloadWorld(uint32_t generation) noexcept
{
    return call<bool>([&](Renderer& state) {
        if (!state.validWorld(generation))
            return state.fail("invalid world unload generation");
        if (vkDeviceWaitIdle(state.context.device) != VK_SUCCESS)
            return state.fail("world retirement failed");
        if (state.surfaceMode && state.ui)
            state.ui->retireAfterIdle();
        // A surface World owns descriptors that reference the sealed texture set,
        // so retire it first. With no surface, keep the N4.1 teardown order.
        const bool hadSurface = state.surfaceMode;
        if (hadSurface) state.world.reset();
        state.retireTextures();
        if (!hadSurface) state.world.reset();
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
    surfaceBegin, treeFrame, litFrame, rigidFrame, skinFrame, handsFrame};
}

extern "C" __declspec(dllexport) const vk_game::Api* __cdecl GetVkGameApi() noexcept
{
    return &gameApi;
}
