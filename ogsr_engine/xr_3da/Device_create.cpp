#include "stdafx.h"

// N4.2 ABI 5 surface export gate by Amazon Ergo 1.0 (Bedrock US),
// model ID us.amazon.ergo-1.0, provider amazon-bedrock, December 2026.
// N4.3 ABI 6 treeFrame export gate by Amazon Ergo 1.0 (model ID:
// us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// N4.4 ABI 7 litFrame export gate by Amazon Ergo 1.0 (model ID:
// us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// N6.1 ABI 8 rigidFrame export gate by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.2 ABI 9 skinFrame export gate by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.3 ABI 10 handsFrame export gate by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.3 ABI 11 createFlat/flatFrame export gate and flat device creation by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N7 M1 ABI 12 createDeferred/deferredFrame export gate and deferred-only device creation by Mistral Vibe (mistral-large-4-0), 15 December 2026.
// AI-Model: Amazon Ergo 1.0 (us.amazon.ergo-1.0; amazon-bedrock); Claude Sonnet 5.5 (claude-sonnet-5-5); Mistral Vibe (mistral-large-4-0).
#include "../Include/xrRender/DrawUtils.h"
#include "render.h"
#include "../Include/vk_game_api.h"
#include "../Include/window_mode.h"
#include "../Include/vk_frame.h"
#include "vk_startup.h"

#include <utility>
#include <vector>

namespace
{
// Interactive Vulkan uses R4's borderless placement. CW_USEDEFAULT belongs
// to the initial 640x480 window and would clip a desktop-sized client.
bool PlaceVkWindow(HWND window, HWND after, int width, int height, UINT flags)
{
    const auto& position = window_mode::position();
    int x = position.x, y = position.y;
    if (vk_startup::options.collect && vk_startup::options.interactive)
    {
        if (psDeviceFlags.test(rsFullscreen))
        {
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &info))
                return false;

            const RECT& screen = info.rcMonitor;
            width = screen.right - screen.left;
            height = screen.bottom - screen.top;
            if (!position.valid)
            {
                x = screen.left;
                y = screen.top;
            }
        }
        else if (!position.valid && strstr(Core.Params, "-center_screen"))
        {
            x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
            y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;
        }
        // Otherwise use the requested background origin or R4's default (0, 0).
    }
    else if (!position.valid || (flags & SWP_FRAMECHANGED))
        flags |= SWP_NOMOVE;

    return SetWindowPos(window, after, x, y, width, height, flags | SWP_NOACTIVATE) != FALSE;
}

bool ConfigureVkWindow(HWND window)
{
    if (!window || !IsWindow(window))
    {
        Msg("! R5VK game create: engine window unavailable");
        return false;
    }

    // A captioned window cannot be as tall as the monitor, so Windows cuts the client to less than
    // the desktop mode. -vk_collect compares its view with R4 runs at that mode: borderless, not exclusive.
    const DWORD style = vk_startup::options.collect ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    RECT bounds{0, 0, static_cast<LONG>(psCurrentVidMode[0]), static_cast<LONG>(psCurrentVidMode[1])};
    const auto extendedStyle = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE));
    SetLastError(ERROR_SUCCESS);
    if ((!SetWindowLongPtrW(window, GWL_STYLE, style) && GetLastError() != ERROR_SUCCESS)
        || !AdjustWindowRectEx(&bounds, style, FALSE, extendedStyle)
        || !PlaceVkWindow(window, HWND_NOTOPMOST, bounds.right - bounds.left, bounds.bottom - bounds.top, SWP_FRAMECHANGED)
        || !SetWindowTextW(window, L"OGSR Engine / R5 Vulkan"))
    {
        Msg("! R5VK game window setup failed win32=%lu", GetLastError());
        return false;
    }
    return true;
}

bool UpdateVkExtent(HWND window, u32& width, u32& height, float& halfWidth, float& halfHeight)
{
    RECT client{};
    if (!GetClientRect(window, &client) || client.right <= client.left || client.bottom <= client.top)
        return false;

    width = static_cast<u32>(client.right - client.left);
    height = static_cast<u32>(client.bottom - client.top);
    halfWidth = static_cast<float>(width) / 2.f;
    halfHeight = static_cast<float>(height) / 2.f;
    return true;
}

class VkDeviceRender final : public IRenderDeviceRender
{
public:
    ~VkDeviceRender() override { Destroy(); }
    void Copy(IRenderDeviceRender&) override {}
    void OnDeviceDestroy(BOOL keepTextures) override
    {
        void VkCollectDeviceDestroy(bool);
        VkCollectDeviceDestroy(!!keepTextures);
    }
    void SetupStates() override {}
    void OnDeviceCreate() override { if (vk_game::live) ::Render->create(); }

