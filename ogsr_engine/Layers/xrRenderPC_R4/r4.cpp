#include "stdafx.h"
#include "../../Include/r5_diag_gate.h"
#include "../../xrGame/ImmersionReplay.h"
#include "r4.h"
#include "../../../tools/renderer_research/frozen/metadata.h"
#include "r4_draw_capture.h"
#include "r4_density.h"
#include "r4_snapshot.h"
#include "r4_attachment_dump.h"
#include "r4_pass_inventory_frame.h"
#include "r4_twin.h"
#include "r4_casters.h"
#include "../../Include/r4_stationary.h"
#include "../../Include/r5_audit.h"
#include "r5_timeline.h"
#include <shellapi.h>
#include "../xrRender/fbasicvisual.h"
#include "../../xr_3da/CustomHUD.h"
#include "../../xr_3da/igame_persistent.h"
#include "../../xr_3da/environment.h"
#include "../xrRender/SkeletonCustom.h"
#include "../xrRender/LightTrack.h"
#include "../xrRender/dxRenderDeviceRender.h"
#include "../xrRender/dxWallMarkArray.h"
#include "../xrRender/dxUIShader.h"
#include "../xrRender/ParticleGroup.h"
#include "../xrRender/ParticleEffectDef.h"
#include "../xrRenderDX10/level_live_mode.h"
#include "level_opaque_control.h"
#include "level_lighting_bridge.h"
#include "level_live_bridge.h"

#include "../xrRenderDX10/3DFluid/dx103DFluidManager.h"
#include "../xrRender/ShaderResourceTraits.h"
#include "../../xr_3da/x_ray.h"
#include "../../Include/r5_shader.h"
#include "../../Include/r4_shader_prepare.h"
#include "../xrRenderDX10/r5_device.h"
#include "../xrRenderDX10/native_read_ahead.h"

CRender RImplementation;

float r_dtex_paralax_range = 50.f;
//////////////////////////////////////////////////////////////////////////
ShaderElement* CRender::rimp_select_sh_dynamic(dxRender_Visual* pVisual, float cdist_sq, bool hud, u32 phase)
{
    u32 id;
    if (CRender::PHASE_NORMAL == phase)
    {
        // if (hud)
        //     Msg("--[%s] Detected hud model: [%s]", __FUNCTION__, pVisual->dbg_name.c_str());
        id = (hud || ((_sqrt(cdist_sq) - pVisual->getVisData().sphere.R) < r_dtex_paralax_range)) ? SE_R2_NORMAL_HQ : SE_R2_NORMAL_LQ;
    }
    else
    {
        id = CRender::PHASE_SMAP_LIGHTS == phase ? SE_R2_SHADOW_LIGHTS : SE_R2_SHADOW;
    }
    return pVisual->shader->E[id]._get();
}

//////////////////////////////////////////////////////////////////////////
ShaderElement* CRender::rimp_select_sh_static(dxRender_Visual* pVisual, float cdist_sq, u32 phase)
{
    if (!pVisual->shader)
        return nullptr;
    u32 id;
    if (CRender::PHASE_NORMAL == phase)
    {
        id = ((_sqrt(cdist_sq) - pVisual->getVisData().sphere.R) < r_dtex_paralax_range) ? SE_R2_NORMAL_HQ : SE_R2_NORMAL_LQ;
    }
    else
    {
        id = CRender::PHASE_SMAP_LIGHTS == phase ? SE_R2_SHADOW_LIGHTS : SE_R2_SHADOW;
    }
    return pVisual->shader->E[id]._get();
}

// custom params export
class cl_custom_export final : public R_constant_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        if (is_s3ds_pip_params)
        {
            extern float g_3dss_pip_res_scale_eff;
            extern float g_3dss_pip_lens_scale_eff; // [PiP okular v3] konsola albo config broni, z narastaniem
            extern bool g_3dss_pip_optical;
            const float ls = (ps_r_3dss_pip && ps_r_3dss_pip_3d_body) ? clampr(g_3dss_pip_lens_scale_eff, 1.0f, 2.5f) : 1.0f;
            const Fvector4 val{
                (ps_r_3dss_pip && ps_r_3dss_pip_3d_body) ? 1.f : 0.f,
                ps_r_3dss_pip ? (g_3dss_pip_optical ? 2.f : 1.f) : 0.f, // 2 = true optical zoom (GA dynamic zoom): no digital zoom or parallax in the lens shader
                ps_r_3dss_pip ? g_3dss_pip_res_scale_eff : 1.f,
                ls
            };
            cmd_list.set_c(C, val);
            return;
        }
        cmd_list.set_c(C, shader_exports.get_custom_params(key));
    }

    shared_str key;
    bool is_s3ds_pip_params{};

public:
    cl_custom_export(const shared_str& v)
        : key(v)
        , is_s3ds_pip_params(xr_strcmp(v.c_str(), "s3ds_pip_params") == 0)
    {}
};


// Shader compile options and custom constant setups. CPU only: no-legacy
// startup calls this without creating any render target.
void CRender::createOptions()
{
    m_SMAPSize = 0; //этому параметру присваивается нужное значение непосредственно перед компиляцией нужного шейдера, т.к. в каждом шейдере теперь используется разный размер smap

    // options (smap-pool-size)
    o.sun_cascades_smapsize[0] = r2_SmapCascade0Size;
    o.sun_cascades_smapsize[1] = r2_SmapCascade0Size; // r2_SmapCascade1Size;
    o.sun_cascades_smapsize[2] = r2_SmapCascade2Size;
    o.rain_smapsize = r2_SmapRainSize;
    o.lights_smapsize = r2_SmapLightsSize;

    // options
    o.noshadows = (strstr(Core.Params, "-noshadows")) ? TRUE : FALSE;
    o.distortion_enabled = TRUE; // !strstr(Core.Params, "-nodistort");
    o.distortion = o.distortion_enabled;
    o.disasm = (strstr(Core.Params, "-disasm")) ? TRUE : FALSE;

    o.dx11_enable_tessellation = HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0 && ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION);

    // constants
    if (!shader_exports.customExports.empty())
    {
        Msg("Export custom shader params...");

        for (const auto& [key, value] : shader_exports.customExports)
        {
            Msg("Export custom shader param [%s]", key.c_str());

            dxRenderDeviceRender::Instance().Resources->RegisterConstantSetup(key.c_str(), xr_new<cl_custom_export>(key));
        }

        Msg("Export custom shader done!!!");
    }
}

