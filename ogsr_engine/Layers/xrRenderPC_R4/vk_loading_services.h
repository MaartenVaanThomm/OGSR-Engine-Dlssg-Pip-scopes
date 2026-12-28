// Loading-only services. GPT-6.3 Astra (Codex), December 2026.
#pragma once
#include "../../Include/xrRender/EnvironmentRender.h"
#include "../../Include/xrRender/LensFlareRender.h"
#include "../../Include/xrRender/RainRender.h"
#include "../../Include/xrRender/ThunderboltDescRender.h"
#include "../../Include/xrRender/ThunderboltRender.h"
#include "../../Include/xrRender/StatsRender.h"
#include "../../Include/xrRender/UISequenceVideoItem.h"
#include "../../Include/vk_sequence_movie.h"
#include "../../xr_3da/xrTheora_Surface.h" // LoadingVideo
#include "../../Include/xrRender/WallMarkArray.h"
#include "vk_ui.h"

namespace
{
// Keep CPU weather, menu and game material initialization alive through the load callback.
// Defer world resources until the corresponding renderer exists. No world pass may execute.
void unexpectedDraw(const char* operation)
{
    Msg("! R5VK unexpected loading pass %s", operation);
    vk_game::failed = true;
}

// UI teardown always releases dbgShaderWindow, even when no debug frame ran.
class LoadingDebug final : public IDebugRender
{
    void Render() override { unexpectedDraw(__FUNCTION__); }
    void add_lines(const Fvector*, const u32&, const u16*, const u32&, const u32&, bool) override { unexpectedDraw(__FUNCTION__); }
    void OnFrameEnd() override {}
    void SetShader(const debug_shader&) override { unexpectedDraw(__FUNCTION__); }
    void CacheSetXformWorld(const Fmatrix&) override {}
    void CacheSetCullMode(CullMode) override {}
    void SetDebugShader(dbgShaderHandle) override { unexpectedDraw(__FUNCTION__); }
    void DestroyDebugShader(dbgShaderHandle) override {}
    void dbg_DrawTRI(Fmatrix&, Fvector&, Fvector&, Fvector&, u32) override { unexpectedDraw(__FUNCTION__); }
};

class LoadingEnvironment final : public IEnvironmentRender
{
    void Copy(IEnvironmentRender&) override {}
    void OnFrame(CEnvironment&) override {}
    void RenderSky(CBackend&, CEnvironment&) override { unexpectedDraw(__FUNCTION__); }
    void RenderClouds(CBackend&, CEnvironment&) override { unexpectedDraw(__FUNCTION__); }
    void OnDeviceCreate() override {}
    void OnDeviceDestroy() override {}
};
class LoadingDescriptor final : public IEnvDescriptorRender
{
    void Copy(IEnvDescriptorRender&) override {}
    void OnDeviceCreate(CEnvDescriptor&) override {}
    void OnDeviceDestroy() override {}
    void OnPrepare(CEnvDescriptor&) override {}
    void OnUnload(CEnvDescriptor&) override {}
};
class LoadingMixer final : public IEnvDescriptorMixerRender
{
    void Copy(IEnvDescriptorMixerRender&) override {}
    void Destroy() override {}
    void Clear() override {}
    void lerp(IEnvDescriptorRender*, IEnvDescriptorRender*) override {}
};
class LoadingFlare final : public IFlareRender
{
    void Copy(IFlareRender&) override {}
    void CreateShader(LPCSTR, LPCSTR) override {}
    void DestroyShader() override {}
};
class LoadingLens final : public ILensFlareRender
{
    void Copy(ILensFlareRender&) override {}
    void Render(CBackend&, CLensFlare&, BOOL, BOOL, BOOL) override { unexpectedDraw(__FUNCTION__); }
    void OnDeviceCreate() override {}
    void OnDeviceDestroy() override {}
};
class LoadingThunder final : public IThunderboltRender
{
    void Copy(IThunderboltRender&) override {}
    void Render(CBackend&, CEffect_Thunderbolt&) override { unexpectedDraw(__FUNCTION__); }
};
class LoadingThunderDesc final : public IThunderboltDescRender
{
    void Copy(IThunderboltDescRender&) override {}
    void CreateModel(LPCSTR) override {}
    void DestroyModel() override {}
};
class LoadingRain final : public IRainRender
{
    Fsphere bounds{};
    void Copy(IRainRender&) override {}
    void Render(CBackend&, CEffect_Rain&) override { unexpectedDraw(__FUNCTION__); }
    void Calculate(CEffect_Rain&) override { unexpectedDraw(__FUNCTION__); }
    const Fsphere& GetDropBounds() const override { return bounds; }
};
class LoadingMarks final : public IWallMarkArray
{
    xr_vector<shared_str> names;
    void Copy(IWallMarkArray& from) override { names = static_cast<LoadingMarks&>(from).names; }
    void AppendMark(LPCSTR name) override { names.emplace_back(name); }
    void clear() override { names.clear(); }
    bool empty() override { return names.empty(); }
    wm_shader GenerateWallmark() override { unexpectedDraw(__FUNCTION__); return {}; }
};
class LoadingStats final : public IStatsRender
{
    void Copy(IStatsRender&) override {}
    void OutData(CGameFont&) override {}
    void GuardVerts(CGameFont&) override {}
    void GuardDrawCalls(CGameFont&) override {}
    void SetDrawParams(IRenderDeviceRender*) override {}
};
// A tutorial video item over the movie the Vulkan UI decodes (vk_flat_collect.h). Without that movie
// (never captured, or freed by Clear) it has no texture: CUISequenceVideoItem::OnRender captures again.
class LoadingVideo final : public IUISequenceVideoItem
{
    uint32_t id = 0;
    static vk_sequence_movie::Player<CTheoraSurface>& player() { return vk_sequence_movie::shared<CTheoraSurface>; }
    void Copy(IUISequenceVideoItem&) override {}
    bool HasTexture() override { return player().get(id) != nullptr; }
    void CaptureTexture() override { id = player().capture(); }
    void ResetTexture() override { player().release(id); }
    BOOL video_IsPlaying() override { return player().playing(id); }
    void video_Sync(u32 time) override { player().sync(id, time); }
    void video_Play(BOOL looped, u32 time) override { player().play(id, !!looped, time); }
    void video_Stop() override { player().stop(id); }
};

// IGame_Level teardown restores post-processing defaults even before the first world draw.
class LoadingTarget final : public IRender_Target
{
    void set_blur(float) override {}
    void set_gray(float) override {}
    void set_duality_h(float) override {}
    void set_duality_v(float) override {}
    void set_noise(float) override {}
    void set_noise_scale(float) override {}
    void set_noise_fps(float) override {}
    void set_color_base(u32) override {}
    void set_color_gray(u32) override {}
    void set_color_add(const Fvector&) override {}
    u32 get_width(CBackend&) override { return Device.dwWidth; }
    u32 get_height(CBackend&) override { return Device.dwHeight; }
    void set_cm_imfluence(float) override {}
    void set_cm_interpolate(float) override {}
    void set_cm_textures(const shared_str&, const shared_str&) override {}
};
}
