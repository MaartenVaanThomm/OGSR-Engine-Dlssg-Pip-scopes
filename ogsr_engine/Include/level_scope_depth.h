#pragma once

#include "level_reticle.h"

namespace level_scope_depth
{
struct Vertex
{
    level_reticle::Vec4 clip;
    level_reticle::Vec2 uv;
    std::uint32_t maskUv;
};

inline float holeScale(const level_reticle::Params& params)
{
    const float k = params.pipParams.w;
    if (level_reticle::eyecupActive(params.eyecupCW))
        return level_reticle::computeEyecupMeshScale(k, params.eyecupFitZ);
    const float rim = level_reticle::saturate((k - 1.f) / 0.08f);
    return k * (1.f + 0.02f * rim) * level_reticle::kUvToRimRatio;
}

// 3dss_base.gs, using only the fields required by 3dss_zwrite.ps.
// The native depth pass owns glass only, so omit marked triangles.
inline bool isMarked(const level_reticle::Vertex* in)
{
    return in[0].tc0.x > level_reticle::kMarkedUvXThreshold ||
        in[1].tc0.x > level_reticle::kMarkedUvXThreshold ||
        in[2].tc0.x > level_reticle::kMarkedUvXThreshold;
}

inline std::array<Vertex, 3> glassTriangle(const level_reticle::Vertex* in,
    const level_reticle::Params& params)
{
    using namespace level_reticle;
    const bool scaled = params.pipParams.y > kFlagThreshold &&
        params.pipParams.w > kScaleThreshold;
    const auto maskUv = static_cast<std::uint32_t>(scaled);
    std::array<Vertex, 3> out{{
        {in[0].hpos, in[0].tc0, maskUv},
        {in[1].hpos, in[1].tc0, maskUv},
        {in[2].hpos, in[2].tc0, maskUv}
    }};
    if (!scaled)
        return out;

    const Vec2 du1{in[1].tc0.x - in[0].tc0.x, in[1].tc0.y - in[0].tc0.y};
    const Vec2 du2{in[2].tc0.x - in[0].tc0.x, in[2].tc0.y - in[0].tc0.y};
    const float det = du1.x * du2.y - du1.y * du2.x;
    if (std::fabs(det) < kDegenerateUvDet)
        return out;

    const Vec2 u0d{in[0].tc0.x - 0.5f, in[0].tc0.y - 0.5f};
    const float w1 = -(u0d.x * du2.y - u0d.y * du2.x) / det;
    const float w2 = -(-u0d.x * du1.y + u0d.y * du1.x) / det;
    const Vec4 center = bary4(1.f - w1 - w2, in[0].hpos, w1, in[1].hpos, w2, in[2].hpos);
    const float scale = holeScale(params);
    for (Vertex& v : out)
    {
        v.clip = lerpScale4(center, v.clip, scale);
        v.clip.z *= 0.5f;
    }
    return out;
}

// The caller supplies a validated, zoomed stream harvested from the HUD.
inline bool buildVertices(const level_reticle::Stream& stream, std::vector<Vertex>& out, bool thermal = false)
{
    out.clear();
    for (const auto& draw : stream.draws)
    {
        if ((!thermal && !level_reticle::isGenericDraw(draw)) || draw.vertices.empty())
            continue;
        const auto& params = draw.params;
        if (!level_reticle::isFiniteVec4(params.pipParams) ||
            !std::isfinite(params.eyecupCW) || !std::isfinite(params.eyecupFitZ))
        {
            out.clear();
            return false;
        }
        const auto& input = draw.inputVertices;
        for (std::size_t i = 0; i < input.size(); i += 3)
        {
            const auto* triangle = input.data() + i;
            const bool marked = isMarked(triangle);
            if (marked && (!thermal || params.pipParams.x > level_reticle::kFlagThreshold))
                continue;
            // 3dss_base.gs passes a visible marked triangle through without expansion.
            auto glass = glassTriangle(triangle, params);
            if (marked)
                for (std::size_t j = 0; j < glass.size(); ++j)
                    glass[j] = {triangle[j].hpos, triangle[j].tc0, glass[j].maskUv};
            for (const Vertex& v : glass)
            {
                if (!level_reticle::isFiniteVec4(v.clip) || !level_reticle::isFiniteVec2(v.uv))
                {
                    out.clear();
                    return false;
                }
            }
            out.insert(out.end(), glass.begin(), glass.end());
        }
    }
    return true;
}
} // namespace level_scope_depth