//////////////////////////////////////////////////////////////////////////
// Just two static storage
void CRender::create()
{
    // M4 A14: a refused -n7_interactive says which switch stops it.
    if (const std::wstring why = level_interactive::refusal(); !why.empty())
        Msg("! R5INTERACTIVE refused %ls", why.c_str());

    level_gloss::nativeRanges = HW.nativeOnly;
    if (HW.nativeOnly)
    {
        // The native backend owns GPU targets. Keep the CPU pools, model
        // factory, shader library and frame subscription needed by the real
        // level, but do not construct the R4 D3D11 target graph.
        particles_pool.init();
        light_pool.init();
        r_sun.sun_cascade_pool.init();
        Device.seqFrame.Add(this, REG_PRIORITY_HIGH + 10000);
        createOptions();
        Target = xr_new<CRenderTarget>();
        Models = xr_new<CModelPool>();
        PSLibrary.OnCreate();
        Msg("R5NATIVE render_targets=native cpu_models=1");
        return;
    }
    if (HW.noLegacy) // the earlier CPU probe stops before any target is created
    {
        r5_audit::emitStop([](const char* line) { Msg("%s", line); }, "render_target");
        return;
    }

    particles_pool.init();
    light_pool.init();
    r_sun.sun_cascade_pool.init();

    Device.seqFrame.Add(this, REG_PRIORITY_HIGH + 10000);

    createOptions();

    Target = xr_new<CRenderTarget>(); // Main target

    Models = xr_new<CModelPool>();
    PSLibrary.OnCreate();

    rmNormal(RCache);

#ifdef DX10_FLUID_ENABLE
    FluidManager.Initialize(70, 70, 70);
    //	FluidManager.Initialize( 100, 100, 100 );
    FluidManager.SetScreenSize(Target->GetRenderWidth(), Target->GetRenderHeight());
#endif
}

void CRender::destroy()
{
    if (HW.nativeOnly)
        native_read_ahead::quit();
    if (r_sun.o.active || r_sun.main_task_started || r_sun.draw_task_started)
        r_sun.sync();
    r4casters::shutdown();
    r4draw::shutdown();
    r4snapshot::reset();
    r4final::reset();
    r5timeline::reset();
#ifdef DX10_FLUID_ENABLE
    FluidManager.Destroy();
#endif

    lstRenderables.clear();
    lstLights.clear();
    lstParticlesCalculation.clear();
    lstBonesCalculation.clear();
    lstUpdateSector.clear();

    HWOCC.occq_destroy();
    // The live bridge's static caches hold shared-memory pins. Drop them while
    // xrCore is alive: WM_QUIT skips level_Unload().
    release_live_caches();
    xr_delete(Models);
    xr_delete(Target);
    PSLibrary.OnDestroy();
    Device.seqFrame.Remove(this);

    get_imm_context().reset();
}

extern u32 reset_frame;

void CRender::reset_begin()
{
    r_main.sync();
    r_sun.sync();
    r_rain.sync();

    light_pool.wait_for_tasks();
    r4draw::shutdown();
    r4casters::shutdown();
    r4snapshot::reset();
    r4final::reset();
    r5timeline::reset();

    // Update incremental shadowmap-visibility solver
    // BUG-ID: 10646
    if (!Lights_LastFrame.empty() && !ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_SMAPVIS))
    {
        for (const auto& it : Lights_LastFrame)
        {
            if (nullptr == it)
                continue;
            //try
            //{
            for (int id = 0; id < R__NUM_CONTEXTS; ++id)
                it->svis[id].finish();
            /*}
            catch (...)
            {
                Msg("! Failed to flush-OCCq on light [%d] %X", it, *(u32*)(&Lights_LastFrame[it]));
            }*/
        }
        Lights_LastFrame.clear();
    }

    reset_frame = Device.dwFrame;

    // AVO: let's reload details while changed details options on vid_restart
    if (b_loaded && dm_current_size != dm_size)
    {
        Details->Unload();
        xr_delete(Details);
    }
    //-AVO

    xr_delete(Target);
    HWOCC.occq_destroy();
}

void CRender::reset_native()
{
    // Join producers before the native queue drain. Unlike reset_begin(),
    // this keeps the CPU catalog, model factory and dimension-only target.
    native_read_ahead::stop("vid_restart");
    r_main.sync();
    r_sun.sync();
    r_rain.sync();
    light_pool.wait_for_tasks();
    // A changed r__detail_radius rebuilds the grass cache here too, as
    // reset_begin and reset_end do. Unload waits for the detail worker.
    if (b_loaded && Details && dm_current_size != dm_size)
    {
        level_grass_bridge::clear();
        Details->Unload();
        xr_delete(Details);
        Details = xr_new<CDetailManager>();
        Details->Load();
    }
    m_bFirstFrameAfterReset = true;
}

void CRender::reset_native_dimensions(u32 width, u32 height)
{
    if (!Target)
        return;
    Target->SetTemporalRenderSize(width, height, width, height);
    Target->reset_target_dimensions();
}

void CRender::reset_end()
{
    Target = xr_new<CRenderTarget>();

    // AVO: let's reload details while changed details options on vid_restart
    if (b_loaded && dm_current_size != dm_size)
    {
        Details = xr_new<CDetailManager>();
        Details->Load();
    }
    //-AVO

#ifdef DX10_FLUID_ENABLE
    FluidManager.SetScreenSize(Target->GetRenderWidth(), Target->GetRenderHeight());
#endif

    cleanup_contexts();

    // Set this flag true to skip the first render frame,
    // that some data is not ready in the first frame (for example device camera position)
    m_bFirstFrameAfterReset = true;
}

void CRender::OnFrame()
{
    ZoneScoped;

    // N7 meadow grass (R4): the native path (which runs with liveStaticMode
    // set) feeds the CPU grass harvest, so its async detail calculation runs
    // there only under the exact armed fx/active/deferred flags. Those flags
    // are run-armed, hence also true while loading, preserving the fade
    // history the first playback harvest joins. Other modes keep the
    // original calculation; control stays excluded.
    if (Details && !level_opaque_control::active() &&
        (!r5::liveStaticMode() || (level_lighting_bridge::fx() && level_lighting_bridge::active() &&
                                      level_lighting_bridge::state().deferred)))
    {
        Details->StartCalculationAsync();
    }

    if (b_loaded)
        prepareShaders("option");
    if (HW.nativeOnly)
        native_read_ahead::frame();

    Models->DeleteQueue();

    if (!IsMainMenuActive() && g_pGameLevel)
    {
        if (Details)
        {
            g_pGamePersistent->GrassBendersUpdateAnimations();
        }
    }
}

