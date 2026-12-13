// EngineAPI.cpp: implementation of the CEngineAPI class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "EngineAPI.h"
#include <shellapi.h>
#include "xr_ioconsole.h"
#include "xr_ioc_cmd.h"

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CEngineAPI::CEngineAPI()
{
    hGame = nullptr;
    hRender = nullptr;
    hTuner = nullptr;
    pCreate = nullptr;
    pDestroy = nullptr;
}

CEngineAPI::~CEngineAPI()
{
}

ENGINE_API int g_current_renderer = 0;

//ENGINE_API bool is_enough_address_space_available()
//{
//    SYSTEM_INFO system_info;
//    GetSystemInfo(&system_info);
//
//    return (*(size_t*)&system_info.lpMaximumApplicationAddress) > 0x90000000ull;
//}

#ifdef XRGAME_STATIC
extern "C" {
DLL_Pure* xrFactory_Create(CLASS_ID clsid);
void xrFactory_Destroy(DLL_Pure* O);
}
#endif

void CEngineAPI::Initialize()
{
    void AttachRender();
    AttachRender();
    // Select before CHW creates a device. R4 and R5 share the engine services
    // registered by AttachRender. The swap chain cannot change API mid-game.
    int argc = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &argc);
    R_ASSERT(args);
    bool r4 = false, r5 = false;
    for (int i = 1; i < argc; ++i)
    {
        if (!_wcsicmp(args[i], L"-r5")) r5 = true;
        if (!_wcsicmp(args[i], L"-r4")) r4 = true;
        if (!_wcsicmp(args[i], L"-renderer"))
        {
            if (++i == argc) FATAL("Expected renderer_r4 or renderer_r5");
            else if (!_wcsicmp(args[i], L"renderer_r5")) r5 = true;
            else if (!_wcsicmp(args[i], L"renderer_r4")) r4 = true;
            else FATAL("Unknown renderer selection");
        }
    }
    LocalFree(args);
    if (r4 && r5) FATAL("Conflicting renderer selections");
    g_current_renderer = r5 ? 5 : 4;
    Msg("R5START requested=%s", r5 ? "renderer_r5" : "renderer_r4");
    Console->Execute(r5 ? "renderer renderer_r5" : "renderer renderer_r4");

    Device.ConnectToRender();

    pCreate = &xrFactory_Create;
    pDestroy = &xrFactory_Destroy;
    void AttachGame();
    AttachGame();
}

void CEngineAPI::Destroy()
{
    pCreate = nullptr;
    pDestroy = nullptr;
    Engine.Event.Destroy();
}