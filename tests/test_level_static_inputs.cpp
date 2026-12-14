#include "mini_test.h"

#include "../ogsr_engine/Include/vk_startup_options.h"

#include <initializer_list>
#include <string>
#include <vector>

// N7 M1 -level_static_inputs startup option tests by Mistral Vibe
// (mistral-large-4-0), 14 December 2026. CPU-only and portable: the strict
// exact opt-in rules of vk_startup_options.h over the existing -level_hands /
// -level_light_inputs matched routes. No engine build, no D3D/Vulkan, no game
// state. The gate is off by default, requires an accepted -level_light_inputs
// (so a matched R4 or Vulkan hands route), never combines with a flat UI menu,
// and every duplicate/orphan/invalid request is rejected with a clear error.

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

// A legal Vulkan hands+lighting request (game, live world chain, skin, hands,
// exactly one reference/sim/replay each).
const wchar_t* kVkHands[] = {
    L"-renderer_r5_vk", L"-start", L"server(escape)",
    L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
    L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
    L"-level_light_inputs",
    L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
};

// The matched R4 control hands+lighting request.
const wchar_t* kR4Hands[] = {
    L"-r4", L"-start", L"server(escape)",
    L"-r4_live_world", L"-r4_surface", L"-r4_foliage", L"-r4_atmosphere",
    L"-r4_rigid", L"-r4_rigid_control", L"-r4_skin", L"-level_hands",
    L"-level_light_inputs",
    L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
};

template <size_t N>
vk_startup::Options withExtra(const wchar_t* const (&base)[N],
                              std::initializer_list<const wchar_t*> extra)
{
    std::vector<const wchar_t*> args(base, base + N);
    args.insert(args.end(), extra.begin(), extra.end());
    return vk_startup::Select(args.data(), static_cast<int>(args.size()));
}

} // namespace

TEST(LevelStaticInputs, OffByDefaultAndOnEveryNarrowerRoute)
{
    CHECK(!Select({}).staticInputs);
    CHECK(!Select({L"-r4", L"-start", L"server(escape)"}).staticInputs);
    CHECK(!Select(kVkHands).staticInputs);
    CHECK(!Select(kR4Hands).staticInputs);
    CHECK(Select(kVkHands).mode == Mode::game && Select(kVkHands).lightInputs);
    CHECK(Select(kR4Hands).mode == Mode::r4 && Select(kR4Hands).lightInputs);
}

TEST(LevelStaticInputs, AcceptedOnVulkanHandsAndMatchedR4)
{
    const auto vk = withExtra(kVkHands, {L"-level_static_inputs"});
    CHECK(vk.mode == Mode::game);
    CHECK(vk.error == nullptr);
    CHECK(vk.lightInputs && vk.staticInputs && vk.hands);

    const auto r4 = withExtra(kR4Hands, {L"-level_static_inputs"});
    CHECK(r4.mode == Mode::r4);
    CHECK(r4.error == nullptr);
    CHECK(r4.lightInputs && r4.staticInputs && r4.rigidControl && r4.matchedRigidControl());
}

TEST(LevelStaticInputs, OrphanAndNarrowerRequestsFailClosed)
{
    const auto orphan = Select({L"-level_static_inputs"});
    CHECK(orphan.mode == Mode::invalid && !orphan.staticInputs);
    CHECK(orphan.error != nullptr);

    // hands without -level_light_inputs is not enough.
    const wchar_t* handsOnly[] = {
        L"-renderer_r5_vk", L"-start", L"server(escape)",
        L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
        L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
        L"-level_static_inputs",
        L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
    };
    const auto noLight = Select(handsOnly);
    CHECK(noLight.mode == Mode::invalid && !noLight.staticInputs && !noLight.lightInputs);
    CHECK(noLight.error != nullptr);
}

TEST(LevelStaticInputs, DuplicateAndFlatMenuRejectedClearly)
{
    const auto dup = withExtra(kVkHands,
        {L"-level_static_inputs", L"-level_static_inputs"});
    CHECK(dup.mode == Mode::invalid && !dup.staticInputs);
    CHECK(dup.error != nullptr);

    const auto flat = withExtra(kVkHands,
        {L"-level_static_inputs", L"-level_ui"});
    CHECK(flat.mode == Mode::invalid && !flat.staticInputs && !flat.flat);
    CHECK(flat.error != nullptr);
}

TEST(LevelStaticInputs, ExactCaseSensitiveTokenOnly)
{
    const auto lookalikes = withExtra(kVkHands,
        {L"-level_static_input", L"-LEVEL_STATIC_INPUTS", L"-level_static_inputs2"});
    CHECK(lookalikes.mode == Mode::game);
    CHECK(lookalikes.error == nullptr);
    CHECK(lookalikes.lightInputs && !lookalikes.staticInputs);

    const auto bad = withExtra(kR4Hands,
        {L"-level_static_inputs", L"-level_static_inputs"});
    CHECK(bad.mode == Mode::invalid && !bad.staticInputs && bad.error != nullptr);
}
