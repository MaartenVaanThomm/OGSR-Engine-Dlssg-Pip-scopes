// N6.3 flat UI collector helpers for native Vulkan. Gemini 4 Hydrogen (Medium), December 2026.
// Resolves recognized R4 UI/font material names to real pixel shader names,
// reads DDS dimensions without loading-API or D3D uploads, and streams menu
// movies via CTheoraSurface + level_ui_images:: helpers.
#pragma once

#include "../xrRender/level_ui_collect.h"
#include "level_ui_images.h"
#include "level_ui_tap.h"
#include "level_interactive.h"
#include "../../Include/vk_sequence_movie.h"
#include "../../Include/vk_ui_seq.h"
#include "../../Include/vk_flat_save.h"
#include "../../xr_3da/xrTheora_Surface.h"

#include <DirectXTex.h>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace vk_flat_collect
{
inline std::string NormalizeMaterialName(LPCSTR name)
{
    std::string result = name ? name : "";
    for (char& ch : result)
    {
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch - 'A' + 'a');
        else if (ch == '/')
            ch = '\\';
    }
    return result;
}

// An unknown material ends a strict run (the caller's batch fails). Interactive play
// skips the batch, so it names each one once.
inline void ReportUnknown(const char* kind, const std::string& shaderName)
{
    if (!level_interactive::enabled())
    {
        Msg("! VKUI error %s name=%s", kind, shaderName.c_str());
        return;
    }
    static std::unordered_map<std::string, bool> named;
    if (named.try_emplace(shaderName).second)
        Msg("! VKUI NOT DRAWN %s name=%s", kind, shaderName.c_str());
}

// Explicit R4 UI material -> pixel shader mapping (cf. CBlender_Screen_SET,
// hud_movie.s, hud_crosshair.s, stub_default.s). Unknown materials fail closed.
inline const char* ResolveUiPs(const std::string& shaderName)
{
    if (shaderName == "hud\\default" || shaderName == "hud\\cursor" ||
        shaderName == "hud\\fog_of_war" || shaderName == "stub_default" ||
        shaderName == "hud\\scope") // r3\hud_scope, its batches rewritten by level_ui_hud_scope
    {
        return "stub_default";
    }
    if (shaderName == "hud\\movie")
        return "yuv2rgb";
    if (shaderName == "hud\\crosshair")
        return "simple_color";

    ReportUnknown("unknown_ui_shader", shaderName);
    return nullptr;
}

// Explicit R4 font material -> pixel shader mapping. Stock font batches use
// "font" (CBlender_Screen_SET -> stub_default -> Role::TintedGlyph), distinct
// from hud\font (hud_font) and hud\font2 (font2). Unknown materials fail closed.
inline const char* ResolveFontPs(const std::string& shaderName)
{
    if (shaderName == "font" || shaderName == "hud\\default" || shaderName == "stub_default")
        return "stub_default";
    if (shaderName == "hud\\font")
        return "hud_font";
    if (shaderName == "hud\\font2")
        return "font2";

    ReportUnknown("unknown_font_shader", shaderName);
    return nullptr;
}

struct TextureExtent
{
    uint32_t width = 0;
    uint32_t height = 0;
    bool valid = false;
};

struct MovieSource
{
    std::unique_ptr<CTheoraSurface> theora;
    uint32_t paddedWidth = 0;
    uint32_t paddedHeight = 0;
    uint32_t frameWidth = 0;
    uint32_t frameHeight = 0;
    bool failed = false;
};

class FlatState
{
public:
    // The texture name to draw now for a UI material texture: the .seq frame R4 would bind at this
    // time when R4 would load the name as a sequence (even if it also has a .dds), else the name. Call once per shader set, so
    // size, image and drawn texture come from one frame. A missing or bad .seq and a missing frame
    // .dds are reported by the caller's .dds lookup.
    std::string FrameName(const std::string& name)
    {
        if (name.empty())
            return name;

        auto [entry, inserted] = sequences.try_emplace(name);
        if (inserted)
            entry->second = LoadSequence(name);
        if (!entry->second)
            return name;
        return entry->second->frames[vk_ui_seq::frameIndex(*entry->second, Device.dwTimeContinual)];
    }

