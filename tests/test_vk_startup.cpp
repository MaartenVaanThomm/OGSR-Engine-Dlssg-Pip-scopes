#include "mini_test.h"
#include "../ogsr_engine/Include/vk_startup_options.h"

#include <initializer_list>

// N4.1 -vk_textures selection tests by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.2 paired reduced surface selection tests by Amazon Ergo 1.0 (Bedrock US),
// model ID us.amazon.ergo-1.0, provider amazon-bedrock, December 2026.
// N4.3 foliage pairing tests by Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0;
// provider: amazon-bedrock), 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock).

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
    CHECK(!Select({}).surface);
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

TEST(VkStartup, WorldReferenceAndCamerasAreExplicit)
{
    CHECK(Select({L"-world_indoor", L"-start"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_world", L"-renderer_r5_vk", L"-load"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_world", L"-load", L"-world_doorway", L"-world_indoor"}).mode == Mode::invalid);
    const auto r4 = Select({L"-r4_world", L"-start", L"-world_doorway"});
    CHECK(r4.mode == Mode::r4 && r4.reference && !r4.world && r4.pose == 1);
    const auto vk = Select({L"-renderer_r5_vk", L"-vk_world", L"-start", L"-world_indoor"});
    CHECK(vk.mode == Mode::game && !vk.reference && vk.world && vk.pose == 2);
}

TEST(VkStartup, WorldFaultsRequireControlsAndFixedOutdoorPose)
{
    CHECK(Select({L"-vk_world_omit"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_world_shift", L"-load"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_controls", L"-vk_world_omit", L"-world_indoor", L"-load"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_controls", L"-vk_world_omit", L"-vk_world_shift", L"-load"}).mode == Mode::invalid);
    const auto omit = Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_controls", L"-vk_world_omit", L"-load"});
    CHECK(omit.mode == Mode::game && omit.omitDraw && !omit.shiftTransform);
    const auto shift = Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_controls", L"-vk_world_shift", L"-load"});
    CHECK(shift.mode == Mode::game && !shift.omitDraw && shift.shiftTransform);
}

TEST(VkStartup, LiveRouteAndReloadAreExplicit)
{
    CHECK(Select({L"-vk_live"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_live", L"-world_indoor", L"-load"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_live", L"-vk_world_reload", L"-load"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_controls", L"-vk_world_reload", L"-renderer_r5_vk", L"-vk_world", L"-load"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_live_world", L"-renderer_r5_vk", L"-load"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_live_world", L"-start"}).liveReference);
    const auto vk = Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live", L"-vk_world_reload", L"-load"});
    CHECK(vk.mode == Mode::game && vk.live && vk.reloadWorld);
}

TEST(VkStartup, TexturesAreAnExplicitWorldOptIn)
{
    CHECK(!Select({}).textures);
    CHECK(!Select({L"-r4", L"-start", L"server(escape)"}).textures);
    CHECK(!Select({L"-renderer_r5_vk", L"-vk_world", L"-start", L"server(escape)"}).textures);

    const auto fixed = Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_textures", L"-start",
        L"server(escape)", L"-world_doorway"});
    CHECK(fixed.mode == Mode::game && fixed.error == nullptr);
    CHECK(fixed.textures && fixed.world && fixed.pose == 1 && !fixed.live);

    const auto fixedDefault = Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_textures",
        L"-start", L"server(escape)"});
    CHECK(fixedDefault.mode == Mode::game && fixedDefault.error == nullptr);
    CHECK(fixedDefault.textures && fixedDefault.world && fixedDefault.pose == 0 && !fixedDefault.live);

    const auto live = Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
        L"-vk_textures", L"-load", L"save"});
    CHECK(live.mode == Mode::game && live.error == nullptr);
    CHECK(live.textures && live.world && live.live);

    CHECK(Select({L"-vk_textures"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_textures", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-load", L"save", L"-vk_textures"}).mode == Mode::invalid);
    CHECK(Select({L"-r4", L"-start", L"server(escape)", L"-vk_textures"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-r5_yard", L"-vk_textures"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_startup_only", L"-vk_textures"}).mode == Mode::invalid);
}

TEST(VkStartup, VulkanSurfaceNeedsTheFullLiveTexturePair)
{
    CHECK(!Select({L"-vk_surface"}).surface);
    CHECK(Select({L"-vk_surface"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-start", L"server(escape)", L"-vk_surface"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-start", L"server(escape)", L"-vk_world", L"-vk_surface"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-start", L"server(escape)", L"-vk_world", L"-vk_textures", L"-vk_surface"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-start", L"server(escape)", L"-vk_world", L"-vk_live", L"-vk_surface"}).mode == Mode::invalid);

    const auto surface = Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
        L"-vk_textures", L"-vk_surface", L"-load", L"save"});
    CHECK(surface.mode == Mode::game);
    CHECK(surface.error == nullptr);
    CHECK(surface.surface && surface.live && surface.world && surface.textures && !surface.liveReference);
}

TEST(VkStartup, R4SurfaceNeedsLiveReferenceAndStaysOffTheDll)
{
    CHECK(!Select({L"-r4_surface"}).surface);
    CHECK(Select({L"-r4_surface"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-r4_world", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-r4_live_world"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-r4_live_world", L"-renderer_r5_vk", L"-start"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-r4_live_world", L"-start", L"-vk_world"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-r4_live_world", L"-start", L"-vk_textures"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-vk_surface", L"-r4_live_world", L"-start"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-r4_live_world", L"-start", L"-r5_native"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-r4_live_world", L"-start", L"-r5"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-r4_live_world", L"-start", L"-renderer", L"renderer_r5"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_surface", L"-r4_live_world", L"-start", L"-r4"}).mode == Mode::r4);
    CHECK(Select({L"-r4_surface", L"-r4_live_world", L"-start", L"-renderer", L"renderer_r4"}).mode == Mode::r4);
    CHECK(Select({L"-r4_surface", L"-r4_live_world", L"-start", L"-renderer=renderer_r4"}).mode == Mode::r4);

    const auto surface = Select({L"-r4_surface", L"-r4_live_world", L"-start", L"server(escape)"});
    CHECK(surface.mode == Mode::r4);
    CHECK(surface.error == nullptr);
    CHECK(surface.surface && surface.liveReference && !surface.world && !surface.textures && !surface.live);
    CHECK(!surface.foliage);
}

TEST(VkStartup, FoliageRequiresItsOwnSurfaceAndRejectsMixedBackends)
{
    CHECK(!Select({}).foliage);
    CHECK(Select({L"-vk_foliage"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_foliage"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
        L"-vk_textures", L"-vk_foliage", L"-load", L"save"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_foliage", L"-r4_live_world", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_foliage", L"-r4_surface", L"-r4_live_world", L"-start",
        L"server(escape)", L"-vk_foliage"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_foliage", L"-r4_surface", L"-r4_live_world", L"-start",
        L"server(escape)", L"-vk_surface"}).mode == Mode::invalid);

    const auto vk = Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
        L"-vk_textures", L"-vk_surface", L"-vk_foliage", L"-load", L"save"});
    CHECK(vk.mode == Mode::game);
    CHECK(vk.error == nullptr);
    CHECK(vk.surface && vk.foliage && vk.live && vk.world && vk.textures);

    const auto r4 = Select({L"-r4_foliage", L"-r4_surface", L"-r4_live_world", L"-start",
        L"server(escape)"});
    CHECK(r4.mode == Mode::r4);
    CHECK(r4.error == nullptr);
    CHECK(r4.surface && r4.foliage && r4.liveReference && !r4.world && !r4.textures && !r4.live);
}