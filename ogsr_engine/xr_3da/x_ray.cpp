//-----------------------------------------------------------------------------
// File: x_ray.cpp
//
// Programmers:
//	Oles		- Oles Shishkovtsov
//	AlexMX		- Alexander Maksimchuk
// N5.2 in-process save reload lifecycle by Gemini 4 Hydrogen (Medium) (Antigravity), 14 December 2026.
// N6.3 -level_ui flat UI shutdown at clean close by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.3 Vulkan quit: close the active main menu before the level is destroyed, by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.3 deterministic loading illustration in the flat UI reference run, by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
//-----------------------------------------------------------------------------
#include "stdafx.h"
#include "../Include/immersion_replay_script.h"
#include "igame_level.h"
#include "igame_persistent.h"
#include "xr_input.h"
#include "xr_ioconsole.h"
#include "x_ray.h"
#include "std_classes.h"
#include "LightAnimLibrary.h"
#include "../xrcdb/ispatial.h"
#include "ILoadingScreen.h"
#include "DiscordRPC.hpp"
#include "Render.h"
#include "splash.h"
#include "vk_level_probe.h"
#include "vk_startup.h"
#include "../Include/level_logo_choice.h"
#include "../Include/immersion_sim_clock.h"
#include "../xrGame/ImmersionReplay.h"
#include "../Layers/xrRenderPC_R4/vk_flat_bridge.h"
#include "../Include/vk_game_api.h"
#include "../Include/window_mode.h"
#include <shellapi.h>
#include <optional>

#define CORE_FEATURE_SET(feature, section) Core.Features.set(xrCore::Feature::feature, READ_IF_EXISTS(pSettings, r_bool, section, #feature, false))

ENGINE_API CApplication* pApp{};
ENGINE_API bool IS_OGSR_GA{};
ENGINE_API CInifile* pGameIni{};
int max_load_stage{};

bool use_reshade{};
extern bool init_reshade();
extern void unregister_reshade();

// startup point
void InitEngine()
{
    Engine.Initialize();
    Device.Initialize();
}