// После рендера мира и пост-эффектов --#SM+#-- +SecondVP+
void CRender::AfterWorldRender()
{
    if (HW.nativeOnly)
        return; // the native presenter owns the output binding
    Target->u_setrt(get_imm_context().cmd_list, Device.dwWidth, Device.dwHeight, Target->rt_second_vp->pRT, nullptr, nullptr, nullptr);
}

void CRender::AfterUIRender() { SetupDisplayBackbuffer(); }

void CRender::SetupDisplayBackbuffer()
{
    if (!Target || HW.nativeOnly)
        return;

    // Loading / 2D UI can run without CRender::Render(), so do not inherit the
    // scene-resolution viewport or bind render-sized depth onto the swapchain.
    Target->EndTemporalUpscaleInput();

    auto& cmd_list = get_imm_context().cmd_list;
    Target->u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, Target->get_base_rt(), nullptr, nullptr, nullptr);
    rmNormal(cmd_list);
}

// Implementation
IRender_ObjectSpecific* CRender::ros_create(IRenderable* parent) { return xr_new<CROS_impl>(); }
void CRender::ros_destroy(IRender_ObjectSpecific*& p) { xr_delete(p); }
IRenderVisual* CRender::model_Create(LPCSTR name, IReader* data) { return Models->Create(name, data); }
IRenderVisual* CRender::model_CreateChild(LPCSTR name, IReader* data) { return Models->CreateChild(name, data); }
IRenderVisual* CRender::model_Duplicate(IRenderVisual* V) { return Models->Instance_Duplicate(smart_cast<dxRender_Visual*>(V)); }
void CRender::model_Delete(IRenderVisual*& V, BOOL bDiscard)
{
    if (V)
    {
        dxRender_Visual* pVisual = smart_cast<dxRender_Visual*>(V);
        Models->Delete(pVisual, bDiscard);
        V = nullptr;
    }
}
IRender_DetailModel* CRender::model_CreateDM(IReader* F) // for rain or thunderbolt only
{
    CDetail* D = xr_new<CDetail>();
    D->Load(F);
    return D;
}
void CRender::model_Delete(IRender_DetailModel*& F)
{
    if (F)
    {
        CDetail* D = (CDetail*)F;
        D->Unload();
        xr_delete(D);
        F = nullptr;
    }
}

IRenderVisual* CRender::model_CreateParticles(LPCSTR name, BOOL bNoPool)
{
    return Models->CreateParticles(name, bNoPool);
}
void CRender::models_Prefetch() { Models->Prefetch(); }
void CRender::models_Clear(BOOL b_complete) { Models->ClearPool(b_complete); }
void CRender::models_savePrefetch() { Models->save_vis_prefetch(); }
void CRender::models_begin_prefetch1(bool val) { Models->begin_prefetch1(val); }

ref_shader CRender::getShader(int id)
{
    return Shaders.at(id);
}
IRenderVisual* CRender::getVisual(int id)
{
    return Visuals.at(id);
}
D3DVERTEXELEMENT9* CRender::getVB_Format(int id, BOOL _alt)
{
    if (_alt)
    {
        return xDC.at(id).begin();
    }
    else
    {
        return nDC.at(id).begin();
    }
}
ID3DVertexBuffer* CRender::getVB(int id, BOOL _alt) const
{
    if (_alt)
    {
        return xVB.at(id);
    }
    else
    {
        return nVB.at(id);
    }
}
ID3DIndexBuffer* CRender::getIB(int id, BOOL _alt)
{
    if (_alt)
    {
        return xIB.at(id);
    }
    else
    {
        return nIB.at(id);
    }
}
FSlideWindowItem* CRender::getSWI(int id)
{
    return &SWIs.at(id);
}

IRender_Target* CRender::getTarget() { return Target; }

IRender_Light* CRender::light_create() { return Lights.Create(); }

//BOOL CRender::occ_visible(vis_data& P) { return HOM.visible(P); }
//BOOL CRender::occ_visible(sPoly& P) { return HOM.visible(P); }
//BOOL CRender::occ_visible(Fbox& P) { return HOM.visible(P); }

void CRender::add_Visual(u32 context_id, IRenderable* root, IRenderVisual* V, Fmatrix& m)
{
    // TODO: this whole function should be replaced by a list of renderables+xforms returned from `renderable_Render` call
    auto& dsgraph = get_context(context_id);
    dsgraph.add_leafs_dynamic(root, smart_cast<dxRender_Visual*>(V), m);
}

void CRender::add_StaticWallmark(ref_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* verts)
{
    if (T->suppress_wm)
        return;
    VERIFY(_valid(P) && _valid(s) && T && verts && (s > EPS_L), "Invalid static wallmark params");
    Wallmarks->AddStaticWallmark(T, verts, P, &*S, s);
}

void CRender::add_StaticWallmark(IWallMarkArray* pArray, const Fvector& P, float s, CDB::TRI* T, Fvector* V)
{
    dxWallMarkArray* pWMA = smart_cast<dxWallMarkArray*>(pArray);
    ref_shader* pShader = pWMA->dxGenerateWallmark();
    if (pShader)
        add_StaticWallmark(*pShader, P, s, T, V);
}

void CRender::add_StaticWallmark(const wm_shader& S, const Fvector& P, float s, CDB::TRI* T, Fvector* V)
{
    dxUIShader* pShader = smart_cast<dxUIShader*>(&*S);
    add_StaticWallmark(pShader->hShader, P, s, T, V);
}

void CRender::append_SkeletonWallmark(intrusive_ptr<CSkeletonWallmark> wm) { Wallmarks->AppendSkeletonWallmark(wm); }

void CRender::add_SkeletonWallmark(Fmatrix* xf, CKinematics* obj, ref_shader& sh, Fvector& start, Fvector& dir, float size)
{
    Wallmarks->AddSkeletonWallmark(xf, obj, sh, start, dir, size);
}

