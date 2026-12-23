#include "mini_test.h"

#include "../ogsr_engine/Include/immersion_replay_script.h"

#include <sstream>

using namespace immersion_replay;

TEST(ImmersionReplay, ParsesBomCommentsAndEveryCommand)
{
    std::istringstream input(
        "\xEF\xBB\xBF# sample\r\n"
        "fixed_dt 0.016666667\r\n"
        "settle 250\r\n"
        " cmd cfg_load pip_test # inline comment\r\n"
        " wait 10\r\n"
        " mouse -101 +27 0\r\n"
        " mouse_smooth 30 -9 125\r\n"
        " action wpn_zoom down\r\n"
        " marker aim, sweep \r\n"
        " action wpn_zoom up\r\n"
        " quit\r\n");
    Script script;
    std::string error;
    if (!ParseScript(input, script, error))
    {
        mini::Fail(__FILE__, __LINE__, error);
        return;
    }
    CHECK_NEAR(script.fixedDt, 0.016666667, 1e-12);
    CHECK_EQ(script.settleMs, 250u);
    CHECK_EQ(script.commands.size(), size_t{8});
    if (script.commands.size() != 8)
        return;

    CHECK(script.commands[0].op == Op::Console);
    CHECK_EQ(script.commands[0].text, "cfg_load pip_test");
    CHECK(script.commands[1].op == Op::Wait);
    CHECK_EQ(script.commands[1].ms, 10u);
    CHECK(script.commands[2].op == Op::Mouse);
    CHECK_EQ(script.commands[2].dx, -101);
    CHECK_EQ(script.commands[2].dy, 27);
    CHECK_EQ(script.commands[2].ms, 0u);
    CHECK(script.commands[3].op == Op::MouseSmooth);
    CHECK_EQ(script.commands[3].ms, 125u);
    CHECK(script.commands[4].op == Op::Down);
    CHECK_EQ(script.commands[4].text, "wpn_zoom");
    CHECK(script.commands[5].op == Op::Marker);
    CHECK_EQ(script.commands[5].text, "aim, sweep");
    CHECK(script.commands[6].op == Op::Up);
    CHECK(script.commands[7].op == Op::Quit);
}

TEST(ImmersionReplay, RejectsInvalidCommandsAndFixedStep)
{
    for (const char* text : {
        "wait 10\nfixed_dt 0.02", "fixed_dt nan", "fixed_dt -0.02", "wait -1", "wait 1 trailing",
        "mouse 2147483648 0 10", "mouse 0 0", "action wpn_zoom hold", "marker  # empty",
        "cmd", "quit 1", "bad_command"})
    {
        std::istringstream input(text);
        Script script;
        std::string error;
        CHECK(!ParseScript(input, script, error));
        CHECK(error.starts_with("line "));
    }
}

TEST(ImmersionReplay, ParsesKeyCursorAndGiveCommands)
{
    std::istringstream input(
        "key kB down\n"
        "key mouse1 up\n"
        "cursor 512 384\n"
        "give wpn_knife\n"
        "quit\n");
    Script script;
    std::string error;
    CHECK(ParseScript(input, script, error));
    CHECK_EQ(script.commands.size(), size_t{5});
    if (script.commands.size() != 5)
        return;
    CHECK(script.commands[0].op == Op::KeyDown);
    CHECK_EQ(script.commands[0].text, "kB");
    CHECK(script.commands[1].op == Op::KeyUp);
    CHECK_EQ(script.commands[1].text, "mouse1");
    CHECK(script.commands[2].op == Op::Cursor);
    CHECK_EQ(script.commands[2].dx, 512);
    CHECK_EQ(script.commands[2].dy, 384);
    CHECK(script.commands[3].op == Op::Give);
    CHECK_EQ(script.commands[3].text, "wpn_knife");
    CHECK(script.commands[4].op == Op::Quit);
}

TEST(ImmersionReplay, RejectsBadKeyCommands)
{
    for (const char* text : {
        // bad name
        "key not_a_real_key down", "key kB2 up", "key kB",
        // bad argument count
        "key", "key down", "key kB down extra",
        // bad state word
        "key kB hold", "key mouse1 press", "key kB DOWN"})
    {
        std::istringstream input(text);
        Script script;
        std::string error;
        CHECK(!ParseScript(input, script, error));
        CHECK(error.starts_with("line "));
    }

    // Key names are case-insensitive, as in keyname_to_ptr.
    std::istringstream lower("key kb down");
    Script script;
    std::string error;
    CHECK(ParseScript(lower, script, error));
}

TEST(ImmersionReplay, RejectsBadCursorAndGiveCommands)
{
    for (const char* text : {
        "cursor", "cursor 10", "cursor 10 20 30", "cursor left 20", "cursor 10 right",
        "give", "give wpn_knife extra", "give \"wpn_knife\""})
    {
        std::istringstream input(text);
        Script script;
        std::string error;
        CHECK(!ParseScript(input, script, error));
        CHECK(error.starts_with("line "));
    }
}

TEST(ImmersionReplay, UsesDefaultSettleAndAllowsRealTime)
{
    std::istringstream input("fixed_dt 0\nquit");
    Script script;
    std::string error;
    CHECK(ParseScript(input, script, error));
    CHECK_EQ(script.settleMs, 3000u);
    CHECK_EQ(script.fixedDt, 0.0);
}

TEST(ImmersionReplay, MouseRemaindersSumToExactSignedDelta)
{
    for (bool smooth : {false, true})
    {
        for (int total : {-101, -1, 0, 1, 101, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()})
        {
            int previous = 0;
            int sum = 0;
            for (double ms : {0., 8., 21.5, 37.25, 82., 99., 100.})
            {
                const int next = MousePosition(total, ms, 100, smooth);
                CHECK(total < 0 ? next <= previous : next >= previous);
                sum += next - previous;
                previous = next;
            }
            CHECK_EQ(sum, total);
            CHECK_EQ(MousePosition(total, 0, 0, smooth), total);
        }
    }
}

TEST(ImmersionReplay, SmoothMouseEasesInAndOut)
{
    CHECK_EQ(MousePosition(1000, 25, 100, false), 250);
    CHECK_EQ(MousePosition(1000, 25, 100, true), 156);
    CHECK_EQ(MousePosition(1000, 50, 100, true), 500);
    CHECK_EQ(MousePosition(1000, 75, 100, true), 844);
}

TEST(ImmersionReplay, StartupKeepsLoadOrStartWhenReplayAppended)
{
    CHECK_EQ(WithoutReplayOption(R"(load "Test save" -immersion_replay "Test Runs\test.imr")"), R"(load "Test save")");
    CHECK_EQ(WithoutReplayOption("start server(single/alife) -immersion_replay test.imr"), "start server(single/alife)");
    CHECK_EQ(WithoutReplayOption(R"(load "-immersion_replay")"), R"(load "-immersion_replay")");
    CHECK_EQ(WithoutReplayOption("load save"), "load save");
    const auto commandLine = R"("My Engine.exe" -immersion_replay "runs\load -start test.imr" -load save)";
    CHECK_EQ(WithoutReplayOption(commandLine), R"("My Engine.exe" -load save)");
}
