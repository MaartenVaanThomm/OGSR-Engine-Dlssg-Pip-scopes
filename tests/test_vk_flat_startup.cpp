#include "mini_test.h"
#include "../ogsr_engine/Include/vk_startup_options.h"

#include <initializer_list>
#include <string>
#include <vector>

// N6.3 -level_ui / -level_ui_exit_menu / -level_ui_inventory startup selection tests by
// Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

namespace
{
using vk_startup::Mode;

std::vector<const wchar_t*> Join(std::initializer_list<std::initializer_list<const wchar_t*>> parts)
{
    std::vector<const wchar_t*> args;
    for (const auto& part : parts)
        args.insert(args.end(), part.begin(), part.end());
    return args;
}

vk_startup::Options SelectV(const std::vector<const wchar_t*>& args)
{
    return vk_startup::Select(args.data(), static_cast<int>(args.size()));
}

const std::initializer_list<const wchar_t*> kVkBase = {L"-renderer_r5_vk", L"-vk_controls", L"-vk_world", L"-vk_live",
    L"-vk_textures", L"-vk_surface", L"-vk_foliage", L"-vk_atmosphere", L"-load", L"save"};
const std::initializer_list<const wchar_t*> kR4Base = {L"-r4_atmosphere", L"-r4_foliage", L"-r4_surface", L"-r4_live_world",
    L"-start", L"server(escape)"};
const std::initializer_list<const wchar_t*> kVkHands = {L"-vk_rigid", L"-vk_skin", L"-level_hands"};
const std::initializer_list<const wchar_t*> kR4Hands = {L"-r4_rigid", L"-r4_skin", L"-r4_rigid_control", L"-level_hands"};
const std::initializer_list<const wchar_t*> kReplay = {L"-immersion_sim", L"-immersion_reference", L"-immersion_replay",
    L"cordon-menu.imr"};

// A complete exact flat Vulkan / matched R4 command line, plus extras.
vk_startup::Options Vk(std::initializer_list<const wchar_t*> extra)
{
    return SelectV(Join({kVkBase, kVkHands, kReplay, {L"-level_ui"}, extra}));
}

vk_startup::Options R4(std::initializer_list<const wchar_t*> extra)
{
    return SelectV(Join({kR4Base, kR4Hands, kReplay, {L"-level_ui"}, extra}));
}

bool FlatOff(const vk_startup::Options& o) { return !o.flat && !o.flatExitMenu && !o.flatInventory; }
}

TEST(VkFlatStartup, ExactRequestIsAcceptedOnBothBackends)
{
    const auto vk = Vk({});
    CHECK(vk.error == nullptr && vk.mode == Mode::game);
    CHECK(vk.flat && !vk.flatExitMenu && !vk.flatInventory && vk.hands && vk.skin && vk.rigid && vk.world && vk.live);

    const auto r4 = R4({});
    CHECK(r4.error == nullptr && r4.mode == Mode::r4);
    CHECK(r4.flat && !r4.flatExitMenu && !r4.flatInventory && r4.hands && r4.matchedRigidControl());

    const auto vkMenu = Vk({L"-level_ui_exit_menu"});
    CHECK(vkMenu.error == nullptr && vkMenu.flat && vkMenu.flatExitMenu && !vkMenu.flatInventory);
    const auto vkInv = Vk({L"-level_ui_inventory"});
    CHECK(vkInv.error == nullptr && vkInv.flat && !vkInv.flatExitMenu && vkInv.flatInventory);
    const auto r4Menu = R4({L"-level_ui_exit_menu"});
    CHECK(r4Menu.error == nullptr && r4Menu.flat && r4Menu.flatExitMenu && !r4Menu.flatInventory);
    const auto r4Inv = R4({L"-level_ui_inventory"});
    CHECK(r4Inv.error == nullptr && r4Inv.flat && !r4Inv.flatExitMenu && r4Inv.flatInventory);

    // Switch order does not matter.
    const auto reordered = SelectV(Join({{L"-level_ui_inventory", L"-level_ui"}, kReplay, kVkHands, kVkBase}));
    CHECK(reordered.error == nullptr && reordered.flat && reordered.flatInventory);
}

