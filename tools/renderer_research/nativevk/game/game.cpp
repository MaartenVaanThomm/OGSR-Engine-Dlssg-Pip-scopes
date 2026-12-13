// GPT-6.2 Sol (Codex), December 2026.
#include "vk_game_api.h"

#include "vkwsi.h"
#include "vkwsi_context.h"

#include <exception>
#include <memory>

namespace
{
constexpr uint32_t frameSlots = 2;

struct Renderer
{
    vk_game::Log log;
    vkwsi::Context context;
    vkwsi::Presenter presenter;
    vkwsi::Frame frame{};
    bool open = false;
    bool failed = false;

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

        vkwsi::CreateInfo info;
        info.instance = context.instance;
        info.physical = context.physical;
        info.device = context.device;
        info.queue = context.queue;
        info.queueFamily = context.family;
        info.hwnd = window;
        info.framesInFlight = frameSlots;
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

        *width = frame.extent.width;
        *height = frame.extent.height;
        open = true;
        return true;
    }

    bool end()
    {
        if (failed) return false;
        if (!open) return fail("end without an acquired frame");

        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = frame.view;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.clearValue.color.float32[3] = 1.0f;

        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = frame.extent;
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &color;
        vkCmdBeginRendering(frame.cmd, &rendering);
        vkCmdEndRendering(frame.cmd);
        open = false;
        const auto result = presenter.endFrame(frame);
        if (result.fatal()) return fail(presenter.lastError().c_str());

        if (presenter.stats().framesPresented == 1 && result.status != vkwsi::Status::OutOfDate && log)
            log("R5VK game first present extent=%ux%u format=%d slot=%u",
                frame.extent.width, frame.extent.height, static_cast<int>(frame.format), frame.slot);
        return true;
    }

    bool destroy()
    {
        presenter.destroy();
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
        return !failed && errors == 0 && warnings == 0 && stats.swapchainsCreated == stats.swapchainsDestroyed;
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

vk_game::Texture __cdecl texture(const uint8_t*, uint32_t, uint32_t) noexcept
{
    return {};
}

void __cdecl release(vk_game::Texture) noexcept {}

bool __cdecl draw(vk_game::Texture, const vk_game::Vertex*, uint32_t, const vk_game::Rect*) noexcept
{
    return false;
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
    return false;
}

constexpr vk_game::Api gameApi{vk_game::version, sizeof(vk_game::Api), create, resize, begin, texture, release, draw,
    end, destroy, controls};
}

extern "C" __declspec(dllexport) const vk_game::Api* __cdecl GetVkGameApi() noexcept
{
    return &gameApi;
}
