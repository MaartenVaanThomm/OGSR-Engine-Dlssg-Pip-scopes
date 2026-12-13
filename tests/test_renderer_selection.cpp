#include "mini_test.h"

#include "../ogsr_engine/Include/renderer_selection.h"

#include <initializer_list>
#include <string>
#include <vector>

namespace
{
renderer_selection::Selection Parse(std::initializer_list<const wchar_t*> args)
{
    std::vector<const wchar_t*> argv(args);
    return renderer_selection::parse(argv.data(), static_cast<int>(argv.size()));
}
}

TEST(RendererSelection, DefaultIsR4)
{
    const auto sel = Parse({});
    CHECK(!sel.r4 && !sel.r5 && !sel.native);
    CHECK(!sel.yard && !sel.timeline);
    CHECK(!sel.invalid && !sel.missing_value);
    CHECK(!renderer_selection::is_conflict(sel));
    CHECK_EQ(renderer_selection::renderer_number(sel), 4);
    CHECK(std::string(renderer_selection::requested_name(sel)) == "renderer_r4");
}

TEST(RendererSelection, LegacyFlags)
{
    const auto r4 = Parse({L"-r4"});
    CHECK(r4.r4 && !r4.r5 && !r4.native);
    CHECK(!renderer_selection::is_conflict(r4));
    CHECK_EQ(renderer_selection::renderer_number(r4), 4);

    const auto r5 = Parse({L"-r5"});
    CHECK(r5.r5 && !r5.r4 && !r5.native);
    CHECK(!renderer_selection::is_conflict(r5));
    CHECK_EQ(renderer_selection::renderer_number(r5), 5);
    CHECK(std::string(renderer_selection::requested_name(r5)) == "renderer_r5");
}

TEST(RendererSelection, FlagsAreCaseInsensitive)
{
    CHECK(Parse({L"-R4"}).r4);
    CHECK(Parse({L"-R5"}).r5);
    CHECK(Parse({L"-R5_NATIVE"}).native);
    CHECK(Parse({L"-RENDERER", L"Renderer_R5_Native"}).native);
    CHECK(Parse({L"-Renderer", L"RENDERER_R4"}).r4);
}

TEST(RendererSelection, RendererValues)
{
    CHECK(Parse({L"-renderer", L"renderer_r4"}).r4);
    CHECK(Parse({L"-renderer", L"renderer_r5"}).r5);
    const auto native = Parse({L"-renderer", L"renderer_r5_native"});
    CHECK(native.native);
    CHECK(!renderer_selection::is_conflict(native));
    CHECK_EQ(renderer_selection::renderer_number(native), 5);
    CHECK(std::string(renderer_selection::requested_name(native)) == "renderer_r5_native");
}

TEST(RendererSelection, NativeFlagKeepsRenderer5)
{
    const auto sel = Parse({L"-r5_native"});
    CHECK(sel.native && !sel.r4 && !sel.r5);
    CHECK(!renderer_selection::is_conflict(sel));
    CHECK_EQ(renderer_selection::renderer_number(sel), 5);
    CHECK(std::string(renderer_selection::requested_name(sel)) == "renderer_r5_native");
}

TEST(RendererSelection, NativeConflicts)
{
    CHECK(renderer_selection::is_conflict(Parse({L"-r5_native", L"-r4"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-r5_native", L"-r5"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-renderer", L"renderer_r5_native", L"-r5"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-renderer", L"renderer_r5_native", L"-r4"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-r5_native", L"-r5_yard"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-r5_native", L"-r5_yard_test"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-r5_native", L"-r5_yard_bench"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-r5_native", L"-r5_timeline"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-renderer", L"renderer_r5_native", L"-r5_yard_test"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-renderer", L"renderer_r5_native", L"-R5_TIMELINE"})));
}

TEST(RendererSelection, LegacyConflictPreserved)
{
    CHECK(renderer_selection::is_conflict(Parse({L"-r4", L"-r5"})));
    CHECK(renderer_selection::is_conflict(Parse({L"-renderer", L"renderer_r4", L"-r5"})));
}

TEST(RendererSelection, YardWithCompatIsNotAConflict)
{
    const auto sel = Parse({L"-r5", L"-r5_yard_test"});
    CHECK(sel.r5 && sel.yard && !sel.native);
    CHECK(!renderer_selection::is_conflict(sel));
    CHECK_EQ(renderer_selection::renderer_number(sel), 5);
}

TEST(RendererSelection, InvalidValuesConflict)
{
    const auto unknown = Parse({L"-renderer", L"renderer_r6"});
    CHECK(unknown.invalid);
    CHECK(renderer_selection::is_conflict(unknown));

    const auto missing = Parse({L"-renderer"});
    CHECK(missing.missing_value);
    CHECK(renderer_selection::is_conflict(missing));
}

TEST(RendererSelection, UnrelatedSwitchesAreIgnored)
{
    const auto sel = Parse({L"-r5", L"-nosound", L"-dxdbg"});
    CHECK(sel.r5 && !sel.native && !sel.invalid && !sel.missing_value);
    CHECK(!renderer_selection::is_conflict(sel));
}