TEST(VkFlatStartup, DuplicatesOrphansAndMixedRoutesFailLoudly)
{
    for (const auto& o : {Vk({L"-level_ui"}), R4({L"-level_ui"}), Vk({L"-level_ui_exit_menu", L"-level_ui_exit_menu"}),
             Vk({L"-level_ui_inventory", L"-level_ui_inventory"}), R4({L"-level_ui_exit_menu", L"-level_ui_exit_menu"}),
             Vk({L"-level_ui_exit_menu", L"-level_ui_inventory"}), R4({L"-level_ui_inventory", L"-level_ui_exit_menu"})})
    {
        CHECK(o.mode == Mode::invalid && o.error != nullptr && FlatOff(o));
        CHECK(!o.hands && !o.skin && !o.rigid);
    }

    // A route flag without -level_ui is an orphan, whatever else the line holds.
    const auto orphanMenu = SelectV(Join({kVkBase, kVkHands, kReplay, {L"-level_ui_exit_menu"}}));
    CHECK(orphanMenu.mode == Mode::invalid && orphanMenu.error != nullptr && FlatOff(orphanMenu));
    const auto orphanInv = SelectV(Join({kR4Base, kR4Hands, kReplay, {L"-level_ui_inventory"}}));
    CHECK(orphanInv.mode == Mode::invalid && FlatOff(orphanInv));
    CHECK(vk_startup::Select(nullptr, 0).flat == false);
    const wchar_t* bare[] = {L"-level_ui"};
    CHECK(vk_startup::Select(bare, 1).mode == Mode::invalid);
    const wchar_t* bareRoute[] = {L"-level_ui_exit_menu"};
    CHECK(vk_startup::Select(bareRoute, 1).mode == Mode::invalid);
}

TEST(VkFlatStartup, RequiresHandsAndTheExactReferenceReplay)
{
    // No hands pairing.
    CHECK(SelectV(Join({kVkBase, {L"-vk_rigid", L"-vk_skin"}, kReplay, {L"-level_ui"}})).mode == Mode::invalid);
    CHECK(SelectV(Join({kR4Base, {L"-r4_rigid", L"-r4_skin", L"-r4_rigid_control"}, kReplay, {L"-level_ui"}})).mode ==
        Mode::invalid);
    // Hands that fail their own pairing stay rejected under -level_ui.
    CHECK(SelectV(Join({kVkBase, {L"-level_hands"}, kReplay, {L"-level_ui"}})).mode == Mode::invalid);
    CHECK(SelectV(Join({kR4Base, {L"-r4_rigid", L"-r4_skin", L"-level_hands"}, kReplay, {L"-level_ui"}})).mode ==
        Mode::invalid);
    CHECK(Vk({L"-skin_actor_route"}).mode == Mode::invalid);

    // Every replay flag is required, exactly once.
    for (const auto& base : {kVkBase, kR4Base})
    {
        const bool vk = base.begin() == kVkBase.begin();
        const auto hands = vk ? kVkHands : kR4Hands;
        const auto without = [&](std::initializer_list<const wchar_t*> replay) {
            return SelectV(Join({base, hands, replay, {L"-level_ui"}}));
        };
        CHECK(without({L"-immersion_sim", L"-immersion_replay", L"cordon-menu.imr"}).mode == Mode::invalid);
        CHECK(without({L"-immersion_reference", L"-immersion_replay", L"cordon-menu.imr"}).mode == Mode::invalid);
        CHECK(without({L"-immersion_sim", L"-immersion_reference"}).mode == Mode::invalid);
        CHECK(without({L"-immersion_sim", L"-immersion_sim", L"-immersion_reference", L"-immersion_replay", L"a.imr"}).mode ==
            Mode::invalid);
        CHECK(without({L"-immersion_sim", L"-immersion_reference", L"-immersion_reference", L"-immersion_replay", L"a.imr"})
                  .mode == Mode::invalid);
        CHECK(without({L"-immersion_sim", L"-immersion_reference", L"-immersion_replay", L"a.imr", L"-immersion_replay", L"b.imr"})
                  .mode == Mode::invalid);
        CHECK(without({}).mode == Mode::invalid);
    }
}

TEST(VkFlatStartup, MixedBackendsAndRejectedModesNeverFallBack)
{
    // Vulkan chain with the R4 control, or the R4 chain with the Vulkan skin.
    CHECK(Vk({L"-r4_rigid_control"}).mode == Mode::invalid);
    CHECK(Vk({L"-r4_skin"}).mode == Mode::invalid);
    CHECK(R4({L"-vk_skin"}).mode == Mode::invalid);
    CHECK(R4({L"-renderer_r5_vk"}).mode == Mode::invalid);
    // R4 flat needs the matched control; Vulkan flat needs the live game pairing.
    CHECK(SelectV(Join({kR4Base, {L"-r4_rigid", L"-r4_skin", L"-level_hands"}, kReplay, {L"-level_ui"}})).mode == Mode::invalid);
    CHECK(SelectV(Join({{L"-renderer_r5_vk", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage", L"-vk_atmosphere",
                            L"-load", L"save"},
                        kVkHands, kReplay, {L"-level_ui"}})).mode == Mode::invalid); // no -vk_live
    // Walk telemetry never combines with the immersion flags a flat run needs.
    CHECK(Vk({L"-vk_walk"}).mode == Mode::invalid);

    // A rejected exact request leaves no flat flag behind.
    const auto rejected = Vk({L"-level_ui", L"-level_ui_exit_menu"});
    CHECK(rejected.mode == Mode::invalid && FlatOff(rejected));
}

