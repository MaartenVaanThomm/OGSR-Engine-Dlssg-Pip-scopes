#pragma once
// N6 M4 worker D: production portable UI collector for the R4 immediate path.
//
// dxUIRender.cpp and dxFontRender.cpp drive this helper only after checking
// level_ui_tap::collecting() once at the start of each batch. Every entry
// point is inert when the opt-in collector is not armed, so earlier modes keep
// their exact previous GPU work, ordering and logging; nothing here allocates
// per vertex on those paths. The collector mirrors the original CPU arguments
// only - the PushPoint values and the four glyph v->set values before the
// mapped writes - and never reads upload memory. Each batch is submitted
// through level_ui_tap immediately after its real RCache.Render, in actual
// issue order, so the portable stream and the paired D3D11 reference consume
// the same records independently.
//
// Identity comes from the real state at issue time:
//  - the pixel shader of the shader bound at SetShader (a batch may bind its
//    shader after StartPrimitive; the crosshair does), never a name guess,
//  - the atlas from RCache.get_ActiveTexture(0) at the flush,
//  - the clip from dxUIRender::SetScissor (the backend applies and forgets
//    scissor state), full display when no scissor was set, clamped half-open
//    into the display extent while preserving a zero-area rectangle,
//  - the display extent from Device.dwWidth/dwHeight, never curr_rt_*.
//
// Only the observed R4 UI combinations are accepted: TL triangle lists for
// Artwork/Movie, TL line lists for the Reticle, and font quads in the exact
// QuadIB order 0,1,2,3,2,1 for Glyph/Inverse. An unsupported topology, point
// type, shader or role fails loudly through level_ui_tap::fail while the
// collector is armed. Draws whose primitive issued nothing are not submitted.
// Author (N6 M4 UI collector): DeepSeek V4.1 Flash 1017 (T3 Code)

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "../../Include/level_ui.h"
#include "../../Include/level_ui_hud_scope.h"
#include "../xrRenderPC_R4/level_ui_images.h"
#include "../xrRenderPC_R4/level_ui_tap.h"
#include "../xrRenderPC_R4/level_interactive.h"

