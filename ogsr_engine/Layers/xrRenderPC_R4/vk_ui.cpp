// Native Vulkan loading UI. GPT-6.2 Sol (Codex), December 2026.
// N5.2 per-cycle UI texture cache retirement by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 gated flat UI collector path by Gemini 4 Hydrogen (Medium), December 2026.
// DDS path search adapted from GLM-5.3-flash's DX12 CPU loader (5076f741b).
// Glyph placement and batching adapted from the engine's dxFontRender.
#include "stdafx.h"
#include "vk_ui.h"
#include "vk_ui_dds.h"
#include "vk_flat_collect.h"
#include "vk_flat_bridge.h"

#include "../../Include/vk_game_api.h"
#include "../../Include/xrRender/FontRender.h"
#include "../../Include/xrRender/UIRender.h"
#include "../../Include/xrRender/UIShader.h"
#include "../../xr_3da/GameFont.h"

#include <cstring>
#include <optional>
#include <unordered_map>
#include <unordered_set>

extern ENGINE_API Fvector2 g_current_font_scale;

namespace
{
struct UiTexture
{
    vk_game::Texture handle = 0;
    uint32_t width = 1;
    uint32_t height = 1;
    bool textured = false;
};

struct UiStats
{
    uint64_t texturedBatches = 0;
    uint64_t texturedTriangles = 0;
    uint64_t fontBatches = 0;
    uint64_t fontTriangles = 0;
    uint64_t scissoredBatches = 0;
    uint64_t drawFailures = 0;
};

UiStats stats;
std::unordered_map<std::string, UiTexture> textures;
// Only slots that actually had an old DDS. A dialog can keep its shader
// across save and reset. Vanilla selects ui_noise for a missing slot image.
std::unordered_set<std::string> retiredSavePictures;
vk_flat_collect::FlatState flat;

std::string NormalizeName(LPCSTR name)
{
    std::string result = name ? name : "";
    for (char& ch : result)
    {
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch - 'A' + 'a');
        else if (ch == '/')
            ch = '\\';
    }
    const size_t dot = result.find_last_of('.');
    if (dot != std::string::npos)
    {
        const auto extension = result.substr(dot);
        if (extension == ".dds" || extension == ".tga" || extension == ".bmp")
            result.resize(dot);
    }
    if (result == "$null")
        result.clear();
    return result;
}

bool FindDds(string_path& path, const char* name)
{
    constexpr LPCSTR search[] = {"$level$", "$game_saves$", "$game_textures$"};
    for (auto alias : search)
    {
        if (FS.path_exist(alias) && FS.exist(path, alias, name, ".dds"))
            return true;
    }
    return false;
}

UiTexture LoadTexture(const std::string& name, vk_ui::ImageUse use)
{
    if (name.empty())
    {
        constexpr uint8_t white[] = {255, 255, 255, 255};
        return {vk_game::api->texture(white, 1, 1)};
    }

    string_path path{};
    if (!FindDds(path, name.c_str()))
    {
        Msg("VKUI error missing_dds name=%s", name.c_str());
        return {};
    }
    IReader* reader = FS.r_open(path);
    if (!reader)
    {
        Msg("VKUI error open_dds name=%s", name.c_str());
        return {};
    }

    vk_ui::Image image;
    const HRESULT status = vk_ui::DecodeDds(static_cast<const uint8_t*>(reader->pointer()), reader->length(), use, image);
    FS.r_close(reader);
    if (FAILED(status))
    {
        Msg("VKUI error decode_dds name=%s hr=0x%08lx", name.c_str(), static_cast<unsigned long>(status));
        return {};
    }

    const auto handle = vk_game::api->texture(image.rgba.data(), image.width, image.height);
    if (handle)
        Msg("VKUI texture name=%s width=%u height=%u use=%s", name.c_str(), image.width, image.height,
            use == vk_ui::ImageUse::color ? "ui" : "font");
    return {handle, image.width, image.height, true};
}

UiTexture GetTexture(const std::string& name, vk_ui::ImageUse use)
{
    if (!vk_game::api)
        return {};
    // The font coverage conversion can differ from the color texture for the same DDS.
    const std::string key = std::to_string(static_cast<unsigned>(use)) + ':' + name;
    auto [entry, inserted] = textures.try_emplace(key);
    if (inserted)
    {
        entry->second = LoadTexture(name, use);
        if (!entry->second.handle)
        {
            Msg("VKUI error texture_unavailable name=%s", name.c_str());
            vk_game::failed = true;
        }
    }
    return entry->second;
}