    void Create(HWND window, u32& width, u32& height, float& halfWidth, float& halfHeight) override
    {
        if (!ConfigureVkWindow(window) || !UpdateVkExtent(window, width, height, halfWidth, halfHeight))
        {
            Fail("engine window or client extent unavailable");
            return;
        }

        module = vk_startup::LoadModule();
        if (!module)
        {
            Fail("module unavailable");
            return;
        }

        const auto query = reinterpret_cast<vk_game::Query>(GetProcAddress(module, "GetVkGameApi"));
        if (!query)
        {
            Msg("! R5VK GetVkGameApi export unavailable win32=%lu", GetLastError());
            Fail("module export unavailable");
            return;
        }

        const auto* api = query();
        if (!api || api->abi != vk_game::version || api->bytes != sizeof(vk_game::Api) ||
            api->frameLayout != vk_frame::layout)
        {
            Msg("! R5VK game ABI mismatch expected=%u/%zu received=%u/%u", vk_game::version, sizeof(vk_game::Api),
                api ? api->abi : 0u, api ? api->bytes : 0u);
            Fail("incompatible module ABI");
            return;
        }
        // N4.1 extends the existing ABI entry-point gate with the generation-checked
        // texture stream; N4.2 adds the immutable surface bindings. N4.3 appends
        // the instanced tree frame. N4.4 appends the lit atmosphere frame.
        // N6.1 appends the rigid frame (ABI 8). Like every other entry point it
        // is required at startup whether or not -vk_rigid is given: an ABI 8
        // module without rigidFrame is rejected before use. N6.2 appends the skin
        // frame (ABI 9) under the same rule: an ABI 9 module without skinFrame is
        // rejected at startup, with or without -vk_skin. N6.3 appends the hands
        // frame (ABI 10) under the same rule: an ABI 10 module without handsFrame is
        // rejected at startup, with or without -level_hands. N6.3 appends the flat UI
        // entry points (ABI 11) under the same rule: a module without createFlat or
        // flatFrame is rejected at startup, with or without -level_ui. Only -level_ui
        // creates the device through createFlat (flat readback enabled); every other
        // mode keeps create. N7 M1 appends the deferred entry points (ABI 12) under
        // the same rule: a module without createDeferred or deferredFrame is rejected
        // at startup, with or without -level_deferred. Only -level_deferred creates the
        // device through createDeferred (deferred packet capture enabled); there is no
        // create or createFlat fallback on its error.
        // Amazon Ergo 1.0 (Bedrock US), December 2026.
        if (!api->create || !api->resize || !api->begin || !api->texture || !api->release || !api->draw || !api->end
            || !api->destroy || !api->controls || !api->uploadWorld || !api->worldFrame || !api->unloadWorld
            || !api->textureBegin || !api->textureUpload || !api->textureEnd || !api->surfaceBegin
            || !api->treeFrame || !api->litFrame || !api->rigidFrame || !api->skinFrame || !api->handsFrame
            || !api->createFlat || !api->flatFrame || !api->createDeferred || !api->deferredFrame
            || !api->uploadLevel || !api->submitFrame)
        {
            Fail("incomplete module API");
            return;
        }
        const bool created = vk_startup::options.needsDeferredDevice()
            ? api->createDeferred(window, Msg, vk_startup::options.validation)
            : vk_startup::options.flat
                ? api->createFlat(window, Msg, vk_startup::options.validation)
                : api->create(window, Msg, vk_startup::options.validation);
        if (!created)
        {
            Fail("Vulkan device initialization failed");
            return;
        }

        vk_game::api = api;
        if (vk_startup::options.controls)
        {
            const bool passed = api->controls();
            Msg("R5VK game controls passed=%d", static_cast<int>(passed));
            if (!passed)
            {
                Fail("Vulkan controls failed");
                return;
            }
        }

        RefreshVideoModes(window);
        Msg("R5VK game device ready extent=%ux%u validation=%d", width, height, static_cast<int>(vk_startup::options.validation));
    }

    void Destroy() override
    {
        if (!modeTokens.empty() && vid_mode_token == modeTokens.data())
            vid_mode_token = nullptr;
        modeTokens.clear();
        modeNames.clear();
        void VkCollectDeviceRelease();
        VkCollectDeviceRelease();
        if (module)
        {
            const auto* api = std::exchange(vk_game::api, nullptr);
            if (api && !api->destroy())
            {
                Msg("! R5VK game device teardown reported failure");
                vk_game::failed = true;
            }
            if (!FreeLibrary(std::exchange(module, nullptr)))
            {
                Msg("! R5VK module unload failed win32=%lu", GetLastError());
                vk_game::failed = true;
            }
        }
    }

    void Reset(HWND window, u32& width, u32& height, float& halfWidth, float& halfHeight) override
    {
        if (const auto* api = vk_game::api)
        {
            if (vk_startup::options.collect)
            {
                // The collector uses a borderless client. Keep its monitor,
                // z-order and activation state even for a background restart.
                const u32 w = psCurrentVidMode[0], h = psCurrentVidMode[1];
                if (!w || !h || w > level_view::kMaxRenderWidth || h > level_view::kMaxRenderHeight ||
                    !PlaceVkWindow(window, nullptr, static_cast<int>(w), static_cast<int>(h), SWP_NOZORDER))
                {
                    Msg("! R5VK vid_restart failed to set client to %ux%u", w, h);
                    return;
                }
            }
            api->resize();
            if (!UpdateVkExtent(window, width, height, halfWidth, halfHeight))
                Msg("! R5VK vid_restart client extent unavailable");
            else
                RefreshVideoModes(window);
        }
    }

