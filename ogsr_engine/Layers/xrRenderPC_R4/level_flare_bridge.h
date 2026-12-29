// Captures R4's sun gradient for the native view. Author: Claude Sonnet 5.6.
// Read-only: the native path returns before R4's RenderFlares, so this repeats
// its gates on the same CLensFlare state.
#pragma once

#include "../../Include/level_flare.h"
#include "../../Include/r5_diag_gate.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "../../xr_3da/Environment.h"
#include "../../xr_3da/xr_efflensflare.h"

#include <DirectXTex.h>

#include <map>
#include <set>
#include <optional>
#include <string>

void fix_texture_name(const char* fn); // dx10Texture.cpp: cuts .tga/.dds/.bmp/.ogm in place

extern float ps_lens_flare_sun_blend; // xrRender_console.cpp

namespace level_flare_bridge
{
namespace detail
{
struct Access : CLensFlare
{
    using CLensFlare::bRender;
    using CLensFlare::fBlend;
    using CLensFlare::fGradientValue;
    using CLensFlare::LightColor;
    using CLensFlare::m_Current;
    using CLensFlare::m_StateBlend;
    using CLensFlare::vecLight;
    using CLensFlare::vecX;
    using CLensFlare::vecY;
};

inline std::shared_ptr<const level_post_pp::NoiseImage> decode(const char* name)
{
    // Weather sections name it like a shader texture list, often with ".tga".
    string_path fixed, path;
    xr_strcpy(fixed, name);
    if (char* comma = strchr(fixed, ','))
        *comma = 0;
    fix_texture_name(fixed);
    if (!FS.exist(path, "$level$", fixed, ".dds") && !FS.exist(path, "$game_saves$", fixed, ".dds") &&
        !FS.exist(path, "$game_textures$", fixed, ".dds"))
    {
        static std::set<std::string> reported;
        if (reported.insert(name).second)
            Msg("! LEVELFLARE texture not found: name=[%s] looked_up=[%s]", name, fixed);
        return {};
    }
    IReader* file = FS.r_open(path);
    if (!file)
        return {};
    DirectX::ScratchImage scratch;
    DirectX::TexMetadata meta{};
    const HRESULT hr = DirectX::LoadFromDDSMemory(reinterpret_cast<const uint8_t*>(file->pointer()),
        file->length(), DirectX::DDS_FLAGS_PERMISSIVE, &meta, scratch);
    FS.r_close(file);
    if (FAILED(hr) || meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || meta.arraySize != 1 ||
        meta.depth != 1 || meta.mipLevels == 0 || meta.mipLevels > 15 ||
        DirectX::IsTypeless(meta.format) || DirectX::IsPlanar(meta.format))
    {
        Msg("! LEVELFLARE texture unusable: [%s] hr=0x%08x", path, static_cast<u32>(hr));
        return {};
    }

    auto image = std::make_shared<level_post_pp::NoiseImage>();
    const bool compressed = DirectX::IsCompressed(meta.format);
    image->width = static_cast<u32>(compressed ? ((meta.width + 3u) & ~size_t(3)) : meta.width);
    image->height = static_cast<u32>(compressed ? ((meta.height + 3u) & ~size_t(3)) : meta.height);
    image->dxgiFormat = static_cast<u32>(meta.format);
    for (size_t mip = 0; mip < meta.mipLevels; ++mip)
    {
        const auto* src = scratch.GetImage(mip, 0, 0);
        if (!src || !src->pixels)
            return {};
        image->mips.push_back({src->rowPitch, {src->pixels, src->pixels + src->slicePitch}});
    }
    return image;
}

inline std::shared_ptr<const level_post_pp::NoiseImage> load(const char* name)
{
    if (!name || !name[0])
        return {};
    return level_flare::sharedCache<level_post_pp::NoiseImage>().get(name, [name] { return decode(name); });
}

// CLensFlare::vecX/vecY/vecLight are only current while R4 would draw.
inline std::optional<level_flare::Quad> sunQuad(Access& owner, float distance, u32 frame)
{
    if (!owner.bRender || !owner.m_Current || !owner.m_Current->m_Flags.is(CLensFlareDescriptor::flSource))
        return {};
    const auto& source = owner.m_Current->m_Source;
    const char* shader = source.shader.c_str();
    const bool opaque = shader && !_stricmp(shader, "effects\\moon");
    if (!opaque && !(shader && !_stricmp(shader, "effects\\sun")))
    {
        static std::set<std::string> reported;
        if (reported.insert(shader ? shader : "none").second)
            Msg("R5OMIT %u sun_disc_shader=%s", frame, shader ? shader : "none");
        return {};
    }
    if (!source.texture.size())
        return {}; // dxFlareRender::CreateShader makes none; R4 draws nothing
    const float light[3] = {owner.vecLight.x, owner.vecLight.y, owner.vecLight.z};
    const float axisX[3] = {owner.vecX.x, owner.vecX.y, owner.vecX.z};
    const float axisY[3] = {owner.vecY.x, owner.vecY.y, owner.vecY.z};
    float color[4] = {1.f, 1.f, 1.f, 1.f};
    if (!source.ignore_color)
    {
        color[0] = owner.LightColor.r;
        color[1] = owner.LightColor.g;
        color[2] = owner.LightColor.b;
        color[3] = owner.LightColor.a;
    }
    color[3] *= owner.m_StateBlend;
    level_flare::Quad quad;
    level_flare::build(quad, light, axisX, axisY, source.fRadius, 1.f, distance, color, 1.f);
    quad.opaque = opaque;
    quad.texture = load(source.texture.c_str()); // missing image: record skips the draw
    return quad;
}
} // namespace detail

// R4's shader lens flare inputs: the binders behind m_actor_position.w,
// m_flare_params, L_sun_color, L_sun_dir_w, eye_position and m_VP. The
// m_hud_params / fakescope gate is applied from the view's bloom gates.
inline std::optional<level_flare::Lens> captureLens(const float viewProjection[16])
{
    if (!ps_r2_ls_flags_ext.test(R2FLAGEXT_LENS_FLARE) || r_lens_flare_mode != new_shader_flare)
        return {};
    const CEnvDescriptor* desc = g_pGamePersistent->Environment().CurrentEnv;
    if (!desc)
        return {};
    level_flare::Lens lens;
    lens.blend = ps_lens_flare_sun_blend;
    lens.sunColor[0] = desc->sun_color.x;
    lens.sunColor[1] = desc->sun_color.y;
    lens.sunColor[2] = desc->sun_color.z;
    const float eye[3] = {Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z};
    const float direction[3] = {desc->sun_dir.x, desc->sun_dir.y, desc->sun_dir.z};
    level_flare::sunUv(lens.sunUv, eye, direction, viewProjection);
    if (!level_flare::lensVisible(lens))
        return {};
    lens.noise = detail::load("fx\\blue_noise");
    return lens;
}

// R4 RenderSky's sun/moon source sprite; empty when R4 draws none.
inline std::optional<level_flare::Quad> captureSun(u32 frame)
{
    auto& env = g_pGamePersistent->Environment();
    if (!env.eff_LensFlare || !env.CurrentEnv)
        return {};
    return detail::sunQuad(*static_cast<detail::Access*>(env.eff_LensFlare),
        env.CurrentEnv->far_plane * 0.75f, frame);
}

// Empty when R4 would not draw the gradient. Every call logs one LEVELFLARE row.
inline std::optional<level_flare::Quad> capture(u32 dev, u32 play, bool pip)
{
    level_flare::sink = [](const char* line) { Msg("%s", line); };
    std::optional<level_flare::Quad> result;
    const char* reason = "no_flare";
    auto& env = g_pGamePersistent->Environment();
    if (CLensFlare* flare = env.eff_LensFlare)
    {
        auto& owner = *static_cast<detail::Access*>(flare);
        if (!owner.bRender || !owner.m_Current)
            reason = "not_rendering";
        else if (!(owner.fBlend >= EPS_L) || !(owner.fGradientValue >= EPS_L))
            reason = "zero_gradient";
        else if (!owner.m_Current->m_Flags.is(CLensFlareDescriptor::flGradient))
            reason = "no_gradient";
        else if (!owner.m_Current->m_Gradient.texture.size())
            reason = "no_texture"; // dxFlareRender::CreateShader makes none; R4 draws nothing
        else
        {
            const auto& gradient = owner.m_Current->m_Gradient;
            level_flare::Quad quad;
            const float light[3] = {owner.vecLight.x, owner.vecLight.y, owner.vecLight.z};
            const float axisX[3] = {owner.vecX.x, owner.vecX.y, owner.vecX.z};
            const float axisY[3] = {owner.vecY.x, owner.vecY.y, owner.vecY.z};
            const float color[4] = {owner.LightColor.r, owner.LightColor.g, owner.LightColor.b, owner.LightColor.a};
            level_flare::build(quad, light, axisX, axisY, gradient.fRadius, owner.fGradientValue,
                env.CurrentEnv->far_plane * 0.75f, color, owner.m_StateBlend);
            quad.texture = detail::load(gradient.texture.c_str());
            // A missing image keeps the quad: the record step skips it and names it.
            reason = quad.texture ? "draw" : "texture_missing";
            result = std::move(quad);
        }
    }
    if (r5_diag_gate::frameLog())
        Msg("LEVELFLARE %u %u %s draws=%u reason=%s", dev, play, pip ? "pip" : "main", result ? 1u : 0u, reason);
    return result;
}
} // namespace level_flare_bridge