void InitSettings()
{
    string_path fname;
    FS.update_path(fname, "$game_config$", "system.ltx");
    pSettings = xr_new<CInifile>(fname, TRUE);
    CHECK_OR_EXIT(!pSettings->sections_ordered().empty(), make_string("Cannot find file %s.\nReinstalling application may fix this problem.", fname));

    FS.update_path(fname, "$game_config$", "game.ltx");
    pGameIni = xr_new<CInifile>(fname, TRUE);
    CHECK_OR_EXIT(!pGameIni->sections_ordered().empty(), make_string("Cannot find file %s.\nReinstalling application may fix this problem.", fname));

    IS_OGSR_GA = strstr(READ_IF_EXISTS(pSettings, r_string, "mod_ver", "mod_ver", "nullptr"), "OGSR");

    // load custom shader params declarations

    // Simp: сюда добавлены параметры для актуальных шейдеров, в конфигах их держать не практично (потерялся параметр - и шейдер будет работать не правильно.)
    shader_exports.set_custom_params("shader_param_grayscale", {});

    shader_exports.set_custom_params("pnv_color_old", {});
    shader_exports.set_custom_params("pnv_params_old", {});

    shader_exports.set_custom_params("pnv_color", {});

    shader_exports.set_custom_params("heat_vision_steps", {});
    shader_exports.set_custom_params("heat_vision_blurring", {});
    shader_exports.set_custom_params("heat_fade_distance", {});

    shader_exports.set_custom_params("breath_size", {});
    shader_exports.set_custom_params("breath_idx", {});

    shader_exports.set_custom_params("gasmask_inertia", {});
    shader_exports.set_custom_params("device_inertia", {});

    shader_exports.set_custom_params("mark_number", {});
    shader_exports.set_custom_params("mark_color", {});

    shader_exports.set_custom_params("s3ds_param_1", {});
    shader_exports.set_custom_params("s3ds_param_2", {});
    shader_exports.set_custom_params("s3ds_param_3", {});
    shader_exports.set_custom_params("s3ds_param_4", {});
    shader_exports.set_custom_params("s3ds_pip_params", {});
    //

    if (pSettings->section_exist("shader_params_export"))
    {
        Msg("[shader_params_export] section found!!!");

        const u32 tb_count = pSettings->line_count("shader_params_export");
        for (u32 tb_idx = 0; tb_idx < tb_count; tb_idx++)
        {
            LPCSTR N, V;
            if (pSettings->r_line("shader_params_export", tb_idx, &N, &V))
            {
                if (strstr(N, "_save"))
                    continue;

                shader_exports.set_custom_params(N, Fvector4{});
            }
        }
    }

    FS.init_gamedata_unused();
}
void InitConsole()
{
    Console = xr_new<CConsole>();
    Console->Initialize();

    strcpy_s(Console->ConfigFile, fsgame::user_ltx);
    if (strstr(Core.Params, "-ltx "))
    {
        string64 c_name;
        sscanf(strstr(Core.Params, "-ltx ") + 5, "%[^ ] ", c_name);
        strcpy_s(Console->ConfigFile, c_name);
    }

    CORE_FEATURE_SET(colorize_ammo, "dragdrop");
    CORE_FEATURE_SET(colorize_untradable, "dragdrop");
    CORE_FEATURE_SET(equipped_untradable, "dragdrop");
    CORE_FEATURE_SET(select_mode_1342, "dragdrop");
    CORE_FEATURE_SET(highlight_equipped, "dragdrop");
    CORE_FEATURE_SET(af_radiation_immunity_mod, "features");
    CORE_FEATURE_SET(condition_jump_weight_mod, "features");
    CORE_FEATURE_SET(forcibly_equivalent_slots, "features");
    CORE_FEATURE_SET(slots_extend_menu, "features");
    CORE_FEATURE_SET(dynamic_sun_movement, "features");
    CORE_FEATURE_SET(show_inv_item_condition, "features");
    CORE_FEATURE_SET(remove_alt_keybinding, "features");
    CORE_FEATURE_SET(binoc_firing, "features");
    CORE_FEATURE_SET(cop_style_scope_texture, "features");    
    CORE_FEATURE_SET(stop_anim_playing, "features");
    CORE_FEATURE_SET(corpses_collision, "features");
    CORE_FEATURE_SET(more_hide_weapon, "features");
    CORE_FEATURE_SET(keep_inprogress_tasks_only, "features");
    CORE_FEATURE_SET(show_dialog_numbers, "features");
    CORE_FEATURE_SET(objects_radioactive, "features");
    CORE_FEATURE_SET(af_zero_condition, "features");
    CORE_FEATURE_SET(af_satiety, "features");
    CORE_FEATURE_SET(af_psy_health, "features");
    CORE_FEATURE_SET(outfit_af, "features");
    CORE_FEATURE_SET(gd_master_only, "features");
    CORE_FEATURE_SET(scope_textures_autoresize, "features");
    CORE_FEATURE_SET(ogse_new_slots, "features");
    CORE_FEATURE_SET(ogse_wpn_zoom_system, "features");
    CORE_FEATURE_SET(wpn_cost_include_addons, "features");
    CORE_FEATURE_SET(hard_ammo_reload, "features");
    CORE_FEATURE_SET(engine_ammo_repacker, "features");
    CORE_FEATURE_SET(ruck_flag_preferred, "features");
    CORE_FEATURE_SET(old_outfit_slot_style, "features");
    CORE_FEATURE_SET(npc_simplified_shooting, "features");
    CORE_FEATURE_SET(use_trade_deficit_factor, "features");
    CORE_FEATURE_SET(show_objectives_ondemand, "features");
    CORE_FEATURE_SET(pickup_check_overlaped, "features");
    CORE_FEATURE_SET(actor_thirst, "features");
    CORE_FEATURE_SET(autoreload_wpn, "features");
    CORE_FEATURE_SET(no_progress_bar_animation, "features");
    CORE_FEATURE_SET(disable_dialog_break, "features");
    CORE_FEATURE_SET(busy_actor_restrictions, "features");
    CORE_FEATURE_SET(dont_switch_active_task_by_prio, "features");
}

void InitInput() { pInput = xr_new<CInput>(); }
void destroyInput() { xr_delete(pInput); }

void InitSound1() { CSound_manager_interface::_create(0); }

void InitSound2() { CSound_manager_interface::_create(1); }
void destroySound() { CSound_manager_interface::_destroy(); }

void destroySettings()
{
    xr_delete(pSettings);
    xr_delete(pGameIni);
}
void destroyConsole()
{
    //Console->Destroy();
    xr_delete(Console);
}
void destroyEngine()
{
    // N6.3: close the flat UI capture state once, before the renderer goes away (no-op outside -level_ui,
    // idempotent when the engine is destroyed again).
    vk_flat::shutdown();
    Device.Destroy();
    Engine.Destroy();
}

void execUserScript()
{
    Console->Execute("unbindall");

    if (FS.exist("$app_data_root$", Console->ConfigFile))
    {
        Console->ExecuteScript(Console->ConfigFile);
    }
    else
    {
        string_path default_full_name;

        FS.update_path(default_full_name, "$game_config$", "rspec_default.ltx");

        Console->ExecuteScript(default_full_name);
    }
}

namespace
{
std::string vkLevelCommand;

bool ReadVkLevelCommand(const wchar_t* const* args, int count)
{
    std::wstring command;
    for (int i = 0; i < count; ++i)
    {
        const std::wstring_view arg = args[i];
        if (arg != L"-start" && arg != L"-load")
            continue;
        if (!command.empty() || i + 1 == count || !args[i + 1][0] || args[i + 1][0] == L'-')
            return false;

        const bool start = arg == L"-start";
        std::wstring value = args[++i];
        while (i + 1 < count && args[i + 1][0] != L'-')
        {
            value += L' ';
            value += args[++i];
        }
        if (start)
        {
            const auto open = value.find(L'(');
            const auto close = value.find(L')');
            if (open == std::wstring::npos || close == std::wstring::npos || close <= open + 1
                || value.find(L'/', open + 1) >= close)
                return false;
        }
        command = start ? L"start " : L"load ";
        command += value;
    }
    if (command.empty())
        return false;

    const int size = WideCharToMultiByte(CP_ACP, 0, command.c_str(), static_cast<int>(command.size()), nullptr, 0, nullptr, nullptr);
    if (!size)
        return false;

    vkLevelCommand.resize(size);
    return WideCharToMultiByte(CP_ACP, 0, command.c_str(), static_cast<int>(command.size()), vkLevelCommand.data(), size, nullptr, nullptr) == size;
}
}