void CRender::add_SkeletonWallmark(Fmatrix* xf, IKinematics* obj, IWallMarkArray* pArray, Fvector& start, Fvector& dir, float size)
{
    dxWallMarkArray* pWMA = smart_cast<dxWallMarkArray*>(pArray);
    ref_shader* pShader = pWMA->dxGenerateWallmark();
    if (pShader)
        add_SkeletonWallmark(xf, smart_cast<CKinematics*>(obj), *pShader, start, dir, size);
}

void CRender::clear_static_wallmarks() { Wallmarks->Clear(); }

void CRender::rmNear(CBackend& cmd_list)
{
    const D3D_VIEWPORT viewport = {0, 0, Target->GetViewportWidth(cmd_list), Target->GetViewportHeight(cmd_list), 0.f, 0.02f};
    cmd_list.SetViewport(viewport);
}

void CRender::rmFar(CBackend& cmd_list)
{
    const D3D_VIEWPORT viewport = {0, 0, Target->GetViewportWidth(cmd_list), Target->GetViewportHeight(cmd_list), 0.99999f, 1.f};
    cmd_list.SetViewport(viewport);
}

void CRender::rmNormal(CBackend& cmd_list)
{
    const D3D_VIEWPORT viewport = {0, 0, Target->GetViewportWidth(cmd_list), Target->GetViewportHeight(cmd_list), 0.f, 1.f};
    cmd_list.SetViewport(viewport);
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
CRender::CRender() : m_bFirstFrameAfterReset(false) { /*init_cascades();*/ }

CRender::~CRender() { _RELEASE(RTdbgBS); }

#include "../../xr_3da/GameFont.h"

void CRender::Statistics(CGameFont* _F)
{
    CGameFont& F = *_F;
    F.OutNext(" **** LT:%2d,LV:%2d **** ", stats.l_total, stats.l_visible);
    stats.l_visible = 0;
    F.OutNext("    S(%2d)   | (%2d)NS   ", stats.l_shadowed, stats.l_unshadowed);
    F.OutNext(" smap use[%2d], merge[%2d], finalclip[%2d]", stats.s_used, stats.s_merged - stats.s_used, stats.s_finalclip);
    stats.s_used = 0;
    stats.s_merged = 0;
    stats.s_finalclip = 0;
    F.OutSkip();
    F.OutNext(" **** Occ-Q(%03.1f) **** ", 100.f * f32(stats.o_culled) / f32(stats.o_queries ? stats.o_queries : 1));
    F.OutNext(" total  : %2d", stats.o_queries);
    F.OutNext(" culled : %2d", stats.o_culled);
    stats.o_queries = 0;
    stats.o_culled = 0;
    F.OutSkip();
    const u32 ict = stats.ic_total + stats.ic_culled;
    F.OutNext(" **** iCULL(%03.1f) **** ", 100.f * f32(stats.ic_culled) / f32(ict ? ict : 1));
    F.OutNext(" visible: %2d", stats.ic_total);
    F.OutNext(" culled : %2d", stats.ic_culled);
    stats.ic_total = 0;
    stats.ic_culled = 0;

    HOM.stats();
}

void CRender::addShaderOption(const char* name, const char* value) { m_ShaderOptions.emplace_back(D3D_SHADER_MACRO{name, value}); }

void CRender::ParticleEffectFillName(xr_vector<shared_str>& s)
{
    for (const auto& pair : PSLibrary.IteratePEDs())
    {
        s.push_back(pair.first);
    }
}

void CRender::ParticleGroupFillName(xr_vector<shared_str>& s)
{
    for (const auto& pair : PSLibrary.IteratePGDs())
    {
        s.push_back(pair.first);
    }
}
float CRender::GetParticlesTimeLimit(LPCSTR name)
{
    if (const PS::CPEDef* effect = RImplementation.PSLibrary.FindPED(name))
    {
        return effect->m_Flags.is(PS::CPEDef::dfTimeLimit) ? effect->m_fTimeLimit : -1.f;
    }

    PS::CPGDef* group = RImplementation.PSLibrary.FindPGD(name);
    return group->m_fTimeLimit;
}


u32 CRender::GetCacheStatPolys()
{
    return RCache.stat.polys;
}

#include "../../Include/level_reticle_r4ps.h"

template <typename T>
static HRESULT create_shader(LPCSTR const pTarget, DWORD const* buffer, u32 const buffer_size, LPCSTR const file_name, T*& result, bool const disasm, const char* dbg_name)
{
    result->sh = HW.noLegacy ? nullptr : ShaderTypeTraits<T>::CreateHWShader(buffer, buffer_size);
    result->present = HW.noLegacy || result->sh;

    if (result->sh)
    {
        DXUT_SetDebugName(result->sh, dbg_name);
        if (pTarget[0] == 'g' && frozen::enabled() && !frozen::save_shader(result->sh, buffer, buffer_size))
            Msg("! r4_freeze: failed to save GS bytecode [%s]", file_name);
    }

    ID3DShaderReflection* pReflection = nullptr;

    HRESULT const _hr = D3DReflect(buffer, buffer_size, IID_ID3DShaderReflection, (void**)&pReflection);
    if (SUCCEEDED(_hr) && pReflection)
    {
        // Parse constant table data
        result->constants.parse(pReflection, ShaderTypeTraits<T>::GetShaderDest());

        _RELEASE(pReflection);
    }
    else
    {
        Msg("! D3DReflectShader [%s] hr == 0x%08x", file_name, _hr);
    }

    return _hr;
}

static HRESULT create_shader(LPCSTR const pTarget, DWORD const* buffer, u32 const buffer_size, LPCSTR const file_name, void*& result, bool const disasm)
{
    r5_audit::count(r5_audit::Id::Shader);
    string128 dbg_name{}, dbg_ext{};
    _splitpath(file_name, nullptr, nullptr, dbg_name, dbg_ext);
    strcat_s(dbg_name, dbg_ext);

    HRESULT _result;
    if (pTarget[0] == 'p')
    {
        SPS* sps_result = (SPS*)result;
        // No-legacy keeps a null handle; reflection below needs only bytecode.
        _result = HW.noLegacy ? S_OK : HW.pDevice->CreatePixelShader(buffer, buffer_size, nullptr, &sps_result->sh);
        if (FAILED(_result))
        {
            Msg("! PS: [%s]", file_name);
            Msg("! CreatePixelShader hr == 0x%08x", _result);
            return E_FAIL;
        }
        sps_result->present = true;
        // The DX12 pass runs these two from the bytecode R4 compiled.
        if (HW.nativeOnly && (!_stricmp(dbg_name, "3dss_reticle.ps") || !_stricmp(dbg_name, "3dss_reticle_pso.ps") || !_stricmp(dbg_name, "3dss_reticle_susat.ps")))
            level_reticle_r4ps::store(_strlwr(dbg_name), buffer, buffer_size);

        if (sps_result->sh)
        {
            DXUT_SetDebugName(sps_result->sh, dbg_name);
            if (frozen::enabled() && !frozen::save_shader(sps_result->sh, buffer, buffer_size))
                Msg("! r4_freeze: failed to save PS bytecode [%s]", file_name);

            // Restrict duplication to the observed 87,008-byte lens permutation.
            // Private data ties the peer to its exact original, even on reload.
            wchar_t probeMode[8]{};
            if (frozen::enabled() && buffer_size == 87008 &&
                r5_diag_gate::envW(L"OGSR_LENS_DUP", probeMode, 8) == 3 && !wcscmp(probeMode, L"age"))
            {
                ID3D11PixelShader* peer = nullptr;
                if (SUCCEEDED(HW.pDevice->CreatePixelShader(buffer, buffer_size, nullptr, &peer)))
                {
                    if (peer != sps_result->sh && SUCCEEDED(sps_result->sh->SetPrivateDataInterface(frozen::peer_key, peer)))
                        Msg("R4PEER created [%s]", file_name);
                    peer->Release();
                }
            }
        }

        ID3DShaderReflection* pReflection = nullptr;

        _result = D3DReflect(buffer, buffer_size, IID_ID3DShaderReflection, (void**)&pReflection);

        //	Parse constant, texture, sampler binding
        //	Store input signature blob
        if (SUCCEEDED(_result) && pReflection)
        {
            //	Let constant table parse it's data
            sps_result->constants.parse(pReflection, RC_dest_pixel);

            _RELEASE(pReflection);
        }
        else
        {
            Msg("! PS: [%s]", file_name);
            Msg("! D3DReflectShader hr == 0x%08x", _result);
        }
    }
    else if (pTarget[0] == 'v')
    {
        SVS* svs_result = (SVS*)result;

        _result = HW.noLegacy ? S_OK : HW.pDevice->CreateVertexShader(buffer, buffer_size, nullptr, &svs_result->sh);

        if (FAILED(_result))
        {
            Msg("! VS: [%s]", file_name);
            Msg("! CreatePixelShader hr == 0x%08x", _result);
            return E_FAIL;
        }
        svs_result->present = true;

        if (svs_result->sh)
        {
            DXUT_SetDebugName(svs_result->sh, dbg_name);
            if (frozen::enabled() && !frozen::save_shader(svs_result->sh, buffer, buffer_size))
                Msg("! r4_freeze: failed to save VS bytecode [%s]", file_name);
        }

        ID3DShaderReflection* pReflection = nullptr;

        _result = D3DReflect(buffer, buffer_size, IID_ID3DShaderReflection, (void**)&pReflection);

        //	Parse constant, texture, sampler binding
        //	Store input signature blob
        if (SUCCEEDED(_result) && pReflection)
        {
            //	TODO: DX10: share the same input signatures

            //	Store input signature (need only for VS)
            // CHK_DX( D3DxxGetInputSignatureBlob(pShaderBuf->GetBufferPointer(), pShaderBuf->GetBufferSize(), &_vs->signature) );
            ID3DBlob* pSignatureBlob;
            CHK_DX(D3DGetInputSignatureBlob(buffer, buffer_size, &pSignatureBlob));
            VERIFY(pSignatureBlob);

            svs_result->signature = dxRenderDeviceRender::Instance().Resources->_CreateInputSignature(pSignatureBlob);

            _RELEASE(pSignatureBlob);

            //	Let constant table parse it's data
            svs_result->constants.parse(pReflection, RC_dest_vertex);

            _RELEASE(pReflection);
        }
        else
        {
            Msg("! VS: [%s]", file_name);
            Msg("! D3DXFindShaderComment hr == 0x%08x", _result);
        }
    }
    else if (pTarget[0] == 'g')
    {
        _result = create_shader(pTarget, buffer, buffer_size, file_name, (SGS*&)result, disasm, dbg_name);
    }
    else if (pTarget[0] == 'c')
    {
        _result = create_shader(pTarget, buffer, buffer_size, file_name, (SCS*&)result, disasm, dbg_name);
    }
    else if (pTarget[0] == 'h')
    {
        _result = create_shader(pTarget, buffer, buffer_size, file_name, (SHS*&)result, disasm, dbg_name);
    }
    else if (pTarget[0] == 'd')
    {
        _result = create_shader(pTarget, buffer, buffer_size, file_name, (SDS*&)result, disasm, dbg_name);
    }
    else
    {
        NODEFAULT;
    }

    if (disasm)
    {
        ID3DBlob* disasm = nullptr;
        D3DDisassemble(buffer, buffer_size, FALSE, nullptr, &disasm);
        // Пусть дизассемблятся по пути шейдеркэша, всё равно его теперь нету.
        string_path dname;
        xr_strconcat(dname, file_name, ".txt");
        IWriter* W = FS.w_open(dname);
        W->w(disasm->GetBufferPointer(), (u32)disasm->GetBufferSize());
        FS.w_close(W);
        _RELEASE(disasm);
    }

    return _result;
}

//--------------------------------------------------------------------------------------------------------------
class includer final : public ID3DInclude
{
    IReader* R{};

public:
    HRESULT __stdcall Open(D3D10_INCLUDE_TYPE IncludeType, LPCSTR pFileName, LPCVOID pParentData, LPCVOID* ppData, UINT* pBytes) override
    {
        string_path pname;
        strconcat(sizeof(pname), pname, RImplementation.getShaderPath(), pFileName);
        R = FS.r_open(fsgame::game_shaders, pname);
        if (!R)
        {
            // possibly in shared directory or somewhere else - open directly
            R = FS.r_open(fsgame::game_shaders, pFileName);
            if (!R)
                return E_FAIL;
        }

        R->skip_bom(pFileName);

        *ppData = R->pointer();
        *pBytes = R->elapsed();
        return D3D_OK;
    }

    HRESULT __stdcall Close(LPCVOID) override
    {
        if (R)
            FS.r_close(R);
        return D3D_OK;
    }
};

// Text of the macro values; it has to outlive the macros.
struct ShaderMacroText
{
    char c_smapsize[10]{};
    char c_sun_shafts[10]{};
    char c_ssao[10]{};
    char c_sun_quality[10]{};
    char c_rain_quality[10]{};
    char c_ssfx_pom_refine[10]{};
    char c_ssfx_terrain_pom_refine[10]{};
};

// The macros of every R4 shader, from the console settings of this moment. Main thread.
static void addShaderDefines(xr_vector<D3D_SHADER_MACRO>& defines, ShaderMacroText& text, u32 smapSize, int skinning)
{
    const auto appendShaderOption = [&](u32 option, const char* macro, const char* value) {
        if (option)
            defines.emplace_back(macro, value);
    };

    {
        sprintf_s(text.c_smapsize, "%d", smapSize);
        defines.emplace_back("SMAP_size", text.c_smapsize);
    }

    // FP16 Filter
    appendShaderOption(1, "FP16_FILTER", "1");

    // FP16 Blend
    appendShaderOption(1, "FP16_BLEND", "1");

    // HW smap
    appendShaderOption(1, "USE_HWSMAP", "1");

    // HW smap PCF
    appendShaderOption(1, "USE_HWSMAP_PCF", "1");

    // Branching
    appendShaderOption(HW.Caps.raster_major >= 3, "USE_BRANCHING", "1");

    // Vertex texture fetch
    appendShaderOption(HW.Caps.geometry.bVTF, "USE_VTF", "1");

    // Motion blur
    appendShaderOption(ps_r2_ls_flags_ext.test(R2FLAGEXT_MOTION_BLUR), "USE_MBLUR", "1");

    appendShaderOption(ps_r_ao_mode == AO_MODE_GTAO, "USE_GTAO", "1");

    if (ps_r_ao_quality)
    {
        sprintf_s(text.c_ssao, "%d", ps_r_ao_quality);
        defines.emplace_back("SSAO_QUALITY", text.c_ssao);
    }

    // skinning
    // SKIN_NONE
    appendShaderOption(skinning < 0, "SKIN_NONE", "1");

    // SKIN_0
    appendShaderOption(0 == skinning, "SKIN_0", "1");

    // SKIN_1
    appendShaderOption(1 == skinning, "SKIN_1", "1");

    // SKIN_2
    appendShaderOption(2 == skinning, "SKIN_2", "1");

    // SKIN_3
    appendShaderOption(3 == skinning, "SKIN_3", "1");

    // SKIN_4
    appendShaderOption(4 == skinning, "SKIN_4", "1");

    // Soft water
    appendShaderOption(TRUE, "USE_SOFT_WATER", "1");

    // Soft particles
    appendShaderOption(TRUE, "USE_SOFT_PARTICLES", "1");

    if (ps_r_sun_shafts)
    {
        sprintf_s(text.c_sun_shafts, "%d", ps_r_sun_shafts);
        defines.emplace_back("SUN_SHAFTS_QUALITY", text.c_sun_shafts);
    }

    if (ps_r_sun_quality)
    {
        sprintf_s(text.c_sun_quality, "%d", ps_r_sun_quality);
        defines.emplace_back("SUN_QUALITY", text.c_sun_quality);
    }

    // Steep parallax
    {
        const bool steepParallax = ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX);
        appendShaderOption(steepParallax, "ALLOW_STEEPPARALLAX", "1");
    }

    // Geometry buffer optimization
    appendShaderOption(TRUE, "GBUFFER_OPTIMIZATION", "1");

    // Shader Model 5.0
    appendShaderOption(HW.FeatureLevel >= D3D_FEATURE_LEVEL_11_0, "SM_5", "1");

    // SSS

    appendShaderOption(ps_r2_ls_flags_ext.test(R2FLAGEXT_SSLR), "SSLR_ENABLED", "1");

    appendShaderOption(ps_r2_ls_flags.test(R2FLAG_SSFX_HEIGHT_FOG), "SSFX_FOG", "1");

    appendShaderOption(ps_r2_ls_flags.test(R2FLAG_SSFX_SKY_DEBANDING), "SSFX_DEBAND", "1");

    appendShaderOption(ps_r2_ls_flags.test(R2FLAG_SSFX_INDIRECT_LIGHT), "SSFX_INDIRECT_LIGHT", "1");

    appendShaderOption(ps_r2_ls_flags.test(R2FLAG_SSFX_BLOOM), "SSFX_BLOOM", "1");

    appendShaderOption(ps_r2_ls_flags.test(R2FLAGEXT_USE_ACES), "USE_ACES", "1");

    appendShaderOption(ps_r2_ls_flags.test(R2FLAGEXT_SSFX_SHADOWS), "SSFX_SHADOWS", "1");

    appendShaderOption(ps_r2_ls_flags.test(R2FLAGEXT_SSFX_SSS), "SSFX_SSS", "1");

    appendShaderOption(ps_r2_ls_flags.test(R2FLAGEXT_SSFX_INTER_GRASS), "SSFX_INTER_GRASS", "1");

    appendShaderOption(ps_r2_ls_flags.test(R2FLAGEXT_SSFX_INTER_BRANCHES), "SSFX_INTER_BRANCHES", "1");

    if (ps_ssfx_rain_1.w > 0.f)
    {
        sprintf_s(text.c_rain_quality, "%.0f", ps_ssfx_rain_1.w);
        defines.emplace_back("SSFX_RAIN_QUALITY", text.c_rain_quality);
    }

    if (ps_ssfx_pom_refine)
    {
        sprintf_s(text.c_ssfx_pom_refine, "%d", ps_ssfx_pom_refine);
        defines.emplace_back("SSFX_POM_REFINE", text.c_ssfx_pom_refine);
    }

    if (ps_ssfx_terrain_pom_refine)
    {
        sprintf_s(text.c_ssfx_terrain_pom_refine, "%d", ps_ssfx_terrain_pom_refine);
        defines.emplace_back("SSFX_TERRA_POM_REFINE", text.c_ssfx_terrain_pom_refine);
    }
    
    if (CApplication::CheckCsCopMode())
        defines.emplace_back("USE_CS_COP_LMAP", "1");
}

