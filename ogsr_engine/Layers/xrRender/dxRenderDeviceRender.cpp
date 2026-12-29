#include "stdafx.h"

#include "dxRenderDeviceRender.h"
#include "ResourceManager.h"
#include "../../Include/r5_audit.h"
#include "m2b_digest.h"
#include "../../Include/cpu_startup.h"
#include "../xrRenderDX10/dx10BufferUtils.h"
#include "../xrRenderDX10/native_read_ahead.h"

extern int rsDIB_Size;

#define USE_RENDERDOC

#ifdef USE_RENDERDOC
#include <../RenderDoc/renderdoc_app.h>
RENDERDOC_API_1_0_0* g_renderdoc_api{};
#endif

dxRenderDeviceRender::dxRenderDeviceRender() : Resources(nullptr) { ; }

void dxRenderDeviceRender::Copy(IRenderDeviceRender& _in) { *this = *smart_cast<dxRenderDeviceRender*>(&_in); }

namespace
{
void applyMetadataNegativeAndDigest(CResourceManager& resources)
{
    const auto log = [](const char* line) { Msg("%s", line); };
    if (m2b::flag("-m2b_neg_blender"))
        Msg("M2B negative blender removed=%d name=models\\model", int(resources.EraseBlender("models\\model")));

    const bool negativeStage = m2b::flag("-m2b_neg_stage");
    if (!negativeStage && !m2b::flag("-m2b_neg_blender") && !m2b::flag("-m2b_digest"))
        return;

    const u32 smapSize = RImplementation.m_SMAPSize;
    RImplementation.m_SMAPSize = 0;
    const char* fault = m2b::run(resources, negativeStage);
    RImplementation.m_SMAPSize = smapSize;
    if (!fault)
        return;
    Msg("! M2B metadata fault=%s", fault);
    if (r5_audit::noLegacyRequested())
        r5_audit::emitStop(log, fault);
}

// -r5_no_legacy: shader VM, blender library, texture descriptions and shader
// reflection, with no D3D11 object. Buffers, streams and targets come later.
void createCpuMetadata(CResourceManager& resources)
{
    if (m2b::flag("-m2b_no_shader_vm"))
    {
        Msg("M2B shader_vm=absent metadata=skipped");
        return;
    }
    resources.OnDeviceCreate();
    Msg("M2B shader_vm=present");
    RImplementation.createOptions();
    applyMetadataNegativeAndDigest(resources);
    if (m2b::flag("-m2b_neg_buffer"))
    {
        ID3DBuffer* buffer{};
        const HRESULT hr = dx10BufferUtils::CreateConstantBuffer(&buffer, 16);
        Msg("M2B negative buffer hr=0x%08x buffer=%d", static_cast<unsigned>(hr), int(buffer != nullptr));
    }
}
} // namespace

// Quad IB, dynamic streams and backend contexts in CPU memory, in the order of
// OnDeviceCreate. Each stream is locked once to show it is usable.
void cpu_startup::createCpuGeometry()
{
    RImplementation.CreateQuadIB();
    RImplementation.Vertex.Create();
    RImplementation.Index.Create();
    RImplementation.OnDeviceCreate();

    u32 vertexOffset{}, indexOffset{};
    void* const vertices = RImplementation.Vertex.Lock(4, 32, vertexOffset);
    const bool vertexWritable = vertices != nullptr;
    if (vertexWritable)
        std::memset(vertices, 0, 4 * 32);
    RImplementation.Vertex.Unlock(4, 32);
    u16* const indices = RImplementation.Index.Lock(6, indexOffset);
    const bool indexWritable = indices != nullptr;
    if (indexWritable)
        std::memset(indices, 0, 6 * sizeof(u16));
    RImplementation.Index.Unlock(6);
    Msg("M2D cpu_geometry vb_stream=%u ib_stream=%u quad_null=%d vb_null=%d ib_null=%d lock=%d%d",
        RImplementation.Vertex.GetSize(), rsDIB_Size * 1024, int(RImplementation.QuadIB == nullptr),
        int(RImplementation.Vertex.Buffer() == nullptr), int(RImplementation.Index.Buffer() == nullptr),
        int(vertexWritable), int(indexWritable));
}
void cpu_startup::attemptRenderTargets() { RImplementation.create(); }

void dxRenderDeviceRender::OnDeviceCreate()
{
    if (HW.noLegacy && !HW.nativeOnly)
    {
        createCpuMetadata(*Resources);
        return;
    }

    // Signal everyone - device created
    RImplementation.CreateQuadIB();

    // streams
    RImplementation.Vertex.Create();
    RImplementation.Index.Create();

    RImplementation.OnDeviceCreate();

    Resources->OnDeviceCreate();
    RImplementation.create();
    applyMetadataNegativeAndDigest(*Resources);
    Device.Statistic->OnDeviceCreate();

    {
        m_WireShader.create("editor\\wire");
        m_SelectionShader.create("editor\\selection");

        m_PortalFadeShader.create("portal");
        m_PortalFadeGeom.create(FVF::F_L, RImplementation.Vertex.Buffer(), nullptr);

        DUImpl.OnDeviceCreate();
    }
}

void dxRenderDeviceRender::OnDeviceDestroy(BOOL bKeepTextures)
{
    m_WireShader.destroy();
    m_SelectionShader.destroy();

    m_PortalFadeGeom.destroy();
    m_PortalFadeShader.destroy();

    Resources->OnDeviceDestroy(bKeepTextures);

    RImplementation.OnDeviceDestroy();

    // streams
    RImplementation.Index.Destroy();
    RImplementation.Vertex.Destroy();

    // Quad
    HW.stats_manager.decrement_stats_ib(RImplementation.QuadIB);
    _RELEASE(RImplementation.QuadIB);
}

