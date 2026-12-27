#pragma once
// N7 V6: content R4 draws and the Vulkan route leaves out, named once in the log so
// that a scored run is refused (score_v5.py rejects any "NOT DRAWN" line). Std only:
// the predicates and the line are tested by tests/test_vk_not_drawn.cpp.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_set>

namespace vk_not_drawn {

// S08: priority-0 passes above 0 (only pass 0 is collected).
inline bool laterPass(unsigned pass, std::size_t items, std::size_t trees) { return pass > 0 && (items > 0 || trees > 0); }
// S09: instanced trees of a priority-1 group (the forward walk reads items only).
inline bool forwardTrees(std::size_t trees) { return trees > 0; }
// L02: an opaque dynamic leaf that is no skeleton part (neither producer takes it).
inline bool nonSkeletalLeaf(bool skeletonType) { return !skeletonType; }
// S05: R4 projects the spot's texture without shadows too; native only in the shadowed
// branch. Whiteness of the texture is not detected; the default spot texture is not white.
inline bool unshadowedSpot(bool spot, std::uint32_t shadow, float r, float g, float b)
{
    return spot && shadow == 0 && (r > 0.f || g > 0.f || b > 0.f);
}
// S22: above low sun quality R4 also softens local shadows; native takes one tap.
inline bool localSoftShadow(std::uint32_t sunQuality, std::uint32_t shadow) { return sunQuality > 0 && shadow != 0; }

// S21: R4 applies r__tf_aniso and r__tf_mipbias each frame; the route keeps the sampler the
// level's textures were begun with (loadedAniso 0: none yet). current is clamped like the loader's.
inline bool filterStale(std::uint32_t loadedAniso, float loadedBias, int currentAniso, float currentBias)
{
    const int aniso = currentAniso < 1 ? 1 : (currentAniso > 16 ? 16 : currentAniso);
    return loadedAniso != 0 && (loadedAniso != static_cast<std::uint32_t>(aniso) || loadedBias != currentBias);
}

inline std::string line(const char* what, const char* detail)
{
    std::string text = "R5VK collect NOT DRAWN ";
    text += what;
    if (detail && *detail)
    {
        text += ' ';
        text.append(detail, std::char_traits<char>::length(detail) < 96 ? std::char_traits<char>::length(detail) : 96);
    }
    return text;
}

// True when the filter-change line is due. The row is cleared while the setting is at the
// level's value, so leaving it again warns again.
template <class Row>
inline bool filterWarning(Row& row, std::uint32_t loadedAniso, float loadedBias, int currentAniso, float currentBias,
    std::string& out)
{
    if (!filterStale(loadedAniso, loadedBias, currentAniso, currentBias))
    {
        row.clear();
        return false;
    }
    char detail[96];
    std::snprintf(detail, sizeof(detail), "aniso=%d bias=%g, level has %u %g; reload the level", currentAniso,
        currentBias, loadedAniso, loadedBias);
    out = line("texture_filter_change", detail);
    return row.changed(out);
}

// True the first time for a line, for at most 64 distinct lines (render thread only).
inline bool firstTime(const std::string& text)
{
    static std::unordered_set<std::string> seen;
    return seen.size() < 64u && seen.insert(text).second;
}

} // namespace vk_not_drawn