HRESULT CRender::shader_compile(LPCSTR name, DWORD const* pSrcData, UINT SrcDataLen, LPCSTR pFunctionName, LPCSTR pTarget, DWORD Flags, void*& result)
{
    xr_vector<D3D_SHADER_MACRO> defines{m_ShaderOptions};
    defines.reserve(50);
    ShaderMacroText text;
    // The cache has one file per name. Only a vertex shader has a name for each SKIN_n, so in native
    // mode the other stages always use SKIN_NONE: the same bytes, proved by tools/r5_shaders (lead 492).
    const bool ownName = !HW.nativeOnly || pTarget[0] == 'v';
    addShaderDefines(defines, text, m_SMAPSize, ownName ? shader_option_skinning() : -1);

    // finish
    defines.emplace_back(nullptr, nullptr);

    char extension[3]{};
    strncpy_s(extension, pTarget, 2);
    string_path file{};
    xr_strconcat(file, "shaders_cache\\", name, ".", extension);
    string_path file_name{};
    FS.update_path(file_name, fsgame::app_data_root, file);

    includer Includer;
    LPD3DBLOB pShaderBuf{};
    LPD3DBLOB pErrorBuf{};
    HRESULT _result{E_FAIL};
    u32 crc{};

    if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SHADER_CACHE))
    {
        r5_timing::Span span("r4_preprocess", name);
        _result = D3DPreprocess(pSrcData, SrcDataLen, "", defines.data(), &Includer, &pShaderBuf, &pErrorBuf);
        if (SUCCEEDED(_result))
            crc = crc32(pShaderBuf->GetBufferPointer(), static_cast<u32>(pShaderBuf->GetBufferSize()));
        else
            Msg("!![%s] D3DPreprocess for [%s] failed with error: [%s]", __FUNCTION__, file_name, Debug.DXerror2string(_result));
        span.stop();
        _RELEASE(pShaderBuf);
        _RELEASE(pErrorBuf);

        sprintf_s(file, "%s\\%s-%s-%x", file_name, pFunctionName, pTarget, Flags);
        if (SUCCEEDED(_result) && FS.exist(file))
        {
            IReader* fp = FS.r_open(file);

            if (fp->elapsed() > 2 * sizeof(crc))
            {
                u32 crc_read = fp->r_u32();
                if (crc_read != crc)
                    _result = E_FAIL;
                crc_read = fp->r_u32();
                if (SUCCEEDED(_result) && crc_read != crc32(fp->pointer(), fp->elapsed()))
                    _result = E_FAIL;
                if (SUCCEEDED(_result))
                    _result = create_shader(pTarget, (DWORD*)fp->pointer(), fp->elapsed(), file_name, result, o.disasm);
            }
            else
                _result = E_FAIL;

            FS.r_close(fp);
        }
        else
            _result = E_FAIL;
    }

    if (FAILED(_result))
    {
        _result = r5_shader::compile(pSrcData, SrcDataLen, "", defines.data(), &Includer, pFunctionName, pTarget, Flags, 0, &pShaderBuf, &pErrorBuf);
        if (SUCCEEDED(_result))
        {
            if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SHADER_CACHE) && crc)
            {
                Msg("--Compiling shader [%s] [%s] [%s]", name, pTarget, pFunctionName);

                IWriter* fp = FS.w_open(file);
                fp->w_u32(crc);

                crc = crc32(pShaderBuf->GetBufferPointer(), static_cast<u32>(pShaderBuf->GetBufferSize()));
                fp->w_u32(crc);

                fp->w(pShaderBuf->GetBufferPointer(), pShaderBuf->GetBufferSize());
                FS.w_close(fp);
            }
            _result = create_shader(pTarget, (DWORD*)pShaderBuf->GetBufferPointer(), static_cast<u32>(pShaderBuf->GetBufferSize()), file_name, result, o.disasm);
        }
    }

    if (FAILED(_result))
    {
        Msg("! %s", file_name);
        if (pErrorBuf)
            Log("! error: " + std::string{reinterpret_cast<const char*>(pErrorBuf->GetBufferPointer())});
        else
            Msg("! Can't compile shader hr=0x%08x", _result);
    }

    _RELEASE(pShaderBuf);
    _RELEASE(pErrorBuf);

    return _result;
}

