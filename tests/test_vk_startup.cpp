#include "mini_test.h"
#include "../ogsr_engine/Include/vk_startup_options.h"
#include "../ogsr_engine/Include/vk_atmosphere_log.h"

#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

// N4.1 -vk_textures selection tests by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.2 paired reduced surface selection tests by Amazon Ergo 1.0 (Bedrock US),
// model ID us.amazon.ergo-1.0, provider amazon-bedrock, December 2026.
// N4.3 foliage pairing tests by Amazon Ergo 1.0 (model ID: us.amazon.ergo-1.0;
// provider: amazon-bedrock), 14 December 2026.
// N4.4 atmosphere pairing tests by Amazon Ergo 1.0 (model ID:
// us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// N5.1 walk telemetry option tests by Gemini 4 Hydrogen (Medium), December 2026.
// N6.1 rigid option tests by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.1 matched rigid control (-r4_rigid_control) option tests by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock); Gemini 4 Hydrogen (Medium); Claude Sonnet 5.5 (claude-sonnet-5-5).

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
    CHECK(!Select({}).atmosphere);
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

TEST(VkStartup, AtmosphereRequiresItsOwnFoliagePair)
{
    CHECK(!Select({L"-vk_atmosphere"}).atmosphere);
    CHECK(Select({L"-vk_atmosphere"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_atmosphere"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_atmosphere", L"-vk_surface", L"-vk_world", L"-vk_live",
        L"-vk_textures", L"-renderer_r5_vk", L"-load", L"save"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_atmosphere", L"-r4_surface", L"-r4_live_world", L"-start",
        L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
        L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_atmosphere", L"-vk_foliage", L"-vk_surface", L"-vk_world",
        L"-vk_live", L"-vk_textures", L"-renderer_r5_vk", L"-load", L"save"}).mode == Mode::invalid);

    const auto vk = Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
        L"-vk_textures", L"-vk_surface", L"-vk_foliage", L"-vk_atmosphere", L"-load", L"save"});
    CHECK(vk.mode == Mode::game);
    CHECK(vk.error == nullptr);
    CHECK(vk.surface && vk.foliage && vk.atmosphere && vk.live && vk.world && vk.textures);

    const auto r4 = Select({L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
        L"-start", L"server(escape)"});
    CHECK(r4.mode == Mode::r4);
    CHECK(r4.error == nullptr);
    CHECK(r4.surface && r4.foliage && r4.atmosphere && r4.liveReference);
    CHECK(!r4.world && !r4.textures && !r4.live);
}

TEST(VkStartup, AtmosphereRejectsDuplicatesAndMixedBackends)
{
    CHECK(Select({L"-vk_atmosphere", L"-vk_atmosphere"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_atmosphere", L"-r4_atmosphere"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_foliage", L"-vk_foliage", L"-vk_atmosphere", L"-vk_surface",
        L"-vk_world", L"-vk_live", L"-vk_textures", L"-renderer_r5_vk", L"-load", L"save"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_foliage", L"-r4_foliage", L"-r4_atmosphere", L"-r4_surface",
        L"-r4_live_world", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_atmosphere", L"-r4_atmosphere", L"-vk_foliage", L"-r4_foliage",
        L"-vk_surface", L"-vk_world", L"-vk_live", L"-vk_textures", L"-renderer_r5_vk",
        L"-load", L"save"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_atmosphere", L"-vk_atmosphere", L"-r4_foliage", L"-r4_surface",
        L"-r4_live_world", L"-start", L"server(escape)"}).mode == Mode::invalid);
}

