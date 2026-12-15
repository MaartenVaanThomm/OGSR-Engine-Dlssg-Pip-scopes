#include "mini_test.h"

#include "../ogsr_engine/Include/vk_startup_options.h"

#include <initializer_list>

// N71Submit -level_deferred startup tests by Mistral Vibe (mistral-large-4-0),
// 15 December 2026. CPU-only: option pairing rules of vk_startup_options.h.
// No engine build, no D3D/Vulkan, no game state, no standalone main.

namespace
{

using vk_startup::Mode;

vk_startup::Options Select(std::initializer_list<const wchar_t*> args)
{
    return vk_startup::Select(args.begin(), static_cast<int>(args.size()));
}

template <size_t N>
vk_startup::Options Select(const wchar_t* const (&args)[N])
{
    return vk_startup::Select(args, static_cast<int>(N));
}

// A legal Vulkan live reference hands route with the complete producer gates
// (surface, foliage, atmosphere, rigid, skin, hands, light/static/model
// inputs, exactly one reference/sim/replay each) plus -level_deferred.
const wchar_t* kVkDeferred[] = {
    L"-renderer_r5_vk", L"-start", L"server(escape)",
    L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
    L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
    L"-level_light_inputs", L"-level_static_inputs", L"-level_model_inputs",
    L"-level_deferred",
    L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
};

// The same route without -level_deferred: the legal model-input-only path
// must stay accepted and unchanged.
const wchar_t* kVkModelOnly[] = {
    L"-renderer_r5_vk", L"-start", L"server(escape)",
    L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
    L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
    L"-level_light_inputs", L"-level_static_inputs", L"-level_model_inputs",
    L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
};

// The matched R4 control hands route (legal without -level_deferred).
const wchar_t* kR4Hands[] = {
    L"-r4", L"-start", L"server(escape)",
    L"-r4_live_world", L"-r4_surface", L"-r4_foliage", L"-r4_atmosphere",
    L"-r4_rigid", L"-r4_rigid_control", L"-r4_skin", L"-level_hands",
    L"-level_light_inputs", L"-level_static_inputs", L"-level_model_inputs",
    L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
};

} // namespace

TEST(LevelDeferredSubmit, VulkanLiveHandsRouteIsAccepted)
{
    const auto request = Select(kVkDeferred);
    CHECK(request.error == nullptr);
    CHECK(request.mode == Mode::game);
    CHECK(request.deferred);
    CHECK(request.modelInputs && request.staticInputs && request.lightInputs && request.hands);
}

TEST(LevelDeferredSubmit, ModelInputOnlyPathIsUnchanged)
{
    const auto request = Select(kVkModelOnly);
    CHECK(request.error == nullptr);
    CHECK(request.mode == Mode::game);
    CHECK(!request.deferred);
    CHECK(request.modelInputs);
}

TEST(LevelDeferredSubmit, DuplicateRequestIsRejected)
{
    const auto request = Select({
        L"-renderer_r5_vk", L"-start", L"server(escape)",
        L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
        L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
        L"-level_light_inputs", L"-level_static_inputs", L"-level_model_inputs",
        L"-level_deferred", L"-level_deferred",
        L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
    });
    CHECK(request.error != nullptr);
    CHECK(request.mode == Mode::invalid);
    CHECK(!request.deferred);
}

TEST(LevelDeferredSubmit, OrphanRequestIsRejected)
{
    const auto request = Select({
        L"-renderer_r5_vk", L"-start", L"server(escape)",
        L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
        L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
        L"-level_light_inputs", L"-level_static_inputs",
        L"-level_deferred",
        L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
    });
    CHECK(request.error != nullptr);
    CHECK(request.mode == Mode::invalid);
    CHECK(!request.deferred);
}

TEST(LevelDeferredSubmit, R4ControlRouteIsRejected)
{
    const auto request = Select({
        L"-r4", L"-start", L"server(escape)",
        L"-r4_live_world", L"-r4_surface", L"-r4_foliage", L"-r4_atmosphere",
        L"-r4_rigid", L"-r4_rigid_control", L"-r4_skin", L"-level_hands",
        L"-level_light_inputs", L"-level_static_inputs", L"-level_model_inputs",
        L"-level_deferred",
        L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
    });
    CHECK(request.error != nullptr);
    CHECK(request.mode == Mode::invalid);
    CHECK(!request.deferred);
}

TEST(LevelDeferredSubmit, FlatUiConflictIsRejected)
{
    const auto request = Select({
        L"-renderer_r5_vk", L"-start", L"server(escape)",
        L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
        L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
        L"-level_light_inputs", L"-level_static_inputs", L"-level_model_inputs",
        L"-level_deferred", L"-level_ui",
        L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
    });
    CHECK(request.error != nullptr);
    CHECK(request.mode == Mode::invalid);
    CHECK(!request.deferred);
}

TEST(LevelDeferredSubmit, ReplayNextConflictIsRejected)
{
    const auto request = Select({
        L"-renderer_r5_vk", L"-start", L"server(escape)",
        L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
        L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
        L"-level_light_inputs", L"-level_static_inputs", L"-level_model_inputs",
        L"-level_deferred", L"-level_ui", L"-vk_replay_next", L"pilot.imr",
        L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
    });
    CHECK(request.error != nullptr);
    CHECK(request.mode == Mode::invalid);
    CHECK(!request.deferred);
}

TEST(LevelDeferredSubmit, OrderingDoesNotMatter)
{
    // The same legal request with -level_deferred first must be accepted too.
    const auto request = Select({
        L"-level_deferred",
        L"-renderer_r5_vk", L"-start", L"server(escape)",
        L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
        L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
        L"-level_light_inputs", L"-level_static_inputs", L"-level_model_inputs",
        L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
    });
    CHECK(request.error == nullptr);
    CHECK(request.mode == Mode::game);
    CHECK(request.deferred);
}

TEST(LevelDeferredSubmit, R4HandsWithoutDeferredStaysLegal)
{
    const auto request = Select(kR4Hands);
    CHECK(request.error == nullptr);
    CHECK(!request.deferred);
    CHECK(request.modelInputs);
}