uint32_t ToRgba(u32 argb)
{
    return (argb & 0xff00ff00u) | ((argb & 0x00ff0000u) >> 16) | ((argb & 0x000000ffu) << 16);
}

void Submit(UiTexture texture, const vk_game::Vertex* vertices, uint32_t count, const vk_game::Rect* clip, bool font = false)
{
    if (!texture.handle || !count || !vk_game::api)
        return;

    if (!vk_game::api->draw(texture.handle, vertices, count, clip))
    {
        ++stats.drawFailures;
        if (!vk_game::failed)
            Msg("VKUI error draw triangles=%u", count / 3);
        vk_game::failed = true;
        return;
    }
    if (font)
    {
        ++stats.fontBatches;
        stats.fontTriangles += count / 3;
    }
    else if (texture.textured)
    {
        ++stats.texturedBatches;
        stats.texturedTriangles += count / 3;
    }
    if (clip)
        ++stats.scissoredBatches;
}

class VkShader final : public IUIShader
{
public:
    void Copy(IUIShader& other) override { *this = static_cast<const VkShader&>(other); }
    void create(LPCSTR shader, LPCSTR texture, bool) override
    {
        initialized = shader && *shader;
        shaderName = vk_flat_collect::NormalizeMaterialName(shader);
        textureName = NormalizeName(texture);
    }
    bool inited() override { return initialized; }

    std::string shaderName;
    std::string textureName;
    bool initialized = false;
};

class VkUi final : public IUIRender
{
public:
    void CreateUIGeom() override { DestroyUIGeom(); }
    void DestroyUIGeom() override
    {
        currentTexture = {};
        scissor.reset();
        vertices.clear();
        triangles.clear();
        primitive = ptNone;
        points = pttNone;
        maxVertices = 0;
        pushedVertices = 0;
        collectingBatch = false;
        flat.ResetActive();
        level_ui_collect::clear_ui_shader();
        level_ui_collect::set_clip(false, 0, 0, 0, 0);
    }

    void SetShader(IUIShader& shader) override
    {
        auto& uiShader = static_cast<VkShader&>(shader);
        static const std::string noPicture = "ui\\ui_noise";
        const auto& textureName = !retiredSavePictures.empty() && retiredSavePictures.find(uiShader.textureName) != retiredSavePictures.end()
            ? noPicture : uiShader.textureName;
        vk_sequence_movie::shared<CTheoraSurface>.prepared = nullptr;
        if (!level_ui_tap::collecting())
        {
            level_ui_collect::clear_ui_shader();
            flat.ResetActive();
            currentTexture = uiShader.inited() ? GetTexture(flat.FrameName(textureName), vk_ui::ImageUse::color) : UiTexture{};
            return;
        }

        if (!uiShader.inited())
        {
            level_ui_collect::clear_ui_shader();
            flat.ResetActive();
            return;
        }

        const char* ps = vk_flat_collect::ResolveUiPs(uiShader.shaderName);
        level_ui_collect::observe_ui_shader(ps);
        if (ps && uiShader.shaderName == "hud\\scope")
            level_ui_collect::hud_scope_ui_shader(&Device.fASPECT);
        if (!ps)
        {
            if (level_interactive::enabled())
                level_ui_collect::omit_ui_shader();
            flat.ResetActive();
            return;
        }

        if (std::strcmp(ps, "simple_color") == 0)
        {
            flat.SetActiveReticle();
        }
        else if (std::strcmp(ps, "yuv2rgb") == 0)
        {
            uint32_t width = 0;
            uint32_t height = 0;
            flat.PrepareMovie(uiShader.textureName, width, height);
            flat.SetActiveTexture(uiShader.textureName, width, height);
        }
        else
        {
            uint32_t width = 0;
            uint32_t height = 0;
            const std::string image = flat.FrameName(textureName);
            flat.ResolveDdsExtent(image, width, height);
            flat.SetActiveTexture(image, width, height);
        }
    }

    void SetAlphaRef(int ref) override
    {
        if (level_ui_tap::collecting())
            return;
        if (ref > 0 && !reportedAlpha)
        {
            Msg("! VKUI unsupported alpha_ref");
            reportedAlpha = true;
        }
    }