#include "r4_shader_prepare_step.h"

void CRender::ClearTarget()
{
    if (HW.nativeOnly)
        return; // the native blank/UI present supplies the black clear
    RCache.ClearRT(RCache.get_RT(), {}); // black
}

void CRender::SetCacheXform(Fmatrix& mView, Fmatrix& mProject)
{
    for (auto& id : contexts_pool)
    {
        id.cmd_list.set_xform_view(mView);
        id.cmd_list.set_xform_project(mProject);
    }
}

void CRender::SetCacheXformOld(Fmatrix& mView, Fmatrix& mProject)
{
    for (auto& id : contexts_pool)
    {
        id.cmd_list.set_xform_view_old(mView);
        id.cmd_list.set_xform_project_old(mProject);
    }
}

void CRender::OnDeviceCreate()
{
    for (u32 id{}; id < std::size(contexts_pool); ++id)
    {
        contexts_pool[id].cmd_list.context_id = id;
        contexts_pool[id].cmd_list.OnDeviceCreate();
    }
}

void CRender::OnDeviceDestroy()
{
    for (auto& id : contexts_pool)
    {
        id.cmd_list.OnDeviceDestroy();
    }
}

void CRender::OnCameraUpdated(bool from_actor)
{
    ::Render->ViewBase.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);

    if (from_actor)
    {
        if (g_pGameLevel)
        {
            r_main.wait_static();

            extern bool Is3dssZoomed;
            extern float g_3dss_pip_fov;
            if (!ShouldSkipRender() && !(ps_r_3dss_pip && Is3dssZoomed && g_3dss_pip_fov > 1.f))
            {
                r_main.init();
                // Reference replay can change FOV on precache frames; an early dispatch would let the
                // worker cull against the r_ssa*/g_fSCREEN values CalculateInternal() is rewriting.
                // Render()'s ensure_calculate_static() starts the traversal after they are published.
                if (!(ImmersionReplay::ReferenceActive() && Device.dwPrecacheFrame))
                    r_main.calculate_static();
            }
        }
    }
}

