// Clock of a tutorial video on the Vulkan route: the sequence item starts, syncs and ends its movie;
// every other movie (menus) keeps the looped continual clock. std only, unit tested.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6).
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

class CTheoraSurface;

namespace vk_sequence_movie
{
// Surface is CTheoraSurface: Play(looped, time), Stop(), playing.
// An item holds a number, never a surface pointer: clear() frees the surfaces under it, and a number
// from before it is never handed out again, so a new surface at the old address does not match.
// One video item at a time: a second start_tutorial moves the first sequencer to g_tutorial2, which
// CGamePersistent::OnFrame destroys at the next frame (GamePersistent.cpp:530).
template <class Surface>
struct Player
{
    Surface* prepared = nullptr;           // movie of the shader set last; null for any other shader
    Surface* driven = nullptr;             // movie of the item holding number `serial`
    std::vector<const Surface*> released;  // released by their items: reload each on next use
    uint32_t serial = 0;
    uint32_t time = 0;

    uint32_t capture()
    {
        if (!prepared)
            return 0;
        driven = prepared;
        return ++serial;
    }
    Surface* get(uint32_t id) const { return id && id == serial ? driven : nullptr; }
    void play(uint32_t id, bool looped, uint32_t at)
    {
        if (Surface* movie = get(id))
        {
            time = at;
            movie->Play(looped, at);
        }
    }
    void sync(uint32_t id, uint32_t at)
    {
        if (get(id))
            time = at;
    }
    void stop(uint32_t id)
    {
        if (Surface* movie = get(id))
            movie->Stop();
    }
    bool playing(uint32_t id) const
    {
        const Surface* movie = get(id);
        return movie && movie->playing;
    }
    void release(uint32_t& id)
    {
        if (Surface* movie = get(id))
        {
            released.push_back(movie);
            driven = nullptr;
        }
        id = 0;
    }
    bool takeReleased(const Surface* movie)
    {
        const auto at = std::find(released.begin(), released.end(), movie);
        if (at == released.end())
            return false;
        released.erase(at);
        return true;
    }
    // Every surface is gone. The numbers go on counting.
    void clear()
    {
        prepared = driven = nullptr;
        released.clear();
    }
    uint32_t clock(const Surface* movie, uint32_t continual) const { return movie == driven ? time : continual; }
};

template <class Surface>
inline Player<Surface> shared; // one per program, not per translation unit
} // namespace vk_sequence_movie
