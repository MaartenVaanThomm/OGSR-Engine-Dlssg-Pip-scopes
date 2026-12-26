#pragma once
// Scalar words of one deferred model binding: the same answer as
// level_model_surface::validateBinding for all 12 modes
// (tests/test_vk_model_binding.cpp). Device-free.

#include <cmath>
#include <cstdint>

#include "level_model_surface.h"
#include "vk_deferred_packet.h"

namespace gamevk
{
// The exact validateBinding scalar rules, on the non-owning packet words:
// known mode, hands pairing, material in [0, 4/3], finite non-negative
// hemisphere weights, scale, parallax and alphaRef per-mode rules with the
// exact zero fields elsewhere, PN tessellation words with the perspective
// contract, and the replica row-count bounds. Image-slot pattern and
// geometry-hash rules stay with the caller.
inline bool bindingScalarsValid(const vk_game::DeferredModelBinding& binding, bool hands,
    uint64_t replicaRows)
{
    const level_model_surface::Mode mode =
        static_cast<level_model_surface::Mode>(binding.mode);
    if (level_model_surface::stageCount(mode) == 0)
        return false; // unknown mode word
    const bool wantsHands =
        binding.mode == static_cast<uint32_t>(level_model_surface::Mode::Hud) ||
        binding.mode == static_cast<uint32_t>(level_model_surface::Mode::HudPN) ||
        binding.mode == static_cast<uint32_t>(level_model_surface::Mode::HudFlat);
    if (hands != wantsHands)
        return false;
    if (!std::isfinite(binding.material) || binding.material < 0.0f ||
        binding.material > 4.0f / 3.0f)
        return false;
    for (uint32_t i = 0; i < 3u; ++i)
    {
        if (!std::isfinite(binding.positive[i]) || binding.positive[i] < 0.0f)
            return false;
        if (!std::isfinite(binding.negative[i]) || binding.negative[i] < 0.0f)
            return false;
    }
    if (mode == level_model_surface::Mode::DetailClassic || mode == level_model_surface::Mode::ColorClassic ||
        mode == level_model_surface::Mode::DetailPN || mode == level_model_surface::Mode::FlatDetail)
    {
        if (!std::isfinite(binding.scale) || binding.scale <= 0.0f)
            return false;
    }
    else if (binding.scale != 0.0f)
    {
        return false;
    }
    if (mode == level_model_surface::Mode::Classic || mode == level_model_surface::Mode::DetailClassic ||
        mode == level_model_surface::Mode::ColorClassic)
    {
        if (!std::isfinite(binding.parallax) || binding.parallax < 0.0f ||
            binding.parallax > 0.5f)
            return false;
    }
    else if (binding.parallax != 0.0f)
    {
        return false;
    }
    const bool foliage = mode == level_model_surface::Mode::ArefFoliage;
    if (foliage)
    {
        if (binding.material != 0.15f || !std::isfinite(binding.foliageGloss) ||
            binding.foliageGloss < 0.0f || binding.foliageGloss > 1.0f ||
            !std::isfinite(binding.wetness) || binding.wetness < 0.0f || binding.wetness > 1.0f)
            return false;
    }
    else if (binding.foliageGloss != 0.0f || binding.wetness != 0.0f)
    {
        return false;
    }
    if (mode == level_model_surface::Mode::Aref || foliage)
    {
        if (!std::isfinite(binding.alphaRef) || binding.alphaRef < 0.0f ||
            binding.alphaRef > 1.0f)
            return false;
    }
    else if (binding.alphaRef != 0.0f)
    {
        return false;
    }
    if (level_model_surface::isPN(mode))
    {
        if (!std::isfinite(binding.tessLod) || binding.tessLod < 0.09f ||
            binding.tessLod > 1.0f)
            return false;
        for (uint32_t i = 0; i < 16u; ++i)
        {
            if (!std::isfinite(binding.tessProjection[i]))
                return false;
        }
        if (!(binding.tessProjection[0] > 0.0f) ||
            !(binding.tessProjection[5] > 0.0f))
            return false;
        if (!(std::fabs(static_cast<double>(binding.tessProjection[11]) - 1.0) <= 1e-4))
            return false;
        if (!(binding.tessProjection[14] < 0.0f))
            return false;
        if (!(binding.tessProjection[15] == 0.0f))
            return false;
    }
    else
    {
        if (binding.tessLod != 0.0f)
            return false;
        for (uint32_t i = 0; i < 16u; ++i)
        {
            if (binding.tessProjection[i] != 0.0f)
                return false;
        }
    }
    if (replicaRows < 1u || replicaRows > level_model_surface::maxVertices)
        return false;
    return true;
}
} // namespace gamevk
