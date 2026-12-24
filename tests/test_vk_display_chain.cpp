// The CPU chain of the display_chain pass: its planted history faults move the
// expected exposure scale beyond the tolerance. No GPU.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/display_chain_fixture.h"

namespace fx = chain_fixture;

TEST(VkDisplayChain, history_faults_move_the_scale)
{
    // The pass's frames up to the generation change: 1.0, .3, 1.6, a dropped
    // frame, then .6.
    fx::History history;
    for (const float level : {1.f, .3f, 1.6f})
    {
        fx::frame(history, fx::width, fx::height, level, true);
        history.current ^= 1;
    }
    fx::History good = history, committed = history, restarted{};
    committed.current ^= 1;
    const float want = fx::frame(good, fx::width, fx::height, .6f, false).scale;
    const float dropped = fx::frame(committed, fx::width, fx::height, .6f, false).scale;
    const float reset = fx::frame(restarted, fx::width, fx::height, .6f, false).scale;
    CHECK(std::fabs(dropped - want) > 4 * .01f * want);
    CHECK(std::fabs(reset - want) > 4 * .01f * want);
}

TEST(VkDisplayChain, resize_restarts_the_history)
{
    fx::History history;
    for (const float level : {1.f, .3f, 1.6f})
    {
        fx::frame(history, fx::width, fx::height, level, true);
        history.current ^= 1;
    }
    fx::History fresh{};
    const float kept = fx::frame(history, fx::smallWidth, fx::smallHeight, 1.2f, true).scale;
    const float restarted = fx::frame(fresh, fx::smallWidth, fx::smallHeight, 1.2f, true).scale;
    CHECK(std::fabs(kept - restarted) > 4 * .01f * restarted);
}
