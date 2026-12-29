#pragma once
// Interactive local shadow budget by GPT-6.3 Astra (Codex).
#include "level_lighting.h"
#include "pip_dlssg_math.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace level_preview_lights
{
// Faces left of one point light, starting at i: 1..6 consecutive OmniFace
// entries with the same source, faces still in export order (+X -X +Y -Y +Z
// -Z). View culling removes faces, so a cube is not always six entries.
// Anything else is a group of one.
template<class List>
size_t groupSize(const List& lights, size_t i, uint32_t omni)
{
    const auto* first = lights[i];
    if (!first || first->flags.type != omni)
        return 1;
    const auto face = [](const auto* light) {
        const auto& d = light->direction;
        const int axis = d.x != 0.f ? 0 : d.y != 0.f ? 1 : 2;
        const float sign = axis == 0 ? d.x : axis == 1 ? d.y : d.z;
        return axis * 2 + (sign < 0.f ? 1 : 0);
    };
    int previous = face(first);
    size_t count = 1;
    for (; count < 6 && i + count < lights.size(); ++count)
    {
        const auto* next = lights[i + count];
        if (!next || next->flags.type != omni || next->range != first->range ||
            next->position.x != first->position.x || next->position.y != first->position.y ||
            next->position.z != first->position.z || next->color.r != first->color.r ||
            next->color.g != first->color.g || next->color.b != first->color.b || face(next) <= previous)
            break;
        previous = face(next);
    }
    return count;
}

// Exact view culling and relevance order (lead 408), by Claude Sonnet 5.6.
// False only when the light's volume lies wholly outside one frustum plane
// (CFrustum convention: outside where n.p + d > 0), so dropping it cannot
// change a visible pixel. The volume is a sphere for point lights and wide
// cones, else the square pyramid around the cone out to the range. A light
// whose range reaches the camera is always kept (near HUD geometry).
constexpr float kCullMargin = 0.1f;

struct Bounds
{
    float points[8][3];
    int count = 0;
    float radius = 0.f; // sphere around points[0] when count == 1
};

template<class Light>
Bounds lightBounds(const Light& light, uint32_t point)
{
    Bounds b;
    const float p[3] = {light.position.x, light.position.y, light.position.z};
    float d[3] = {light.direction.x, light.direction.y, light.direction.z};
    const float length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    const float half = light.cone * 0.5f;
    for (int k = 0; k < 3; ++k)
        b.points[0][k] = p[k];
    b.count = 1;
    b.radius = light.range;
    if (light.flags.type == point || !(length > 1e-6f) || !(half > 0.f && half < 1.3f))
        return b;
    for (int k = 0; k < 3; ++k)
        d[k] /= length;
    const int helper = std::fabs(d[0]) < 0.9f ? 0 : 1;
    float u[3] = {helper == 0 ? 0.f : d[2], helper == 0 ? -d[2] : 0.f, helper == 0 ? d[1] : -d[0]};
    const float ul = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (int k = 0; k < 3; ++k)
        u[k] /= ul;
    const float v[3] = {d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0]};
    const float t = std::tan(half);
    for (int corner = 0; corner < 4; ++corner)
        for (int k = 0; k < 3; ++k)
            b.points[1 + corner][k] = p[k] +
                light.range * (d[k] + t * ((corner & 1) ? u[k] : -u[k]) + t * ((corner & 2) ? v[k] : -v[k]));
    b.count = 5;
    b.radius = 0.f;
    return b;
}

template<class Light>
float distanceTo(const Light& light, const float camera[3])
{
    const float x = light.position.x - camera[0], y = light.position.y - camera[1], z = light.position.z - camera[2];
    return std::sqrt(x * x + y * y + z * z);
}

