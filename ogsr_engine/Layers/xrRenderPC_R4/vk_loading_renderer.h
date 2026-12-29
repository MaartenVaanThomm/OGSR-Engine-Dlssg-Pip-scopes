// GPU ownership lives in renderer_r5_vk.dll. This adapter implements only the loading subset.
// GPT-6.3 Astra (Codex), December 2026.
// N5.2 in-process save reload lifecycle by Gemini 4 Hydrogen (Medium) (Antigravity), 14 December 2026.
// N5.2 per-cycle UI cache retirement by Gemini 4 Hydrogen (Medium), December 2026.
// N6.1 add_Visual forwarding for the -vk_rigid CPU dynamic walk by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.1 gameplay ViewBase frustum update in OnCameraUpdated by Gemini 4 Hydrogen (Medium), 14 December 2026.
// N6.3 -level_ui paused-menu prelude tolerance and flat UI cache cleanup by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N7 V3 -vk_collect adapter (vk_collect_renderer.h) derives from these classes, by Claude Sonnet 5.6.
// N6.4 console save Screenshot(SM_FOR_GAMESAVE) queue and unload check by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
#pragma once
#include "../../Include/vk_game_api.h"
#include "vk_loading_services.h"
#include "vk_world.h"

IRenderDeviceRender* CreateVkDeviceRender();
void DestroyVkDeviceRender(IRenderDeviceRender*);

namespace
{
class VkLoadingFactory : public IRenderFactory
{
    IUIShader* CreateUIShader() override { return VkCreateShader(); }
    void DestroyUIShader(IUIShader* shader) override { VkDestroyShader(shader); }
    IFontRender* CreateFontRender() override { return VkCreateFont(); }
    void DestroyFontRender(IFontRender* font) override { VkDestroyFont(font); }
    IWallMarkArray* CreateWallMarkArray() override { return xr_new<LoadingMarks>(); }
    void DestroyWallMarkArray(IWallMarkArray* object) override { xr_delete(object); }
    IEnvironmentRender* CreateEnvironmentRender() override { return xr_new<LoadingEnvironment>(); }
    void DestroyEnvironmentRender(IEnvironmentRender* object) override { xr_delete(object); }
    IEnvDescriptorRender* CreateEnvDescriptorRender() override { return xr_new<LoadingDescriptor>(); }
    void DestroyEnvDescriptorRender(IEnvDescriptorRender* object) override { xr_delete(object); }
    IEnvDescriptorMixerRender* CreateEnvDescriptorMixerRender() override { return xr_new<LoadingMixer>(); }
    void DestroyEnvDescriptorMixerRender(IEnvDescriptorMixerRender* object) override { xr_delete(object); }
    IRainRender* CreateRainRender() override { return xr_new<LoadingRain>(); }
    void DestroyRainRender(IRainRender* object) override { xr_delete(object); }
    ILensFlareRender* CreateLensFlareRender() override { return xr_new<LoadingLens>(); }
    void DestroyLensFlareRender(ILensFlareRender* object) override { xr_delete(object); }
    IFlareRender* CreateFlareRender() override { return xr_new<LoadingFlare>(); }
    void DestroyFlareRender(IFlareRender* object) override { xr_delete(object); }
    IThunderboltRender* CreateThunderboltRender() override { return xr_new<LoadingThunder>(); }
    void DestroyThunderboltRender(IThunderboltRender* object) override { xr_delete(object); }
    IThunderboltDescRender* CreateThunderboltDescRender() override { return xr_new<LoadingThunderDesc>(); }
    void DestroyThunderboltDescRender(IThunderboltDescRender* object) override { xr_delete(object); }
    IStatsRender* CreateStatsRender() override { return xr_new<LoadingStats>(); }
    void DestroyStatsRender(IStatsRender* object) override { xr_delete(object); }
    IUISequenceVideoItem* CreateUISequenceVideoItem() override { return xr_new<LoadingVideo>(); }
    void DestroyUISequenceVideoItem(IUISequenceVideoItem* object) override { xr_delete(object); }
    IRenderDeviceRender* CreateRenderDeviceRender() override { return CreateVkDeviceRender(); }
    void DestroyRenderDeviceRender(IRenderDeviceRender* device) override { DestroyVkDeviceRender(device); }
};

class VkLoadingRenderer : public IRender_interface
{
protected:
    static void unsupported(const char* operation)
    {
        Msg("! R5VK unsupported renderer operation %s", operation);
        vk_game::failed = true;
    }

