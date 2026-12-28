// Clock of a tutorial video on the Vulkan route: the sequence item starts, syncs and ends its movie;
// every other movie (menus) keeps the looped continual clock. std only, unit tested.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6).
#pragma once
#include <cstdint>

class CTheoraSurface;

namespace vk_sequence_movie
{
// Surface is CTheoraSurface: Play(looped, time), Stop(), playing.
template <class Surface>
struct Player
{
    Surface* prepared = nullptr; // movie of the shader set last; null for any other shader
    Surface* driven = nullptr;   // movie a sequence item owns
    Surface* retired = nullptr;  // released by its item: reload it on next use
    uint32_t time = 0;

    void capture(Surface*& item) { item = driven = prepared; }
    void play(Surface* item, bool looped, uint32_t at)
    {
        time = at;
        item->Play(looped, at);
    }
    void release(Surface*& item)
    {
        if (!item)
            return;
        if (driven == item)
            driven = nullptr;
        retired = item;
        item = nullptr;
    }
    uint32_t clock(const Surface* movie, uint32_t continual) const { return movie == driven ? time : continual; }
};

template <class Surface>
inline Player<Surface> shared; // one per program, not per translation unit
} // namespace vk_sequence_movie