TEST(VkFlatStartup, OrdinaryModesAndLookalikesAreUnchanged)
{
    CHECK(FlatOff(vk_startup::Select(nullptr, 0)));
    CHECK(FlatOff(SelectV(Join({kVkBase, kVkHands}))));
    CHECK(FlatOff(SelectV(Join({kR4Base, kR4Hands, kReplay}))));
    CHECK(FlatOff(SelectV(Join({kVkBase, {L"-vk_rigid"}}))));

    // The command line is parsed exactly: lookalikes are not the switches.
    for (const wchar_t* lookalike : {L"-level_ui2", L"-level_ui_", L"-level_ui_exit", L"-LEVEL_UI", L"-level_ui_inventory2",
             L"level_ui", L"--level_ui"})
    {
        const auto vk = SelectV(Join({kVkBase, kVkHands, kReplay, {lookalike}}));
        CHECK(vk.error == nullptr && vk.mode == Mode::game && FlatOff(vk));
        const auto r4 = SelectV(Join({kR4Base, kR4Hands, kReplay, {lookalike}}));
        CHECK(r4.error == nullptr && r4.mode == Mode::r4 && FlatOff(r4));
    }

    // Flat never changes the other flags of an accepted run.
    const auto base = SelectV(Join({kVkBase, kVkHands, kReplay}));
    const auto flat = Vk({});
    CHECK(base.mode == flat.mode && base.rigid == flat.rigid && base.skin == flat.skin && base.hands == flat.hands &&
        base.surface == flat.surface && base.foliage == flat.foliage && base.atmosphere == flat.atmosphere &&
        base.live == flat.live && base.world == flat.world && base.textures == flat.textures &&
        base.validation == flat.validation && base.controls == flat.controls);
}

// -n7_interactive: the Vulkan play session without a replay. Claude Sonnet 5.6 (claude-sonnet-5-6).
namespace
{
const std::initializer_list<const wchar_t*> kPlay = {L"-renderer_r5_vk", L"-vk_live", L"-vk_world", L"-vk_collect",
    L"-level_fx", L"-level_ui", L"-n7_interactive", L"-start", L"server(test)"};

vk_startup::Options Play(std::initializer_list<const wchar_t*> extra, const wchar_t* without = nullptr)
{
    std::vector<const wchar_t*> args;
    for (const wchar_t* arg : Join({kPlay, extra}))
        if (!without || std::wstring_view(arg) != without)
            args.push_back(arg);
    return SelectV(args);
}

std::string Error(const vk_startup::Options& o) { return o.error ? o.error : ""; }
}

TEST(VkInteractive, Accepted)
{
    const auto o = Play({});
    CHECK(!o.error && o.interactive && o.flat && o.collect);
    CHECK(level_interactive_args::Enabled(level_interactive_args::Scan(Join({kPlay}).data(), static_cast<int>(kPlay.size()))));
}

TEST(VkInteractive, Rejected)
{
    CHECK(Error(Play({L"-immersion_reference"})) == "-n7_interactive cannot be combined with -immersion_* switches");
    CHECK(Error(Play({L"-immersion_sim"})) == "-n7_interactive cannot be combined with -immersion_* switches");
    CHECK(Error(Play({L"-immersion_replay", L"a.imr"})) == "-n7_interactive cannot be combined with -immersion_* switches");
    CHECK(Error(Play({L"-n7_interactive"})) == "duplicate -n7_interactive request");
    CHECK(Error(Play({}, L"-vk_collect")) == "-n7_interactive requires -vk_collect");
    CHECK(Error(Play({}, L"-renderer_r5_vk")) == "-n7_interactive requires -renderer_r5_vk (not the R4 renderer)");
    CHECK(Error(Play({}, L"-vk_live")) == "-n7_interactive requires -vk_live -vk_world");
    CHECK(Error(Play({}, L"-level_ui")) == "-n7_interactive requires -level_fx -level_ui");
    for (const wchar_t* route : {L"-level_ui_exit_menu", L"-level_ui_inventory", L"-vk_replay_next", L"-level_live_dir"})
        CHECK(Error(Play({route, L"x.imr"})) == "-n7_interactive rejects replay-only and capture switches");
    CHECK(!Play({}, L"-vk_collect").interactive);
}

TEST(VkInteractive, WithoutTheSwitchNothingChanges)
{
    CHECK(Error(Play({}, L"-n7_interactive")) == "flat UI requires exactly one -immersion_reference");
    CHECK(!Play({}, L"-n7_interactive").interactive);
}
