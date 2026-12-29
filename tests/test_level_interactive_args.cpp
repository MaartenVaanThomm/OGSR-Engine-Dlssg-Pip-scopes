#include "mini_test.h"

#include "../ogsr_engine/Include/level_interactive_args.h"

#include <initializer_list>
#include <vector>

namespace {
std::wstring Why(std::initializer_list<std::wstring_view> args)
{
    const std::vector<std::wstring_view> list(args);
    return level_interactive_args::refusal(list);
}
} // namespace

TEST(LevelInteractiveArgs, AcceptedOrNotAsked)
{
    CHECK(Why({}).empty());
    CHECK(Why({L"-r5_native", L"-immersion_reference"}).empty());
    CHECK(Why({L"-n7_interactive", L"-r5_native", L"-level_fx", L"-level_ui"}).empty());
}

TEST(LevelInteractiveArgs, NamesTheFirstFault)
{
    CHECK(Why({L"-n7_interactive", L"-n7_interactive"}) == L"repeated=-n7_interactive");
    CHECK(Why({L"-n7_interactive", L"-level_fx", L"-level_ui"}) == L"missing=-r5_native");
    CHECK(Why({L"-n7_interactive", L"-r5_native", L"-level_ui"}) == L"missing=-level_fx");
    CHECK(Why({L"-n7_interactive", L"-r5_native", L"-level_fx"}) == L"missing=-level_ui");
    CHECK(Why({L"-n7_interactive", L"-r5_native", L"-level_fx", L"-level_ui", L"-level_live_dir"}) ==
        L"conflict=-level_live_dir");
    CHECK(Why({L"-n7_interactive", L"-immersion_play", L"-level_ui_frames"}) == L"conflict=-immersion_play");
}