// Only the dedicated stationary diagnostic enables queries. Its time
// series must never be pooled with clean launches of either renderer.
static bool timelineEnabled()
{
    static const bool enabled = [] {
        int count = 0;
        auto args = r5_diag_gate::argv(&count);
        if (!args) return false;
        bool found = false;
        for (int i = 1; i < count; ++i)
            if (wcscmp(args[i], L"-r5_timeline") == 0) found = true;
        LocalFree(args);
        return found;
    }();
    return enabled;
}

void CRender::Begin()
{
    r4pass::beginFrame(); // opt-in -r4_pass_inventory; no-op unless the switch and a selected frame match

    // M4 A3: the GPU timeline is D3D11 only; native-only has no device.
    if (timelineEnabled() && !HW.noLegacy && r4_stationary::startFrame && Device.dwFrame >= r4_stationary::startFrame)
        r5timeline::begin(HW.pDevice, HW.get_context(CHW::IMM_CTX_ID), Device.dwFrame, Device.dwFrame - r4_stationary::startFrame);

    for (auto& id : contexts_pool)
    {
        id.cmd_list.OnFrameBegin();
    }

    // state main state parms on frame start only
    float mipBias = ps_r__tf_Mipbias;
    if (Target && Target->GetRenderWidth() < Target->GetDisplayWidth())
    {
        const float renderScale = static_cast<float>(Target->GetRenderWidth()) / static_cast<float>(Target->GetDisplayWidth());
        mipBias += std::log2(renderScale);
    }
    SSManager.SetParams(ps_r__tf_Anisotropic, mipBias);

    Vertex.Flush();
    Index.Flush();

    PIX_FRAME_START();
}

