#include "stdafx.h"
#include "dxEnvironmentRender.h"

#include "dxRenderDeviceRender.h"

#include "../../xr_3da/environment.h"
#include "../../Layers/xrRender/ResourceManager.h"

#include "../../xr_3da/xr_efflensflare.h"

#include "../xrRenderPC_R4/level_weather_images.h"

//////////////////////////////////////////////////////////////////////////
// half box def
constexpr Fvector3 hbox_verts[24] = {
    {-1.f, -1.f, -1.f} ,  {-1.f, -1.01f, -1.f}, // down
    {1.f, -1.f, -1.f},    {1.f, -1.01f, -1.f}, // down
    {-1.f, -1.f, 1.f},    {-1.f, -1.01f, 1.f}, // down
    {1.f, -1.f, 1.f},     {1.f, -1.01f, 1.f}, // down
    {-1.f, 1.f, -1.f},    {-1.f, 1.f, -1.f},
    {1.f, 1.f, -1.f},    {1.f, 1.f, -1.f},
    {-1.f, 1.f, 1.f},    {-1.f, 1.f, 1.f},
    {1.f, 1.f, 1.f},     {1.f, 1.f, 1.f},
    {-1.f, -0.01f, -1.f},{-1.f, -1.f, -1.f}, // half
    {1.f, -0.01f, -1.f}, {1.f, -1.f, -1.f}, // half
    {1.f, -0.01f, 1.f},  {1.f, -1.f, 1.f}, // half
    {-1.f, -0.01f, 1.f}, {-1.f, -1.f, 1.f} // half
};
constexpr u16 hbox_faces[20 * 3] = {0, 2,  3, 3, 1, 0, 4, 5, 7,  7,  6,  4, 0,  1,  9, 9, 8, 0,  8, 9, 5, 5, 4,  8, 1,  3, 10, 10, 9, 1,
                                 9, 10, 7, 7, 5, 9, 3, 2, 11, 11, 10, 3, 10, 11, 6, 6, 7, 10, 2, 0, 8, 8, 11, 2, 11, 8, 4,  4,  6, 11};

#pragma pack(push, 1)
struct v_skybox
{
    Fvector3 p;
    u32 color;
    Fvector3 uv[2];

    void set(const Fvector3& _p, const u32 _c, const Fvector3& _tc)
    {
        p = _p;
        color = _c;
        uv[0] = _tc;
        uv[1] = _tc;
    }
};
const u32 v_skybox_fvf = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2 | D3DFVF_TEXCOORDSIZE3(0) | D3DFVF_TEXCOORDSIZE3(1);
struct v_clouds
{
    Fvector3 p;
    u32 color;
    u32 intensity;
    void set(Fvector3& _p, u32 _c, u32 _i)
    {
        p = _p;
        color = _c;
        intensity = _i;
    }
};
const u32 v_clouds_fvf = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_SPECULAR;
#pragma pack(pop)

void dxEnvDescriptorRender::Copy(IEnvDescriptorRender& _in) { *this = *smart_cast<dxEnvDescriptorRender*>(&_in); }

void dxEnvDescriptorMixerRender::Copy(IEnvDescriptorMixerRender& _in) { *this = *smart_cast<dxEnvDescriptorMixerRender*>(&_in); }

void dxEnvironmentRender::Copy(IEnvironmentRender& _in) { *this = *smart_cast<dxEnvironmentRender*>(&_in); }

void dxEnvDescriptorMixerRender::Destroy()
{
    sky_r_textures.clear();
    sky_r_textures_env.clear();
    clouds_r_textures.clear();
}

void dxEnvDescriptorMixerRender::Clear()
{
    const std::pair<u32, ref_texture> zero = mk_pair(u32(0), ref_texture(nullptr));
    sky_r_textures.clear();
    sky_r_textures.push_back(zero);
    sky_r_textures.push_back(zero);

    sky_r_textures_env.clear();
    sky_r_textures_env.push_back(zero);
    sky_r_textures_env.push_back(zero);

    clouds_r_textures.clear();
    clouds_r_textures.push_back(zero);
    clouds_r_textures.push_back(zero);
}