namespace level_ui_collect
{
// Raster layout of the batch that dxUIRender actually started.
enum class Topology : std::uint32_t
{
    None = 0,
    TriangleList = 1,
    LineList = 2
};

namespace detail
{
constexpr std::size_t kMaxNameBytes = 255u;

// Actual clip mirror. RCache.set_Scissor applies the rectangle and keeps no
// readable copy, so this is the only state-neutral record of the clip.
struct Clip
{
    bool set = false;
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
};

// One in-flight batch. UI primitives and font quads never overlap, but they
// are kept apart so a font batch can stay quads until the QuadIB expansion.
struct Batch
{
    bool active = false;
    bool lineList = false;
    bool shadow = false;
    std::vector<level_ui::Vertex> vertices;
};

struct UiShader
{
    bool valid = false;
    bool omitted = false; // interactive: unknown material, batches skipped
    std::string ps;
    const float* hudScopeAspect = nullptr; // hud_scope bound: read at submit, when R4 binds it
};

inline Clip g_clip{};
inline Batch g_ui{};
inline Batch g_font{};
inline UiShader g_uiShader{};

inline void discard(Batch& batch)
{
    batch.active = false;
    batch.lineList = false;
    batch.shadow = false;
    batch.vertices.clear();
}

inline bool fail(const char* token)
{
    level_ui_tap::fail(token);
    return false;
}

// Logical texture name: original separators, ASCII lowercase, no .dds
// extension, nonempty and within the frozen 255-byte limit.
inline bool normalize_name(const char* raw, std::string& out)
{
    out.clear();
    if (!raw)
        return false;
    const std::size_t length = std::strlen(raw);
    if (length == 0u || length > kMaxNameBytes)
        return false;
    out.assign(raw, length);
    for (char& c : out)
    {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    }
    if (out.size() >= 4u && out.compare(out.size() - 4u, 4u, ".dds") == 0)
        out.erase(out.size() - 4u);
    return !out.empty();
}

// Half-open clip in display pixels, clamped into [0,width]x[0,height]. An
// inverted or out-of-range rectangle collapses to zero area in place instead
// of being dropped.
inline void clip_rect(std::uint32_t width, std::uint32_t height, std::int32_t out[4])
{
    const std::int32_t maxWidth = static_cast<std::int32_t>(width);
    const std::int32_t maxHeight = static_cast<std::int32_t>(height);
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = maxWidth;
    std::int32_t bottom = maxHeight;
    if (g_clip.set)
    {
        left = g_clip.left;
        top = g_clip.top;
        right = g_clip.right;
        bottom = g_clip.bottom;
    }
    left = left < 0 ? 0 : (left > maxWidth ? maxWidth : left);
    right = right < 0 ? 0 : (right > maxWidth ? maxWidth : right);
    top = top < 0 ? 0 : (top > maxHeight ? maxHeight : top);
    bottom = bottom < 0 ? 0 : (bottom > maxHeight ? maxHeight : bottom);
    if (right < left)
        right = left;
    if (bottom < top)
        bottom = top;
    out[0] = left;
    out[1] = top;
    out[2] = right;
    out[3] = bottom;
}

// Role from the actual pixel shader identity of the bound UI shader. These
// are the only R4 UI pixel shaders the pilot observed in gameplay and menus.
inline bool role_from_ui_ps(const std::string& ps, level_ui::Role& role)
{
    if (ps == "stub_default")
    {
        role = level_ui::Role::Artwork;
        return true;
    }
    if (ps == "yuv2rgb")
    {
        role = level_ui::Role::Movie;
        return true;
    }
    if (ps == "simple_color")
    {
        role = level_ui::Role::Reticle;
        return true;
    }
    return false;
}

// Role from the actual pixel shader of the font shader element: the ordinary
// hud_font glyph rule (vertex tint, atlas alpha), the font2 inverse rule and
// the stock stub_default rule (tex * tint) that dxFontRender actually binds
// for some font batches. Only an exact font-batch stub_default becomes
// TintedGlyph; the UI path keeps stub_default as Artwork.
inline bool role_from_font_ps(const char* ps, level_ui::Role& role)
{
    if (!ps)
        return false;
    if (std::strcmp(ps, "hud_font") == 0)
    {
        role = level_ui::Role::Glyph;
        return true;
    }
    if (std::strcmp(ps, "font2") == 0)
    {
        role = level_ui::Role::Inverse;
        return true;
    }
    if (std::strcmp(ps, "stub_default") == 0)
    {
        role = level_ui::Role::TintedGlyph;
        return true;
    }
    return false;
}
} // namespace detail

// dxUIRender::SetScissor: exact active clip, nullptr restoring the full
// display. Called for every UI scissor, not per vertex.
inline void set_clip(bool set, std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom)
{
    detail::g_clip.set = set;
    detail::g_clip.left = left;
    detail::g_clip.top = top;
    detail::g_clip.right = right;
    detail::g_clip.bottom = bottom;
}

// dxUIRender::SetShader: snapshot the actual pixel shader of the bound
// element. Cleared on the default path so no stale identity can be submitted.
inline void observe_ui_shader(const char* ps)
{
    detail::g_uiShader.hudScopeAspect = nullptr;
    detail::g_uiShader.omitted = false;
    detail::g_uiShader.valid = (ps != nullptr && ps[0] != '\0');
    if (detail::g_uiShader.valid)
        detail::g_uiShader.ps.assign(ps);
    else
        detail::g_uiShader.ps.clear();
}

// Interactive play: the bound material is unknown, so its batches are not drawn.
inline void omit_ui_shader() { detail::g_uiShader.omitted = true; }
inline void hud_scope_ui_shader(const float* aspect) { detail::g_uiShader.hudScopeAspect = aspect; }

inline void clear_ui_shader()
{
    detail::g_uiShader.hudScopeAspect = nullptr;
    detail::g_uiShader.omitted = false;
    detail::g_uiShader.valid = false;
    detail::g_uiShader.ps.clear();
}

// dxUIRender::StartPrimitive: the single collector check of a UI batch.
// Returns true only when an armed batch may be captured.
inline bool begin_ui(Topology topology, bool tlPointType)
{
    detail::discard(detail::g_ui);
    if (!level_ui_tap::collecting())
        return false;
    if (!tlPointType)
        return detail::fail("ui_point_type");
    if (topology == Topology::None)
        return detail::fail("ui_prim_type");
    detail::g_ui.active = true;
    detail::g_ui.lineList = (topology == Topology::LineList);
    return true;
}

inline bool ui_active()
{
    return detail::g_ui.active;
}

// dxUIRender::PushPoint mirror of the original TL arguments, before the
// mapped vertex write. z/w are regenerated by FVF::TL::set and live in the
// vertex shader for the portable layout.
inline void push_ui_vertex(float x, float y, std::uint32_t color, float u, float v)
{
    if (!detail::g_ui.active)
        return;
    detail::g_ui.vertices.push_back(level_ui::Vertex{ x, y, color, u, v });
}

// dxUIRender::FlushPrimitive: submit right after the real RCache.Render.
// drawn is the vertex count the issued primitive actually consumed, so any
// unused trailing vertices of the batch are excluded like on the device.
inline void submit_ui(std::uint32_t displayWidth, std::uint32_t displayHeight, std::uint32_t drawn,
    const char* atlasName, std::uint32_t atlasWidth, std::uint32_t atlasHeight)
{
    if (!detail::g_ui.active)
        return;

    const bool lineList = detail::g_ui.lineList;
    std::vector<level_ui::Vertex> vertices = std::move(detail::g_ui.vertices);
    detail::g_ui.active = false;
    detail::g_ui.lineList = false;

    if (drawn == 0u)
        return;
    if (drawn > vertices.size())
    {
        detail::fail("ui_vertices");
        return;
    }
    vertices.resize(drawn);

    if (detail::g_uiShader.omitted)
        return;
    if (!detail::g_uiShader.valid)
    {
        detail::fail("ui_shader");
        return;
    }
    level_ui::Role role{};
    if (!detail::role_from_ui_ps(detail::g_uiShader.ps, role))
    {
        detail::fail("ui_role");
        return;
    }
    if (role == level_ui::Role::Reticle)
    {
        if (!lineList || (drawn % 2u) != 0u)
        {
            detail::fail("ui_reticle_layout");
            return;
        }
    }
    else
    {
        if (lineList || (drawn % 3u) != 0u)
        {
            detail::fail("ui_triangle_layout");
            return;
        }
    }

    if (detail::g_uiShader.hudScopeAspect)
    {
        if (const char* refusal = level_ui_hud_scope::apply(vertices, *detail::g_uiShader.hudScopeAspect))
        {
            // Interactive play leaves the batch out; a replay run fails.
            if (!level_interactive::enabled())
                detail::fail(refusal);
            else
            {
                static const char* named = nullptr;
                if (named != refusal)
                    Msg("! VKUI NOT DRAWN %s name=%s", named = refusal, atlasName ? atlasName : "-");
            }
            return;
        }
        if (vertices.empty())
            return;
    }

    level_ui::Draw draw;
    draw.role = role;
    draw.shadow = false;
    detail::clip_rect(displayWidth, displayHeight, draw.clip);
    draw.vertices = std::move(vertices);

    // The reticle binds no texture and carries no name or image.
    if (role != level_ui::Role::Reticle)
    {
        if (!detail::normalize_name(atlasName, draw.name))
        {
            detail::fail("ui_name");
            return;
        }
        if (atlasWidth == 0u || atlasHeight == 0u)
        {
            detail::fail("ui_image_size");
            return;
        }
        draw.image = level_ui_images::resolve(draw.name, role, atlasWidth, atlasHeight);
        if (!draw.image)
        {
            detail::fail("ui_image");
            return;
        }
    }

    level_ui_tap::submit(std::move(draw));
}

// dxFontRender::RenderFragment: one font batch per shadow/foreground fragment.
inline bool begin_font(bool shadow)
{
    detail::discard(detail::g_font);
    if (!level_ui_tap::collecting())
        return false;
    detail::g_font.active = true;
    detail::g_font.shadow = shadow;
    return true;
}

inline bool font_active()
{
    return detail::g_font.active;
}

// Mirror of one glyph v->set argument tuple, before the mapped write.
inline void push_font_vertex(float x, float y, std::uint32_t color, float u, float v)
{
    if (!detail::g_font.active)
        return;
    detail::g_font.vertices.push_back(level_ui::Vertex{ x, y, color, u, v });
}

// Submit the fragment after its real RCache.Render. The font geometry is a TL
// quad stream drawn through QuadIB, so quads expand in the exact index order
// 0,1,2,3,2,1; shadow and foreground stay independent draws.
inline void submit_font(std::uint32_t displayWidth, std::uint32_t displayHeight, const char* ps,
    const char* atlasName, std::uint32_t atlasWidth, std::uint32_t atlasHeight)
{
    if (!detail::g_font.active)
        return;

    const bool shadow = detail::g_font.shadow;
    std::vector<level_ui::Vertex> quads = std::move(detail::g_font.vertices);
    detail::g_font.active = false;
    detail::g_font.shadow = false;

    if (quads.empty())
        return;
    if ((quads.size() % 4u) != 0u)
    {
        detail::fail("ui_font_vertices");
        return;
    }

    level_ui::Role role{};
    if (!detail::role_from_font_ps(ps, role))
    {
        detail::fail("ui_font_role");
        return;
    }

    level_ui::Draw draw;
    draw.role = role;
    draw.shadow = shadow;
    detail::clip_rect(displayWidth, displayHeight, draw.clip);
    draw.vertices.resize(quads.size() / 4u * 6u);
    std::size_t out = 0u;
    for (std::size_t q = 0u; q + 3u < quads.size(); q += 4u)
    {
        draw.vertices[out++] = quads[q + 0u];
        draw.vertices[out++] = quads[q + 1u];
        draw.vertices[out++] = quads[q + 2u];
        draw.vertices[out++] = quads[q + 3u];
        draw.vertices[out++] = quads[q + 2u];
        draw.vertices[out++] = quads[q + 1u];
    }

    if (!detail::normalize_name(atlasName, draw.name))
    {
        detail::fail("ui_name");
        return;
    }
    if (atlasWidth == 0u || atlasHeight == 0u)
    {
        detail::fail("ui_image_size");
        return;
    }
    draw.image = level_ui_images::resolve(draw.name, role, atlasWidth, atlasHeight);
    if (!draw.image)
    {
        detail::fail("ui_image");
        return;
    }

    level_ui_tap::submit(std::move(draw));
}

} // namespace level_ui_collect
