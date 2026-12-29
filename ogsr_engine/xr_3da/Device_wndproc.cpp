#include "stdafx.h"
#include "../Include/vk_game_api.h"
#include "../Include/window_mode.h"

bool CRenderDevice::on_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT& result)
{
    if (vk_game::selected && hWnd == m_hWnd)
    {
        switch (uMsg)
        {
        case WM_SYSKEYDOWN:
        case WM_SYSCOMMAND:
            return false;
        case WM_SIZE:
            if (const auto* api = vk_game::api; api && wParam != SIZE_MINIMIZED)
                api->resize();
            return false;
        case WM_CLOSE:
            vk_game::closing = true;
            PostQuitMessage(0);
            result = 0;
            return true;
        default:
            break;
        }
    }

    switch (uMsg)
    {
    case WM_SYSKEYDOWN: {
        return true;
    }
    case WM_ACTIVATE: {
        OnWM_Activate(wParam, lParam);
        return (false);
    }
    case WM_SETCURSOR: {
        result = 1;
        return (true);
    }
    case WM_SYSCOMMAND: {
        // Prevent moving/sizing and power loss in fullscreen mode
        switch (wParam)
        {
        case SC_MOVE:
        case SC_SIZE:
        case SC_MAXIMIZE:
        case SC_MONITORPOWER: result = 1; return (true);
        }
        return (false);
    }
    case WM_CLOSE: {
        result = 0;
        return (true);
    }
    }

    return (false);
}
//-----------------------------------------------------------------------------
// Name: WndProc()
// Desc: Static msg handler which passes messages to the application class.
//-----------------------------------------------------------------------------
extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    extern bool is_editor_active;
    if (!vk_game::selected && is_editor_active && !window_mode::background() &&
        ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam))
        return true;

    LRESULT result;
    if (Device.on_message(hWnd, uMsg, wParam, lParam, result))
        return (result);

    return (DefWindowProc(hWnd, uMsg, wParam, lParam));
}