void dxEnvDescriptorMixerRender::lerp(IEnvDescriptorRender* inA, IEnvDescriptorRender* inB)
{
    dxEnvDescriptorRender* pA = smart_cast<dxEnvDescriptorRender*>(inA);
    dxEnvDescriptorRender* pB = smart_cast<dxEnvDescriptorRender*>(inB);

    sky_r_textures.clear();
    sky_r_textures.push_back(mk_pair(0, pA->sky_texture));
    sky_r_textures.push_back(mk_pair(1, pB->sky_texture));

    sky_r_textures_env.clear();
    sky_r_textures_env.push_back(mk_pair(0, pA->sky_texture_env));
    sky_r_textures_env.push_back(mk_pair(1, pB->sky_texture_env));

    clouds_r_textures.clear();
    clouds_r_textures.push_back(mk_pair(0, pA->clouds_texture));
    clouds_r_textures.push_back(mk_pair(1, pB->clouds_texture));
}

void dxEnvDescriptorRender::OnDeviceCreate(CEnvDescriptor& owner)
{
    static const bool dev_gamedata_unused{!!strstr(Core.Params, "-dev_gamedata_unused")}, dev_reference_copy{!!strstr(Core.Params, "-dev_reference_copy")},
        prefetch_weather_textures{!!strstr(Core.Params, "-prefetch_weather_textures")};
    if (dev_gamedata_unused || dev_reference_copy || prefetch_weather_textures)
    {
        OnPrepare(owner);
        return;
    }

    sky_texture.create("$null");
    sky_texture_env.create("$null");
    clouds_texture.create("$null");
}

void dxEnvDescriptorRender::OnDeviceDestroy()
{
    sky_texture.destroy();
    sky_texture_env.destroy();
    clouds_texture.destroy();
}

void dxEnvDescriptorRender::OnPrepare(CEnvDescriptor& owner)
{
    if (b_textures_loaded)
        return;

    if (!owner.sky_texture_name.empty())
        sky_texture.create(owner.sky_texture_name.c_str());

    if (!owner.sky_texture_env_name.empty())
        sky_texture_env.create(owner.sky_texture_env_name.c_str());

    if (!owner.clouds_texture_name.empty())
        clouds_texture.create(owner.clouds_texture_name.c_str());

    b_textures_loaded = true;
}

void dxEnvDescriptorRender::OnUnload(CEnvDescriptor& owner)
{
    if (!b_textures_loaded)
        return;

    sky_texture.destroy();
    sky_texture_env.destroy();
    clouds_texture.destroy();

    sky_texture.create("$null");
    sky_texture_env.create("$null");
    clouds_texture.create("$null");

    b_textures_loaded = false;
}

dxEnvironmentRender::dxEnvironmentRender()
{
    tsky0 = DEV->_CreateTexture("$user$sky0");
    tsky1 = DEV->_CreateTexture("$user$sky1");
}

void dxEnvironmentRender::OnFrame(CEnvironment& env)
{
    const dxEnvDescriptorMixerRender& mixRen = *smart_cast<dxEnvDescriptorMixerRender*>(&*env.CurrentEnv->m_pDescriptorMixer);

    //. Setup skybox textures, somewhat ugly
    ID3DBaseTexture* e0 = mixRen.sky_r_textures[0].second->surface_get();
    ID3DBaseTexture* e1 = mixRen.sky_r_textures[1].second->surface_get();

    tsky0->surface_set(e0);
    tsky1->surface_set(e1);
}