template<class Light>
bool touchesView(const Light& light, uint32_t point, const float camera[3],
    const pipdlssg::PipFrustumPlane* planes, int planeCount)
{
    if (!(distanceTo(light, camera) > light.range + kCullMargin))
        return true;
    const Bounds b = lightBounds(light, point);
    for (int i = 0; i < planeCount; ++i)
    {
        const auto& n = planes[i];
        bool outside = true;
        for (int k = 0; k < b.count && outside; ++k)
            outside = n.a * b.points[k][0] + n.b * b.points[k][1] + n.c * b.points[k][2] + n.d >
                b.radius + kCullMargin;
        if (outside)
            return false;
    }
    return true;
}

// The camera within the light's range: kept without any visibility test.
template<class Light>
bool cameraInRange(const Light& light, const float camera[3])
{
    return !(distanceTo(light, camera) > light.range + kCullMargin);
}

// Box for the occlusion test, grown by the margin: the shader lights receivers from
// P + N * 0.015, so a surface just outside the exact volume can still receive light.
inline void occlusionBox(const Bounds& b, float low[3], float high[3])
{
    for (int k = 0; k < 3; ++k)
    {
        low[k] = b.points[0][k] - b.radius;
        high[k] = b.points[0][k] + b.radius;
        for (int i = 1; i < b.count; ++i)
        {
            low[k] = std::min(low[k], b.points[i][k]);
            high[k] = std::max(high[k], b.points[i][k]);
        }
        low[k] -= kCullMargin;
        high[k] += kCullMargin;
    }
}

// Culling, relevance order and batching are native-only interactive play; hybrid
// interactive keeps one batch with direct overflow, replays stay strict.
struct Budget
{
    bool relevance;
    size_t batches;
};

constexpr Budget viewBudget(bool interactive, bool nativeOnly, size_t maxBatches)
{
    const bool native = interactive && nativeOnly;
    return {native, native ? maxBatches : 1};
}

// Greedy packing of whole lights into batches, the same rule the renderer uses.
struct Packer
{
    size_t limit, batches, used = 0, batch = 1;
    bool add(size_t count)
    {
        if (count > limit)
            return false;
        if (used + count > limit)
        {
            if (batch >= batches)
                return false;
            ++batch;
            used = 0;
        }
        used += count;
        return true;
    }
};

// Over the budget only: choose the lights that get shadow maps. Groups holding
// the camera come first, then the largest range / distance. The chosen set is the
// longest such prefix that still packs once back in descending range (the stream's
// frozen order). Returns its entry count; the rest follow in relevance order.
template<class List>
size_t orderByRelevance(List& lights, size_t limit, uint32_t omni, const float camera[3], size_t batches = 1)
{
    struct Group
    {
        size_t first, count;
        bool inside;
        float score, range;
    };
    std::vector<Group> groups;
    Packer fits{limit, batches};
    bool all = true;
    for (size_t i = 0; i < lights.size();)
    {
        const size_t count = groupSize(lights, i, omni);
        const float range = lights[i]->range;
        const float distance = distanceTo(*lights[i], camera);
        all = all && fits.add(count);
        groups.push_back({i, count, distance <= range, range / std::max(distance, 0.001f), range});
        i += count;
    }
    if (all)
        return lights.size();
    std::stable_sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) {
        return a.inside != b.inside ? a.inside : a.score > b.score;
    });
    size_t kept = 0, total = 0;
    while (kept < groups.size() && total + groups[kept].count <= limit * batches)
        total += groups[kept++].count;
    std::vector<Group> chosen;
    for (;; --kept)
    {
        chosen.assign(groups.begin(), groups.begin() + static_cast<std::ptrdiff_t>(kept));
        std::stable_sort(chosen.begin(), chosen.end(), [](const Group& a, const Group& b) { return a.range > b.range; });
        Packer packer{limit, batches};
        if (std::all_of(chosen.begin(), chosen.end(), [&](const Group& g) { return packer.add(g.count); }))
            break;
    }
    std::copy(chosen.begin(), chosen.end(), groups.begin());
    std::vector<typename List::value_type> ordered;
    ordered.reserve(lights.size());
    size_t boundary = 0;
    for (size_t at = 0; at < groups.size(); ++at)
    {
        for (size_t i = 0; i < groups[at].count; ++i)
            ordered.push_back(lights[groups[at].first + i]);
        if (at < kept)
            boundary += groups[at].count;
    }
    std::copy(ordered.begin(), ordered.end(), lights.begin());
    return boundary;
}

