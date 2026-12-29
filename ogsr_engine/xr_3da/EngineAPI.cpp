// EngineAPI.cpp: implementation of the CEngineAPI class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "../Include/r5_diag_gate.h"
#include "EngineAPI.h"
#include <shellapi.h>
#include "xr_ioconsole.h"
#include "xr_ioc_cmd.h"
#include "../Include/renderer_selection.h"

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

// Native hybrid marker: -r5_native or -renderer renderer_r5_native. Native
// keeps g_current_renderer at 5 so the existing renderer console service
// keeps working; this flag selects the native device path instead.
ENGINE_API bool g_r5_native = false;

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
    auto args = r5_diag_gate::argv(&argc);
    R_ASSERT(args);
    namespace rs = renderer_selection;
    const rs::Selection sel = rs::parse(args + 1, argc - 1);
    LocalFree(args);
    if (sel.missing_value) FATAL("Expected renderer_r4, renderer_r5 or renderer_r5_native");
    if (sel.invalid) FATAL("Unknown renderer selection");
    if (rs::is_conflict(sel)) FATAL("Conflicting renderer selections");
    // Native keeps g_current_renderer at 5 so the existing renderer console
    // service keeps working; g_r5_native selects the native device path.
    g_r5_native = sel.native;
    g_current_renderer = rs::renderer_number(sel);
    if (g_r5_native)
        Msg("R5NATIVE requested=renderer_r5_native");
    else
        Msg("R5START requested=%s", rs::requested_name(sel));
    Console->Execute(g_current_renderer == 5 ? "renderer renderer_r5" : "renderer renderer_r4");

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