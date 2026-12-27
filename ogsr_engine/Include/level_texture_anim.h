#pragma once
// Animated (.seq) level textures: every frame is an ordinary catalog image and a lookup of the
// sequence's base id is redirected to the frame R4 binds at the same time. Claude Sonnet 5.6 (W4).
// Pure std, covered by tests/test_level_texture_anim.cpp.
#include <cstdint>
#include <numeric>
#include <vector>

#include "texture_meta.h"

namespace level_texture {

struct Animation {
    std::uint32_t base = 0;
    std::uint32_t msPerFrame = 0;
    bool cycled = false;
    std::vector<std::uint32_t> frames; // image ids in .seq order
};

// A sequence animates only if every frame is usable; otherwise its static image stays.
template <typename Frames, typename Usable>
bool allFrames(const Frames& frames, Usable usable) {
    for (const auto& frame : frames)
        if (!usable(frame))
            return false;
    return true;
}

class Animations {
public:
    void clear() {
        list_.clear();
        map_.clear();
    }

    // count = number of images in the table. False leaves the set unchanged.
    bool add(std::uint32_t count, const Animation& animation) {
        if (animation.base >= count || animation.msPerFrame == 0 || animation.frames.empty())
            return false;
        for (const std::uint32_t frame : animation.frames)
            if (frame >= count)
                return false;
        if (map_.size() != count) {
            map_.resize(count);
            std::iota(map_.begin(), map_.end(), 0u);
        }
        list_.push_back(animation);
        return true;
    }

    void select(std::uint32_t timeMs) {
        for (const Animation& animation : list_) {
            std::uint32_t frame = 0;
            if (texture_meta::sequenceFrameIndex(timeMs, animation.msPerFrame,
                    animation.frames.size(), animation.cycled, frame))
                map_[animation.base] = animation.frames[frame];
        }
    }

    std::uint32_t map(std::uint32_t id) const { return id < map_.size() ? map_[id] : id; }

private:
    std::vector<Animation> list_;
    std::vector<std::uint32_t> map_;
};

} // namespace level_texture
