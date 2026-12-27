// World-space UI stream (bullet tracers) for the native D3D12 path. std only.
// Author: Claude Sonnet 5.6 (Claude Code).
#pragma once

#include "level_post_pp.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <cstring>
#include <memory>
#include <vector>

namespace level_world_ui
{
// Byte layout of FVF::LIT: position, D3DCOLOR (BGRA bytes), uv.
struct Vertex
{
    float position[3]{};
    std::uint32_t color = 0;
    float uv[2]{};
};
static_assert(sizeof(Vertex) == 24 && offsetof(Vertex, color) == 12 && offsetof(Vertex, uv) == 16);

inline constexpr std::size_t kMaxVertices = 65536;
struct Stream
{
    std::uint32_t frame = 0;
    float viewProjection[16]{};
    float viewZ[4]{}; // dot(float4(position, 1), viewZ) is the view-space depth
    std::shared_ptr<const level_post_pp::NoiseImage> texture;
    std::vector<Vertex> vertices; // triangle list
};

// Where drop() writes; the renderer points it at the engine log.
inline void (*logLine)(const char*) = nullptr;
inline std::map<std::string, unsigned long long> dropCounts;

// The only way a tracer is lost: never fatal, one line per event, count is the
// running number of events for that reason (the last line holds the total).
inline void drop(const char* reason, unsigned frame, std::size_t vertices, std::size_t badIndex = 0, float badValue = 0.0f)
{
    const unsigned long long count = ++dropCounts[reason];
    char line[160];
    std::snprintf(line, sizeof(line), "R5OMIT %u tracers reason=%s count=%llu vertices=%zu bad_index=%zu bad_value=%f",
        frame, reason, count, vertices, badIndex, badValue);
    if (logLine)
        logLine(line);
}

// What repair() removed, by cause, or inspect() found wrong.
struct Report
{
    std::size_t nonFinite = 0; // vertices in triangles with a non-finite position
    std::size_t overCap = 0; // vertices past kMaxVertices
    std::size_t incomplete = 0; // vertices of an unfinished last triangle
    std::size_t badVertex = 0; // first non-finite vertex, or its index in the constants
    float badValue = 0.0f;
};

// Removes what cannot be drawn: an incomplete last triangle, triangles past the
// cap, and triangles with a non-finite position (the rasterizer discards those,
// so R4 draws nothing for them either). Non-finite uv is kept, as R4 draws it.
inline Report repair(Stream& stream)
{
    Report report;
    std::vector<Vertex>& v = stream.vertices;
    std::size_t kept = 0;
    for (std::size_t first = 0; first + 3 <= v.size(); first += 3)
    {
        bool finite = true;
        for (std::size_t i = first; i < first + 3; ++i)
            for (float f : v[i].position)
                if (finite && !std::isfinite(f))
                {
                    if (!report.nonFinite)
                    {
                        report.badVertex = i;
                        report.badValue = f;
                    }
                    finite = false;
                }
        if (!finite)
            report.nonFinite += 3;
        else if (kept + 3 > kMaxVertices)
            report.overCap += 3;
        else
        {
            for (std::size_t i = 0; i < 3; ++i)
                v[kept + i] = v[first + i];
            kept += 3;
        }
    }
    report.incomplete = v.size() % 3;
    v.resize(kept);
    return report;
}

// nullptr when the stream can be drawn; otherwise the reason, with the first bad value.
inline const char* inspect(const Stream& stream, Report& report) noexcept
{
    if (!stream.texture)
        return "no_texture";
    if (stream.vertices.empty())
        return "no_vertices";
    if (stream.vertices.size() > kMaxVertices)
        return "over_vertex_cap";
    if (stream.vertices.size() % 3 != 0)
        return "incomplete_triangle";
    for (std::size_t i = 0; i < 20; ++i)
    {
        const float f = i < 16 ? stream.viewProjection[i] : stream.viewZ[i - 16];
        if (!std::isfinite(f))
        {
            report.badVertex = i;
            report.badValue = f;
            return "non_finite_transform";
        }
    }
    for (std::size_t i = 0; i < stream.vertices.size(); ++i)
        for (float f : stream.vertices[i].position)
            if (!std::isfinite(f))
            {
                report.badVertex = i;
                report.badValue = f;
                return "non_finite_position";
            }
    return nullptr;
}

inline bool validate(const Stream& stream) noexcept
{
    Report report;
    return !inspect(stream, report);
}

// Appends a second batch of the same view and texture. False when it belongs to
// another view or texture, or would pass the cap.
inline bool join(Stream& into, const Stream& next)
{
    if (into.frame != next.frame || into.texture != next.texture ||
        std::memcmp(into.viewProjection, next.viewProjection, sizeof(into.viewProjection)) != 0 ||
        std::memcmp(into.viewZ, next.viewZ, sizeof(into.viewZ)) != 0 ||
        into.vertices.size() + next.vertices.size() > kMaxVertices)
        return false;
    into.vertices.insert(into.vertices.end(), next.vertices.begin(), next.vertices.end());
    return true;
}
} // namespace level_world_ui
