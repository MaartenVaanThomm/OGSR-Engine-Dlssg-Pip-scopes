// 2E UI negative-control tests by Claude Sonnet 5.6.
#include "mini_test.h"
#include "../ogsr_engine/Include/r5_ui_neg.h"

namespace {
std::vector<level_ui::Draw> sample()
{
    std::vector<level_ui::Draw> draws(3);
    draws[0].name = "ui\\ui_common";
    draws[1].name = "ui\\ui_cursor";
    draws[2].name = "ui\\ui_font_letterica18";
    return draws;
}
}

TEST(UiNegative, DefaultKeepsEveryDraw)
{
    const wchar_t* argv[]{L"x", L"-level_ui"};
    r5_ui_neg::Options options;
    CHECK(r5_ui_neg::parse(2, argv, options));
    CHECK(!options.any());
    auto draws = sample();
    CHECK_EQ(r5_ui_neg::apply(options, draws), size_t(0));
    CHECK_EQ(draws.size(), size_t(3));
}

TEST(UiNegative, DropRemovesOnlyTheNamedWidget)
{
    const wchar_t* argv[]{L"x", L"-r5_ui_drop", L"UI_Cursor"};
    r5_ui_neg::Options options;
    CHECK(r5_ui_neg::parse(3, argv, options));
    auto draws = sample();
    CHECK_EQ(r5_ui_neg::apply(options, draws), size_t(1));
    CHECK_EQ(draws.size(), size_t(2));
}

TEST(UiNegative, BlankAndSwitches)
{
    const wchar_t* argv[]{L"x", L"-r5_ui_blank", L"-r5_ui_freeze", L"-r5_ui_noload"};
    r5_ui_neg::Options options;
    CHECK(r5_ui_neg::parse(4, argv, options));
    CHECK(options.blank && options.freeze && options.noLoading);
    auto draws = sample();
    CHECK_EQ(r5_ui_neg::apply(options, draws), size_t(3));
}

TEST(UiNegative, DropNeedsAValue)
{
    const wchar_t* argv[]{L"x", L"-r5_ui_drop", L"-level_ui"};
    r5_ui_neg::Options options;
    CHECK(!r5_ui_neg::parse(3, argv, options));
    CHECK(!r5_ui_neg::parse(2, argv, options));
}
