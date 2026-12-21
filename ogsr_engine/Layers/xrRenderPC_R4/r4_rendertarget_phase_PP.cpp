#include "stdafx.h"

#include "r4_rendertarget.h"
#include "r4_twin.h"
#include "r4_attachment_dump.h"

#include <algorithm>
#include <DirectXTex.h>

extern bool r4_pp_trace_enabled();

namespace
{
std::shared_ptr<const level_post_pp::NoiseImage> loadPostPpNoise()
{
    const char* name = level_post_pp::noiseName;
    string_path path{};
    if (!FS.exist(path, "$level$", name, ".dds") &&
        !FS.exist(path, "$game_saves$", name, ".dds") &&
        !FS.exist(path, "$game_textures$", name, ".dds"))
        return {};

    IReader* file = FS.r_open(path);
    if (!file)
        return {};
    DirectX::ScratchImage scratch;
    DirectX::TexMetadata meta{};
    const HRESULT hr = DirectX::LoadFromDDSMemory(reinterpret_cast<const uint8_t*>(file->pointer()),
        file->length(), DirectX::DDS_FLAGS_PERMISSIVE, &meta, scratch);
    FS.r_close(file);
    if (FAILED(hr) || meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D ||
        meta.arraySize != 1 || meta.depth != 1 || meta.mipLevels == 0 ||
        meta.mipLevels > 15 || DirectX::IsTypeless(meta.format) || DirectX::IsPlanar(meta.format))
        return {};

    auto image = std::make_shared<level_post_pp::NoiseImage>();
    // Match CRender::texture_load's allocated size for block-compressed DDS.
    const bool compressed = DirectX::IsCompressed(meta.format);
    image->width = static_cast<u32>(compressed ? ((meta.width + 3u) & ~size_t(3)) : meta.width);
    image->height = static_cast<u32>(compressed ? ((meta.height + 3u) & ~size_t(3)) : meta.height);
    image->dxgiFormat = static_cast<u32>(meta.format);
    image->mips.reserve(meta.mipLevels);
    for (size_t mip = 0; mip < meta.mipLevels; ++mip)
    {
        const auto* src = scratch.GetImage(mip, 0, 0);
        if (!src || !src->pixels)
            return {};
        image->mips.push_back({src->rowPitch, {src->pixels, src->pixels + src->slicePitch}});
    }
    return image;
}
}

level_post_pp::UvRect CRenderTarget::advancePostPpNoise(u32 textureWidth, u32 textureHeight)
{
    const u32 tw = iCeil(float(textureWidth) * param_noise_scale + EPS_S);
    const u32 th = iCeil(float(textureHeight) * param_noise_scale + EPS_S);
    VERIFY(tw && th, "Noise scale can't be zero in any way");

    // Both renderers call this at the single main-view PP site. The clock
    // uses the same two global RNG draws only when it rolls over.
    im_noise_time -= Device.fTimeDelta;
    if (im_noise_time < 0)
    {
        im_noise_shift_w = ::Random.randI(tw ? tw : 1);
        im_noise_shift_h = ::Random.randI(th ? th : 1);
        const float fps_time = 1 / param_noise_fps;
        while (im_noise_time < 0)
            im_noise_time += fps_time;
    }
    return level_post_pp::noiseUvs(Device.dwWidth, Device.dwHeight,
        tw, th, im_noise_shift_w, im_noise_shift_h);
}

level_post_pp::Settings CRenderTarget::postPpSettings(u32 sceneWidth, u32 sceneHeight)
{
    if (sceneHeight != Device.dwHeight)
        param_blur = 1.f;

    level_post_pp::Settings settings{};
    settings.color = level_post_pp::packedColor(param_color_base, param_noise);
    settings.grayColor = level_post_pp::packedColor(param_color_gray, param_gray);
    settings.brightness = {param_color_add.x, param_color_add.y, param_color_add.z};
    settings.scene = level_post_pp::sceneUvs(static_cast<float>(sceneWidth),
        static_cast<float>(sceneHeight), param_blur, param_duality_h, param_duality_v);
    settings.duality = {param_duality_h, param_duality_v};
    settings.blur = param_blur;
    settings.grayAmount = param_gray;
    settings.noiseAmount = param_noise;
    settings.noiseScale = param_noise_scale;
    settings.noiseFps = param_noise_fps;
    settings.cmapInfluence = param_color_map_influence;
    settings.cmapInterpolate = param_color_map_interpolate;
    settings.cmap = u_need_CM();
    return settings;
}

