// -vk_collect renderer adapter (N7 V3): DX12's CPU scene collection on the real
// CRender, with Vulkan's UI, device and present code.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
//
// Included only by vk_loading_renderer.h. No D3D device exists on this route:
// HW.noLegacy (DX12's flag) stays set and device use stops with a named error.
#pragma once

#include "../xrRender/dxRenderDeviceRender.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/dxWallMarkArray.h"
#include "r4_rendertarget.h"
#include "vk_level_backend.h"

// Set for this route only; device.cpp calls it after the UI of a world frame.
extern ENGINE_API void (*g_level_collect_flush)();

void VkCollectDeviceDestroy(bool keepTextures)
{
    if (!g_collectDeviceRender)
        return;
    // Same order as dxRenderDeviceRender::OnDeviceDestroy.
    g_collectDeviceRender->Resources->OnDeviceDestroy(keepTextures);
    RImplementation.OnDeviceDestroy();
    RImplementation.Index.Destroy();
    RImplementation.Vertex.Destroy();
}

void VkCollectDeviceRelease()
{
    if (!g_collectDeviceRender)
        return;
    xr_delete(g_collectDeviceRender->Resources);
    xr_delete(g_collectDeviceRender);
}

IResourceManager* VkCollectResourceManager() { return g_collectDeviceRender ? g_collectDeviceRender->Resources : nullptr; }