    std::string activeTextureName;
    uint32_t activeTextureWidth = 1;
    uint32_t activeTextureHeight = 1;
    uint32_t submitTextureWidth = 0;
    uint32_t submitTextureHeight = 0;
    bool activeReticle = false;

    void ResetActive()
    {
        activeTextureName.clear();
        activeTextureWidth = 1;
        activeTextureHeight = 1;
        submitTextureWidth = 0;
        submitTextureHeight = 0;
        activeReticle = false;
    }

    void SetActiveReticle()
    {
        activeTextureName.clear();
        activeTextureWidth = 1;
        activeTextureHeight = 1;
        submitTextureWidth = 0;
        submitTextureHeight = 0;
        activeReticle = true;
    }

    void SetActiveTexture(const std::string& name, uint32_t width, uint32_t height)
    {
        activeTextureName = name;
        activeTextureWidth = width ? width : 1;
        activeTextureHeight = height ? height : 1;
        submitTextureWidth = width;
        submitTextureHeight = height;
        activeReticle = false;
    }

    bool ResolveDdsExtent(const std::string& name, uint32_t& outWidth, uint32_t& outHeight)
    {
        outWidth = 0;
        outHeight = 0;
        if (name.empty())
            return false;

        auto [entry, inserted] = ddsExtents.try_emplace(name);
        if (inserted)
        {
            constexpr LPCSTR search[] = {"$level$", "$game_saves$", "$game_textures$"};
            string_path path{};
            bool found = false;
            for (LPCSTR alias : search)
            {
                if (FS.path_exist(alias) && FS.exist(path, alias, name.c_str(), ".dds"))
                {
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                Msg("! VKUI error missing_dds name=%s", name.c_str());
                return false;
            }

            IReader* reader = FS.r_open(path);
            if (!reader)
            {
                Msg("! VKUI error open_dds name=%s", name.c_str());
                return false;
            }

            DirectX::TexMetadata meta{};
            const HRESULT hr = DirectX::GetMetadataFromDDSMemory(
                static_cast<const uint8_t*>(reader->pointer()), reader->length(), DirectX::DDS_FLAGS_PERMISSIVE, meta);
            FS.r_close(reader);
            if (FAILED(hr) || meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || meta.arraySize != 1 ||
                meta.depth != 1 || meta.width == 0 || meta.height == 0 ||
                meta.width > level_ui_images::maxDimension || meta.height > level_ui_images::maxDimension)
            {
                Msg("! VKUI error dds_metadata name=%s hr=0x%08lx", name.c_str(), static_cast<unsigned long>(hr));
                return false;
            }

            entry->second.width = static_cast<uint32_t>(meta.width);
            entry->second.height = static_cast<uint32_t>(meta.height);
            entry->second.valid = true;
        }

        if (!entry->second.valid)
            return false;
        outWidth = entry->second.width;
        outHeight = entry->second.height;
        return true;
    }

    // Stream menu movie frames via genuine CTheoraSurface Update/DecompressFrame
    // and level_ui_images::{stageMovieFrame, noteMovieFrame}. Uses original
    // Device.dwTimeContinual by default to match dx10SH_Texture.cpp; if
    // cross-run deterministic movie frame hashing is required, both R4 and
    // Vulkan must share an integer-anchored first-frame clock.
    bool PrepareMovie(const std::string& name, uint32_t& outWidth, uint32_t& outHeight)
    {
        outWidth = 0;
        outHeight = 0;
        vk_sequence_movie::shared<CTheoraSurface>.prepared = nullptr;
        if (name.empty())
            return false;

        auto [entry, inserted] = movies.try_emplace(name);
        MovieSource& movie = entry->second;
        if (!inserted && movie.theora && vk_sequence_movie::shared<CTheoraSurface>.takeReleased(movie.theora.get()))
        {
            movie = MovieSource{};
            inserted = true;
        }
        if (inserted)
        {
            string_path fn{};
            if (!FS.exist(fn, fsgame::game_textures, name.c_str(), ".ogm"))
            {
                Msg("! VKUI error missing_ogm name=%s", name.c_str());
                movie.failed = true;
                return false;
            }

            auto surface = std::make_unique<CTheoraSurface>();
            if (!surface->Load(fn))
            {
                Msg("! VKUI error load_ogm name=%s", name.c_str());
                movie.failed = true;
                return false;
            }

            const u32 pw = surface->Width(false);
            const u32 ph = surface->Height(false);
            const u32 fw = surface->Width(true);
            const u32 fh = surface->Height(true);
            if (fw == 0 || fh == 0 || pw < fw || ph < fh ||
                pw > level_ui_images::maxDimension || ph > level_ui_images::maxDimension)
            {
                Msg("! VKUI error movie_extent name=%s pw=%u ph=%u fw=%u fh=%u", name.c_str(), pw, ph, fw, fh);
                movie.failed = true;
                return false;
            }

            surface->Play(TRUE, Device.dwTimeContinual);
            movie.theora = std::move(surface);
            movie.paddedWidth = pw;
            movie.paddedHeight = ph;
            movie.frameWidth = fw;
            movie.frameHeight = fh;
        }

        if (movie.failed || !movie.theora)
            return false;

        vk_sequence_movie::shared<CTheoraSurface>.prepared = movie.theora.get();
        if (movie.theora->Update(vk_sequence_movie::shared<CTheoraSurface>.clock(movie.theora.get(), Device.dwTimeContinual)))
        {
            std::vector<uint8_t> vuya;
            if (!level_ui_images::stageMovieFrame(movie.paddedWidth, movie.paddedHeight, movie.frameWidth,
                    movie.frameHeight,
                    [&movie](u32* dst, u32 pad, int& pos) { movie.theora->DecompressFrame(dst, pad, pos); }, vuya) ||
                !level_ui_images::noteMovieFrame(name, movie.paddedWidth, movie.paddedHeight, vuya))
            {
                Msg("! VKUI error movie_stage name=%s", name.c_str());
                level_ui_tap::fail("movie_stage");
                movie.failed = true;
                return false;
            }
        }

        outWidth = movie.paddedWidth;
        outHeight = movie.paddedHeight;
        return true;
    }

    void InvalidateSave(const std::string& name)
    {
        ddsExtents.erase(name);
        auto& images = level_ui_images::state();
        vk_flat_save::forgetPreview(images.cache, images.bytes, name);
    }

    void Clear()
    {
        ResetActive();
        sequences.clear();
        ddsExtents.clear();
        movies.clear();
        vk_sequence_movie::shared<CTheoraSurface>.clear(); // the surfaces are gone
        level_ui_collect::clear_ui_shader();
        level_ui_collect::set_clip(false, 0, 0, 0, 0);
        level_ui_images::clear();
    }

private:
    static std::optional<vk_ui_seq::Sequence> LoadSequence(const std::string& name)
    {
        string_path path{};
        const auto exists = [&](const char* extension) { return !!FS.exist(path, "$game_textures$", name.c_str(), extension); };
        if (!vk_ui_seq::usesSequence(exists))
            return std::nullopt;

        IReader* reader = FS.r_open(path);
        if (!reader)
        {
            Msg("! VKUI error open_seq name=%s", name.c_str());
            return std::nullopt;
        }
        vk_ui_seq::Sequence sequence;
        const bool parsed = vk_ui_seq::parse(
            {static_cast<const char*>(reader->pointer()), static_cast<size_t>(reader->length())}, sequence);
        FS.r_close(reader);
        if (!parsed)
        {
            Msg("! VKUI error bad_seq name=%s", name.c_str());
            return std::nullopt;
        }
        for (std::string& frame : sequence.frames)
        {
            frame = NormalizeMaterialName(frame.c_str());
            const size_t dot = frame.find_last_of('.');
            if (dot != std::string::npos)
            {
                const auto extension = frame.substr(dot);
                if (extension == ".dds" || extension == ".tga" || extension == ".bmp")
                    frame.resize(dot);
            }
        }
        return sequence;
    }

    std::unordered_map<std::string, std::optional<vk_ui_seq::Sequence>> sequences;
    std::unordered_map<std::string, TextureExtent> ddsExtents;
    std::unordered_map<std::string, MovieSource> movies;
};
} // namespace vk_flat_collect