    void SetScissor(Irect* rect) override
    {
        if (rect)
        {
            scissor = vk_game::Rect{rect->x1, rect->y1, rect->x2, rect->y2};
            level_ui_collect::set_clip(true, rect->x1, rect->y1, rect->x2, rect->y2);
        }
        else
        {
            scissor.reset();
            level_ui_collect::set_clip(false, 0, 0, 0, 0);
        }
    }

    const vk_game::Rect* Clip() const { return scissor ? &*scissor : nullptr; }

    void GetActiveTextureResolution(Fvector2& res) override
    {
        if (level_ui_tap::collecting())
        {
            res.set(static_cast<float>(flat.activeTextureWidth), static_cast<float>(flat.activeTextureHeight));
            return;
        }
        res.set(static_cast<float>(currentTexture.width), static_cast<float>(currentTexture.height));
    }

    void StartPrimitive(u32 max, ePrimitiveType type, ePointType pointType) override
    {
        VERIFY(primitive == ptNone);
        primitive = type;
        points = pointType;
        maxVertices = max;
        pushedVertices = 0;
        collectingBatch = level_ui_tap::collecting();
        if (collectingBatch)
        {
            level_ui_collect::Topology topology = level_ui_collect::Topology::None;
            if (primitive == ptTriList)
                topology = level_ui_collect::Topology::TriangleList;
            else if (primitive == ptLineList)
                topology = level_ui_collect::Topology::LineList;
            level_ui_collect::begin_ui(topology, points == pttTL);
            return;
        }

        vertices.clear();
        if (points == pttTL && (primitive == ptTriList || primitive == ptTriStrip))
            vertices.reserve(max);
    }

    void PushPoint(float x, float y, float, u32 color, float u, float v) override
    {
        if (collectingBatch)
        {
            if (points != pttTL)
                return;
            VERIFY(pushedVertices < maxVertices);
            if (pushedVertices < maxVertices)
            {
                ++pushedVertices;
                level_ui_collect::push_ui_vertex(x, y, color, u, v);
            }
            return;
        }

        if (points != pttTL || (primitive != ptTriList && primitive != ptTriStrip))
            return;

        VERIFY(vertices.size() < maxVertices);
        if (vertices.size() < maxVertices)
        {
            // Game UI points include the half-pixel subtraction undone by stub_notransform_t.
            vertices.push_back({x + 0.5f, y + 0.5f, u, v, ToRgba(color)});
        }
    }

    void FlushPrimitive() override
    {
        if (collectingBatch)
        {
            u32 primCount = 0;
            if (primitive == ptTriList)
                primCount = pushedVertices / 3;
            else if (primitive == ptLineList)
                primCount = pushedVertices / 2;

            if (level_ui_collect::ui_active())
            {
                const u32 drawn = (primitive == ptTriList) ? primCount * 3 : primCount * 2;
                level_ui_collect::submit_ui(Device.dwWidth, Device.dwHeight, drawn,
                    flat.activeReticle ? nullptr : flat.activeTextureName.c_str(),
                    flat.activeReticle ? 0u : flat.submitTextureWidth,
                    flat.activeReticle ? 0u : flat.submitTextureHeight);
            }

            collectingBatch = false;
            primitive = ptNone;
            points = pttNone;
            return;
        }

        if (points == pttTL && primitive == ptTriList)
        {
            const size_t count = vertices.size() / 3 * 3;
            Submit(currentTexture, vertices.data(), static_cast<uint32_t>(count), Clip());
        }
        else if (points == pttTL && primitive == ptTriStrip)
        {
            triangles.clear();
            for (size_t i = 2; i < vertices.size(); ++i)
            {
                const size_t swap = i & 1;
                triangles.push_back(vertices[i - 2 + swap]);
                triangles.push_back(vertices[i - 1 - swap]);
                triangles.push_back(vertices[i]);
            }
            Submit(currentTexture, triangles.data(), static_cast<uint32_t>(triangles.size()), Clip());
        }
        else if (primitive != ptNone && !reportedPrimitive)
        {
            Msg("! VKUI unsupported primitive=%d points=%d", int(primitive), int(points));
            reportedPrimitive = true;
        }

        primitive = ptNone;
        points = pttNone;
    }

