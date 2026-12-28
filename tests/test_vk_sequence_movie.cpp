// Author: Claude Sonnet 5.6 (claude-sonnet-5-6)
#include "mini_test.h"

#include "../ogsr_engine/Include/vk_sequence_movie.h"

namespace
{
// Start, update and end as CTheoraSurface does them.
struct Movie
{
    bool playing = false, looped = false;
    uint32_t start = 0, position = 0, total = 1000, calls = 0;
    void Play(bool loop, uint32_t at) { playing = true, looped = loop, start = at, ++calls; }
    void Stop() { playing = false, ++calls; }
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
using Player = vk_sequence_movie::Player<Movie>;
} // namespace

TEST(vk_sequence_movie, starts_syncs_and_ends)
{
    Player player;
    Movie movie, menu;
    movie.Play(true, 5000); // as PrepareMovie loads it
    player.prepared = &movie;

    uint32_t item = player.capture();
    CHECK(player.get(item) == &movie);
    player.stop(item); // CUISequenceVideoItem::OnRender
    CHECK(!player.playing(item));

    player.play(item, false, 0); // sound start, sync time 0
    player.sync(item, 400);      // the sound's play time
    movie.Update(player.clock(&movie, 90000));
    CHECK(player.playing(item));
    CHECK(movie.position == 400);
    CHECK(player.clock(&menu, 90000) == 90000);

    player.sync(item, 1000);
    movie.Update(player.clock(&movie, 90000));
    CHECK(!player.playing(item)); // not looped: a silent item ends here

    player.release(item);
    CHECK(item == 0);
    CHECK(player.clock(&movie, 90000) == 90000);
    CHECK(player.takeReleased(&movie));
}

TEST(vk_sequence_movie, needs_a_movie_shader)
{
    Player player;
    uint32_t item = player.capture();
    CHECK(item == 0);
    CHECK(player.get(item) == nullptr);
    player.release(item);
    CHECK(player.released.empty());
}

TEST(vk_sequence_movie, clear_during_play_leaves_no_movie)
{
    Player player;
    Movie movie;
    player.prepared = &movie;
    uint32_t item = player.capture();
    player.play(item, false, 10);

    player.clear();
    movie = {}; // stands for freed memory: nothing below may touch it
    CHECK(player.get(item) == nullptr);
    CHECK(!player.playing(item));
    player.play(item, false, 20);
    player.sync(item, 30);
    player.stop(item);
    player.release(item);
    CHECK(!movie.playing);
    CHECK(movie.calls == 0);
    CHECK(player.released.empty());
}

TEST(vk_sequence_movie, old_number_is_rejected_by_a_new_movie_at_the_same_address)
{
    Player player;
    Movie movie;
    player.prepared = &movie;
    uint32_t old = player.capture();
    player.clear();
    player.prepared = &movie; // reloaded where the old one was
    const uint32_t current = player.capture();
    CHECK(current != old);
    CHECK(player.get(old) == nullptr);
    player.stop(old);
    player.release(old);
    CHECK(player.get(current) == &movie);
    CHECK(player.released.empty());
}

TEST(vk_sequence_movie, two_finished_videos_are_both_reloaded)
{
    Player player;
    Movie first, second;
    player.prepared = &first;
    uint32_t item = player.capture();
    player.release(item);
    player.prepared = &second;
    item = player.capture();
    player.release(item);
    CHECK(player.takeReleased(&first));
    CHECK(player.takeReleased(&second));
    CHECK(!player.takeReleased(&first));
}