void dxEnvironmentRender::RenderSky(CBackend& cmd_list, CEnvironment& env)
{
    if (env.bNeed_re_create_env)
    {
        OnDeviceDestroy();
        OnDeviceCreate();

        OnFrame(env);

        env.bNeed_re_create_env = FALSE;
    }

    RImplementation.rmFar(cmd_list);

    dxEnvDescriptorMixerRender& mixRen = *smart_cast<dxEnvDescriptorMixerRender*>(&*env.CurrentEnv->m_pDescriptorMixer);

    // draw sky box
    // Separate history per pass: the PiP scope pass renders the sky in the same frame as the main
    // pass, and sharing one history would give the main view zero sky motion vectors.
    static Fmatrix mSkyPerPass[2] = {Fidentity, Fidentity};
    Fmatrix& mSky = mSkyPerPass[RImplementation.IsRenderingPipScope() ? 1 : 0];
    const Fmatrix mSkyOld = mSky;

    mSky.rotateY(env.CurrentEnv->sky_rotation);
    mSky.translate_over(Device.vCameraPosition);

    u32 i_offset, v_offset;
    const u32 C = color_rgba(iFloor(env.CurrentEnv->sky_color.x * 255.f), iFloor(env.CurrentEnv->sky_color.y * 255.f), 
                             iFloor(env.CurrentEnv->sky_color.z * 255.f), iFloor(env.CurrentEnv->weight * 255.f));

    // Fill index buffer
    u16* pib = RImplementation.Index.Lock(20 * 3, i_offset);
    CopyMemory(pib, hbox_faces, sizeof hbox_faces);
    RImplementation.Index.Unlock(20 * 3);

    // Fill vertex buffer
    v_skybox* pv = (v_skybox*)RImplementation.Vertex.Lock(12, skybox_geom.stride(), v_offset);
    for (u32 v = 0; v < 12; v++)
        pv[v].set(hbox_verts[v * 2], C, hbox_verts[v * 2 + 1]);
    RImplementation.Vertex.Unlock(12, skybox_geom.stride());

    // Render
    cmd_list.set_xform_world(mSky);
    cmd_list.set_xform_world_old(mSkyOld);
    cmd_list.set_Geometry(skybox_geom);
    cmd_list.set_Shader(skybox_sh);

    cmd_list.set_Textures(&mixRen.sky_r_textures);
    cmd_list.Render(D3DPT_TRIANGLELIST, v_offset, 0, 12, i_offset, 20);

    env.eff_LensFlare->Render(cmd_list, TRUE, FALSE, FALSE);

    // Sun
    RImplementation.rmNormal(cmd_list);
}

void dxEnvironmentRender::RenderClouds(CBackend& cmd_list, CEnvironment& env)
{
    RImplementation.rmFar(cmd_list);

    dxEnvDescriptorMixerRender& mixRen = *smart_cast<dxEnvDescriptorMixerRender*>(&*env.CurrentEnv->m_pDescriptorMixer);

    Fmatrix mCloud;
    mCloud.rotateY(env.CurrentEnv->sky_rotation);

    Fmatrix mScale;
    mScale.scale(10, 0.4f, 10);
    mCloud.mulB_43(mScale);

    mCloud.translate_over(Device.vCameraPosition);

    Fvector wd0, wd1;
    Fvector4 wind_dir;
    wd0.setHP(PI_DIV_4, 0);
    wd1.setHP(PI_DIV_4 + PI_DIV_8, 0);
    wind_dir.set(wd0.x, wd0.z, wd1.x, wd1.z).mul(0.5f).add(0.5f).mul(255.f);
    u32 i_offset, v_offset;
    u32 C0 = color_rgba(iFloor(wind_dir.x), iFloor(wind_dir.y), iFloor(wind_dir.w), iFloor(wind_dir.z));
    u32 C1 = color_rgba(iFloor(env.CurrentEnv->clouds_color.x * 255.f), iFloor(env.CurrentEnv->clouds_color.y * 255.f), iFloor(env.CurrentEnv->clouds_color.z * 255.f), iFloor(env.CurrentEnv->clouds_color.w * 255.f));

    // Fill index buffer
    u16* pib = RImplementation.Index.Lock(env.CloudsIndices.size(), i_offset);
    CopyMemory(pib, &env.CloudsIndices.front(), env.CloudsIndices.size() * sizeof(u16));
    RImplementation.Index.Unlock(env.CloudsIndices.size());

    // Fill vertex buffer
    v_clouds* pv = (v_clouds*)RImplementation.Vertex.Lock(env.CloudsVerts.size(), clouds_geom.stride(), v_offset);
    for (FvectorIt it = env.CloudsVerts.begin(); it != env.CloudsVerts.end(); ++it, pv++)
        pv->set(*it, C0, C1);
    RImplementation.Vertex.Unlock(env.CloudsVerts.size(), clouds_geom.stride());

    // Render
    cmd_list.set_xform_world(mCloud);
    cmd_list.set_Geometry(clouds_geom);
    cmd_list.set_Shader(clouds_sh);

    cmd_list.set_Textures(&mixRen.clouds_r_textures);
    cmd_list.Render(D3DPT_TRIANGLELIST, v_offset, 0, env.CloudsVerts.size(), i_offset, env.CloudsIndices.size() / 3);

    RImplementation.rmNormal(cmd_list);
}