    LPCSTR UpdateShaderName(LPCSTR tex_name, LPCSTR shader) override
    {
        if (vk_flat::enabled() && tex_name && *tex_name)
        {
            string_path buff{};
            if (FS.exist(buff, fsgame::game_textures, tex_name, ".ogm"))
                return "hud\\movie";
        }
        return shader;
    }
    void CacheSetXformWorld(const Fmatrix&) override {}
    void CacheSetCullMode(CullMode) override {}

private:
    UiTexture currentTexture;
    std::optional<vk_game::Rect> scissor;
    std::vector<vk_game::Vertex> vertices;
    std::vector<vk_game::Vertex> triangles;
    ePrimitiveType primitive = ptNone;
    ePointType points = pttNone;
    u32 maxVertices = 0;
    u32 pushedVertices = 0;
    bool collectingBatch = false;
    bool reportedAlpha = false;
    bool reportedPrimitive = false;
};

VkUi ui;
} // namespace

class VkFontRender final : public IFontRender
{
public:
    void Initialize(LPCSTR shader, LPCSTR texture) override
    {
        shaderName = vk_flat_collect::NormalizeMaterialName(shader);
        textureName = NormalizeName(texture);
        use = shader && !_stricmp(shader, "hud\\font2") ? vk_ui::ImageUse::inverseAlphaFont : vk_ui::ImageUse::font;
    }

    void OnRender(CGameFont& owner) override
    {
        if (owner.strings.empty())
            return;

        if (level_ui_tap::collecting())
        {
            CollectFont(owner);
            return;
        }

        const auto texture = GetTexture(textureName, use);
        if (!texture.handle)
            return;

        if (!(owner.uFlags & CGameFont::fsValid))
        {
            owner.vTS.set(static_cast<int>(texture.width), static_cast<int>(texture.height));
            owner.fTCHeight = owner.fHeight / static_cast<float>(owner.vTS.y);
            owner.uFlags |= CGameFont::fsValid;
        }

        for (size_t first = 0; first < owner.strings.size();)
        {
            size_t last = first + 1;
            u32 chars = owner.SmartLength(owner.strings[first].string);
            for (; last < owner.strings.size(); ++last)
            {
                const u32 length = owner.SmartLength(owner.strings[last].string);
                if (chars + length >= MAX_MB_CHARS)
                    break;
                chars += length;
            }
            vertices.reserve(chars * 6);

            if (ps_r2_ls_flags_ext.test(R2FLAGEXT_FONT_SHADOWS))
                DrawFragment(texture, owner, first, last, true);
            DrawFragment(texture, owner, first, last, false);
            first = last;
        }
    }

private:
    void CollectFont(CGameFont& owner)
    {
        uint32_t texWidth = 0;
        uint32_t texHeight = 0;
        if (!flat.ResolveDdsExtent(textureName, texWidth, texHeight) || !texWidth || !texHeight)
        {
            level_ui_tap::fail("ui_image_size");
            return;
        }

        if (!(owner.uFlags & CGameFont::fsValid))
        {
            owner.vTS.set(static_cast<int>(texWidth), static_cast<int>(texHeight));
            owner.fTCHeight = owner.fHeight / static_cast<float>(owner.vTS.y);
            owner.uFlags |= CGameFont::fsValid;
        }

        const char* ps = vk_flat_collect::ResolveFontPs(shaderName);
        if (!ps && level_interactive::enabled())
            return;
        for (size_t first = 0; first < owner.strings.size();)
        {
            size_t last = first + 1;
            u32 chars = owner.SmartLength(owner.strings[first].string);
            for (; last < owner.strings.size(); ++last)
            {
                const u32 length = owner.SmartLength(owner.strings[last].string);
                if (chars + length >= MAX_MB_CHARS)
                    break;
                chars += length;
            }

            if (ps_r2_ls_flags_ext.test(R2FLAGEXT_FONT_SHADOWS))
                CollectFragment(owner, first, last, true, ps, texWidth, texHeight);
            CollectFragment(owner, first, last, false, ps, texWidth, texHeight);
            first = last;
        }
    }

