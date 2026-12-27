#pragma once
// Animated (.seq) textures on static level surfaces. Every frame is an ordinary level texture,
// loaded with the level, and has its own material row: a copy of the animated material with
// that frame in place of the sequence's base image. A frame then only picks the row, so it
// uploads and allocates nothing. Standard library only, covered by
// tests/test_level_surface_anim.cpp. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

#include <cstddef>
#include <cstdint>
#include <vector>

#include "vk_ui_seq.h"

namespace level_surface_anim
{
struct Material
{
    uint32_t material = 0;            // the row draws name
    uint32_t image = 0;               // the sequence's base texture id
    vk_ui_seq::Sequence sequence;     // frames.size() == rows.size() == images.size()
    std::vector<uint32_t> rows, images; // per frame: material row and texture id
};

// Appends one row per frame for a material that uses the sequence's base image. False, with
// nothing changed, if the sequence and ids do not match.
template <class Binding>
bool add(std::vector<Binding>& materials, std::vector<Material>& animated, uint32_t material, uint32_t image,
    const vk_ui_seq::Sequence& sequence, const std::vector<uint32_t>& images)
{
    if (material >= materials.size() || images.empty() || images.size() != sequence.frames.size() ||
        !sequence.msPerFrame)
        return false;
    Material out{material, image, sequence, {}, images};
    const Binding base = materials[material];
    for (const uint32_t frame : images)
    {
        Binding row = base;
        for (auto& id : row.images)
            if (id == image)
                id = frame;
        out.rows.push_back(static_cast<uint32_t>(materials.size()));
        materials.push_back(row);
    }
    animated.push_back(std::move(out));
    return true;
}

// Points every draw of an animated material at the row of the frame R4 binds at timeMs, and
// with it the draw's hemisphere and gloss texture ids that named the base image. draws, hemi
// and gloss are ordinal-dense; hemi and gloss may be shorter.
template <class Draw, class Hemi, class Gloss>
void select(const std::vector<Material>& animated, uint32_t timeMs, std::vector<Draw>& draws,
    std::vector<Hemi>& hemi, std::vector<Gloss>& gloss)
{
    for (size_t i = 0; i < draws.size() && !animated.empty(); ++i)
        for (const Material& entry : animated)
        {
            if (draws[i].material != entry.material)
                continue;
            const size_t frame = vk_ui_seq::frameIndex(entry.sequence, timeMs);
            const uint32_t image = entry.images[frame];
            const auto swap = [&](uint32_t& id) {
                if (id == entry.image)
                    id = image;
            };
            draws[i].material = entry.rows[frame];
            if (i < hemi.size())
                swap(hemi[i].image);
            if (i < gloss.size())
            {
                for (uint32_t& id : gloss[i].images)
                    swap(id);
                swap(gloss[i].foliageNormal);
                swap(gloss[i].detailImage);
                swap(gloss[i].detailCorrection);
                swap(gloss[i].heightImage);
            }
            break;
        }
}
} // namespace level_surface_anim