TEST(VkStartup, RigidRequiresItsOwnAtmospherePairAndStaysOptIn)
{
    CHECK(!Select({}).rigid);
    CHECK(!Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live", L"-vk_textures", L"-vk_surface",
        L"-vk_foliage", L"-vk_atmosphere", L"-load", L"save"}).rigid);
    CHECK(!Select({L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world", L"-start", L"server(escape)"}).rigid);

    // -vk_rigid / -r4_rigid alone, or on a narrower mode, never fall back.
    CHECK(Select({L"-vk_rigid"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_rigid"}).mode == Mode::invalid);
    CHECK(!Select({L"-vk_rigid"}).rigid);
    CHECK(Select({L"-vk_rigid", L"-vk_foliage", L"-vk_surface", L"-vk_world", L"-vk_live", L"-vk_textures",
        L"-renderer_r5_vk", L"-load", L"save"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_rigid", L"-r4_foliage", L"-r4_surface", L"-r4_live_world", L"-start", L"server(escape)"}).mode == Mode::invalid);

    const auto vk = Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live", L"-vk_textures",
        L"-vk_surface", L"-vk_foliage", L"-vk_atmosphere", L"-vk_rigid", L"-load", L"save"});
    CHECK(vk.mode == Mode::game);
    CHECK(vk.error == nullptr);
    CHECK(vk.rigid && vk.atmosphere && vk.foliage && vk.surface && vk.live && vk.world && vk.textures);

    const auto r4 = Select({L"-r4_rigid", L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
        L"-start", L"server(escape)"});
    CHECK(r4.mode == Mode::r4);
    CHECK(r4.error == nullptr);
    CHECK(r4.rigid && r4.atmosphere && r4.liveReference);
    CHECK(!r4.world && !r4.textures && !r4.live);

    // Switch order does not matter, including the rigid switch first.
    CHECK(Select({L"-start", L"server(escape)", L"-r4_live_world", L"-r4_surface", L"-r4_foliage", L"-r4_atmosphere",
        L"-r4_rigid"}).rigid);
}

TEST(VkStartup, RigidRejectsMixedBackendsDuplicatesAndLookalikes)
{
    const std::initializer_list<const wchar_t*> vkBase = {L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
        L"-vk_textures", L"-vk_surface", L"-vk_foliage", L"-vk_atmosphere", L"-load", L"save"};
    auto with = [&](std::initializer_list<const wchar_t*> extra) {
        std::vector<const wchar_t*> args(vkBase.begin(), vkBase.end());
        args.insert(args.end(), extra.begin(), extra.end());
        return vk_startup::Select(args.data(), static_cast<int>(args.size()));
    };
    CHECK(with({L"-vk_rigid"}).mode == Mode::game);
    CHECK(with({L"-vk_rigid", L"-vk_rigid"}).mode == Mode::invalid);
    CHECK(with({L"-vk_rigid", L"-r4_rigid"}).mode == Mode::invalid);
    CHECK(with({L"-r4_rigid"}).mode == Mode::invalid);           // R4 rigid needs the R4 atmosphere pair
    CHECK(with({L"-level_rigid"}).mode == Mode::game);            // the DX12 switch is not ours
    CHECK(!with({L"-level_rigid"}).rigid);
    CHECK(!with({L"-vk_rigid_extra"}).rigid);
    CHECK(!with({L"-VK_RIGID"}).rigid);                           // exact, case-sensitive

    CHECK(Select({L"-r4_rigid", L"-r4_rigid", L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
        L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_rigid", L"-vk_rigid", L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
        L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-vk_rigid", L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
        L"-start", L"server(escape)"}).mode == Mode::invalid);
    // A rejected request clears every derived flag.
    const auto bad = Select({L"-vk_rigid", L"-r4_rigid"});
    CHECK(bad.mode == Mode::invalid && !bad.rigid && !bad.atmosphere && bad.error != nullptr);
    // Other renderer selections still conflict with the R4 control.
    CHECK(Select({L"-r4_rigid", L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world", L"-start",
        L"server(escape)", L"-r3"}).mode == Mode::invalid);
}

TEST(VkStartup, MatchedRigidControlNeedsRigidAndReferenceAndStaysOptIn)
{
    const std::initializer_list<const wchar_t*> r4Base = {L"-r4_rigid", L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface",
        L"-r4_live_world", L"-start", L"server(escape)"};
    const std::initializer_list<const wchar_t*> reference = {L"-immersion_sim", L"-immersion_reference",
        L"-immersion_replay", L"cordon-wall.imr"};
    auto with = [&](std::initializer_list<const wchar_t*> extra, bool withReference = true, bool withRigid = true) {
        std::vector<const wchar_t*> args;
        for (const wchar_t* arg : r4Base)
            if (withRigid || std::wstring_view(arg) != L"-r4_rigid")
                args.push_back(arg);
        if (withReference)
            args.insert(args.end(), reference.begin(), reference.end());
        args.insert(args.end(), extra.begin(), extra.end());
        return vk_startup::Select(args.data(), static_cast<int>(args.size()));
    };

    // Accepted: the exact pair plus the flag, wherever the flag sits.
    const auto ok = with({L"-r4_rigid_control"});
    CHECK(ok.mode == Mode::r4);
    CHECK(ok.error == nullptr);
    CHECK(ok.rigid && ok.rigidControl && ok.liveReference && ok.atmosphere && ok.matchedRigidControl());
    CHECK(Select({L"-r4_rigid_control", L"-immersion_reference", L"-start", L"server(escape)", L"-r4_live_world",
        L"-r4_surface", L"-r4_foliage", L"-r4_atmosphere", L"-r4_rigid"}).matchedRigidControl());

    // Opt-in: without the flag the ordinary -r4_rigid control is unchanged, with or without a reference.
    const auto plain = with({});
    CHECK(plain.mode == Mode::r4 && plain.rigid && !plain.rigidControl && !plain.matchedRigidControl());
    const auto plainNoReference = with({}, false);
    CHECK(plainNoReference.mode == Mode::r4 && plainNoReference.rigid && !plainNoReference.matchedRigidControl());
    CHECK(!Select({}).rigidControl && !Select({}).matchedRigidControl());

    // Requires -r4_rigid and -immersion_reference; never falls back to the ordinary control.
    CHECK(with({L"-r4_rigid_control"}, true, false).mode == Mode::invalid);   // no -r4_rigid
    CHECK(with({L"-r4_rigid_control"}, false).mode == Mode::invalid);         // no -immersion_reference
    CHECK(Select({L"-r4_rigid_control", L"-immersion_sim", L"-immersion_replay", L"x.imr", L"-r4_rigid", L"-r4_atmosphere",
        L"-r4_foliage", L"-r4_surface", L"-r4_live_world", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_rigid_control"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_rigid_control", L"-immersion_reference"}).mode == Mode::invalid);

    // Duplicates are rejected, including a duplicate reference once the control is requested.
    CHECK(with({L"-r4_rigid_control", L"-r4_rigid_control"}).mode == Mode::invalid);
    CHECK(with({L"-r4_rigid_control", L"-immersion_reference"}).mode == Mode::invalid);
    CHECK(with({L"-r4_rigid_control", L"-r4_rigid"}).mode == Mode::invalid);

    // Never combined with the Vulkan rigid switch or a Vulkan game start; other renderers conflict.
    CHECK(with({L"-r4_rigid_control", L"-vk_rigid"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live", L"-vk_textures", L"-vk_surface",
        L"-vk_foliage", L"-vk_atmosphere", L"-vk_rigid", L"-r4_rigid_control", L"-immersion_reference", L"-load",
        L"save"}).mode == Mode::invalid);
    CHECK(with({L"-r4_rigid_control", L"-r3"}).mode == Mode::invalid);

    // The R4 atmosphere chain stays mandatory.
    CHECK(Select({L"-r4_rigid", L"-r4_rigid_control", L"-immersion_reference", L"-r4_foliage", L"-r4_surface",
        L"-r4_live_world", L"-start", L"server(escape)"}).mode == Mode::invalid);

    // Exact, case-sensitive tokens: lookalikes neither request nor fail anything.
    const auto lookalike = with({L"-r4_rigid_controls", L"-R4_RIGID_CONTROL", L"-vk_rigid_control", L"-r4_rigid_control2"});
    CHECK(lookalike.mode == Mode::r4 && lookalike.rigid && !lookalike.rigidControl);
    CHECK(with({L"-level_opaque_control"}).mode == Mode::r4);
    CHECK(!with({L"-level_opaque_control"}).rigidControl);

    // A rejected request clears every derived flag.
    const auto bad = with({L"-r4_rigid_control", L"-r4_rigid_control"});
    CHECK(bad.mode == Mode::invalid && !bad.rigid && !bad.rigidControl && !bad.matchedRigidControl() && bad.error != nullptr);
}

TEST(VkAtmosphere, SkyAndVpRowsUseCanonicalBitsAndOrder)
{
    vk_atmosphere::Source source;
    source.sky[0] = 0.5f; source.sky[1] = 0.6f; source.sky[2] = 0.7f;
    source.fogNear = 0.1f;
    source.fog[0] = source.fog[1] = source.fog[2] = 0.8f;
    source.fogFar = 100.0f;
    source.sun[0] = 1.0f; source.sun[1] = 1.0f; source.sun[2] = 0.9f;
    source.direction[0] = 0.0f; source.direction[1] = 0.0f; source.direction[2] = 1.0f;
    source.ambient[0] = source.ambient[1] = source.ambient[2] = 0.2f;

    level_view::Atmosphere atmosphere{};
    std::string error;
    CHECK(vk_atmosphere::capture(source, atmosphere, error));
    CHECK(error.empty());
    CHECK(atmosphere.padSun == 0.0f && atmosphere.padDirection == 0.0f && atmosphere.padAmbient == 0.0f);
    CHECK(vk_atmosphere::skyLine(7, atmosphere) ==
        "LEVELSKY 7 main 3f000000 3f19999a 3f333333 3dcccccd "
        "3f4ccccd 3f4ccccd 3f4ccccd 42c80000 3f800000 3f800000 3f666666 "
        "00000000 00000000 3f800000 3e4ccccd 3e4ccccd 3e4ccccd");

    float vp[16]{};
    vp[0] = vp[5] = vp[10] = vp[15] = 1.0f;
    CHECK(vk_atmosphere::vpLine(9, vp) ==
        "CORDONVP 9 main 3f800000 00000000 00000000 00000000 "
        "00000000 3f800000 00000000 00000000 00000000 00000000 "
        "3f800000 00000000 00000000 00000000 00000000 3f800000");
    vp[3] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!vk_atmosphere::finiteViewProjection(vp, error));
    CHECK(error == "non_finite_view_projection");
}

TEST(VkAtmosphere, InvalidEnvironmentFailsClosedAndClearsOutput)
{
    vk_atmosphere::Source source;
    source.sky[0] = source.sky[1] = source.sky[2] = 0.5f;
    source.fogNear = 10.0f;
    source.fog[0] = source.fog[1] = source.fog[2] = 0.5f;
    source.fogFar = 10.0f;
    source.sun[0] = source.sun[1] = source.sun[2] = 1.0f;
    source.direction[2] = 1.0f;
    source.ambient[0] = source.ambient[1] = source.ambient[2] = 0.2f;

    level_view::Atmosphere atmosphere{};
    atmosphere.sky[0] = 9.0f;
    atmosphere.padSun = 9.0f;
    std::string error;
    CHECK(!vk_atmosphere::capture(source, atmosphere, error));
    CHECK(error == "fog_far_not_greater_fog_near");
    CHECK(atmosphere.sky[0] == 0.0f && atmosphere.padSun == 0.0f);
}

TEST(VkAtmosphere, DiagnosticRowsUseSealedSurfaceAndVisualShaderBounds)
{
    level_surface::Catalog surface;
    surface.ready = true;
    surface.foliage = true;
    surface.materials.resize(5);
    surface.materials[1].kind = level_surface::Kind::Base;
    surface.materials[2].kind = level_surface::Kind::Diagnostic;
    surface.materials[3].kind = level_surface::Kind::Cutout;
    surface.materials[4].kind = level_surface::Kind::Diagnostic;

    level_catalog::Catalog level;
    level.ready = true;
    level.shaders.resize(5);
    level.visuals.resize(4);
    for (uint32_t i = 0; i < 4; ++i)
    {
        level.visuals[i].levelIndex = i;
        level.visuals[i].shaderId = i + 1;
    }

    level_view::Draw draws[4]{};
    for (uint32_t i = 0; i < 4; ++i)
    {
        draws[i].ordinal = i;
        draws[i].visual = i;
        draws[i].material = i + 1;
    }

    std::vector<vk_atmosphere::Diagnostic> rows;
    std::string error;
    CHECK(vk_atmosphere::collectDiagnostics(draws, 4, surface, level, rows, error));
    CHECK(error.empty());
    CHECK(rows.size() == 2);
    CHECK(rows[0].ordinal == 1 && rows[0].visual == 1 && rows[0].material == 2);
    CHECK(rows[1].ordinal == 3 && rows[1].visual == 3 && rows[1].material == 4);
    CHECK(vk_atmosphere::gapLine(42, rows[0]) == "CORDONGAP 42 main 1 1 2");
    CHECK(vk_atmosphere::gapLine(42, rows[1]) == "CORDONGAP 42 main 3 3 4");
    CHECK(vk_atmosphere::gapsLine(42, static_cast<uint32_t>(rows.size())) == "CORDONGAPS 42 main 2");

    for (uint32_t i = 0; i < 4; ++i)
        surface.materials[i + 1].kind = level_surface::Kind::Base;
    CHECK(vk_atmosphere::collectDiagnostics(draws, 4, surface, level, rows, error));
    CHECK(rows.empty());
    CHECK(vk_atmosphere::gapsLine(42, 0) == "CORDONGAPS 42 main 0");

    draws[0].material = 5;
    CHECK(!vk_atmosphere::collectDiagnostics(draws, 4, surface, level, rows, error));
    CHECK(error == "material_out_of_bounds");
    draws[0].material = 1;
    level.visuals[0].shaderId = 2;
    CHECK(!vk_atmosphere::collectDiagnostics(draws, 4, surface, level, rows, error));
    CHECK(error == "visual_shader_mismatch");
    level.visuals[0].shaderId = 1;
    surface.materials[1].kind = static_cast<level_surface::Kind>(99);
    CHECK(!vk_atmosphere::collectDiagnostics(draws, 4, surface, level, rows, error));
    CHECK(error == "material_kind_out_of_bounds");
}

TEST(VkStartup, WalkTelemetryRequiresLiveAndRejectsImmersion)
{
    CHECK(!Select({}).walk);
    CHECK(!Select({L"-r4", L"-start", L"server(escape)"}).walk);
    CHECK(Select({L"-vk_walk"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_walk", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_live", L"-vk_walk", L"-immersion_replay", L"x.imr", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_live", L"-vk_walk", L"-immersion_sim", L"-start", L"server(escape)"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_live", L"-vk_walk", L"-immersion_reference", L"-start", L"server(escape)"}).mode == Mode::invalid);

    const auto walk = Select({
        L"-renderer_r5_vk", L"-vk_world", L"-vk_live", L"-vk_textures",
        L"-vk_surface", L"-vk_foliage", L"-vk_atmosphere", L"-vk_walk",
        L"-start", L"server(test/single/alife/load)", L"client(localhost)"
    });
    CHECK(walk.mode == Mode::game);
    CHECK(walk.error == nullptr);
    CHECK(walk.live && walk.walk && walk.atmosphere && walk.foliage && walk.surface && walk.textures && walk.world);
}

TEST(VkStartup, StillWindNeedsTheReferenceRunAndThePoseSwitch)
{
    const auto on = Select({L"-immersion_reference", L"-r4_reference_pose", L"-r4_still_wind", L"-load", L"save"});
    CHECK(on.r4StillWind);
    CHECK(on.mode == Mode::r4);
    CHECK(!Select({L"-immersion_reference", L"-r4_reference_pose", L"-load", L"save"}).r4StillWind);
    CHECK(Select({L"-r4_still_wind"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_reference_pose", L"-r4_still_wind"}).mode == Mode::invalid);
    const auto noPose = Select({L"-immersion_reference", L"-r4_still_wind"});
    CHECK(noPose.mode == Mode::invalid);
    CHECK(!noPose.r4StillWind);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-immersion_reference", L"-r4_reference_pose", L"-r4_still_wind", L"-load", L"save"}).mode == Mode::invalid);
}

TEST(VkStartup, NoGrassNeedsTheReferenceRunAndThePoseSwitch)
{
    const auto on = Select({L"-immersion_reference", L"-r4_reference_pose", L"-r4_no_grass", L"-load", L"save"});
    CHECK(on.r4NoGrass);
    CHECK(!on.r4StillWind);
    CHECK(on.mode == Mode::r4);
    CHECK(!Select({L"-immersion_reference", L"-r4_reference_pose", L"-load", L"save"}).r4NoGrass);
    CHECK(Select({L"-r4_no_grass"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_reference_pose", L"-r4_no_grass"}).mode == Mode::invalid);
    const auto noPose = Select({L"-immersion_reference", L"-r4_no_grass"});
    CHECK(noPose.mode == Mode::invalid);
    CHECK(!noPose.r4NoGrass);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-immersion_reference", L"-r4_reference_pose", L"-r4_no_grass", L"-load", L"save"}).mode == Mode::invalid);
}

TEST(VkStartup, NoEmissiveNeedsTheReferenceRunAndThePoseSwitch)
{
    const auto on = Select({L"-immersion_reference", L"-r4_reference_pose", L"-r4_no_emissive", L"-load", L"save"});
    CHECK(on.r4NoEmissive);
    CHECK(!on.r4StillWind);
    CHECK(on.mode == Mode::r4);
    CHECK(!Select({L"-immersion_reference", L"-r4_reference_pose", L"-load", L"save"}).r4NoEmissive);
    CHECK(Select({L"-r4_no_emissive"}).mode == Mode::invalid);
    CHECK(Select({L"-r4_reference_pose", L"-r4_no_emissive"}).mode == Mode::invalid);
    const auto noPose = Select({L"-immersion_reference", L"-r4_no_emissive"});
    CHECK(noPose.mode == Mode::invalid);
    CHECK(!noPose.r4NoEmissive);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-immersion_reference", L"-r4_reference_pose", L"-r4_no_emissive", L"-load", L"save"}).mode == Mode::invalid);
}

TEST(VkStartup, CollectNeedsTheLiveWorldRouteAndNoOldRouteSwitch)
{
    const auto live = Select({L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-vk_collect", L"-start", L"server(escape)"});
    CHECK(live.mode == Mode::game);
    CHECK(live.collect);
    CHECK(live.pinsReferencePose());
    const auto control = Select({L"-r4_reference_pose", L"-load", L"save"});
    CHECK(control.pinsReferencePose());
    CHECK(!control.matchedRigidControl());
    CHECK(!Select({L"-load", L"save"}).pinsReferencePose());
    CHECK(Select({L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-r4_reference_pose", L"-load", L"save"}).mode == Mode::invalid);
    CHECK(!Select({L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-start", L"server(escape)"}).collect);
    CHECK(Select({L"-vk_collect"}).mode == Mode::invalid);
    CHECK(Select({L"-renderer_r5_vk", L"-vk_world", L"-vk_collect", L"-load", L"save"}).mode == Mode::invalid);
    const auto mixed = Select({L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-vk_collect", L"-vk_textures", L"-load", L"save"});
    CHECK(mixed.mode == Mode::invalid);
    CHECK(!mixed.collect);
    // DX12's chain tokens pass through to the collector and select no old-route feature.
    const auto chain = Select({L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-vk_collect", L"-level_hands",
        L"-level_light_inputs", L"-level_deferred", L"-level_sun", L"-load", L"save"});
    CHECK(chain.mode == Mode::game);
    CHECK(chain.collect && !chain.hands && !chain.lightInputs && !chain.deferred);
    CHECK(chain.needsDeferredDevice() && live.needsDeferredDevice());
    CHECK(!Select({L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-start", L"server(escape)"}).needsDeferredDevice());
}

TEST(VkStartup, TestSwitchesNamesEveryOgsrVariable)
{
    const wchar_t block[] = L"=C:=C:\\x\0OGSR=1\0ogsr_vk_no_grass=1\0OGSR_VK_OUTPUT=D:\\a b\0PATH=OGSR_X=1\0OGSR_R4_WORLD_CAPTURE=\u0105\0";
    const auto found = vk_startup::TestSwitches(block);
    CHECK_EQ(found.size(), size_t{3});
    CHECK_EQ(found[0], std::string("OGSR_VK_NO_GRASS=1"));
    CHECK_EQ(found[1], std::string("OGSR_VK_OUTPUT=D:\\a b"));
    CHECK_EQ(found[2], std::string("OGSR_R4_WORLD_CAPTURE=?"));
    CHECK(vk_startup::TestSwitches(L"\0").empty());
}