static bool vkLeftLevel = false; // interactive: a level was played and left for the main menu

void StartVkLevelLoading()
{
    Console->Execute(vkLevelCommand.c_str());
    Engine.Event.OnFrame();
    if (!vk_game::closing && !vk_game::failed && g_loading_events.empty())
    {
        Msg("! R5VK startup command did not start a level");
        vk_game::failed = true;
    }
}

void FinishVkLevelLoading()
{
    g_loading_events.clear();
    // The R4 disconnect handler runs "main_menu off" while the level and the Lua state are still
    // alive (KERNEL:disconnect, above). The Vulkan path returns from that handler early and ends
    // the level here, so the active menu would otherwise survive ai().unload() (script engine
    // restart inside ~CLevel) and be closed later from CGamePersistent::OnAppEnd against a dialog
    // that no longer exists. Close it now, in the same order as R4: deactivate (restores pause,
    // input capture and the level's frame/render registration), then drop the dialog while the
    // script engine that owns its class is still live.
    if (g_pGamePersistent && g_pGamePersistent->m_pMainMenu && g_pGamePersistent->m_pMainMenu->IsActive())
    {
        g_pGamePersistent->m_pMainMenu->Activate(false);
        g_pGamePersistent->m_pMainMenu->DestroyInternal(true);
    }
    if (g_pGameLevel)
    {
        g_pGameLevel->net_Stop();
        xr_delete(g_pGameLevel);
        g_pGamePersistent->Disconnect();
    }
    pApp->DestroyLoadingScreen();

    if (vk_game::closing)
        Msg(vk_game::reachedLevel ? "R5VK game closing" : "R5VK game loading canceled");
    else if (!vk_game::reachedLevel && !vk_game::failed && !vkLeftLevel)
    {
        Msg("! R5VK game loading exited before Render->level_Load");
        vk_game::failed = true;
    }
}

int Startup()
{
    InitSound1();
    execUserScript();
    // Every run names its test switches; the scorers require these lines.
    if (wchar_t* block = GetEnvironmentStringsW())
    {
        const auto switches = vk_startup::TestSwitches(block);
        FreeEnvironmentStringsW(block);
        Msg("Test switches count=%u", static_cast<u32>(switches.size()));
        for (const std::string& line : switches)
            Msg("Test switch %s", line.c_str());
    }
    // After the user script, so no ltx line can set the flag again.
    wchar_t noGrass[2]{};
    if (vk_startup::options.collect && GetEnvironmentVariableW(L"OGSR_VK_NO_GRASS", noGrass, 2) == 1 && noGrass[0] == L'1')
        vk_startup::options.r4NoGrass = true;
    if (vk_startup::options.r4NoGrass)
    {
        psDeviceFlags.set(rsDetails, FALSE);
        Msg("R4 no_grass on: rsDetails cleared");
    }
    if (vk_startup::options.r4NoEmissive)
        Msg("R4 no_emissive on: emissive passes skipped");
    InitSound2();

    // The Vulkan load command runs after the game app services have started.
    if (!vk_game::selected)
    {
        const auto startupParams = immersion_replay::WithoutReplayOption(Core.Params);
        if (LPCSTR start = strstr(startupParams.c_str(), "-start "))
            Console->Execute(start + 1);
        if (LPCSTR load = strstr(startupParams.c_str(), "-load "))
            Console->Execute(load + 1);
    }

    use_reshade = !vk_game::selected && init_reshade();
    if (vk_game::selected)
        Msg("R5VK game ReShade disabled");

    Device.Create();
    if (vk_game::selected && (vk_game::failed || vk_startup::options.startupOnly))
    {
        if (!vk_game::failed)
            Msg("R5VK game deliberate stop boundary=Device.Create startup_only=%d", static_cast<int>(vk_startup::options.startupOnly));

        destroyConsole();
        destroyEngine();
        destroyInput();
        destroySound();
        destroySettings();
        return vk_game::failed ? 3 : 0;
    }

    if (vk_game::selected)
    {
        void InitializeGameLuaAllocator();
        InitializeGameLuaAllocator();
    }
    LALib.OnCreate();
    pApp = xr_new<CApplication>();
    g_pGamePersistent = (IGame_Persistent*)NEW_INSTANCE(CLSID_GAME_PERSISTANT);
    g_SpatialSpace = xr_new<ISpatial_DB>();
    g_SpatialSpacePhysic = xr_new<ISpatial_DB>();

    if (!vk_game::selected)
    {
        Discord.Init();
        use_reshade = init_reshade();
        if (use_reshade)
            Msg("--[ReShade]: Loaded compatibility addon");
        else
            Msg("!![ReShade]: ReShade not installed or version too old - didn't load compatibility addon");
    }

    // Main cycle
    Memory.mem_usage();

    if (!vk_game::selected || !vk_game::failed)
        Device.Run();

    if (use_reshade)
        unregister_reshade();
    if (!vk_game::selected)
        Discord.Destroy();

    // Destroy APP
    xr_delete(g_SpatialSpacePhysic);
    xr_delete(g_SpatialSpace);
    xr_delete(g_pGamePersistent);
    xr_delete(pApp);
    Engine.Event.Dump();

    if (vk_game::selected)
    {
        destroyConsole();
        destroyEngine();
        destroyInput();
        destroySound();
        LALib.OnDestroy();
        destroySettings();
        return vk_game::failed ? 3 : 0;
    }

    // Destroying
    destroyInput();

    destroySettings();

    LALib.OnDestroy();

    destroyConsole();

    destroySound();

    destroyEngine();
    return 0;
}