void dxEnvironmentRender::OnDeviceCreate()
{
    skybox_sh.create("skybox");
    skybox_geom.create(v_skybox_fvf, RImplementation.Vertex.Buffer(), RImplementation.Index.Buffer());
    clouds_sh.create("clouds");
    clouds_geom.create(v_clouds_fvf, RImplementation.Vertex.Buffer(), RImplementation.Index.Buffer());
}

void dxEnvironmentRender::OnDeviceDestroy()
{
    tsky0->surface_set(nullptr);
    tsky1->surface_set(nullptr);

    skybox_sh.destroy();
    skybox_geom.destroy();
    clouds_sh.destroy();
    clouds_geom.destroy();
}

// N7 M1 isolated weather collector: Vulkan mirror of the DX12 N7 M1 slice 1
// (D) BuildWeatherStream (source pin dx12-research fcef15e26). CPU packet
// directly from the live engine, no GPU access. Mirrors the exact words of
// RenderSky/RenderClouds (world matrices, colour and wind words, cloud skip)
// with WVP from the backend chain wv.mul_43(Device.mView, world);
// wvp.mul(Device.mProject, wv); native has no jitter. Unlike DX12 this never
// touches the descriptor-mixer render object (a LoadingMixer stub on Vulkan):
// sky, environment (small cubes) and cloud logical names come in mixer slot
// order (A then B, exactly dxEnvDescriptorMixerRender::lerp) from the real
// CEnvironment descriptor pair env.Current[0]/env.Current[1], and are
// resolved from the VFS by level_weather_images::resolve. Cloud geometry is
// read through the existing CEnvironment friendship, never re-derived.
// Generation stays 0: the vk_weather_bridge caller sets it from lighting and
// validates. DX12 worker D (Muse Spark, Meta, T3 Code); Vulkan mirror by
// mistral-large-4-0 (Mistral Vibe, T3 Code).
bool dxEnvironmentRender::BuildWeatherStream(CEnvironment& env, level_weather::Stream& stream, std::string& error)
{
    stream = level_weather::Stream{};

    CEnvDescriptorMixer* desc = env.CurrentEnv;
    if (!desc)
    {
        error = "null_environment";
        return false;
    }
    // The live descriptor pair behind the mixer, in mixer slot order. Both
    // descriptors live unchanged on R4 and Vulkan; no mixer render downcast.
    const CEnvDescriptor* pair[2] = {env.Current[0], env.Current[1]};
    for (const CEnvDescriptor* d : pair)
    {
        if (!d)
        {
            error = "null_descriptor_pair";
            return false;
        }
    }

    // Sky world: same local matrix as RenderSky, without touching its static
    // per-pass history (no draw behavior change).
    Fmatrix mSky;
    mSky.rotateY(desc->sky_rotation);
    mSky.translate_over(Device.vCameraPosition);

    const u32 skyColor = color_rgba(iFloor(desc->sky_color.x * 255.f), iFloor(desc->sky_color.y * 255.f),
        iFloor(desc->sky_color.z * 255.f), iFloor(desc->weight * 255.f));

    Fmatrix wv;
    wv.mul_43(Device.mView, mSky);
    Fmatrix wvp;
    wvp.mul(Device.mProject, wv);

    level_weather::Layer sky{};
    static_assert(sizeof(sky.wvp) == sizeof(Fmatrix), "sky WVP must copy the full row-vector matrix");
    std::memcpy(sky.wvp, &wvp, sizeof(sky.wvp));
    sky.color = skyColor;

    for (u32 i = 0; i < 2; ++i)
    {
        const shared_str& name = pair[i]->sky_texture_name;
        if (!name.c_str() || !*name.c_str())
        {
            error = "sky_texture_name_empty";
            return false;
        }
        auto image = level_weather_images::resolve(name.c_str(), true);
        if (!image)
        {
            error = "sky_image_resolve_failed";
            return false;
        }
        sky.images[i] = std::move(image);
    }

    sky.vertices.resize(12);
    for (u32 v = 0; v < 12; ++v)
    {
        std::memcpy(sky.vertices[v].position, &hbox_verts[v * 2], sizeof(sky.vertices[v].position));
        std::memcpy(sky.vertices[v].direction, &hbox_verts[v * 2 + 1], sizeof(sky.vertices[v].direction));
    }
    sky.indices.assign(hbox_faces, hbox_faces + 20 * 3);

    stream.sky = std::move(sky);
    stream.active = true;
    stream.time = Device.fTimeGlobal;

    // Ambient environment cubes: the small env textures the R4 combine pass
    // binds, resolved here independently of sky by logical name only from the
    // same descriptor pair. Present with or without clouds, hence before the
    // no-clouds return.
    for (u32 i = 0; i < 2; ++i)
    {
        const shared_str& name = pair[i]->sky_texture_env_name;
        if (!name.c_str() || !*name.c_str())
        {
            error = "env_texture_name_empty";
            return false;
        }
        auto image = level_weather_images::resolve(name.c_str(), true);
        if (!image)
        {
            error = "env_image_resolve_failed";
            return false;
        }
        stream.environment[i] = std::move(image);
    }

    // Cloud skip exactly like CEnvironment::RenderClouds.
    if (fis_zero(desc->clouds_color.w, EPS_L))
        return true;

    Fmatrix mCloud;
    mCloud.rotateY(desc->sky_rotation);

    Fmatrix mScale;
    mScale.scale(10, 0.4f, 10);
    mCloud.mulB_43(mScale);

    mCloud.translate_over(Device.vCameraPosition);

    Fvector wd0, wd1;
    Fvector4 wind_dir;
    wd0.setHP(PI_DIV_4, 0);
    wd1.setHP(PI_DIV_4 + PI_DIV_8, 0);
    wind_dir.set(wd0.x, wd0.z, wd1.x, wd1.z).mul(0.5f).add(0.5f).mul(255.f);
    const u32 C0 = color_rgba(iFloor(wind_dir.x), iFloor(wind_dir.y), iFloor(wind_dir.w), iFloor(wind_dir.z));
    const u32 C1 = color_rgba(iFloor(desc->clouds_color.x * 255.f), iFloor(desc->clouds_color.y * 255.f),
        iFloor(desc->clouds_color.z * 255.f), iFloor(desc->clouds_color.w * 255.f));

    Fmatrix cwv;
    cwv.mul_43(Device.mView, mCloud);
    Fmatrix cwvp;
    cwvp.mul(Device.mProject, cwv);

    level_weather::Layer dome{};
    static_assert(sizeof(dome.wvp) == sizeof(Fmatrix), "dome WVP must copy the full row-vector matrix");
    std::memcpy(dome.wvp, &cwvp, sizeof(dome.wvp));
    dome.color = C1;

    for (u32 i = 0; i < 2; ++i)
    {
        const shared_str& name = pair[i]->clouds_texture_name;
        if (!name.c_str() || !*name.c_str())
        {
            error = "cloud_texture_name_empty";
            return false;
        }
        auto image = level_weather_images::resolve(name.c_str(), false);
        if (!image)
        {
            error = "cloud_image_resolve_failed";
            return false;
        }
        dome.images[i] = std::move(image);
    }

    // Friend access: CEnvironment names dxEnvironmentRender a friend, so the
    // live cloud geometry is read directly, never re-derived or re-uploaded.
    dome.vertices.resize(env.CloudsVerts.size());
    for (size_t v = 0; v < env.CloudsVerts.size(); ++v)
    {
        std::memcpy(dome.vertices[v].position, &env.CloudsVerts[v], sizeof(dome.vertices[v].position));
        dome.vertices[v].direction[0] = 0.0f;
        dome.vertices[v].direction[1] = 0.0f;
        dome.vertices[v].direction[2] = 0.0f;
    }
    dome.indices.assign(env.CloudsIndices.begin(), env.CloudsIndices.end());

    stream.dome = std::move(dome);
    stream.clouds = true;
    stream.wind = C0;
    return true;
}