    void create() override
    {
        if (!vk_game::live) return;
        // The CPU skeleton and hierarchy loaders use this same pool for
        // shader-independent metadata, child duplication and bone overrides.
        R_ASSERT(!RImplementation.Models);
        RImplementation.Models = xr_new<CModelPool>();
        RImplementation.PSLibrary.OnCreate();
        Msg("R5VK live CPU visual services ready");
    }
    void destroy() override
    {
        if (vk_game::live && RImplementation.Models)
        {
            xr_delete(RImplementation.Models);
            RImplementation.PSLibrary.OnDestroy();
        }
        VkClearFlatUiCache(); // N6.3: drop flat collector images before the UI textures go
        VkReleaseUi();
    }
    void reset_begin() override {}
    void reset_end() override {}
    VkLevelWorld world;
    void level_Load(IReader* stream) override
    {
        if (!stream || !stream->length() || !g_pGameLevel || !vk_game::api || vk_game::frameOpen || vk_game::reachedLevel)
        {
            unsupported(__FUNCTION__);
            return;
        }
        Msg("R5VK level_Load level=%s bytes=%u frame=%u", g_pGameLevel->name().c_str(), stream->length(), Device.dwFrame);
        if (vk_startup::options.world && !world.load(*stream, g_pGameLevel->name().c_str()))
        {
            vk_game::failed = true;
            return;
        }
        vk_game::reachedLevel = true;
    }
    void level_Unload() override
    {
        if (vk_game::live)
        {
            vk_flat::retire(); // N6.4: a save still pending here can never be satisfied
            VkRetireUiCache();
        }
        world.unload();
        Msg("R5VK level_Unload frame=%u", Device.dwFrame);
    }
    HRESULT shader_compile(LPCSTR, const DWORD*, UINT, LPCSTR, LPCSTR, DWORD, void*&) override
    {
        unsupported(__FUNCTION__);
        return E_NOTIMPL;
    }
    LPCSTR getShaderPath() override { return "r3\\"; }
    IRenderVisual* getVisual(int) override { unsupported(__FUNCTION__); return nullptr; }
    u32 getVisualCount() override { return 0; }
    IRender_Sector::sector_id_t get_camera_sector_id() const override
    {
        return vk_game::live ? RImplementation.last_sector_id : IRender_Sector::INVALID_SECTOR_ID;
    }
    LoadingTarget target;
    IRender_Target* getTarget() override { return &target; }
    Ivector2 get_view_extent() override { return Ivector2().set(int(Device.dwWidth), int(Device.dwHeight)); }
    void add_Visual(u32 context, IRenderable* root, IRenderVisual* visual, Fmatrix& xform) override
    {
        // [N6.1] -vk_rigid: only inside the main view's CPU dynamic walk, where
        // it reaches the same add_leafs_dynamic as R4 and ends at the rigid
        // harvest before any shader lookup. Anywhere else it stays unsupported.
        if (vk_game::live && cordon_rigid::collecting)
        {
            RImplementation.add_Visual(context, root, visual, xform);
            return;
        }
        unsupported(__FUNCTION__);
    }
    void add_StaticWallmark(const wm_shader&, const Fvector&, float, CDB::TRI*, Fvector*) override { unsupported(__FUNCTION__); }
    void add_StaticWallmark(IWallMarkArray*, const Fvector&, float, CDB::TRI*, Fvector*) override { unsupported(__FUNCTION__); }
    void add_SkeletonWallmark(Fmatrix*, IKinematics*, IWallMarkArray*, Fvector&, Fvector&, float) override { unsupported(__FUNCTION__); }
    void clear_static_wallmarks() override {}
    IRender_ObjectSpecific* ros_create(IRenderable* owner) override
    {
        if (vk_game::live) return RImplementation.ros_create(owner);
        unsupported(__FUNCTION__); return nullptr;
    }
    void ros_destroy(IRender_ObjectSpecific*& value) override { if (value) RImplementation.ros_destroy(value); }
    IRender_Light* light_create() override
    {
        if (vk_game::live) return RImplementation.light_create();
        unsupported(__FUNCTION__); return nullptr;
    }
    void ParticleEffectFillName(xr_vector<shared_str>& names) override { if (vk_game::live) RImplementation.ParticleEffectFillName(names); }
    void ParticleGroupFillName(xr_vector<shared_str>& names) override { if (vk_game::live) RImplementation.ParticleGroupFillName(names); }
    float GetParticlesTimeLimit(LPCSTR name) override
    {
        if (vk_game::live) return RImplementation.GetParticlesTimeLimit(name);
        unsupported(__FUNCTION__); return 0;
    }
    IRenderVisual* model_CreateParticles(LPCSTR name, BOOL noPool) override
    {
        if (vk_game::live) return RImplementation.model_CreateParticles(name, noPool);
        unsupported(__FUNCTION__); return nullptr;
    }
    IRenderVisual* model_Create(LPCSTR name, IReader* reader) override
    {
        if (vk_game::live) return RImplementation.model_Create(name, reader);
        unsupported(__FUNCTION__); return nullptr;
    }
    IRenderVisual* model_CreateChild(LPCSTR name, IReader* reader) override
    {
        if (vk_game::live) return RImplementation.model_CreateChild(name, reader);
        unsupported(__FUNCTION__); return nullptr;
    }
    IRenderVisual* model_Duplicate(IRenderVisual* visual) override
    {
        if (vk_game::live) return RImplementation.model_Duplicate(visual);
        unsupported(__FUNCTION__); return nullptr;
    }
    void model_Delete(IRenderVisual*& visual, BOOL discard) override { if (visual && vk_game::live) RImplementation.model_Delete(visual, discard); }
    void model_Logging(BOOL enabled) override { if (vk_game::live) RImplementation.model_Logging(enabled); }
    void models_Prefetch() override { Msg("R5VK skipping world model prefetch during loading"); }
    void models_Clear(BOOL all) override { if (vk_game::live && RImplementation.Models) RImplementation.models_Clear(all); }
    void models_savePrefetch() override {}
    void models_begin_prefetch1(bool) override {}
    // [N6.3] -level_ui paused menu: the stock CMainMenu::OnRender prelude calls Calculate() and
    // Render() before its dialog draws. With the menu active there is no world to calculate or
    // submit (the flat menu frame is submitted separately), so both are no-ops, driven by the
    // real menu state. In every other case they behave exactly as before.
    void Calculate() override
    {
        if (vk_startup::options.flat && IsMainMenuActive()) return;
        unsupported(__FUNCTION__);
    }
    void Render() override
    {
        if (vk_startup::options.flat && IsMainMenuActive()) return;
        if (!vk_game::live || !world.frame()) unsupported(__FUNCTION__);
    }
    void AfterWorldRender() override {}
    void AfterUIRender() override {}
    void SetupDisplayBackbuffer() override {}
    // N6.4: a genuine console save reaches here from CMainMenu::OnFrame before the frame renders.
    // Only the opt-in live + flat run accepts it; the bridge owns the name and writes the thumbnail
    // from the next game world frame's flat readback. Interactive collection
    // cannot read back normal screenshots. Keep diagnostic runs strict.
    void Screenshot(ScreenshotMode mode, LPCSTR name) override
    {
        if (mode == SM_NORMAL && vk_startup::options.collect && vk_startup::options.interactive)
        {
            Msg("R5VK collect NOT DRAWN screenshot");
            return;
        }
        if (mode == SM_FOR_GAMESAVE && vk_game::live && vk_startup::options.flat)
        {
            if (!vk_flat::queueSave(name)) vk_game::failed = true;
            return;
        }
        unsupported(__FUNCTION__);
    }
    void ScreenshotImpl(ScreenshotMode, LPCSTR) override { unsupported(__FUNCTION__); }
    void rmNear(CBackend&) override { unsupported(__FUNCTION__); }
    void rmFar(CBackend&) override { unsupported(__FUNCTION__); }
    void rmNormal(CBackend&) override { unsupported(__FUNCTION__); }
    u32 memory_usage() override { return 0; }
    u32 GetCacheStatPolys() override { return 0; }
    void Begin() override
    {
        uint32_t width = 0, height = 0;
        if (!vk_game::api || vk_game::frameOpen || !vk_game::api->begin(&width, &height))
        {
            vk_game::failed = true;
            return;
        }
        if (!width || !height)
            return;
        vk_game::frameOpen = true;
        if (width != Device.dwWidth || height != Device.dwHeight)
        {
            Device.dwWidth = width;
            Device.dwHeight = height;
            Device.fWidth_2 = width * .5f;
            Device.fHeight_2 = height * .5f;
            Device.seqResolutionChanged.Process(rp_ScreenResolutionChanged);
        }
    }
    void Clear() override {}
    void End() override
    {
        if (!vk_game::frameOpen || !vk_game::api->end())
            vk_game::failed = true;
        vk_game::frameOpen = false;
    }
    void ClearTarget() override {}
    void SetCacheXform(Fmatrix&, Fmatrix&) override {}
    void SetCacheXformOld(Fmatrix&, Fmatrix&) override {}
    CBackend& get_imm_command_list() override
    {
        unsupported(__FUNCTION__);
        // A D3D command list cannot be emulated by a reference to an unrelated object.
        std::abort();
    }
    void OnCameraUpdated(bool) override
    {
        // Keep the active IRender_interface gameplay frustum current for IK updates (vk_world.h updates RImplementation.ViewBase).
        if (vk_game::live) ViewBase.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
    }
    void CaptureMainRTTexture() override { unsupported(__FUNCTION__); }
    void DrawMainRTTexture(float, float) override { unsupported(__FUNCTION__); }
    void DrawRTTextures() override { unsupported(__FUNCTION__); }
};

LoadingDebug loadingDebug;
VkLoadingFactory loadingFactory;
VkLoadingRenderer loadingRenderer;
}

#include "vk_collect_renderer.h"

void AttachVkRender()
{
    const bool collect = vk_startup::options.collect;
    ::Render = collect ? static_cast<IRender_interface*>(&collectRenderer) : &loadingRenderer;
    ::RenderFactory = collect ? static_cast<IRenderFactory*>(&collectFactory) : &loadingFactory;
    ::DU = nullptr;
    DRender = &loadingDebug;
    UIRender = VkUiRender();
    xrRender_initconsole();
    Msg("R5VK loading only, deferring weather, video, world, HUD and post-processing resources");
    Msg("R5VK bound loading renderer before device connection, debug and editor drawing disabled");
}