constexpr auto dwStickyKeysStructSize = sizeof(STICKYKEYS);
constexpr auto dwFilterKeysStructSize = sizeof(FILTERKEYS);
constexpr auto dwToggleKeysStructSize = sizeof(TOGGLEKEYS);

struct damn_keys_filter
{
    BOOL bScreenSaverState;

    // Sticky & Filter & Toggle keys

    STICKYKEYS StickyKeysStruct;
    FILTERKEYS FilterKeysStruct;
    TOGGLEKEYS ToggleKeysStruct;

    DWORD dwStickyKeysFlags;
    DWORD dwFilterKeysFlags;
    DWORD dwToggleKeysFlags;

    damn_keys_filter()
    {
        // Screen saver stuff

        bScreenSaverState = FALSE;

        // Saveing current state
        SystemParametersInfo(SPI_GETSCREENSAVEACTIVE, 0, (PVOID)&bScreenSaverState, 0);

        if (bScreenSaverState)
            // Disable screensaver
            SystemParametersInfo(SPI_SETSCREENSAVEACTIVE, FALSE, NULL, 0);

        dwStickyKeysFlags = 0;
        dwFilterKeysFlags = 0;
        dwToggleKeysFlags = 0;

        ZeroMemory(&StickyKeysStruct, dwStickyKeysStructSize);
        ZeroMemory(&FilterKeysStruct, dwFilterKeysStructSize);
        ZeroMemory(&ToggleKeysStruct, dwToggleKeysStructSize);

        StickyKeysStruct.cbSize = dwStickyKeysStructSize;
        FilterKeysStruct.cbSize = dwFilterKeysStructSize;
        ToggleKeysStruct.cbSize = dwToggleKeysStructSize;

        // Saving current state
        SystemParametersInfo(SPI_GETSTICKYKEYS, dwStickyKeysStructSize, (PVOID)&StickyKeysStruct, 0);
        SystemParametersInfo(SPI_GETFILTERKEYS, dwFilterKeysStructSize, (PVOID)&FilterKeysStruct, 0);
        SystemParametersInfo(SPI_GETTOGGLEKEYS, dwToggleKeysStructSize, (PVOID)&ToggleKeysStruct, 0);

        if (StickyKeysStruct.dwFlags & SKF_AVAILABLE)
        {
            // Disable StickyKeys feature
            dwStickyKeysFlags = StickyKeysStruct.dwFlags;
            StickyKeysStruct.dwFlags = 0;
            SystemParametersInfo(SPI_SETSTICKYKEYS, dwStickyKeysStructSize, (PVOID)&StickyKeysStruct, 0);
        }

        if (FilterKeysStruct.dwFlags & FKF_AVAILABLE)
        {
            // Disable FilterKeys feature
            dwFilterKeysFlags = FilterKeysStruct.dwFlags;
            FilterKeysStruct.dwFlags = 0;
            SystemParametersInfo(SPI_SETFILTERKEYS, dwFilterKeysStructSize, (PVOID)&FilterKeysStruct, 0);
        }

        if (ToggleKeysStruct.dwFlags & TKF_AVAILABLE)
        {
            // Disable FilterKeys feature
            dwToggleKeysFlags = ToggleKeysStruct.dwFlags;
            ToggleKeysStruct.dwFlags = 0;
            SystemParametersInfo(SPI_SETTOGGLEKEYS, dwToggleKeysStructSize, (PVOID)&ToggleKeysStruct, 0);
        }
    }