    void CollectFragment(CGameFont& owner, size_t first, size_t last, bool shadow, const char* ps,
        uint32_t texWidth, uint32_t texHeight)
    {
        if (!level_ui_collect::begin_font(shadow))
            return;

        const bool multibyte = owner.IsMultibyte();
        const float widthScale = g_current_font_scale.x * owner.GetWidthScale();
        const float heightScale = g_current_font_scale.y * owner.GetHeightScale();
        const float interval = owner.GetInterval().x;
        const float offset = shadow ? 2.f : 0.f;

        for (size_t i = first; i < last; ++i)
        {
            const auto& text = owner.strings[i];
            wide_char wide[MAX_MB_CHARS];
            const u32 count = multibyte ? mbhMulti2Wide(wide, nullptr, MAX_MB_CHARS, text.string) : xr_strlen(text.string);
            if (!count)
                continue;

            float y = static_cast<float>(iFloor(text.y)) + offset;
            float bottom = y + text.height * heightScale;
            float x = static_cast<float>(iFloor(text.x)) + offset;

            if (text.align == CGameFont::alCenter || text.align == CGameFont::alRight)
            {
                const float size = multibyte ? owner.SizeOf_(wide) : owner.SizeOf_(text.string);
                const float factor = text.align == CGameFont::alCenter ? 0.5f : 1.f;
                x -= iFloor(size * factor) * g_current_font_scale.x;
            }

            u32 topColor = text.color;
            u32 bottomColor = (owner.uFlags & CGameFont::fsGradient)
                ? color_rgba(color_get_R(topColor) / 2, color_get_G(topColor) / 2, color_get_B(topColor) / 2, color_get_A(topColor))
                : topColor;
            if (shadow)
            {
                const float luminance = 0.299f * color_get_R(topColor) + 0.587f * color_get_G(topColor) + 0.114f * color_get_B(topColor);
                if (luminance < 40.f)
                    break;
                bottomColor = topColor = color_argb(_min(color_get_A(topColor), 220u), 20u, 20u, 20u);
            }

            x -= 0.5f;
            y -= 0.5f;
            bottom -= 0.5f;

            for (u32 j = 0; j < count; ++j)
            {
                const u16 symbol = multibyte ? wide[1 + j] : static_cast<u8>(text.string[j]);
                const Fvector& glyph = owner.GetCharTC(symbol);
                const float width = glyph.z * widthScale;
                if (!fis_zero(glyph.z))
                {
                    const float u = glyph.x / owner.vTS.x;
                    const float v = glyph.y / owner.vTS.y;
                    const float uRight = u + glyph.z / owner.vTS.x;
                    const float vBottom = v + owner.fTCHeight;
                    level_ui_collect::push_font_vertex(x, bottom, bottomColor, u, vBottom);
                    level_ui_collect::push_font_vertex(x, y, topColor, u, v);
                    level_ui_collect::push_font_vertex(x + width, bottom, bottomColor, uRight, vBottom);
                    level_ui_collect::push_font_vertex(x + width, y, topColor, uRight, v);
                }

                x += width * interval;
                if (multibyte && IsSpaceCharacter(symbol))
                    x += owner.GetfXStep() * interval * owner.GetWidthScale();
            }
        }

        level_ui_collect::submit_font(Device.dwWidth, Device.dwHeight, ps, textureName.c_str(), texWidth, texHeight);
    }

