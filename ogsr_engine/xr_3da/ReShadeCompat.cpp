#include "stdafx.h"

#include "../../3rd_party/Src/reshade/reshade.hpp"

EXTERN_C IMAGE_DOS_HEADER __ImageBase;

#pragma warning(disable : 4047)

HINSTANCE hInstance = (HINSTANCE)&__ImageBase;

#pragma warning(default : 4047)

// Credits for idea SSE ReShade Helper https://www.nexusmods.com/skyrimspecialedition/mods/78961
// Extended for D3D11 <-> D3D12 DLSS-G Bridge + HDR10 HUDless ITM (preserves 200-nit OLED HUD)

extern bool DlssGBridge_IsActive();
extern void DlssGBridge_OnInitEffectRuntime(reshade::api::effect_runtime* runtime);
extern void DlssGBridge_OnDestroyEffectRuntime(reshade::api::effect_runtime* runtime);
extern void DlssGBridge_SetEffectsState(reshade::api::effect_runtime* runtime, bool state);
extern bool DlssGBridge_RenderReShadeEffects(reshade::api::effect_runtime* runtime);

static bool s_addon_registered = false;
static reshade::api::effect_runtime* m_runtime = nullptr;
static reshade::api::command_list* m_cmdlist = nullptr;
static reshade::api::resource_view m_rtv = {0};
static reshade::api::resource_view m_rtv_srgb = {0};

static void on_init_effect_runtime(reshade::api::effect_runtime* runtime)
{
    if (!runtime || !runtime->get_device())
        return;

    if (runtime->get_device()->get_api() == reshade::api::device_api::d3d12)
    {
        m_runtime = runtime;
        DlssGBridge_OnInitEffectRuntime(runtime);
    }
    else if (!DlssGBridge_IsActive())
    {
        m_runtime = runtime;
    }
}

static void on_destroy_effect_runtime(reshade::api::effect_runtime* runtime)
{
    DlssGBridge_OnDestroyEffectRuntime(runtime);
    if (m_runtime == runtime)
    {
        m_runtime = nullptr;
        m_cmdlist = nullptr;
        m_rtv = {0};
        m_rtv_srgb = {0};
    }
}

static void on_reshade_begin_effects(reshade::api::effect_runtime* runtime, reshade::api::command_list* cmd_list, reshade::api::resource_view rtv, reshade::api::resource_view rtv_srgb)
{
    if (DlssGBridge_IsActive())
    {
        if (runtime && runtime->get_device() && runtime->get_device()->get_api() == reshade::api::device_api::d3d12)
        {
            m_runtime = runtime;
            DlssGBridge_OnInitEffectRuntime(runtime);
        }
        return;
    }

    m_runtime = runtime;
    m_cmdlist = cmd_list;
    m_rtv = rtv;
    m_rtv_srgb = rtv_srgb;
}

void render_reshade_effects()
{
    if (!m_runtime)
        return;

    if (DlssGBridge_IsActive())
    {
        DlssGBridge_RenderReShadeEffects(m_runtime);
        return;
    }

    if (m_cmdlist && m_rtv.handle != 0)
        m_runtime->render_effects(m_cmdlist, m_rtv, m_rtv_srgb);
}

bool init_reshade()
{
    if (s_addon_registered)
        return true;

    if (!reshade::register_addon(hInstance))
        return false;

    reshade::register_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
    reshade::register_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
    reshade::register_event<reshade::addon_event::reshade_begin_effects>(on_reshade_begin_effects);
    s_addon_registered = true;
    return true;
}

void unregister_reshade()
{
    if (!s_addon_registered)
        return;

    if (m_runtime)
        DlssGBridge_OnDestroyEffectRuntime(m_runtime);

    reshade::unregister_event<reshade::addon_event::reshade_begin_effects>(on_reshade_begin_effects);
    reshade::unregister_event<reshade::addon_event::destroy_effect_runtime>(on_destroy_effect_runtime);
    reshade::unregister_event<reshade::addon_event::init_effect_runtime>(on_init_effect_runtime);
    reshade::unregister_addon(hInstance);

    s_addon_registered = false;
    m_runtime = nullptr;
    m_cmdlist = nullptr;
    m_rtv = {0};
    m_rtv_srgb = {0};
}

void disable_reshade(bool v)
{
    if (!m_runtime)
        return;

    if (DlssGBridge_IsActive())
        DlssGBridge_SetEffectsState(m_runtime, !v); // takes the bridge's presentMutex
    else
        m_runtime->set_effects_state(!v);
}

void get_screenshot_width_and_height(uint32_t* out_width, uint32_t* out_height)
{
    if (m_runtime)
        m_runtime->get_screenshot_width_and_height(out_width, out_height);
}

void capture_screenshot(uint8_t* pixels)
{
    if (m_runtime)
        m_runtime->capture_screenshot(pixels);
}