    ~damn_keys_filter()
    {
        if (bScreenSaverState)
            // Restoring screen saver
            SystemParametersInfo(SPI_SETSCREENSAVEACTIVE, TRUE, NULL, 0);

        if (dwStickyKeysFlags)
        {
            // Restore StickyKeys feature
            StickyKeysStruct.dwFlags = dwStickyKeysFlags;
            SystemParametersInfo(SPI_SETSTICKYKEYS, dwStickyKeysStructSize, (PVOID)&StickyKeysStruct, 0);
        }

        if (dwFilterKeysFlags)
        {
            // Restore FilterKeys feature
            FilterKeysStruct.dwFlags = dwFilterKeysFlags;
            SystemParametersInfo(SPI_SETFILTERKEYS, dwFilterKeysStructSize, (PVOID)&FilterKeysStruct, 0);
        }

        if (dwToggleKeysFlags)
        {
            // Restore FilterKeys feature
            ToggleKeysStruct.dwFlags = dwToggleKeysFlags;
            SystemParametersInfo(SPI_SETTOGGLEKEYS, dwToggleKeysStructSize, (PVOID)&ToggleKeysStruct, 0);
        }
    }
};

int APIENTRY WinMain_impl(HINSTANCE hInstance, HINSTANCE hPrevInstance, char* lpCmdLine, int nCmdShow)
{
    HANDLE hCheckPresenceMutex = INVALID_HANDLE_VALUE;
    if (!strstr(lpCmdLine, "-multi_instances"))
    { // Check for another instance
        constexpr const char* STALKER_PRESENCE_MUTEX = "STALKER-SoC";
        hCheckPresenceMutex = OpenMutex(READ_CONTROL, FALSE, STALKER_PRESENCE_MUTEX);
        if (hCheckPresenceMutex == nullptr)
        {
            // New mutex
            hCheckPresenceMutex = CreateMutex(nullptr, FALSE, STALKER_PRESENCE_MUTEX);
            if (hCheckPresenceMutex == nullptr)
            {
                // Shit happens
                return 0;
            }
        }
        else
        {
            // Already running
            CloseHandle(hCheckPresenceMutex);
            return 0;
        }
    }

    Debug._initialize();

    // SetThreadAffinityMask		(GetCurrentThread(),1);

    // Title window

    DisableProcessWindowsGhosting();

    ShowSplash(hInstance);

    LPCSTR fsgame_ltx_name = "-fsltx ";
    string_path fsgame = "";
    if (strstr(lpCmdLine, fsgame_ltx_name))
    {
        int sz = xr_strlen(fsgame_ltx_name);
        sscanf(strstr(lpCmdLine, fsgame_ltx_name) + sz, "%[^ ] ", fsgame);
    }

    Core._initialize("xray", NULL, TRUE, fsgame[0] ? fsgame : NULL);
    InitSettings();
    const auto finish = [&](int result)
    {
        Core._destroy();
        if (hCheckPresenceMutex != INVALID_HANDLE_VALUE)
            CloseHandle(hCheckPresenceMutex);
        return result;
    };
    const auto destroyStartupWindow = []
    {
        if (IsWindow(Device.m_hWnd))
            DestroyWindow(Device.m_hWnd);
        Device.m_hWnd = nullptr;
        gGameWindow = nullptr;
        HideSplash();
    };

    using vk_startup::Mode;
    int argc = 0;
    if (auto* args = CommandLineToArgvW(GetCommandLineW(), &argc))
    {
        vk_startup::options = vk_startup::Select(args + 1, argc - 1);
        if (vk_startup::options.mode == Mode::game && !vk_startup::options.startupOnly && !ReadVkLevelCommand(args + 1, argc - 1))
        {
            vk_startup::options.mode = Mode::invalid;
            vk_startup::options.error = "Vulkan game startup requires one -start server(...) or -load <save>";
        }
        LocalFree(args);
    }
    else
    {
        vk_startup::options.mode = Mode::invalid;
        vk_startup::options.error = "could not parse command line";
    }

    const auto mode = vk_startup::options.mode;
    if (mode == Mode::probe || mode == Mode::yard || mode == Mode::invalid)
    {
        // Statically linked R4 objects need factory pointers during CRT teardown.
        void AttachRenderInterfaces();
        AttachRenderInterfaces();

        int result = 2;
        if (mode == Mode::probe)
        {
            HideSplash();
            result = vk_level_probe::Run(lpCmdLine);
            Msg("LEVELPROBE exit=%d", result);
        }
        else if (mode == Mode::yard)
        {
            Device.Initialize();
            HideSplash();
            result = 3;
            if (!Device.m_hWnd)
                Msg("! R5VK yard engine window unavailable");
            else if (const auto module = vk_startup::LoadModule())
            {
                using Run = int (__cdecl*)(HWND, const char*, void (__cdecl*)(const char*, ...));
                const auto run = reinterpret_cast<Run>(GetProcAddress(module, "RunYard"));
                if (run)
                    result = run(Device.m_hWnd, lpCmdLine, Msg);
                else
                    Msg("! R5VK RunYard export unavailable win32=%lu", GetLastError());
                if (!FreeLibrary(module))
                {
                    Msg("! R5VK yard module unload failed win32=%lu", GetLastError());
                    result = 3;
                }
            }
            Msg("R5VK yard exit=%d", result);
        }
        else if (vk_level_probe::hasFlag(lpCmdLine, "-vk_level_probe") || vk_level_probe::hasFlag(lpCmdLine, "-vk_level_probe_dump"))
        {
            Msg("! LEVELPROBE error %s", vk_startup::options.error);
            Msg("LEVELPROBE exit=%d", result);
        }
        else
        {
            Msg("! R5VK startup rejected: %s", vk_startup::options.error);
            Msg("R5VK startup exit=%d", result);
        }

        destroyStartupWindow();
        destroySettings();
        return finish(result);
    }

    vk_game::selected = mode == Mode::game;
    vk_game::live = vk_game::selected && vk_startup::options.live;
    {
        extern ENGINE_API bool g_level_collect;
        g_level_collect = vk_game::live && vk_startup::options.collect;
    }

    // Adjust player & computer name for Asian
    if (pSettings->line_exist("string_table", "no_native_input"))
    {
        strcpy_s(Core.UserName, "Player");
        strcpy_s(Core.CompName, "Computer");
    }

    {
        // Windowed loading does not need to alter system-wide accessibility shortcuts.
        std::optional<damn_keys_filter> filter;
        if (!vk_game::selected && !window_mode::background())
            filter.emplace();

        InitEngine();
        if (vk_game::selected && !Device.m_hWnd)
        {
            void AttachRenderInterfaces();
            AttachRenderInterfaces();
            vk_game::failed = true;
            Msg("! R5VK game engine window unavailable");
            Engine.Destroy();
            destroySettings();
            destroyStartupWindow();
            Msg("R5VK game exit=3");
            return finish(3);
        }

        InitInput();
        InitConsole();

        Engine.External.Initialize();
        Console->Execute("stat_memory");
        const int result = Startup();
        if (vk_game::selected)
        {
            destroyStartupWindow();
            Msg("R5VK game exit=%d", result);
        }
        return finish(result);
    }
}

