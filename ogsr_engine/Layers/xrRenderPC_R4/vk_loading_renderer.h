// GPU ownership lives in renderer_r5_vk.dll. This adapter implements only the loading subset.
// GPT-6.3 Astra (Codex), December 2026.
#pragma once
#include "../../Include/vk_game_api.h"

IRenderDeviceRender* CreateVkDeviceRender();
void DestroyVkDeviceRender(IRenderDeviceRender*);

namespace
{
// Keep the existing CPU-side factory products for engine services outside the loading path.
// The device is always Vulkan. Never dispatch unsupported drawing into a D3D implementation.
class VkLoadingFactory final : public dxRenderFactory
{
    IRenderDeviceRender* CreateRenderDeviceRender() override { return CreateVkDeviceRender(); }
    void DestroyRenderDeviceRender(IRenderDeviceRender* device) override { DestroyVkDeviceRender(device); }
};

class VkLoadingRenderer final : public IRender_interface
{
    static void unsupported(const char* operation)
    {
        Msg("! R5VK unsupported renderer operation %s", operation);
        vk_game::failed = true;
    }

    void create() override {}
    void destroy() override {}
    void reset_begin() override {}
    void reset_end() override {}
    void level_Load(IReader*) override { unsupported(__FUNCTION__); }
    void level_Unload() override {}
    HRESULT shader_compile(LPCSTR, const DWORD*, UINT, LPCSTR, LPCSTR, DWORD, void*&) override
    {
        unsupported(__FUNCTION__);
        return E_NOTIMPL;
    }
    LPCSTR getShaderPath() override { return "r3\\"; }
    IRenderVisual* getVisual(int) override { unsupported(__FUNCTION__); return nullptr; }
    u32 getVisualCount() override { return 0; }
    IRender_Target* getTarget() override { unsupported(__FUNCTION__); return nullptr; }
    void add_Visual(u32, IRenderable*, IRenderVisual*, Fmatrix&) override { unsupported(__FUNCTION__); }
    void add_StaticWallmark(const wm_shader&, const Fvector&, float, CDB::TRI*, Fvector*) override { unsupported(__FUNCTION__); }
    void add_StaticWallmark(IWallMarkArray*, const Fvector&, float, CDB::TRI*, Fvector*) override { unsupported(__FUNCTION__); }
    void add_SkeletonWallmark(Fmatrix*, IKinematics*, IWallMarkArray*, Fvector&, Fvector&, float) override { unsupported(__FUNCTION__); }
    void clear_static_wallmarks() override {}
    IRender_ObjectSpecific* ros_create(IRenderable*) override { unsupported(__FUNCTION__); return nullptr; }
    void ros_destroy(IRender_ObjectSpecific*&) override {}
    IRender_Light* light_create() override { unsupported(__FUNCTION__); return nullptr; }
    void ParticleEffectFillName(xr_vector<shared_str>&) override {}
    void ParticleGroupFillName(xr_vector<shared_str>&) override {}
    float GetParticlesTimeLimit(LPCSTR) override { unsupported(__FUNCTION__); return 0; }
    IRenderVisual* model_CreateParticles(LPCSTR, BOOL) override { unsupported(__FUNCTION__); return nullptr; }
    IRenderVisual* model_Create(LPCSTR, IReader*) override { unsupported(__FUNCTION__); return nullptr; }
    IRenderVisual* model_CreateChild(LPCSTR, IReader*) override { unsupported(__FUNCTION__); return nullptr; }
    IRenderVisual* model_Duplicate(IRenderVisual*) override { unsupported(__FUNCTION__); return nullptr; }
    void model_Delete(IRenderVisual*&, BOOL) override {}
    void model_Logging(BOOL) override {}
    void models_Prefetch() override { Msg("R5VK skipping world model prefetch during loading"); }
    void models_Clear(BOOL) override {}
    void models_savePrefetch() override {}
    void models_begin_prefetch1(bool) override {}
    void Calculate() override { unsupported(__FUNCTION__); }
    void Render() override { unsupported(__FUNCTION__); }
    void AfterWorldRender() override {}
    void AfterUIRender() override {}
    void SetupDisplayBackbuffer() override {}
    void Screenshot(ScreenshotMode, LPCSTR) override { unsupported(__FUNCTION__); }
    void ScreenshotImpl(ScreenshotMode, LPCSTR) override { unsupported(__FUNCTION__); }
    void rmNear(CBackend&) override { unsupported(__FUNCTION__); }
    void rmFar(CBackend&) override { unsupported(__FUNCTION__); }
    void rmNormal(CBackend&) override { unsupported(__FUNCTION__); }
    u32 memory_usage() override { return 0; }
    u32 GetCacheStatPolys() override { return 0; }
    void Begin() override { unsupported(__FUNCTION__); }
    void Clear() override {}
    void End() override { unsupported(__FUNCTION__); }
    void ClearTarget() override {}
    void SetCacheXform(Fmatrix&, Fmatrix&) override {}
    void SetCacheXformOld(Fmatrix&, Fmatrix&) override {}
    CBackend& get_imm_command_list() override
    {
        unsupported(__FUNCTION__);
        // A D3D command list cannot be emulated by a reference to an unrelated object.
        std::abort();
    }
    void OnCameraUpdated(bool) override {}
    void CaptureMainRTTexture() override { unsupported(__FUNCTION__); }
    void DrawMainRTTexture(float, float) override { unsupported(__FUNCTION__); }
    void DrawRTTextures() override { unsupported(__FUNCTION__); }
};

VkLoadingFactory loadingFactory;
VkLoadingRenderer loadingRenderer;
}

void AttachVkRender()
{
    ::Render = &loadingRenderer;
    ::RenderFactory = &loadingFactory;
    ::DU = nullptr;
    DRender = nullptr;
    UIRender = nullptr;
    xrRender_initconsole();
    Msg("R5VK bound loading renderer before device connection, debug and editor drawing disabled");
}
