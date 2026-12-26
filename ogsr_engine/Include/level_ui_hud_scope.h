#pragma once
// R4's r3\hud_scope drawn with the module's ordinary artwork role: the collected copy of a
// batch is rewritten so that the unchanged module shader and its clamping sampler give the
// same result. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
//
//  - hud_scope.ps squeezes u around 0.5 by x = 1 / (ogse_c_screen.y * 1.6), height/width.
//  - R4 samples with wrap, the module clamps: triangles are cut at every whole u and each
//    piece is shifted into 0..1. The half texel at a seam clamps instead of blending.
//  - hud_scope.vs adds no half pixel and does not swizzle the colour; the module does both.

#include "level_ui.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace level_ui_hud_scope
{
using level_ui::Vertex;

// Planted faults for the CPU tests only; the collector always passes none.
enum class Fault { none, no_remap, clamp, no_half_pixel, no_swap };

constexpr float kTextureAspect = 1280.f / 800.f;

inline std::uint32_t swapRedBlue(std::uint32_t argb) noexcept
{
    return (argb & 0xff00ff00u) | ((argb & 0x00ff0000u) >> 16) | ((argb & 0x000000ffu) << 16);
}

// The point of edge a-b at u = k. Both triangles of a shared edge must get the same bits, so
// the interpolation always starts at the same end.
inline Vertex cut(Vertex a, Vertex b, float k) noexcept
{
    if (std::tie(b.u, b.x, b.y, b.v) < std::tie(a.u, a.x, a.y, a.v))
        std::swap(a, b);
    const float t = (k - a.u) / (b.u - a.u);
    std::uint32_t color = 0;
    for (int shift = 0; shift < 32; shift += 8)
    {
        const float from = static_cast<float>((a.color >> shift) & 0xffu);
        const float to = static_cast<float>((b.color >> shift) & 0xffu);
        color |= static_cast<std::uint32_t>(std::lround(from + (to - from) * t)) << shift;
    }
    return Vertex{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, color, k, a.v + (b.v - a.v) * t};
}

// Rewrites a triangle list in place. aspect is Device.fASPECT, the value R4 binds as
// ogse_c_screen.y. Returns a refusal name, with the batch unchanged, or nullptr.
inline const char* apply(std::vector<Vertex>& vertices, float aspect, Fault fault = Fault::none)
{
    if (vertices.size() % 3u != 0u)
        return "ui_hud_scope_layout";
    if (!(aspect > 0.f) || !std::isfinite(aspect))
        return "ui_hud_scope_aspect";
    for (const Vertex& v : vertices)
    {
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.u))
            return "ui_hud_scope_vertex";
        if (!(v.v >= 0.f && v.v <= 1.f)) // v is not cut: wrap and clamp would differ
            return "ui_hud_scope_v";
        if (std::fabs(v.u) > 16.f)
            return "ui_hud_scope_u";
    }

    const float x = 1.f / (aspect * kTextureAspect);
    std::vector<Vertex> out;
    out.reserve(vertices.size());
    for (std::size_t first = 0; first < vertices.size(); first += 3u)
    {
        Vertex triangle[3];
        for (int i = 0; i < 3; ++i)
        {
            Vertex v = vertices[first + i];
            if (fault != Fault::no_remap)
                v.u = v.u * x + 0.5f * (1.f - x);
            if (fault != Fault::no_half_pixel)
            {
                v.x -= 0.5f;
                v.y -= 0.5f;
            }
            if (fault != Fault::no_swap)
                v.color = swapRedBlue(v.color);
            triangle[i] = v;
        }
        if (fault == Fault::clamp)
        {
            for (Vertex v : triangle)
            {
                v.u = std::clamp(v.u, 0.f, 1.f);
                out.push_back(v);
            }
            continue;
        }

        const float lowest = std::min({triangle[0].u, triangle[1].u, triangle[2].u});
        const float highest = std::max({triangle[0].u, triangle[1].u, triangle[2].u});
        const float begin = std::floor(lowest);
        const float end = std::max(begin + 1.f, std::ceil(highest));
        for (float k = begin; k < end; k += 1.f)
        {
            // The triangle's part between u = k and u = k + 1, from its own edges only.
            std::vector<Vertex> piece;
            for (int i = 0; i < 3; ++i)
            {
                const Vertex& a = triangle[i];
                const Vertex& b = triangle[(i + 1) % 3];
                if (a.u >= k && a.u <= k + 1.f)
                    piece.push_back(a);
                const bool rising = a.u < b.u;
                for (const float at : {rising ? k : k + 1.f, rising ? k + 1.f : k})
                    if (at > std::min(a.u, b.u) && at < std::max(a.u, b.u))
                        piece.push_back(cut(a, b, at));
            }
            for (std::size_t i = 2; i < piece.size(); ++i)
            {
                Vertex fan[3] = {piece[0], piece[i - 1], piece[i]};
                const float area = (fan[1].x - fan[0].x) * (fan[2].y - fan[0].y) -
                    (fan[2].x - fan[0].x) * (fan[1].y - fan[0].y);
                if (area == 0.f)
                    continue;
                for (Vertex& v : fan)
                {
                    v.u -= k;
                    out.push_back(v);
                }
            }
        }
    }
    vertices = std::move(out);
    return nullptr;
}
}