int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, char* lpCmdLine, int nCmdShow)
{
    gModulesLoaded = true;

    const int status = WinMain_impl(hInstance, hPrevInstance, lpCmdLine, nCmdShow);

    ExitFromWinMain = true;

    return status;
}

CApplication::CApplication() : loadingScreen(nullptr)
{
    ll_dwReference = 0;

    // events
    eQuit = Engine.Event.Handler_Attach("KERNEL:quit", this);
    eStart = Engine.Event.Handler_Attach("KERNEL:start", this);
    eDisconnect = Engine.Event.Handler_Attach("KERNEL:disconnect", this);

    // levels
    Level_Current = 0;
    Level_Scan();

    // Register us
    Device.seqFrame.Add(this, REG_PRIORITY_HIGH + 1000);

    if (!vk_game::selected)
        Console->Show();
}

CApplication::~CApplication()
{
    Console->Hide();
    for (auto& level : Levels)
        xr_free(level.folder);

    Device.seqFrame.Remove(this);

    // events
    Engine.Event.Handler_Detach(eDisconnect, this);
    Engine.Event.Handler_Detach(eStart, this);
    Engine.Event.Handler_Detach(eQuit, this);
}

void CApplication::OnEvent(EVENT E, u64 P1, u64 P2)
{
    if (E == eQuit)
    {
        if (vk_game::selected)
            vk_game::closing = true;
        PostQuitMessage(0);
    }
    else if (E == eStart)
    {
        LPSTR op_server = LPSTR(P1);
        LPSTR op_client = LPSTR(P2);
        if (vk_game::selected && (g_pGameLevel || vk_game::failed || vk_game::closing))
        {
            xr_free(op_server);
            xr_free(op_client);
            return;
        }
        if (vk_game::live)
            Msg("R5VK live start frame=%u", Device.dwFrame);

        R_ASSERT(0 == g_pGameLevel);
        R_ASSERT(g_pGamePersistent);

        {
            if (!vk_game::selected || vk_startup::options.interactive) // interactive may load from the menu
                Console->Execute("main_menu off");
            Console->Hide();
            
            g_pGamePersistent->PreStart(op_server);
            
            g_pGameLevel = (IGame_Level*)NEW_INSTANCE(CLSID_GAME_LEVEL);

            pApp->LoadBegin();
            g_pGamePersistent->Start(op_server);
            g_pGameLevel->net_Start(op_server, op_client);
            pApp->LoadEnd();
        }
        xr_free(op_server);
        xr_free(op_client);
    }
    else if (E == eDisconnect)
    {
        const bool vkLiveReload = vk_game::selected && vk_game::live && !vk_game::failed && !vk_game::closing &&
            (Engine.Event.Peek("KERNEL:start") || vk_startup::options.interactive);
        if (vk_game::selected && !vkLiveReload)
        {
            vk_game::closing = true;
            PostQuitMessage(0);
            return;
        }
        if (vkLiveReload)
        {
            Msg("R5VK live disconnect pending_start=1 frame=%u", Device.dwFrame);
            if (load_screen_renderer.b_registered)
                load_screen_renderer.stop();
            else
                DestroyLoadingScreen();
            Device.PreCache(0, false, false);
        }
        if (g_pGameLevel)
        {
            if (!vk_game::selected || vk_startup::options.interactive)
                Console->Execute("main_menu off");
            Console->Hide();

            g_pGameLevel->net_Stop();
            xr_delete(g_pGameLevel);

            Console->Show();

            if (!vk_game::selected && (FALSE == Engine.Event.Peek("KERNEL:quit")) && (FALSE == Engine.Event.Peek("KERNEL:start")))
            {
                Console->Execute("main_menu on");
            }
        }

        g_pGamePersistent->Disconnect();
        if (vkLiveReload)
            vk_game::reachedLevel = false;
        // Interactive play may leave to the main menu, as in R4; other Vulkan runs close above.
        if (vkLiveReload && vk_startup::options.interactive && !Engine.Event.Peek("KERNEL:start") &&
            !Engine.Event.Peek("KERNEL:quit"))
        {
            vkLeftLevel = true;
            Console->Execute("main_menu on");
        }
    }
}

