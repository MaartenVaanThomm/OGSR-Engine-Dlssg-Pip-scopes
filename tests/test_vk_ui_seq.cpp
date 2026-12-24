// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#include "../ogsr_engine/Include/vk_ui_seq.h"
#include "mini_test.h"

#include <algorithm>
#include <initializer_list>

TEST(VkUiSeq, ParsesPlainAndCycledFiles)
{
    vk_ui_seq::Sequence s;
    CHECK(vk_ui_seq::parse("10\r\n ui\\a \r\n\r\nui\\b\r\n", s));
    CHECK(!s.cycled);
    CHECK_EQ(s.msPerFrame, 100u);
    CHECK_EQ(s.frames.size(), size_t(2));
    CHECK_EQ(s.frames[0], std::string("ui\\a"));
    CHECK(vk_ui_seq::parse("CYCLED\n30\nui\\a", s));
    CHECK(s.cycled);
    CHECK_EQ(s.msPerFrame, 33u);
    CHECK_EQ(s.frames.size(), size_t(1));
}

TEST(VkUiSeq, RejectsMalformedFiles)
{
    vk_ui_seq::Sequence s;
    for (const char* text : {"", "cycled\n", "0\na\n", "-5\na\n", "fast\na\n", "1001\na\n", "10\n", "10\n  \n", "cycled\na\n"})
        CHECK(!vk_ui_seq::parse(text, s));
}

TEST(VkUiSeq, PicksFramesAtBoundariesAndWraps)
{
    vk_ui_seq::Sequence s;
    CHECK(vk_ui_seq::parse("10\na\nb\nc\n", s));
    CHECK_EQ(vk_ui_seq::frameIndex(s, 0), size_t(0));
    CHECK_EQ(vk_ui_seq::frameIndex(s, 99), size_t(0));
    CHECK_EQ(vk_ui_seq::frameIndex(s, 100), size_t(1));
    CHECK_EQ(vk_ui_seq::frameIndex(s, 299), size_t(2));
    CHECK_EQ(vk_ui_seq::frameIndex(s, 300), size_t(0));
}

TEST(VkUiSeq, CycledGoesForwardThenBack)
{
    vk_ui_seq::Sequence s;
    CHECK(vk_ui_seq::parse("cycled\n10\na\nb\nc\n", s));
    const size_t expected[] = {0, 1, 2, 2, 1, 0, 0, 1};
    for (uint32_t i = 0; i < 8; ++i)
        CHECK_EQ(vk_ui_seq::frameIndex(s, i * 100), expected[i]);
}

TEST(VkUiSeq, SequenceWinsOverDdsButNotOverMovies)
{
    const auto uses = [](std::initializer_list<std::string_view> files) {
        return vk_ui_seq::usesSequence(
            [&](std::string_view extension) { return std::find(files.begin(), files.end(), extension) != files.end(); });
    };
    CHECK(uses({".seq", ".dds"}));
    CHECK(uses({".seq"}));
    CHECK(!uses({".dds"}));
    CHECK(!uses({".ogm", ".seq", ".dds"}));
    CHECK(!uses({".avi", ".seq"}));
}