namespace
{
// Real wallmark shaders. Physics collide marks travel through a wm_shader, which
// is a Vulkan UI shader here, so it carries the picked texture name.
class CollectMarks final : public dxWallMarkArray
{
    xr_vector<shared_str> names;
    void Copy(IWallMarkArray& from) override
    {
        dxWallMarkArray::Copy(from);
        names = static_cast<CollectMarks&>(from).names;
    }
    void AppendMark(LPCSTR name) override
    {
        dxWallMarkArray::AppendMark(name);
        names.emplace_back(name);
    }
    void clear() override
    {
        dxWallMarkArray::clear();
        names.clear();
    }
    wm_shader GenerateWallmark() override
    {
        wm_shader result;
        if (!names.empty()) // one randI, as dxWallMarkArray
        {
            LPCSTR name = names[::Random.randI(0, names.size())].c_str();
            result->create(strstr(name, "wm_blood_") ? "effects\\wallmark_blood" : "effects\\wallmark", name);
        }
        return result;
    }
};

// Rain's Calculate runs from CEnvironment inside CRender::Calculate. Rain is
// not collected, so it stays a quiet stub.
class CollectRain final : public IRainRender
{
    Fsphere bounds{};
    void Copy(IRainRender&) override {}
    void Render(CBackend&, CEffect_Rain&) override { unexpectedDraw(__FUNCTION__); }
    void Calculate(CEffect_Rain&) override {}
    const Fsphere& GetDropBounds() const override { return bounds; }
};

class VkCollectFactory final : public VkLoadingFactory
{
    IWallMarkArray* CreateWallMarkArray() override { return xr_new<CollectMarks>(); }
    IRainRender* CreateRainRender() override { return xr_new<CollectRain>(); }
};

class VkCollectRenderer final : public VkLoadingRenderer
{
    // CPU-only startup. RImplementation.create() is the only creator of Models
    // and PSLibrary.
    void create() override
    {
        if (!vk_game::live) return;
        R_ASSERT(!g_collectDeviceRender && !RImplementation.Models);
        VkInstallLevelBackend();
        g_level_collect_flush = &VkFlushCollectFrame;
        HW.noLegacy = true;
        HW.FeatureLevel = D3D_FEATURE_LEVEL_11_0;
        HW.Caps.Update();
        HW.m_ChainDesc.BufferDesc.Width = Device.dwWidth;
        HW.m_ChainDesc.BufferDesc.Height = Device.dwHeight;

        g_collectDeviceRender = xr_new<dxRenderDeviceRender>();
        g_collectDeviceRender->Resources = xr_new<CResourceManager>();

        RImplementation.CreateQuadIB();
        RImplementation.Vertex.Create();
        RImplementation.Index.Create();
        RImplementation.OnDeviceCreate();
        g_collectDeviceRender->Resources->OnDeviceCreate(); // shader VM, blender library, texture descriptions
        RImplementation.create();
    }
    void destroy() override
    {
        g_level_collect_flush = nullptr;
        if (g_collectDeviceRender)
            RImplementation.destroy();
        VkClearFlatUiCache();
        VkReleaseUi();
    }
    void level_Load(IReader* stream) override
    {
        if (!stream || !stream->length() || !g_pGameLevel || !vk_game::api || vk_game::frameOpen || vk_game::reachedLevel)
        {
            unsupported(__FUNCTION__);
            return;
        }
        Msg("R5VK collect level_Load level=%s frame=%u", g_pGameLevel->name().c_str(), Device.dwFrame);
        RImplementation.level_Load(stream);
        vk_game::reachedLevel = true;
    }
    void level_Unload() override
    {
        vk_flat::retire();
        VkRetireUiCache();
        RImplementation.level_Unload();
        Msg("R5VK collect level_Unload frame=%u", Device.dwFrame);
    }
    HRESULT shader_compile(LPCSTR name, const DWORD* data, UINT size, LPCSTR function, LPCSTR target, DWORD flags, void*& result) override
    {
        return RImplementation.shader_compile(name, data, size, function, target, flags, result);
    }
    IRenderVisual* getVisual(int id) override { return RImplementation.getVisual(id); }
    u32 getVisualCount() override { return RImplementation.getVisualCount(); }
    IRender_Target* getTarget() override { return RImplementation.getTarget(); }
    void add_Visual(u32 context, IRenderable* root, IRenderVisual* visual, Fmatrix& xform) override
    {
        RImplementation.add_Visual(context, root, visual, xform);
    }
    void add_StaticWallmark(const wm_shader& shader, const Fvector& p, float size, CDB::TRI* triangle, Fvector* verts) override
    {
        LPCSTR texture = VkShaderTexture(&*shader);
        if (!*texture)
            return;
        ref_shader real = GetCachedShader(strstr(texture, "wm_blood_") ? "effects\\wallmark_blood" : "effects\\wallmark", texture);
        RImplementation.addStaticWallmarkShader(real, p, size, triangle, verts);
    }
    void add_StaticWallmark(IWallMarkArray* marks, const Fvector& p, float size, CDB::TRI* triangle, Fvector* verts) override
    {
        RImplementation.add_StaticWallmark(marks, p, size, triangle, verts);
    }
    void add_SkeletonWallmark(Fmatrix* xf, IKinematics* object, IWallMarkArray* marks, Fvector& start, Fvector& dir, float size) override
    {
        RImplementation.add_SkeletonWallmark(xf, object, marks, start, dir, size);
    }
    void clear_static_wallmarks() override { RImplementation.clear_static_wallmarks(); }
    void models_Prefetch() override { RImplementation.models_Prefetch(); }
    void models_Clear(BOOL all) override
    {
        if (RImplementation.Models)
            RImplementation.models_Clear(all);
    }
    void models_savePrefetch() override { RImplementation.models_savePrefetch(); }
    void models_begin_prefetch1(bool value) override { RImplementation.models_begin_prefetch1(value); }
    // The paused menu has no world, as on the old route.
    void Calculate() override
    {
        if (vk_startup::options.flat && IsMainMenuActive()) return;
        RImplementation.Calculate();
        ViewBase = RImplementation.ViewBase; // gameplay reads ::Render->ViewBase
    }
    void Render() override
    {
        if (vk_startup::options.flat && IsMainMenuActive()) return;
        RImplementation.Render(); // takes its level_backend::collecting() branch
    }
    void OnCameraUpdated(bool fromActor) override
    {
        RImplementation.OnCameraUpdated(fromActor); // writes ::Render->ViewBase
        RImplementation.ViewBase = ViewBase;
    }
    void Begin() override
    {
        VkLoadingRenderer::Begin();
        auto* real = RImplementation.Target;
        if (real && vk_game::frameOpen && (real->GetRenderWidth() != Device.dwWidth || real->GetRenderHeight() != Device.dwHeight))
        {
            real->SetTemporalRenderSize(Device.dwWidth, Device.dwHeight, Device.dwWidth, Device.dwHeight);
            real->reset_target_dimensions();
        }
    }
};

VkCollectFactory collectFactory;
VkCollectRenderer collectRenderer;
}