    void DeferredLoad(BOOL) override {}
    void ResourcesDeferredUpload() override {}
    void ResourcesGetMemoryUsage(u32& mBase, u32& cBase, u32& mLmaps, u32& cLmaps) override
    {
        mBase = cBase = mLmaps = cLmaps = 0;
    }
    void ResourcesDumpMemoryUsage() override {}
    void ResourcesPrefetchCreateTexture(LPCSTR) override {}
    DeviceState GetDeviceState() override { return vk_game::api && !vk_game::failed ? dsOK : dsLost; }
    void OnAssetsChanged() override {}
    IResourceManager* GetResourceManager() const override
    {
        IResourceManager* VkCollectResourceManager();
        return VkCollectResourceManager(); // null unless -vk_collect
    }

private:
    HMODULE module = nullptr;

    // The Options dialog and console tips use a sentinel-terminated list, even
    // without an R4 device. Only publish pointers after the strings stop moving.
    std::vector<std::string> modeNames;
    std::vector<xr_token> modeTokens;

    void RefreshVideoModes(HWND window)
    {
        if (!vk_startup::options.interactive)
            return;

        std::vector<std::string> names;
        auto add = [&names](u32 width, u32 height) {
            if (!width || !height || width > level_view::kMaxRenderWidth || height > level_view::kMaxRenderHeight)
                return;
            string32 name;
            xr_sprintf(name, sizeof(name), "%ux%u", width, height);
            if (std::find(names.begin(), names.end(), name) == names.end())
                names.emplace_back(name);
        };

        MONITORINFOEXW monitor{};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor))
        {
            DEVMODEW mode{};
            mode.dmSize = sizeof(mode);
            for (DWORD i = 0; EnumDisplaySettingsW(monitor.szDevice, i, &mode); ++i)
                if (mode.dmPelsWidth >= 800)
                    add(mode.dmPelsWidth, mode.dmPelsHeight);
        }
        // Borderless clients also accept custom sizes. Keep the current mode
        // selectable even when Windows cannot enumerate the monitor.
        add(psCurrentVidMode[0], psCurrentVidMode[1]);
        if (names.empty())
        {
            RECT rect{};
            if (GetClientRect(window, &rect))
                add(rect.right, rect.bottom);
        }
        if (names.empty())
            return;

        std::vector<xr_token> tokens;
        for (const auto& name : names)
            tokens.push_back({name.c_str(), static_cast<int>(tokens.size())});
        tokens.push_back({nullptr, -1});
        modeNames.swap(names);
        modeTokens.swap(tokens);
        vid_mode_token = modeTokens.data();
        Msg("R5VK video modes=%u current=%ux%u", static_cast<u32>(modeNames.size()), psCurrentVidMode[0], psCurrentVidMode[1]);
    }

    void Fail(const char* reason)
    {
        Msg("! R5VK game device creation failed: %s", reason);
        vk_game::failed = true;
        Destroy();
    }
};
}

IRenderDeviceRender* CreateVkDeviceRender() { return xr_new<VkDeviceRender>(); }

void DestroyVkDeviceRender(IRenderDeviceRender* device) { xr_delete(device); }

void CRenderDevice::_SetupStates()
{
    // General Render States
    mView.identity();
    mProject.identity();
    mFullTransform.identity();
    vCameraPosition.set(0, 0, 0);
    vCameraDirection.set(0, 0, 1);
    vCameraTop.set(0, 1, 0);
    vCameraRight.set(1, 0, 0);

    m_pRender->SetupStates();
}

void CRenderDevice::_Create()
{
    Memory.mem_compact();

    // after creation
    b_is_Ready = TRUE;

    _SetupStates();

    m_pRender->OnDeviceCreate();

    dwFrame = 0;
}

void CRenderDevice::ConnectToRender()
{
    if (!m_pRender)
        m_pRender = RenderFactory->CreateRenderDeviceRender();
}

void CRenderDevice::Create()
{
    if (b_is_Ready)
        return; // prevent double call

    ZoneScoped;

    Statistic = xr_new<CStats>();

    cdb_clRAY = &Statistic->clRAY; // total: ray-testing
    cdb_clBOX = &Statistic->clBOX; // total: box query
    cdb_clFRUSTUM = &Statistic->clFRUSTUM; // total: frustum query

    if (!m_pRender)
        m_pRender = RenderFactory->CreateRenderDeviceRender();

    Log("Starting RENDER device...");

    fFOV = 90.f;
    fASPECT = 1.f;
    m_pRender->Create(m_hWnd, dwWidth, dwHeight, fWidth_2, fHeight_2);
    if (vk_game::selected && vk_game::failed)
    {
        RenderFactory->DestroyRenderDeviceRender(m_pRender);
        m_pRender = nullptr;
        cdb_clRAY = cdb_clBOX = cdb_clFRUSTUM = nullptr;
        xr_delete(Statistic);
        return;
    }

    _Create();

    PreCache(0, false, false);
}