// Both producers see the same stable range order. Keep a prefix ending
// between lights, never between faces of one point light. Replay leaves
// the list intact for the original strict volume-count check.
template<class List>
bool shadowPrefix(const List& lights, bool interactive, size_t limit,
    uint32_t omni, uint32_t spot, size_t& keep, size_t batches = 1)
{
    keep = lights.size();
    if (!interactive || keep <= limit)
        return true;
    Packer packer{limit, batches};

    size_t prefix = 0;
    for (size_t i = 0; i < lights.size();)
    {
        const auto* first = lights[i];
        if (!first || !first->flags.bShadow)
            return false;
        const bool cube = first->flags.type == omni;
        if (!cube && first->flags.type != spot)
            return false;
        // light::export_to emits the faces consecutively; equal ranges stay
        // consecutive through light_Package::sort.
        const size_t count = groupSize(lights, i, omni);
        if (cube)
            for (size_t f = 0; f < count; ++f)
                if (!lights[i + f]->flags.bShadow)
                    return false;
        // The prefix ends at the first light that fits no batch.
        if (prefix == i && packer.add(count))
            prefix = i + count;
        i += count;
    }
    keep = prefix;
    return true;
}

enum class LightResult
{
    kept,
    refused, // content: leave the whole light out
    stop     // the view has already failed
};

// The shadowed prefix light by light: one spot, or the faces left of a point light. A refused face
// takes the whole point light: checkpoint() returns what undoes its earlier faces, and dropped()
// records every face so the lighting producer leaves the same lights out.
template<class List, class Consider, class Checkpoint, class Dropped>
bool harvestLights(const List& lights, uint32_t omni, Consider consider, Checkpoint checkpoint, Dropped dropped)
{
    for (size_t i = 0; i < lights.size();)
    {
        const size_t count = groupSize(lights, i, omni);
        auto undo = checkpoint();
        for (size_t f = 0; f < count; ++f)
        {
            const LightResult result = consider(lights[i + f]);
            if (result == LightResult::stop)
                return false;
            if (result == LightResult::kept)
                continue;
            undo();
            for (size_t face = 0; face < count; ++face)
                dropped(lights[i + face]);
            break;
        }
        i += count;
    }
    return true;
}

// Rebuild one direct point per cube group from the original RGB and
// range. Never sum six faces or modify any of the engine light objects.
template<class List, class Append>
bool appendOverflow(const List& lights, size_t keep, uint32_t omni,
    level_lighting::Stream& stream, Append append, size_t emitted = static_cast<size_t>(-1))
{
    if (keep == lights.size())
        return true;
    // keep indexes the source list. The stream holds `emitted` shadow rows, fewer than
    // keep after a refused light.
    if (emitted == static_cast<size_t>(-1))
        emitted = keep;
    if (keep > lights.size() || emitted > stream.lights.size())
        return false;
    for (size_t i = keep; i < lights.size();)
    {
        const bool cube = lights[i]->flags.type == omni;
        append(lights[i], cube ? level_lighting::Kind::Point : level_lighting::Kind::Spot, 0u, cube);
        i += groupSize(lights, i, omni);
    }
    auto begin = stream.lights.begin() + static_cast<std::ptrdiff_t>(emitted);
    for (auto it = begin; it != stream.lights.end(); ++it)
        if (!std::isfinite(it->range))
            return false;
    std::stable_sort(begin, stream.lights.end(), [](const auto& a, const auto& b) {
        return a.kind != b.kind ? a.kind < b.kind : a.range > b.range;
    });
    return true;
}
} // namespace level_preview_lights
