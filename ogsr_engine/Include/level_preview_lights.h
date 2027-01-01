#pragma once
// Interactive local shadow budget by GPT-6.3 Astra (Codex).
#include "level_lighting.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace level_preview_lights
{
// Both producers see the same stable range order. Keep a prefix ending
// between lights, never between faces of one point light. Replay leaves
// the list intact for the original strict volume-count check.
template<class List>
bool shadowPrefix(const List& lights, bool interactive, size_t limit,
    uint32_t omni, uint32_t spot, size_t& keep)
{
    keep = lights.size();
    if (!interactive || keep <= limit)
        return true;

    size_t prefix = 0;
    for (size_t i = 0; i < lights.size();)
    {
        const auto* first = lights[i];
        if (!first || !first->flags.bShadow)
            return false;
        const bool cube = first->flags.type == omni;
        if (!cube && first->flags.type != spot)
            return false;
        const size_t count = cube ? 6u : 1u;
        if (lights.size() - i < count)
            return false;
        // light::export_to emits +X, -X, +Y, -Y, +Z, -Z consecutively.
        // Equal ranges remain consecutive through light_Package::sort.
        if (cube)
            for (size_t f = 0; f < count; ++f)
            {
                const auto* face = lights[i + f];
                const float sign = (f & 1u) ? -1.f : 1.f;
                if (!face || !face->flags.bShadow || face->flags.type != omni ||
                    face->direction.x != (f < 2 ? sign : 0.f) ||
                    face->direction.y != (f / 2 == 1 ? sign : 0.f) ||
                    face->direction.z != (f >= 4 ? sign : 0.f) ||
                    face->range != first->range ||
                    face->position.x != first->position.x || face->position.y != first->position.y ||
                    face->position.z != first->position.z || face->color.r != first->color.r ||
                    face->color.g != first->color.g || face->color.b != first->color.b)
                    return false;
            }
        i += count;
        if (i <= limit)
            prefix = i;
    }
    keep = prefix;
    return true;
}

// Rebuild one direct point per complete cube from the original RGB and
// range. Never sum six faces or modify any of the engine light objects.
template<class List, class Append>
bool appendOverflow(const List& lights, size_t keep, uint32_t omni,
    level_lighting::Stream& stream, Append append)
{
    if (keep == lights.size())
        return true;
    if (keep > lights.size() || keep > stream.lights.size())
        return false;
    for (size_t i = keep; i < lights.size();)
    {
        const bool cube = lights[i]->flags.type == omni;
        append(lights[i], cube ? level_lighting::Kind::Point : level_lighting::Kind::Spot, 0u, cube);
        i += cube ? 6u : 1u;
    }
    auto begin = stream.lights.begin() + static_cast<std::ptrdiff_t>(keep);
    for (auto it = begin; it != stream.lights.end(); ++it)
        if (!std::isfinite(it->range))
            return false;
    std::stable_sort(begin, stream.lights.end(), [](const auto& a, const auto& b) {
        return a.kind != b.kind ? a.kind < b.kind : a.range > b.range;
    });
    return true;
}
} // namespace level_preview_lights
