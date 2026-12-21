#pragma once

#include <cmath>

#include "level_surface.h"

namespace level_pip_cutout {

// The ordinal-matched batch selects the native tree PSO. An invalid
// captured binder word rejects the draw rather than guessing a cutoff.
inline std::optional<float> selectAlphaRef(const level_view::View& view,
    const level_view::Draw& draw, const level_view::TreeBatch* tree,
    const level_surface::Binding& binding) noexcept
{
    const auto& liveAlphaRef = level_view::treeAlphaRef(view);
    if (!liveAlphaRef || !view.deferred || !view.foliage ||
        tree == nullptr || tree->ordinal != draw.ordinal || tree->instances.empty() ||
        binding.kind != level_surface::Kind::Cutout)
    {
        return binding.alphaRef;
    }

    const float alphaRef = *liveAlphaRef;
    if (!std::isfinite(alphaRef) || alphaRef < 0.f || alphaRef > 1.f)
        return std::nullopt;
    return alphaRef;
}

} // namespace level_pip_cutout
