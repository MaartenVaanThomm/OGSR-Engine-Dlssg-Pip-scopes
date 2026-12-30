#pragma once

#include "../Include/vk_startup_options.h"

#include <iterator>
#include <string>

class IRenderDeviceRender;

IRenderDeviceRender* CreateVkDeviceRender();
void DestroyVkDeviceRender(IRenderDeviceRender* device);

namespace vk_startup
{
inline Options options;
inline char collectionError[384]{}; // Shown after the frame workers have joined.

inline HMODULE LoadModule()
{
    wchar_t path[32768];
    const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (!length || length >= std::size(path))
    {
        Msg("! R5VK executable path lookup failed win32=%lu", GetLastError());
        return nullptr;
    }

    std::wstring dll(path, length);
    const auto separator = dll.find_last_of(L"\\/");
    if (separator == std::wstring::npos)
    {
        Msg("! R5VK executable path has no parent directory");
        return nullptr;
    }
    dll.replace(separator + 1, std::wstring::npos, L"renderer_r5_vk.dll");
    const auto module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module)
        Msg("! R5VK load renderer_r5_vk.dll failed win32=%lu", GetLastError());
    else if (GetProcAddress(module, "r5vkPlanted"))
    {
        Msg("! R5VK refused: renderer_r5_vk.dll is the test build with planted faults");
        FreeLibrary(module);
        return nullptr;
    }
    return module;
}
}
