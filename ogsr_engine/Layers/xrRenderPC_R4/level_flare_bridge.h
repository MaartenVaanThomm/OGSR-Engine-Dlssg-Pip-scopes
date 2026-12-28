// Captures R4's sun gradient for the native view. Author: Claude Sonnet 5.6.
// Read-only: the native path returns before R4's RenderFlares, so this repeats
// its gates on the same CLensFlare state.
#pragma once

#include "../../Include/vk_frame_log.h"
#include "../../Include/level_backend.h"
#include "../../Include/level_flare.h"
#include "../../Include/level_image_cache.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "../../xr_3da/Environment.h"
#include "../../xr_3da/xr_efflensflare.h"

#include <DirectXTex.h>

#include <map>
#include <optional>
#include <string>

void fix_texture_name(const char* fn); // dx10Texture.cpp: cuts .tga/.dds/.bmp/.ogm in place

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
{    // Weather sections name it like a shader texture list, often with ".tga".
    string_path fixed, path;
    xr_strcpy(fixed, name);
    if (char* comma = strchr(fixed, ','))
        *comma = 0;
    fix_texture_name(fixed);
    if (!FS.exist(path, "$level$", fixed, ".dds") && !FS.exist(path, "$game_saves$", fixed, ".dds") &&
        !FS.exist(path, "$game_textures$", fixed, ".dds"))
    {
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

inline level_image_cache::Lookups<level_post_pp::NoiseImage>& lookups()
{
    static level_image_cache::Lookups<level_post_pp::NoiseImage> cache;
    return cache;
}

inline std::shared_ptr<const level_post_pp::NoiseImage> load(const char* name)
{
    if (!name || !name[0])
        return {};
    // The Vulkan route remembers a failure until the level changes; others retry as before.
    return lookups().get(name, level_backend::collecting(), [name] { return decode(name); });
}
} // namespace detail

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
            // A missing image still counts as required: the record step fails closed.
            reason = quad.texture ? "draw" : "texture_missing";
            result = std::move(quad);
        }
    }
    if (vk_frame_log::on())
        Msg("LEVELFLARE %u %u %s draws=%u reason=%s", dev, play, pip ? "pip" : "main", result ? 1u : 0u, reason);
    return result;
}

// R4's sun disc: dxEnvironmentRender::RenderSky draws it with bSun only, so the
// gates are bRender, m_Current, flSource and a texture; neither fBlend nor the
// gradient value matters. Every call logs one LEVELSUNDISC row.
inline std::optional<level_flare::Quad> captureSunDisc(u32 dev, u32 play, bool pip)
{
    std::optional<level_flare::Quad> result;
    const char* reason = "no_flare";
    auto& env = g_pGamePersistent->Environment();
    if (CLensFlare* flare = env.eff_LensFlare)
    {
        auto& owner = *static_cast<detail::Access*>(flare);
        if (!owner.bRender || !owner.m_Current)
            reason = "not_rendering";
        else if (!owner.m_Current->m_Flags.is(CLensFlareDescriptor::flSource))
            reason = "no_source";
        else if (!owner.m_Current->m_Source.texture.size())
            reason = "no_texture";
        else
        {
            const auto& source = owner.m_Current->m_Source;
            level_flare::Quad quad;
            const float light[3] = {owner.vecLight.x, owner.vecLight.y, owner.vecLight.z};
            const float axisX[3] = {owner.vecX.x, owner.vecX.y, owner.vecX.z};
            const float axisY[3] = {owner.vecY.x, owner.vecY.y, owner.vecY.z};
            const float color[4] = {owner.LightColor.r, owner.LightColor.g, owner.LightColor.b, owner.LightColor.a};
            level_flare::buildSource(quad, light, axisX, axisY, source.fRadius, env.CurrentEnv->far_plane * 0.75f,
                color, source.ignore_color != FALSE, owner.m_StateBlend);
            quad.texture = detail::load(source.texture.c_str());
            reason = quad.texture ? "draw" : "texture_missing";
            result = std::move(quad);
        }
    }
    if (vk_frame_log::on())
        Msg("LEVELSUNDISC %u %u %s draws=%u reason=%s", dev, play, pip ? "pip" : "main", result ? 1u : 0u, reason);
    return result;
}
} // namespace level_flare_bridge