static CTimer phase_timer;
extern ENGINE_API BOOL g_appLoaded = FALSE;

void CApplication::LoadBegin(bool quick)
{
    ll_dwReference++;
    if (1 == ll_dwReference)
    {
        g_appLoaded = FALSE;

        phase_timer.Start();

        load_stage = 0;
        if (quick)
            max_load_stage = 4; // при быстром сохранении меньше фаз загрузки. 4 вроде б
        else 
            max_load_stage = 16; // 17; //KRodin: пересчитал кол-во стадий, у нас их 15 при создании НИ + 1 на автопаузу
    }
}

void CApplication::LoadEnd()
{
    ll_dwReference--;
    if (0 == ll_dwReference)
    {
        Msg("* phase time: %d ms", phase_timer.GetElapsed_ms());
        Msg("* phase cmem: %d K", Memory.mem_usage() / 1024);
        Console->Execute("stat_memory");
        g_appLoaded = TRUE;
    }
}

void CApplication::SetLoadingScreen(ILoadingScreen* newScreen)
{
    if (loadingScreen)
    {
        Log("! Trying to create new loading screen, but there is already one..");
        xr_delete(newScreen);
        return;
    }

    loadingScreen = newScreen;
}

void CApplication::DestroyLoadingScreen()
{
    xr_delete(loadingScreen);
    if (vk_game::selected)
        ll_dwReference = 0;
}

void CApplication::LoadDraw() const
{
    // on_idle requests a final loading draw after the level callback. The
    // fixed-camera diagnostic already presented the world in that callback.
    if (vk_game::selected && vk_startup::options.world && !vk_game::live && vk_game::reachedLevel)
        return;
    if (g_appLoaded || (vk_game::selected && (vk_game::failed || vk_game::closing || !loadingScreen)))
        return;
    Device.dwFrame += 1;

    if (!Device.Begin())
        return;

    load_draw_internal();

    Device.End();
}

void CApplication::LoadForceFinish() { loadingScreen->ForceFinish(); }

void CApplication::SetLoadStageTitle(pcstr _ls_title) { loadingScreen->SetStageTitle(_ls_title); }

void CApplication::LoadTitleInt() { loadingScreen->SetStageTip(); }

void CApplication::LoadStage()
{
    VERIFY(ll_dwReference);

    Msg("* phase time: %d ms", phase_timer.GetElapsed_ms());
    phase_timer.Start();
    Msg("* phase cmem: %d K", Memory.mem_usage() / 1024);


    LoadDraw();

    ++load_stage;
    // Msg("--LoadStage is [%d]", load_stage);
}

// Sequential
void CApplication::OnFrame()
{
    ZoneScoped;

    Engine.Event.OnFrame();

    {
        static u32 last_frame{0};

        if (Device.dwFrame > last_frame)
        {
            g_SpatialSpace->update(true);
            g_SpatialSpacePhysic->update(false);

            last_frame = Device.dwFrame + 30;
        }
    }

    if (g_pGameLevel)
        g_pGameLevel->SoundEvent_Dispatch();
}

void CApplication::Level_Append(LPCSTR folder)
{
    string_path N1, N2, N3, N4;
    strconcat(sizeof(N1), N1, folder, "level");
    strconcat(sizeof(N2), N2, folder, "level.ltx");
    strconcat(sizeof(N3), N3, folder, "level.geom");
    strconcat(sizeof(N4), N4, folder, "level.cform");
    if (FS.exist("$game_levels$", N1) && FS.exist("$game_levels$", N2) && FS.exist("$game_levels$", N3) && FS.exist("$game_levels$", N4))
    {
        Levels.emplace_back(sLevelInfo{xr_strdup(folder)});
    }
}

