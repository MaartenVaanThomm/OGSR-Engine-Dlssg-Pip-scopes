#pragma once
// The sun wind scan's decision over one level's branch wind shaders (M4 A2),
// std only. A level load starts a new Scan: none of the previous level's
// names or state reach it. Claude Sonnet 5.6 (W1).

#include <string>

namespace level_wind_scan
{

// Grass samples its own waves image, the one the detail blender binds
// (details_blend.s). Those shaders load after the texture catalog, so a level
// with grass and no branch wind shader names it here.
inline constexpr char kGrassWaves[] = "fx\\wind_wave";

struct Scan
{
    std::string name{};
    bool saw = false;

    // One branch shader's waves image. False: a second, different image.
    bool add(const std::string& waves)
    {
        if (!saw)
        {
            name = waves;
            saw = true;
            return true;
        }
        return name == waves;
    }
    // After the branch shaders: grass needs the image when none of them did.
    void addGrass(bool details)
    {
        if (!saw && details)
            add(kGrassWaves);
    }
    // Neither branch wind shader nor grass: the level needs no waves image.
    bool none() const noexcept { return !saw; }
};

} // namespace level_wind_scan
