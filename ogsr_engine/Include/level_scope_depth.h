#pragma once

#include "level_reticle.h"

namespace level_scope_depth
{
inline constexpr std::uint32_t kCircleMask = 1u;
inline constexpr std::uint32_t kPrimed = 2u;

struct Vertex
{
    level_reticle::Vec4 clip;
    level_reticle::Vec2 uv;
    std::uint32_t flags;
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
// The native depth pass owns glass only. R4 can also pass marked housing
// through this stage when pipParams.x <= kFlagThreshold.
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
    const auto maskUv = scaled ? kCircleMask : 0u;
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

inline bool canPrimeDraw(const level_reticle::Draw& draw)
{
    return draw.hasHudGlassDepthPair && !draw.vertices.empty();
}

inline bool hasPrimeDraws(const level_reticle::Stream& stream)
{
    return stream.active && std::any_of(stream.draws.begin(), stream.draws.end(), canPrimeDraw);
}

// The caller supplies a validated, zoomed HUD stream. Every primed triangle
// also receives E[1]. Legacy generic restores remain unconditional on their
// own coverage, including where an unprimed draw overlaps a primed draw.
inline bool buildVertices(const level_reticle::Stream& stream, std::vector<Vertex>& restore,
    std::vector<Vertex>* prime = nullptr)
{
    restore.clear();
    if (prime)
        prime->clear();
    for (const auto& draw : stream.draws)
    {
        const bool primeDraw = prime && stream.active && canPrimeDraw(draw);
        if (!primeDraw && (!level_reticle::isGenericDraw(draw) || draw.vertices.empty()))
            continue;
        const auto& params = draw.params;
        if (!level_reticle::isFiniteVec4(params.pipParams) ||
            !std::isfinite(params.eyecupCW) || !std::isfinite(params.eyecupFitZ))
        {
            return false;
        }
        const auto& input = draw.inputVertices;
        for (std::size_t i = 0; i < input.size(); i += 3)
        {
            const auto* triangle = input.data() + i;
            if (isMarked(triangle))
                continue;
            auto glass = glassTriangle(triangle, params);
            for (Vertex& v : glass)
            {
                if (!level_reticle::isFiniteVec4(v.clip) || !level_reticle::isFiniteVec2(v.uv))
                {
                    return false;
                }
                if (primeDraw)
                    v.flags |= kPrimed;
            }
            restore.insert(restore.end(), glass.begin(), glass.end());
            if (primeDraw)
                prime->insert(prime->end(), glass.begin(), glass.end());
        }
    }
    return true;
}
} // namespace level_scope_depth
