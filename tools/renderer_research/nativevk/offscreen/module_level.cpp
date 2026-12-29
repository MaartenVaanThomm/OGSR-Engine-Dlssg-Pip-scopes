// n7_module_level <renderer_r5_vk.dll>: one real call of the module's
// uploadLevel entry point, a rejected second upload and a clean unload. It
// creates a GPU device and a window that is never shown.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include "vk_frame.h"
#include "vk_game_api.h"
#include "window_mode.h"

namespace
{
std::string lines;

void __cdecl log(const char* format, ...)
{
    char text[2048];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    std::printf("  %s\n", text);
    lines += text;
    lines += '\n';
}

bool logged(const char* text) { return lines.find(text) != std::string::npos; }

int failures = 0;
void check(const char* what, bool ok)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);
    failures += !ok;
}
}

int main(int argc, char** argv)
{
    if (argc > 1 && !std::strcmp(argv[argc - 1], "-bg_window"))
        --argc;
    if (argc != 2)
    {
        std::printf("usage: n7_module_level <renderer_r5_vk.dll>\n");
        return 2;
    }
    const HMODULE module = LoadLibraryA(argv[1]);
    const auto query = module ? reinterpret_cast<vk_game::Query>(GetProcAddress(module, "GetVkGameApi")) : nullptr;
    const vk_game::Api* api = query ? query() : nullptr;
    if (!api || api->abi != vk_game::version || api->bytes != sizeof(vk_game::Api) ||
        api->frameLayout != vk_frame::layout)
    {
        std::printf("FAIL module or ABI\n");
        return 2;
    }
    // Never shown, so it cannot take focus.
    const auto& position = window_mode::position();
    if (window_mode::background() && !position.valid)
        return 2;
    const HWND window = CreateWindowExA(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "STATIC", "n7_module_level",
        WS_POPUP, position.x, position.y, 640, 360, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
    if (!window)
        return 2;

    static const uint8_t bytes[96]{};
    const vk_game::VertexSource vertices{bytes, 3, 32};
    const vk_game::IndexSource indices{reinterpret_cast<const uint16_t*>(bytes), 3};
    vk_frame::LevelBuffers level{};
    level.bytes = sizeof(level);
    level.worldGeneration = 1;
    level.sets[0] = {&vertices, &indices, 1, 1};

    // Session 1: nothing rejected, so teardown must report success.
    check("create", api->create(window, log, true));
    check("upload", api->uploadLevel(&level));
    check("unload", api->unloadWorld(1));
    level.worldGeneration = 2;
    check("upload after unload", api->uploadLevel(&level));
    check("unload again", api->unloadWorld(2));
    check("destroy clean", api->destroy());
    check("no validation messages", logged("validationErrors=0 validationWarnings=0"));

    // Session 2: the second upload is rejected. The module records that as a
    // failure, so destroy returns false; the teardown itself must stay clean.
    lines.clear();
    level.worldGeneration = 1;
    check("create", api->create(window, log, true));
    check("upload", api->uploadLevel(&level));
    level.worldGeneration = 2;
    check("second upload rejected", !api->uploadLevel(&level));
    check("rejection logged", logged("invalid level upload generation or state"));
    check("unload after rejection", api->unloadWorld(1));
    check("destroy reports the rejection", !api->destroy());
    check("no validation messages after rejection", logged("validationErrors=0 validationWarnings=0"));
    check("nothing left loaded", !logged("unreleased"));

    DestroyWindow(window);
    FreeLibrary(module);
    std::printf("RESULT %s failures=%d\n", failures ? "fail" : "pass", failures);
    return failures ? 1 : 0;
}
