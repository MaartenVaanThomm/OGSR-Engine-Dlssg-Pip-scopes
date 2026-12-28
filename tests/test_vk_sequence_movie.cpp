// Author: Claude Sonnet 5.6 (claude-sonnet-5-6)
#include "mini_test.h"

#include "../ogsr_engine/Include/vk_sequence_movie.h"

namespace
{
// Start, update and end as CTheoraSurface does them.
struct Movie
{
    bool playing = false, looped = false;
    uint32_t start = 0, position = 0, total = 1000;
    void Play(bool loop, uint32_t at) { playing = true, looped = loop, start = at; }
    void Stop() { playing = false; }
    void Update(uint32_t now)
    {
        if (!playing)
            return;
        position = now - start;
        if (position >= total)
        {
            if (looped)
                start += total, position -= total;
            else
                Stop();
        }
    }
};
} // namespace

TEST(vk_sequence_movie, starts_syncs_and_ends)
{
    vk_sequence_movie::Player<Movie> player;
    Movie movie, menu;
    movie.Play(true, 5000); // as PrepareMovie loads it
    player.prepared = &movie;

    Movie* item = nullptr;
    player.capture(item);
    CHECK(item == &movie);
    item->Stop(); // CUISequenceVideoItem::OnRender
    CHECK(!item->playing);

    player.play(item, false, 0); // sound start, sync time 0
    player.time = 400;           // video_Sync with the sound's play time
    movie.Update(player.clock(&movie, 90000));
    CHECK(movie.playing);
    CHECK(movie.position == 400);
    CHECK(player.clock(&menu, 90000) == 90000);

    player.time = 1000;
    movie.Update(player.clock(&movie, 90000));
    CHECK(!movie.playing); // not looped: a silent item ends here

    player.release(item);
    CHECK(item == nullptr);
    CHECK(player.retired == &movie);
    CHECK(player.clock(&movie, 90000) == 90000);
}

TEST(vk_sequence_movie, needs_a_movie_shader)
{
    vk_sequence_movie::Player<Movie> player;
    Movie* item = nullptr;
    player.capture(item);
    CHECK(item == nullptr);
    player.release(item);
    CHECK(player.retired == nullptr);
}
