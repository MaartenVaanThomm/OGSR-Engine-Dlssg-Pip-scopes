#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace level_pip_wind
{

enum class Variant { Unknown, Still, Trunk, Branch };
inline constexpr std::uint32_t unused = UINT32_MAX;

struct Binding
{
    std::string vertexShader;
    Variant variant = Variant::Unknown;
    bool currentConstants = false;
    std::uint32_t wavesStage = unused;
    std::string wavesName;
    std::uint32_t wavesImage = unused;
};

// Exact shipped normal-pass shader families for MAIN and PiP. The branch
// blender uses the trunk family at LQ. Its HQ flat branch has no shipped
// detail variant.
inline constexpr Variant classify(std::string_view name) noexcept
{
    constexpr std::string_view prefix = "deffer_tree";
    if (!name.starts_with(prefix))
        return Variant::Unknown;
    name.remove_prefix(prefix.size());

    Variant variant = Variant::Trunk;
    if (name.starts_with("_s_"))
    {
        variant = Variant::Still;
        name.remove_prefix(2);
    }
    else if (name.starts_with("_branch_"))
    {
        variant = Variant::Branch;
        name.remove_prefix(7);
    }

    if (name == "_flat" || name == "_bump-hq" || name == "_bump_d-hq" ||
        (variant != Variant::Branch &&
            (name == "_flat_d" || name == "_bump" || name == "_bump_d")))
        return variant;
    return Variant::Unknown;
}

inline constexpr bool moving(Variant variant) noexcept
{
    return variant == Variant::Trunk || variant == Variant::Branch;
}

inline const char* bindingError(const Binding& binding, bool currentWind,
    std::uint32_t currentImage) noexcept
{
    if (binding.vertexShader.empty())
        return "pip_wind_missing_vs";
    if (binding.variant == Variant::Unknown ||
        classify(binding.vertexShader) != binding.variant)
        return "pip_wind_unknown_vs";
    if (!moving(binding.variant))
        return nullptr;
    if (!binding.currentConstants)
        return "pip_wind_missing_vs_constants";
    if (!currentWind)
        return "pip_wind_missing_current";
    if (binding.variant == Variant::Branch)
    {
        if (binding.wavesStage == unused || binding.wavesName.empty())
            return "pip_wind_missing_s_waves";
        if (binding.wavesImage == unused)
            return "pip_wind_unmapped_s_waves";
        if (binding.wavesImage != currentImage)
            return "pip_wind_s_waves_mismatch";
    }
    return nullptr;
}

inline constexpr const char* variantName(Variant variant) noexcept
{
    switch (variant)
    {
    case Variant::Still: return "still";
    case Variant::Trunk: return "trunk";
    case Variant::Branch: return "branch";
    default: return "unknown";
    }
}

} // namespace level_pip_wind
