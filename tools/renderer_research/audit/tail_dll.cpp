// tail_dll.cpp - calls back from its process detach (warp_probe tail-dll).
// Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.
#include <windows.h>

static void (*g_call)();

extern "C" __declspec(dllexport) void arm(void (*call)()) { g_call = call; }

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_DETACH && g_call)
        g_call();
    return TRUE;
}
