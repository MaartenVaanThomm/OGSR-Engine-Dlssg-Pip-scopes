#pragma once

#include "../../Include/xrRender/EnvironmentRender.h"
#include "../../Include/level_weather.h"

#include <string>

class CEnvironment;

class dxEnvDescriptorRender : public IEnvDescriptorRender
{
    friend class dxEnvDescriptorMixerRender;

public:
    virtual void OnDeviceCreate(CEnvDescriptor& owner);
    virtual void OnDeviceDestroy();

    virtual void OnPrepare(CEnvDescriptor& owner);
    virtual void OnUnload(CEnvDescriptor& owner);

    virtual void Copy(IEnvDescriptorRender& _in);

private:
    ref_texture sky_texture;
    ref_texture sky_texture_env;
    ref_texture clouds_texture;

    bool b_textures_loaded{};
};

class dxEnvDescriptorMixerRender : public IEnvDescriptorMixerRender
{
public:
    virtual void Copy(IEnvDescriptorMixerRender& _in);

    virtual void Destroy();
    virtual void Clear();
    virtual void lerp(IEnvDescriptorRender* inA, IEnvDescriptorRender* inB);
    // private:
public:
    STextureList sky_r_textures;
    STextureList sky_r_textures_env;
    STextureList clouds_r_textures;
};

class dxEnvironmentRender : public IEnvironmentRender
{
public:
    dxEnvironmentRender();
    virtual void Copy(IEnvironmentRender& _in);

    // N7 M1 isolated weather collector (Vulkan mirror of the DX12 N7 M1
    // slice 1 (D) BuildWeatherStream, source pin dx12-research fcef15e26).
    // R4-only CPU packet builder for the portable weather stream: fills
    // active/time/wind/sky/dome from the live engine state. The Vulkan build
    // never downcasts the LoadingMixer stub: sky, environment (small cubes)
    // and cloud names come in mixer slot order (A then B) from the actual
    // CEnvironment descriptor pair env.Current[0]/env.Current[1], which lives
    // unchanged on both R4 and Vulkan. Cloud geometry is read through the
    // existing CEnvironment friendship. No D3D objects, no GPU calls, no
    // boot/legacy/R4 draws. Generation stays 0; the vk_weather_bridge caller
    // sets it from lighting and validates. Returns false with a token in
    // error on any invalid input; logs nothing.
    // DX12 worker D (Muse Spark, Meta, T3 Code); Vulkan mirror by
    // mistral-large-4-0 (Mistral Vibe, T3 Code).
    static bool BuildWeatherStream(CEnvironment& env, level_weather::Stream& stream, std::string& error);

    virtual void OnFrame(CEnvironment& env);
    virtual void RenderSky(CBackend& cmd_list, CEnvironment& env);
    virtual void RenderClouds(CBackend& cmd_list, CEnvironment& env);
    virtual void OnDeviceCreate();
    virtual void OnDeviceDestroy();

private:
    ref_shader skybox_sh;
    ref_geom skybox_geom;

    ref_shader clouds_sh;
    ref_geom clouds_geom;

    ref_texture tsky0, tsky1;
};