    void DrawFragment(UiTexture texture, CGameFont& owner, size_t first, size_t last, bool shadow)
    {
        vertices.clear();
        const bool multibyte = owner.IsMultibyte();
        const float widthScale = g_current_font_scale.x * owner.GetWidthScale();
        const float heightScale = g_current_font_scale.y * owner.GetHeightScale();
        const float interval = owner.GetInterval().x;
        for (size_t i = first; i < last; ++i)
        {
            const auto& text = owner.strings[i];
            wide_char wide[MAX_MB_CHARS];
            const u32 count = multibyte ? mbhMulti2Wide(wide, nullptr, MAX_MB_CHARS, text.string) : xr_strlen(text.string);
            if (!count)
                continue;

            const float offset = shadow ? 2.f : 0.f;
            const float y = static_cast<float>(iFloor(text.y)) + offset;
            const float bottom = y + text.height * heightScale;
            float x = static_cast<float>(iFloor(text.x)) + offset;

            if (text.align == CGameFont::alCenter || text.align == CGameFont::alRight)
            {
                const float size = multibyte ? owner.SizeOf_(wide) : owner.SizeOf_(text.string);
                const float factor = text.align == CGameFont::alCenter ? 0.5f : 1.f;
                x -= iFloor(size * factor) * g_current_font_scale.x;
            }

            u32 topColor = text.color;
            u32 bottomColor = (owner.uFlags & CGameFont::fsGradient)
                ? color_rgba(color_get_R(topColor) / 2, color_get_G(topColor) / 2, color_get_B(topColor) / 2, color_get_A(topColor))
                : topColor;
            if (shadow)
            {
                const float luminance = 0.299f * color_get_R(topColor) + 0.587f * color_get_G(topColor) + 0.114f * color_get_B(topColor);
                if (luminance < 40.f)
                    break;
                bottomColor = topColor = color_argb(_min(color_get_A(topColor), 220u), 20u, 20u, 20u);
            }

            const auto topRgba = ToRgba(topColor);
            const auto bottomRgba = ToRgba(bottomColor);
            for (u32 j = 0; j < count; ++j)
            {
                const u16 symbol = multibyte ? wide[1 + j] : static_cast<u8>(text.string[j]);
                const Fvector& glyph = owner.GetCharTC(symbol);
                const float width = glyph.z * widthScale;
                if (!fis_zero(glyph.z))
                {
                    const float u = glyph.x / owner.vTS.x;
                    const float v = glyph.y / owner.vTS.y;
                    const float uRight = u + glyph.z / owner.vTS.x;
                    const float vBottom = v + owner.fTCHeight;
                    const vk_game::Vertex tl{x, y, u, v, topRgba};
                    const vk_game::Vertex tr{x + width, y, uRight, v, topRgba};
                    const vk_game::Vertex bl{x, bottom, u, vBottom, bottomRgba};
                    const vk_game::Vertex br{x + width, bottom, uRight, vBottom, bottomRgba};
                    vertices.insert(vertices.end(), {bl, tl, br, br, tl, tr});
                }

                x += width * interval;
                if (multibyte && IsSpaceCharacter(symbol))
                    x += owner.GetfXStep() * interval * owner.GetWidthScale();
            }
        }
        Submit(texture, vertices.data(), static_cast<uint32_t>(vertices.size()), ui.Clip(), true);
    }

    std::string shaderName;
    std::string textureName;
    vk_ui::ImageUse use = vk_ui::ImageUse::font;
    std::vector<vk_game::Vertex> vertices;
};

IUIRender* VkUiRender() { return &ui; }
IUIShader* VkCreateShader() { return xr_new<VkShader>(); }
IFontRender* VkCreateFont() { return xr_new<VkFontRender>(); }
const char* VkShaderTexture(const IUIShader* shader) { return static_cast<const VkShader*>(shader)->textureName.c_str(); }
void VkDestroyShader(IUIShader* shader) { xr_delete(shader); }
void VkDestroyFont(IFontRender* font) { xr_delete(font); }

void level_ui_tap::invalidateSave(const char* filename)
{
    const auto name = NormalizeName(filename);
    if (name.empty())
        return;
    retiredSavePictures.insert(name);
    flat.InvalidateSave(name);
    // Outside flat collection, the loading UI caches module handles separately.
    // The module retains submitted images in their frame slots.
    const auto key = std::to_string(static_cast<unsigned>(vk_ui::ImageUse::color)) + ':' + name;
    if (const auto it = textures.find(key); it != textures.end())
    {
        if (it->second.handle && vk_game::api)
            vk_game::api->release(it->second.handle);
        textures.erase(it);
    }
}

void VkClearFlatUiCache()
{
    flat.Clear();
}

void VkRetireUiCache()
{
    ui.DestroyUIGeom();
    flat.Clear();
    const size_t entryCount = textures.size();
    size_t handleCount = 0;
    if (vk_game::api)
    {
        for (const auto& entry : textures)
        {
            if (entry.second.handle)
            {
                vk_game::api->release(entry.second.handle);
                ++handleCount;
            }
        }
    }
    textures.clear();
    Msg("VKUI level_retire entries=%zu handles=%zu", entryCount, handleCount);
}

void VkReleaseUi()
{
    retiredSavePictures.clear();
    ui.DestroyUIGeom();
    flat.Clear();
    if (vk_game::api)
    {
        for (const auto& entry : textures)
        {
            if (entry.second.handle)
                vk_game::api->release(entry.second.handle);
        }
    }
    Msg("VKUI teardown texturedBatches=%llu texturedTriangles=%llu fontBatches=%llu fontGlyphQuads=%llu "
        "fontTriangles=%llu scissoredBatches=%llu drawFailures=%llu",
        stats.texturedBatches, stats.texturedTriangles, stats.fontBatches, stats.fontTriangles / 2,
        stats.fontTriangles, stats.scissoredBatches, stats.drawFailures);
    textures.clear();
    stats = {};
}