level_post_pp::Settings CRenderTarget::capturePostPp()
{
    auto settings = postPpSettings(Device.dwWidth, Device.dwHeight);
    if (!postPpNoiseLoaded_)
    {
        postPpNoise_ = loadPostPpNoise();
        postPpNoiseLoaded_ = true;
    }

    settings.noiseImage = postPpNoise_;
    if (postPpNoise_)
    {
        settings.noise = advancePostPpNoise(postPpNoise_->width, postPpNoise_->height);
        // Same main sampler bias as CRender::OnFrame, including its clamp.
        float bias = ps_r__tf_Mipbias;
        if (GetRenderWidth() < GetDisplayWidth())
            bias += std::log2(static_cast<float>(GetRenderWidth()) / static_cast<float>(GetDisplayWidth()));
        settings.noiseMipBias = std::clamp(bias, -3.f, 3.f);
    }
    return settings;
}

bool CRenderTarget::u_need_CM() const { return (param_color_map_influence > 0.001f); }

struct TL_2c3uv
{
    Fvector4 p;
    u32 color0;
    u32 color1;
    Fvector2 uv[3];
    IC void set(float x, float y, u32 c0, u32 c1, float u0, float v0, float u1, float v1, float u2, float v2)
    {
        p.set(x, y, EPS_S, 1.f);
        color0 = c0;
        color1 = c1;
        uv[0].set(u0, v0);
        uv[1].set(u1, v1);
        uv[2].set(u2, v2);
    }
};

void CRenderTarget::phase_pp(CBackend& cmd_list)
{
    // combination/postprocess
    u_setrt(cmd_list, Device.dwWidth, Device.dwHeight, get_base_rt(), nullptr, nullptr, nullptr);
    RImplementation.rmNormal(cmd_list);

    const auto settings = postPpSettings(get_width(RCache), get_height(RCache));
    const bool bCMap = settings.cmap;
    cmd_list.set_Element(s_postprocess->E[bCMap ? 4 : 0]);

    const u32 p_color = settings.color;
    const u32 p_gray = settings.grayColor;
    const auto& p_brightness = settings.brightness;
    const auto& [r0x, r0y, r1x, r1y] = settings.scene.right;
    const auto& [l0x, l0y, l1x, l1y] = settings.scene.left;
    CTexture* texture = cmd_list.get_ActiveTexture(2);
    VERIFY(texture, "Texture #3 in noise shader should be set up");
    const auto [n0x, n0y, n1x, n1y] = advancePostPpNoise(texture->get_Width(), texture->get_Height());

    u32 Offset;
    const float _w = float(Device.dwWidth);
    const float _h = float(Device.dwHeight);

    if (r4dump::selected() && r4_pp_trace_enabled() && !RImplementation.IsRenderingPipScope())
    {
        Msg("R4_PP_TRACE frame=%u color=0x%08x gray_color=0x%08x brightness=%.9g,%.9g,%.9g "
            "gray=%.9g gray_alpha=%d noise=%.9g noise_alpha=%d cmap_element=%d cmap_influence=%.9g cmap_interpolate=%.9g "
            "duality=%.9g,%.9g blur=%.9g right_uv=%.9g,%.9g,%.9g,%.9g left_uv=%.9g,%.9g,%.9g,%.9g noise_uv=%.9g,%.9g,%.9g,%.9g",
            Device.dwFrame, p_color, p_gray, p_brightness[0], p_brightness[1], p_brightness[2],
            param_gray, int(color_get_A(p_gray)), param_noise, int(color_get_A(p_color)),
            bCMap ? 4 : 0, param_color_map_influence, param_color_map_interpolate,
            param_duality_h, param_duality_v, param_blur, r0x, r0y, r1x, r1y,
            l0x, l0y, l1x, l1y, n0x, n0y, n1x, n1y);
    }

    // Fill vertex buffer
    float du = 0, dv = 0;
    TL_2c3uv* pv = (TL_2c3uv*)RImplementation.Vertex.Lock(4, g_postprocess.stride(), Offset);
    pv->set(du + 0, dv + float(_h), p_color, p_gray, r0x, r1y, l0x, l1y, n0x, n1y);
    pv++;
    pv->set(du + 0, dv + 0, p_color, p_gray, r0x, r0y, l0x, l0y, n0x, n0y);
    pv++;
    pv->set(du + float(_w), dv + float(_h), p_color, p_gray, r1x, r1y, l1x, l1y, n1x, n1y);
    pv++;
    pv->set(du + float(_w), dv + 0, p_color, p_gray, r1x, r0y, l1x, l0y, n1x, n0y);
    pv++;
    RImplementation.Vertex.Unlock(4, g_postprocess.stride());

    // Actual rendering
    cmd_list.set_c("c_brightness", p_brightness[0], p_brightness[1], p_brightness[2], 0);
    cmd_list.set_c("c_colormap", param_color_map_influence, param_color_map_interpolate, 0, 0);
    cmd_list.set_Geometry(g_postprocess);
    r4final::begin(cmd_list, get_base_rt(), Device.dwFrame);
    cmd_list.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}