void CApplication::Level_Scan()
{
    for (auto& lvl : Levels)
    {
        xr_free(lvl.folder);
    }
    Levels.clear();

    xr_vector<char*>* folder = FS.file_list_open("$game_levels$", FS_ListFolders | FS_RootOnly);
    if (vk_game::selected && (!folder || folder->empty()))
    {
        Msg("! R5VK game did not find any level folders");
        vk_game::failed = true;
        if (folder)
            FS.file_list_close(folder);
        return;
    }
    R_ASSERT(folder && folder->size());

    for (auto& i : *folder)
        Level_Append(i);

    FS.file_list_close(folder);

#ifdef DEBUG
    folder = FS.file_list_open("$game_levels$", "$debug$\\", FS_ListFolders | FS_RootOnly);
    if (folder)
    {
        string_path tmp_path;
        for (u32 i = 0; i < folder->size(); i++)
        {
            strconcat(sizeof(tmp_path), tmp_path, "$debug$\\", (*folder)[i]);
            Level_Append(tmp_path);
        }

        FS.file_list_close(folder);
    }
#endif
}

// Taken from OpenXray/xray-16 and refactored
void generate_logo_path(string_path& path, pcstr level_name, int num = -1)
{
    strconcat(sizeof(path), path, "intro\\intro_", level_name);

   // const auto len = xr_strlen(path);
  //  if (path[len - 1] == '\\')
  //      path[len - 1] = 0;

    if (num < 0)
        return;

    string16 buff;
    xr_strcat(path, sizeof(path), "_");
    xr_strcat(path, sizeof(path), _itoa(num + 1, buff, 10));
}

// Taken from OpenXray/xray-16 and refactored
// Return true if logo exists
// Always sets the path even if logo doesn't exist
bool validate_logo_path(string_path& path, pcstr level_name, int num = -1)
{
    generate_logo_path(path, level_name, num);
    string_path temp;
    return FS.exist(temp, "$game_textures$", path, ".dds") || FS.exist(temp, "$level$", path, ".dds");
}

void CApplication::Level_Set(u32 L)
{
    if (L >= Levels.size())
        return;

    Level_Current = L;
    FS.get_path("$level$")->_set(Levels[L].folder);

    std::string temp = Levels[L].folder;
    temp.pop_back();
    const char* level_name = temp.c_str();

    static string_path path;
    path[0] = 0;
    
    int count = 0;
    while (true)
    {
        if (validate_logo_path(path, level_name, count))
            count++;
        else
            break;
    }

    if (count)
    {
        int curr = ::Random.randI(count); // always drawn, so the RNG stream is unchanged
        // Flat UI reference run only: the draw happens before the simulated clock starts, so replace its result
        // with a seeded index (same rule for R4 and Vulkan).
        if (vk_startup::options.flat && ImmersionReplay::ReferenceActive())
        {
            curr = level_logo::Choose(true, curr, immersion_sim::Seed, level_name, count);
            Msg("LEVELUILOGO choices=%u index=%u", static_cast<u32>(count), static_cast<u32>(curr)); // index is 0-based
        }
        generate_logo_path(path, level_name, curr);
    }
    else if (!validate_logo_path(path, level_name))
    {
        if (!validate_logo_path(path, "no_start_picture"))
            path[0] = 0;
    }

    if (path[0])
        loadingScreen->SetLevelLogo(path);

    loadingScreen->SetLevelText(level_name);
}

int CApplication::Level_ID(const char* name, const char* ver, const bool bSet)
{
    int result = -1;
    bool arch_res = false;

    string256 buffer;
    strconcat(sizeof(buffer), buffer, name, "\\");
    for (u32 I = 0; I < Levels.size(); ++I)
    {
        if (0 == _stricmp(buffer, Levels[I].folder))
        {
            result = int(I);
            break;
        }
    }

    if (bSet && result != -1)
        Level_Set(result);

    if (arch_res)
        g_pGamePersistent->OnAssetsChanged();

    return result;
}

extern void render_reshade_effects();

void CApplication::load_draw_internal() const
{
    if (::Render)
        ::Render->SetupDisplayBackbuffer();

    if (use_reshade)
        render_reshade_effects();

    loadingScreen->Update(load_stage, max_load_stage);
}

bool CApplication::CheckCsCopMode()
{
#pragma todo("Simp: на будущее, активировать эту функцию когда будет надо!")
    if constexpr (true)
        return false;

    // Определять, что мы запускаем ЧН/ЗП будем по названию папки конфигов. Решение так себе, но ничего лучше пока не придумал.
    static const char* cfg_path{FS.get_path("$game_config$")->m_Path};
    static const char* cfg_dir_name{cfg_path + (strlen(cfg_path) - (strlen("configs") + 1))};
    static const bool res{!!strstr(cfg_dir_name, "configs")};

    static bool first_call{true};
    if (first_call)
    {
        Msg("~~[%s] Configs dir name: [%s]", __FUNCTION__, cfg_dir_name);
        first_call = false;
    }

    return res;
}

#pragma todo("Simp: нужно ли это? сомневаюсь.")
// Always request high performance GPU
extern "C" {
// https://docs.nvidia.com/gameworks/content/technologies/desktop/optimus.htm
_declspec(dllexport) u32 NvOptimusEnablement = 0x00000001; // NVIDIA Optimus

// https://gpuopen.com/amdpowerxpressrequesthighperformance/
_declspec(dllexport) u32 AmdPowerXpressRequestHighPerformance = 0x00000001; // PowerXpress or Hybrid Graphics
}