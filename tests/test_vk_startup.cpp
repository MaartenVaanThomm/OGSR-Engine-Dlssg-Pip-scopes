#include "mini_test.h"
#include "../ogsr_engine/Include/vk_startup_options.h"

#include <initializer_list>

namespace
{
using vk_startup::Mode;

vk_startup::Options Select(std::initializer_list<const wchar_t*> args)
{
    return vk_startup::Select(args.begin(), static_cast<int>(args.size()));
}
}

TEST(VkStartup, LeavesDefaultAndExplicitR4OnTheExistingPath)
{
    CHECK(Select({}).mode == Mode::r4);
    CHECK(Select({L"-r4", L"-start", L"server(escape)"}).mode == Mode::r4);
    CHECK(Select({L"-renderer", L"renderer_r4"}).mode == Mode::r4);
    CHECK(Select({L"-f", L"config -renderer_r5_vk.ltx", L"-renderer_r5_vk_extra"}).mode == Mode::r4);
}

TEST(VkStartup, ExplicitGameSelectionAllowsNormalStartup)
{
    const auto request = Select({L"-renderer_r5_vk", L"-start", L"server(escape)", L"-vk_controls", L"-vk_validation"});
    CHECK(request.mode == Mode::game);
    CHECK(request.error == nullptr);
    CHECK(request.validation);
    CHECK(request.controls);
    CHECK(!request.startupOnly);
    CHECK(Select({L"-renderer_r5_vk", L"-load", L"save"}).mode == Mode::game);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_startup_only"}).startupOnly);
}

TEST(VkStartup, YardRemainsAnExplicitIndependentMode)
{
    CHECK(Select({L"-r5_yard", L"-renderer_r5_vk", L"-vk_validation", L"-vk_test"}).mode == Mode::yard);
    CHECK(Select({L"-r5_yard"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-r5_yard", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-r5_yard", L"-load", L"save"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-r5_yard", L"-vk_startup_only"}).mode == Mode::invalid);
}

TEST(VkStartup, MixedRendererSelectionsFailBeforeDeviceCreation)
{
    CHECK(Select({L"-r4", L"-renderer_r5_vk"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-renderer", L"renderer_r4"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-r5_native"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-r5", L"-r5_yard"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_controls"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_startup_only"}).mode == Mode::invalid);
}

TEST(VkStartup, ProbeRemainsHeadlessAndRejectsMixedStartup)
{
    CHECK(Select({L"-vk_level_probe", L"escape", L"-vk_level_probe_dump"}).mode == Mode::probe);
    CHECK(Select({L"-vk_level_probe_dump"}).mode == Mode::probe);
    CHECK(Select({L"-vk_level_probe", L"escape", L"-renderer_r5_vk"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_level_probe", L"escape", L"-r5_yard"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_level_probe", L"escape", L"-start", L"server(escape)"}).mode == Mode::invalid);
}

TEST(VkStartup, WorldDiagnosticRequiresVulkanLevel)
{
    CHECK(!Select({L"-renderer_r5_vk", L"-load", L"test"}).world);
    CHECK(Select({L"-renderer_r5_vk", L"-load", L"test", L"-vk_world"}).world);
    CHECK(Select({L"-load", L"test", L"-vk_world"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_startup_only"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-r5_yard"}).mode == Mode::invalid);
}