void CRender::Clear()
{
    if (HW.nativeOnly)
        return; // native record/present clears its own targets and output
    RCache.ClearZB(RCache.get_ZB(), 1.0f, 0);
    if (psDeviceFlags.test(rsClearBB))
    {
        HW.m_dlssgBridge.BeforeBackbufferWrite(); // [DLSS-G pacer v3] the bound RT may be the shared backbuffer
        RCache.ClearRT(RCache.get_RT(), {}); // black
    }
}

void CRender::End()
{
    r_main.sync();

    // DoAsyncScreenshot();

    if (!HW.nativeOnly)
        R_ASSERT(HW.pDevice);

    {
        ZoneScopedN("Cleanup");

        for (auto& id : contexts_pool)
        {
            id.cmd_list.OnFrameEnd();
        }

        cleanup_contexts();
    }

    {
        ZoneScopedN("PresentWait");

        if (timelineEnabled()) r5timeline::beforeWait();
        HW.WaitOnSwapChain(); // wait for prev Present to finish. not sure that it is best place to wait, but it works
        if (timelineEnabled()) r5timeline::afterWait();
    }

    {
        ZoneScopedN("fps_lock");

        const auto now = std::chrono::high_resolution_clock::now();
        static auto s_LastPresentTime = now;

        constexpr long long menuFPSlimit{60ll}, pauseFPSlimit{60ll};
        const long long curFPSLimit = IsMainMenuActive() ? menuFPSlimit : Device.Paused() ? pauseFPSlimit : g_dwFPSlimit;

        if (curFPSLimit > 0ll)
        {
            const auto frameTime = std::chrono::duration_cast<std::chrono::microseconds>(now - s_LastPresentTime).count();
            // конверсия лимита фпс в микросекунды
            const auto targetFrameTime = 1000000ll / curFPSLimit;

            if (frameTime < targetFrameTime)
            {
                // считаем сколько спать
                const auto remainingTime = targetFrameTime - frameTime;
                const auto sleepTime = remainingTime / 1000ll;

                if (sleepTime > 2ll)
                {
                    Sleep(static_cast<DWORD>(sleepTime - 2ll)); // поспать на 2мс меньше, чтоб не переспать
                }

                // spinwait оставшееся время
                const auto spinWaitEnd = now + std::chrono::microseconds(targetFrameTime - frameTime);
                while (std::chrono::high_resolution_clock::now() < spinWaitEnd)
                {
                    YieldProcessor();
                }
            }
        }

        s_LastPresentTime = std::chrono::high_resolution_clock::now();
    }

    PIX_FRAME_END();

    {
        ZoneScopedN("Present");

        if (ImmersionReplay::FlashFrame() && !HW.nativeOnly)
        {
            // Clear the actual present surface after scene, HUD and editor rendering.
            HW.m_dlssgBridge.BeforeBackbufferWrite();
            RCache.ClearRT(Target->get_base_rt(), Fcolor{1.f, 1.f, 1.f, 1.f});
        }
        // Native direct presentation does not consume the R4 base RT, just as
        // the existing direct hybrid path. Most importantly, do not return
        // before PresentSwapChain: doing so strands the live view and UI capture
        // and causes secondary pair_mismatch/nested_ui_begin failures.

        // After scene, HUD, UI and ImGui; the exact surface handed to Present.
        if (r4dump::selected())
        {
            r4dump::noteMainIfUnset(Target->GetRenderWidth(), Target->GetRenderHeight(), Target->GetDisplayWidth(), Target->GetDisplayHeight());
            r4dump::baseRt(CHW::IMM_CTX_ID, "pre_present", "base_color", Target->get_base_rt(), HW.m_dlssgBridge.IsActive());
        }
        r4pass::endFrame();

        r4final::compare();
        if (timelineEnabled()) r5timeline::beforePresent();

        if (psDeviceFlags.test(rsVSync))
            {
                // 512: DXGI_PRESENT_ALLOW_TEARING - allows for true V-Sync off with flip model
                HW.PresentSwapChain(1, 0);
            }
        else
            {
                HW.PresentSwapChain(0, DXGI_PRESENT_ALLOW_TEARING);
            }
    }

    if (timelineEnabled()) r5timeline::afterPresent();
    ImmersionReplay::OnPresentedFrame();
    r4density::finish(Device.dwFrame);
    r4draw::endFrame(Device.dwFrame);
    const bool castersOk = r4casters::endFrame();
    const bool snapshotsOk = r4snapshot::complete();
    r4snapshot::reset();
    r4draw::endFrameComplete(castersOk && snapshotsOk);
    if (!HW.nativeOnly)
    {
        r5_audit::ToolScope tool("tracy");
        TracyD3D11Collect(HW.profiler_ctx);
    }

    Target->reset_target_dimensions();
}