void dxRenderDeviceRender::Destroy()
{
    // No-legacy never ran OnDeviceDestroy: release the library, shader VM and
    // the CPU streams.
    if (HW.noLegacy && !HW.nativeOnly && Resources)
    {
        Resources->OnDeviceDestroy(FALSE);
        RImplementation.OnDeviceDestroy();
        RImplementation.Index.Destroy();
        RImplementation.Vertex.Destroy();
    }
    xr_delete(Resources);
    HW.DestroyDevice();
}

void dxRenderDeviceRender::Reset(HWND hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2)
{
    if (HW.nativeOnly)
    {
        RImplementation.reset_native();
        HW.ResetDevice(hWnd);
        dwWidth = HW.m_ChainDesc.BufferDesc.Width;
        dwHeight = HW.m_ChainDesc.BufferDesc.Height;
        fWidth_2 = float(dwWidth / 2);
        fHeight_2 = float(dwHeight / 2);
        RImplementation.reset_native_dimensions(dwWidth, dwHeight);
        if (RImplementation.b_loaded)
            RImplementation.prepareShaders("restart");
        native_read_ahead::resume();
        return;
    }
    if (HW.noLegacy) // the earlier CPU probe has no reset implementation
    {
        r5_audit::emitStop([](const char* line) { Msg("%s", line); }, "device_reset");
        return;
    }
#ifdef DEBUG
    _SHOW_REF("*ref -CRenderDevice::ResetTotal: DeviceREF:", HW.pDevice);
#endif // DEBUG

    RImplementation.HWOCC.cleanup_lost(true);

    Resources->reset_begin();
    HW.ResetDevice(hWnd);

    dwWidth = HW.m_ChainDesc.BufferDesc.Width;
    dwHeight = HW.m_ChainDesc.BufferDesc.Height;

    fWidth_2 = float(dwWidth / 2);
    fHeight_2 = float(dwHeight / 2);

    Resources->reset_end();

#ifdef DEBUG
    _SHOW_REF("*ref +CRenderDevice::ResetTotal: DeviceREF:", HW.pDevice);
#endif // DEBUG
}

void dxRenderDeviceRender::SetupStates()
{
    HW.Caps.Update();

    SSManager.SetParams(ps_r__tf_Anisotropic, ps_r__tf_Mipbias);
}

void dxRenderDeviceRender::Create(HWND hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2)
{
    if (strstr(Core.Params, "-shadersdbg"))
    {
        ps_r2_ls_flags_ext.set(R2FLAGEXT_SHADER_DBG, TRUE);
    }

#ifdef USE_RENDERDOC
    if (!g_renderdoc_api)
    {
        {
            static HMODULE hModule = GetModuleHandle("renderdoc.dll");
            if (!hModule)
                hModule = LoadLibrary("renderdoc.dll");

            if (hModule)
            {
                const auto RENDERDOC_GetAPI = reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(hModule, "RENDERDOC_GetAPI"));
                const auto Result = RENDERDOC_GetAPI(eRENDERDOC_API_Version_1_0_0, reinterpret_cast<void**>(&g_renderdoc_api));

                if (Result == 1)
                {
                    g_renderdoc_api->UnloadCrashHandler();

                    string_path FolderName{};
                    FS.update_path(FolderName, fsgame::app_data_root, "renderdoc_captures\\");
                    VerifyPath(FolderName);
                    g_renderdoc_api->SetCaptureFilePathTemplate(FolderName);
                    Msg("~~[%s] RenderDoc folder: [%s]", __FUNCTION__, FolderName);

                    RENDERDOC_InputButton CaptureButton[] = {eRENDERDOC_Key_Home};
                    g_renderdoc_api->SetCaptureKeys(CaptureButton, std::size(CaptureButton));
                    g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_AllowVSync, 0);
                    g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_DebugOutputMute, 0);

                    g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_RefAllResources, 1);
                    g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_CaptureCallstacks, 1);
                    g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_VerifyBufferAccess, 1);
                    g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_APIValidation, 1);
                    g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_CaptureAllCmdLists, 1);
                }
            }
        }
    }
#endif

    HW.CreateDevice(hWnd);
    if (r5_audit::stopped())
        return;

    dwWidth = HW.m_ChainDesc.BufferDesc.Width;
    dwHeight = HW.m_ChainDesc.BufferDesc.Height;

    fWidth_2 = float(dwWidth / 2);
    fHeight_2 = float(dwHeight / 2);

    Resources = xr_new<CResourceManager>();
}

void dxRenderDeviceRender::DeferredLoad(BOOL E) { Resources->DeferredLoad(E); }

void dxRenderDeviceRender::ResourcesDeferredUpload() { Resources->DeferredUpload(); }

void dxRenderDeviceRender::ResourcesPrefetchCreateTexture(LPCSTR name)
{
    const auto t = Resources->_CreateTexture(name);
    ++t->ref_count; // to avoid unload
}

void dxRenderDeviceRender::ResourcesGetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps)
{
    if (Resources)
        Resources->_GetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);
}

void dxRenderDeviceRender::ResourcesDumpMemoryUsage() { Resources->_DumpMemoryUsage(); }

dxRenderDeviceRender::DeviceState dxRenderDeviceRender::GetDeviceState()
{
    //const auto result = HW.m_pSwapChain->Present(0, DXGI_PRESENT_TEST);

    //switch (result)
    //{
    //// Check if the device is ready to be reset
    //case DXGI_ERROR_DEVICE_RESET: return dsNeedReset;
    //}

    return dsOK;
}

void dxRenderDeviceRender::OnAssetsChanged()
{
    Resources->m_textures_description.UnLoad();
    Resources->m_textures_description.Load();
}

IResourceManager* dxRenderDeviceRender::GetResourceManager() const { return Resources; }
