#pragma once

// Startup option selection by GPT-6.2 Sol (Codex).
// N4.1 -vk_textures opt-in by Amazon Ergo 1.0 (Bedrock US), December 2026.
// N4.2 paired reduced static surfaces by Amazon Ergo 1.0 (Bedrock US),
// model ID us.amazon.ergo-1.0, provider amazon-bedrock, December 2026.
// N4.3 instanced foliage opt-ins by Amazon Ergo 1.0 (model ID:
// us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// N4.4 atmosphere opt-ins by Amazon Ergo 1.0 (model ID:
// us.amazon.ergo-1.0; provider: amazon-bedrock), 14 December 2026.
// N5.1 -vk_walk opt-in by Gemini 4 Hydrogen (Medium), December 2026.
// N6.1 -vk_rigid / -r4_rigid opt-ins by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.1 -r4_rigid_control (matched opaque R4 control) option by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.2 -vk_skin / -r4_skin / -skin_actor_route opt-ins by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.3 -level_hands first-person hands opt-in (paired with -vk_skin, or with -r4_skin and
// -r4_rigid_control) by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.3 -level_ui / -level_ui_exit_menu / -level_ui_inventory flat UI opt-ins by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// N6.4 -vk_replay_next one-shot replay continuation opt-in by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026;
// narrowed to Vulkan game + -vk_live + -level_ui (R4 rejected) by Claude Sonnet 5.5, 14 December 2026.
// N7 M1 -level_light_inputs lighting input opt-in on the existing -level_hands modes only (Vulkan -vk_skin route and matched R4 -r4_rigid_control route), requiring exactly one -immersion_reference, -immersion_sim and -immersion_replay, by Mistral Vibe (mistral-large-4-0), engine worker A, 14 December 2026.
// N7 M1 -level_static_inputs static material metadata gate opt-in on top of an accepted -level_light_inputs request only (so a matched R4 or Vulkan hands route), rejecting any flat UI menu combination, by Mistral Vibe (mistral-large-4-0), 14 December 2026.
// N71Armed -level_model_inputs live model+weather collector opt-in on top of an accepted -level_static_inputs request only (so the inherited matched R4 or Vulkan live hands routes), rejecting any flat UI menu combination, by Mistral Vibe (mistral-large-4-0), 15 December 2026.
// N71Submit -level_deferred deferred packet submission opt-in on top of an accepted -level_model_inputs request only (so the Vulkan live reference hands route with the complete producer gates), rejecting any flat UI menu, replay continuation or matched R4 control combination, by Mistral Vibe (mistral-large-4-0), 15 December 2026.
// Provenance (N7.1, Claude Sonnet 5.5, claude-sonnet-5-5, 14 December 2026): this file's N7 block was split inside the N6.4 credit
// by an earlier edit; the two credits above are now separate and unchanged in wording. No option behaviour was changed.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock); Gemini 4 Hydrogen (Medium); Mistral Vibe (mistral-large-4-0); Claude Sonnet 5.5 (claude-sonnet-5-5).
#include "level_interactive_args.h"
#include "vk_replay_next.h"

#include <string>
#include <string_view>
#include <vector>

namespace vk_startup
{
enum class Mode { r4, probe, yard, game, invalid };

struct Options
{
    Mode mode = Mode::r4;
    const char* error = nullptr;
    bool validation = false;
    bool controls = false;
    bool world = false;
    bool textures = false;
    bool live = false;
    bool reloadWorld = false;
    bool reference = false;
    bool liveReference = false;
    bool surface = false; // -vk_surface (Vulkan DLL) or -r4_surface (R4 control, no DLL)
    bool foliage = false; // -vk_foliage or -r4_foliage; always paired with its backend's surface
    bool atmosphere = false; // -vk_atmosphere or -r4_atmosphere; always paired with its backend's foliage
    bool rigid = false; // -vk_rigid or -r4_rigid; always paired with its backend's atmosphere
    bool rigidControl = false; // -r4_rigid_control: matched opaque R4 control; always with -r4_rigid and -immersion_reference
    bool skin = false; // -vk_skin or -r4_skin; always paired with its backend's rigid
    bool skinActorRoute = false; // -skin_actor_route: supplemental actor route capture list; always with skin
    bool hands = false; // -level_hands: first-person arm stream; always paired with skin (R4: also the matched control)
    bool lightInputs = false; // -level_light_inputs: lighting input stream; only with hands and exactly one reference/sim/replay each
    bool staticInputs = false; // -level_static_inputs: static material gate; only with an accepted -level_light_inputs (matched R4 or Vulkan hands), never with flat UI
    bool modelInputs = false; // [N71Armed] -level_model_inputs: live model+weather collector gate; only with an accepted -level_static_inputs (inheriting the matched hands routes), never with flat UI
    bool deferred = false; // [N71Submit] -level_deferred: deferred packet submission; only with an accepted -level_model_inputs on the Vulkan live reference hands route, never with flat UI, replay continuation or the R4 control
    bool flat = false; // -level_ui: flat UI frame (real HUD/menu collector); always paired with hands and an exact reference replay
    bool flatExitMenu = false; // -level_ui_exit_menu: paused-menu route; only with flat, exclusive with flatInventory
    bool flatInventory = false; // -level_ui_inventory: inventory route; only with flat, exclusive with flatExitMenu
    bool interactive = false; // accepted -n7_interactive: flat UI and normal play without a replay
    bool omitDraw = false;
    bool shiftTransform = false;
    unsigned pose = 0;
    bool startupOnly = false;
    bool walk = false; // -vk_walk: opt-in live telemetry for no-replay in-level player control
    bool collect = false; // -vk_collect: DX12 CPU scene collection; only with -vk_live -vk_world
    // -r4_reference_pose: the R4 control of the -vk_collect route. It adds only the physics join and the
    // stable crouch choice to a reference replay; -vk_collect applies both by itself.
    bool r4ReferencePose = false;
    bool pinsReferencePose() const { return collect || r4ReferencePose; }
    // The module takes submitFrame only on a deferred device. -vk_collect submits that way
    // without -level_deferred's old-route packet, so this is wider than `deferred`.
    bool needsDeferredDevice() const { return deferred || collect; }
    // -r4_still_wind: R4 comparison control. Shaders get zero wind velocity and tree setup, so trees and
    // grass do not move; the environment keeps the real wind. Only with -immersion_reference and -r4_reference_pose.
    bool r4StillWind = false;
    // -r4_no_grass: R4 comparison control, or OGSR_VK_NO_GRASS=1 for a -vk_collect run (its argument
    // line has no room for a switch), rsDetails is cleared at startup (rs_detail exists only in
    // Debug builds). Same guards as -r4_still_wind.
    bool r4NoGrass = false;
    // -r4_no_emissive: R4 comparison control, both R4 emissive passes are skipped. Same guards as -r4_no_grass.
    bool r4NoEmissive = false;
    std::string replayNext; // -vk_replay_next <relative .imr>: the one continuation replay; empty = off (only with flat)

    // The matched opaque R4 control (-r4_rigid_control) on the R4 reference path. Select() already
    // guarantees -r4_rigid and -immersion_reference; the live reference state is checked at render time.
    bool matchedRigidControl() const { return rigid && liveReference && rigidControl; }
};

// Takes arguments after the executable name. Windows supplies the tokenization.
// The OGSR_* variables of an environment block (GetEnvironmentStringsW), as
// "NAME=value" with the name in upper case. Every one is a test switch: the
// engine log names them all and the scorers reject one the run does not call for.
inline std::vector<std::string> TestSwitches(const wchar_t* block)
{
    std::vector<std::string> found;
    for (const wchar_t* at = block; at && *at; at += std::wstring_view(at).size() + 1)
    {
        const std::wstring_view entry(at);
        const size_t equals = entry.find(L'=', 1);
        if (equals == std::wstring_view::npos || equals < 5)
            continue;
        std::string line;
        for (size_t i = 0; i < entry.size(); ++i)
        {
            wchar_t c = entry[i];
            if (i < equals && c >= L'a' && c <= L'z')
                c -= L'a' - L'A';
            line += c >= 32 && c < 127 ? static_cast<char>(c) : '?';
        }
        if (line.compare(0, 5, "OGSR_") == 0)
            found.push_back(line);
    }
    return found;
}

inline Options Select(const wchar_t* const* args, int count)
{
    Options result;
    bool game = false;
    bool yard = false;
    bool probe = false;
    bool probeDump = false;
    bool otherRenderer = false;
    bool autoStart = false;
    bool vkSurface = false;
    bool r4Surface = false;
    bool vkFoliage = false;
    bool r4Foliage = false;
    bool vkAtmosphere = false;
    bool r4Atmosphere = false;
    bool duplicateFoliage = false;
    bool duplicateAtmosphere = false;
    bool vkRigid = false;
    bool r4Rigid = false;
    bool duplicateRigid = false;
    bool r4RigidControl = false;
    bool duplicateRigidControl = false;
    bool vkSkin = false;
    bool r4Skin = false;
    bool duplicateSkin = false;
    bool actorRoute = false;
    bool duplicateActorRoute = false;
    bool handsSwitch = false;
    bool duplicateHands = false;
    bool lightInputsSwitch = false;
    bool duplicateLightInputs = false;
    bool staticInputsSwitch = false;
    bool duplicateStaticInputs = false;
    bool modelInputsSwitch = false; // [N71Armed] -level_model_inputs
    bool duplicateModelInputs = false;
    bool deferredSwitch = false; // [N71Submit] -level_deferred
    bool duplicateDeferred = false;
    bool hasReference = false;
    bool duplicateReference = false;
    bool nonR4Renderer = false;
    bool hasImmersion = false;
    bool levelUi = false;
    bool duplicateLevelUi = false;
    bool levelUiExitMenu = false;
    bool duplicateLevelUiExitMenu = false;
    bool levelUiInventory = false;
    bool duplicateLevelUiInventory = false;
    bool hasSim = false;
    bool duplicateSim = false;
    bool hasReplay = false;
    bool duplicateReplay = false;
    bool collectSwitch = false;
    bool referencePoseSwitch = false;
    bool stillWindSwitch = false;
    bool noGrassSwitch = false;
    bool noEmissiveSwitch = false;
    bool hasReplayNext = false;
    bool duplicateReplayNext = false;
    const char* replayNextProblem = nullptr;
    std::string replayNextValue;

    for (int i = 0; i < count; ++i)
    {
        const std::wstring_view arg = args[i];
        if (arg == L"-renderer_r5_vk")
            game = true;
        else if (arg == L"-r5_yard")
            yard = true;
        else if (arg == L"-vk_level_probe")
            probe = true;
        else if (arg == L"-vk_level_probe_dump")
            probeDump = true;
        else if (arg == L"-vk_validation")
            result.validation = true;
        else if (arg == L"-r4_live_world")
            result.liveReference = true;
        else if (arg == L"-r4_world")
            result.reference = true;
        else if (arg == L"-world_doorway" || arg == L"-world_indoor")
        {
            if (result.pose) result.error = "choose only one diagnostic camera";
            result.pose = arg == L"-world_doorway" ? 1u : 2u;
        }
        else if (arg == L"-vk_world_omit")
            result.omitDraw = true;
        else if (arg == L"-vk_world_shift")
            result.shiftTransform = true;
        else if (arg == L"-vk_world_reload")
            result.reloadWorld = true;
        else if (arg == L"-vk_live")
            result.live = true;
        else if (arg == L"-vk_world")
            result.world = true;
        else if (arg == L"-vk_textures")
            result.textures = true;
        else if (arg == L"-vk_surface")
            vkSurface = true;
        else if (arg == L"-r4_surface")
            r4Surface = true;
        else if (arg == L"-vk_foliage")
        {
            if (vkFoliage)
                duplicateFoliage = true;
            vkFoliage = true;
        }
        else if (arg == L"-r4_foliage")
        {
            if (r4Foliage)
                duplicateFoliage = true;
            r4Foliage = true;
        }
        else if (arg == L"-vk_atmosphere")
        {
            if (vkAtmosphere)
                duplicateAtmosphere = true;
            vkAtmosphere = true;
        }
        else if (arg == L"-r4_atmosphere")
        {
            if (r4Atmosphere)
                duplicateAtmosphere = true;
            r4Atmosphere = true;
        }
        else if (arg == L"-vk_rigid")
        {
            if (vkRigid)
                duplicateRigid = true;
            vkRigid = true;
        }
        else if (arg == L"-r4_rigid")
        {
            if (r4Rigid)
                duplicateRigid = true;
            r4Rigid = true;
        }
        else if (arg == L"-r4_rigid_control")
        {
            if (r4RigidControl)
                duplicateRigidControl = true;
            r4RigidControl = true;
        }
        else if (arg == L"-vk_skin")
        {
            if (vkSkin)
                duplicateSkin = true;
            vkSkin = true;
        }
        else if (arg == L"-r4_skin")
        {
            if (r4Skin)
                duplicateSkin = true;
            r4Skin = true;
        }
        else if (arg == L"-skin_actor_route")
        {
            if (actorRoute)
                duplicateActorRoute = true;
            actorRoute = true;
        }
        else if (arg == L"-level_hands")
        {
            if (handsSwitch)
                duplicateHands = true;
            handsSwitch = true;
        }
        else if (arg == L"-level_light_inputs")
        {
            if (lightInputsSwitch)
                duplicateLightInputs = true;
            lightInputsSwitch = true;
        }
        else if (arg == L"-level_static_inputs")
        {
            if (staticInputsSwitch)
                duplicateStaticInputs = true;
            staticInputsSwitch = true;
        }
        else if (arg == L"-level_model_inputs") // [N71Armed]
        {
            if (modelInputsSwitch)
                duplicateModelInputs = true;
            modelInputsSwitch = true;
        }
        else if (arg == L"-level_deferred") // [N71Submit]
        {
            if (deferredSwitch)
                duplicateDeferred = true;
            deferredSwitch = true;
        }
        else if (arg == L"-level_ui")
        {
            if (levelUi)
                duplicateLevelUi = true;
            levelUi = true;
        }
        else if (arg == L"-level_ui_exit_menu")
        {
            if (levelUiExitMenu)
                duplicateLevelUiExitMenu = true;
            levelUiExitMenu = true;
        }
        else if (arg == L"-level_ui_inventory")
        {
            if (levelUiInventory)
                duplicateLevelUiInventory = true;
            levelUiInventory = true;
        }
        else if (arg == L"-vk_replay_next")
        {
            if (hasReplayNext)
                duplicateReplayNext = true;
            hasReplayNext = true;
            // The value is consumed here so it is never read as a switch. A following "-x" is a missing value.
            const bool hasValue = i + 1 < count;
            std::string narrow;
            bool ascii = hasValue;
            if (hasValue)
            {
                for (const wchar_t* c = args[i + 1]; *c; ++c)
                {
                    if (*c >= 128)
                        ascii = false;
                    narrow += *c < 128 ? static_cast<char>(*c) : '?';
                }
            }
            const char* problem = vk_replay_next::ValueProblem(hasValue && ascii, narrow);
            if (hasValue && !narrow.empty() && narrow.front() != '-')
                ++i; // consume a non-switch value even when it is rejected
            if (problem && !replayNextProblem)
                replayNextProblem = problem;
            if (!problem && replayNextValue.empty())
                replayNextValue = narrow;
        }
        else if (arg == L"-vk_collect")
            collectSwitch = true;
        else if (arg == L"-r4_reference_pose")
            referencePoseSwitch = true;
        else if (arg == L"-r4_still_wind")
            stillWindSwitch = true;
        else if (arg == L"-r4_no_grass")
            noGrassSwitch = true;
        else if (arg == L"-r4_no_emissive")
            noEmissiveSwitch = true;
        else if (arg == L"-vk_controls")
            result.controls = true;
        else if (arg == L"-vk_startup_only")
            result.startupOnly = true;
        else if (arg == L"-vk_walk")
            result.walk = true;
        else if (arg == L"-immersion_replay" || arg == L"-immersion_sim" || arg == L"-immersion_reference")
        {
            hasImmersion = true;
            if (arg == L"-immersion_reference")
            {
                if (hasReference)
                    duplicateReference = true;
                hasReference = true;
            }
            else if (arg == L"-immersion_sim")
            {
                if (hasSim)
                    duplicateSim = true;
                hasSim = true;
            }
            else
            {
                if (hasReplay)
                    duplicateReplay = true;
                hasReplay = true;
            }
        }
        else if (arg == L"-start" || arg == L"-load")
            autoStart = true;
        else if (arg == L"-r4")
            otherRenderer = true;
        else if (arg == L"-r1" || arg == L"-r2" || arg == L"-r3" || arg == L"-r5"
            || arg == L"-r5_native" || arg == L"-r5_timeline")
        {
            otherRenderer = true;
            nonR4Renderer = true;
        }
        else if (arg == L"-renderer")
        {
            otherRenderer = true;
            if (i + 1 >= count || std::wstring_view(args[i + 1]) != L"renderer_r4")
                nonR4Renderer = true;
        }
        else if (arg.starts_with(L"-renderer="))
        {
            otherRenderer = true;
            if (arg.substr(10) != L"renderer_r4")
                nonR4Renderer = true;
        }
        else if (arg.starts_with(L"-renderer_r"))
        {
            otherRenderer = true;
            if (arg != L"-renderer_r4")
                nonR4Renderer = true;
        }
    }

    // The collect route arms DX12's producers with their own -level_* chain. Three of
    // those tokens are also old-route switches; on this route they select nothing here.
    if (collectSwitch)
        handsSwitch = lightInputsSwitch = deferredSwitch = false;

    result.surface = vkSurface || r4Surface;
    result.foliage = vkFoliage || r4Foliage;
    result.atmosphere = vkAtmosphere || r4Atmosphere;
    result.rigid = vkRigid || r4Rigid;
    result.rigidControl = r4RigidControl;
    result.skin = vkSkin || r4Skin;
    result.skinActorRoute = actorRoute;
    result.hands = handsSwitch;
    result.lightInputs = lightInputsSwitch;
    result.staticInputs = staticInputsSwitch;
    result.modelInputs = modelInputsSwitch; // [N71Armed]
    result.deferred = deferredSwitch; // [N71Submit]
    result.flat = levelUi;
    result.flatExitMenu = levelUiExitMenu;
    result.flatInventory = levelUiInventory;
    result.replayNext = replayNextValue;

    // Hands ride on the skin pairing (the arm leaves are skeleton parts packed by
    // the skin core). Checked first so the exact request is judged at once and a
    // rejected hands request never falls back to the narrower skin mode: a
    // duplicate or orphan switch, the actor route, a mixed backend, or the R4
    // control without its matched opaque mode all fail loudly. Without
    // -level_hands none of this runs and every earlier rule below is unchanged.
    // N6.3 flat UI is judged before everything else so an exact -level_ui request is accepted
    // or rejected whole: no duplicate, orphan mode flag, mixed route, missing hands pairing or
    // missing exact reference replay (-immersion_reference, -immersion_sim, -immersion_replay,
    // each exactly once). The backend pairing (Vulkan or matched R4) is then judged by the
    // hands rules below. Without any -level_ui flag none of this runs and nothing changes.
    // N6.4 continuation: judged first like the flat UI request it rides on. It is a flat UI reference
    // feature only: no duplicate, missing or unsafe value, no orphan without -level_ui, Vulkan only (-renderer_r5_vk and -vk_live; R4 is rejected even when the path matches), no mixed
    // exit-menu / inventory route. Without -vk_replay_next none of this runs.
    const level_interactive_args::Args interactiveArgs = level_interactive_args::Scan(args, count);
    const char* interactiveProblem = level_interactive_args::VulkanProblem(interactiveArgs);
    const bool interactive = !interactiveProblem && interactiveArgs.vulkan && level_interactive_args::Enabled(interactiveArgs);
    if (interactiveProblem)
        result.error = interactiveProblem;
    else if (duplicateReplayNext)
        result.error = "duplicate replay continuation request";
    else if (replayNextProblem)
        result.error = replayNextProblem;
    else if (hasReplayNext && !levelUi)
        result.error = "replay continuation requires -level_ui";
    else if (hasReplayNext && !(game && result.live))
        result.error = "replay continuation requires -renderer_r5_vk and -vk_live (not the R4 reference)";
    else if (hasReplayNext && (levelUiExitMenu || levelUiInventory))
        result.error = "replay continuation rejects flat UI routes";
    else if (duplicateLevelUi)
        result.error = "duplicate flat UI request";
    else if ((levelUiExitMenu || levelUiInventory) && !levelUi)
        result.error = "flat UI route flags require -level_ui";
    else if (duplicateLevelUiExitMenu || duplicateLevelUiInventory)
        result.error = "duplicate flat UI route request";
    else if (levelUiExitMenu && levelUiInventory)
        result.error = "choose one flat UI route";
    else if (levelUi && !handsSwitch && !collectSwitch)
        result.error = "flat UI requires -level_hands";
    else if (levelUi && !interactive && (!hasReference || duplicateReference))
        result.error = "flat UI requires exactly one -immersion_reference";
    else if (levelUi && !interactive && (!hasSim || duplicateSim))
        result.error = "flat UI requires exactly one -immersion_sim";
    else if (levelUi && !interactive && (!hasReplay || duplicateReplay))
        result.error = "flat UI requires exactly one -immersion_replay";
    else if (referencePoseSwitch && (game || nonR4Renderer))
        result.error = "-r4_reference_pose is for the R4 control only";
    else if (stillWindSwitch && !(hasReference && referencePoseSwitch))
        result.error = "-r4_still_wind requires -immersion_reference and -r4_reference_pose";
    else if (noGrassSwitch && !(hasReference && referencePoseSwitch))
        result.error = "-r4_no_grass requires -immersion_reference and -r4_reference_pose";
    else if (noEmissiveSwitch && !(hasReference && referencePoseSwitch))
        result.error = "-r4_no_emissive requires -immersion_reference and -r4_reference_pose";
    // -vk_collect replaces the old route's per-stream switches, so it takes none of them.
    else if (collectSwitch && !(game && result.live && result.world))
        result.error = "-vk_collect requires -renderer_r5_vk -vk_live -vk_world";
    else if (collectSwitch && (result.textures || vkSurface || r4Surface || vkFoliage || r4Foliage || vkAtmosphere ||
        r4Atmosphere || vkRigid || r4Rigid || r4RigidControl || vkSkin || r4Skin || actorRoute || staticInputsSwitch ||
        modelInputsSwitch || hasReplayNext))
        result.error = "-vk_collect rejects the old Vulkan route's switches";
    else if (lightInputsSwitch && duplicateLightInputs)
        result.error = "duplicate lighting input request";
    else if (lightInputsSwitch && !handsSwitch)
        result.error = "lighting inputs require -level_hands";
    else if (lightInputsSwitch && (!hasReference || duplicateReference))
        result.error = "lighting inputs require exactly one -immersion_reference";
    else if (lightInputsSwitch && (!hasSim || duplicateSim))
        result.error = "lighting inputs require exactly one -immersion_sim";
    else if (lightInputsSwitch && (!hasReplay || duplicateReplay))
        result.error = "lighting inputs require exactly one -immersion_replay";
    // N7 M1 -level_static_inputs rides on an accepted -level_light_inputs request
    // only, so the matched R4 or Vulkan hands pairing is inherited; it never
    // combines with a flat UI menu and every duplicate/orphan/invalid request
    // fails loudly with its own message.
    else if (duplicateStaticInputs)
        result.error = "duplicate static material input request";
    else if (staticInputsSwitch && !lightInputsSwitch)
        result.error = "static material inputs require -level_light_inputs";
    else if (staticInputsSwitch && (levelUi || levelUiExitMenu || levelUiInventory))
        result.error = "static material inputs reject flat UI routes";
    // [N71Armed] -level_model_inputs rides on an accepted -level_static_inputs
    // request only, so the inherited matched R4 / Vulkan live hands routes are
    // kept; it never combines with a flat UI menu and every duplicate/orphan/
    // invalid request fails loudly with its own message.
    else if (duplicateModelInputs)
        result.error = "duplicate model input request";
    else if (modelInputsSwitch && !staticInputsSwitch)
        result.error = "model inputs require -level_static_inputs";
    else if (modelInputsSwitch && (levelUi || levelUiExitMenu || levelUiInventory))
        result.error = "model inputs reject flat UI routes";
    // [N71Submit] -level_deferred rides on an accepted -level_model_inputs
    // request only, so the complete producer gates (surface, foliage,
    // atmosphere, rigid, skin, hands, light/static/model inputs and exactly
    // one reference/sim/replay each) are inherited; it stays on the Vulkan
    // live reference hands route only and never combines with a flat UI
    // menu, a replay continuation or the matched R4 control. Every
    // duplicate/orphan/R4/conflict request fails loudly with its own
    // message, independent of argument ordering.
    else if (duplicateDeferred)
        result.error = "duplicate deferred submission request";
    else if (deferredSwitch && !modelInputsSwitch)
        result.error = "deferred submission requires -level_model_inputs";
    else if (deferredSwitch && (levelUi || levelUiExitMenu || levelUiInventory))
        result.error = "deferred submission rejects flat UI routes";
    else if (deferredSwitch && hasReplayNext)
        result.error = "deferred submission rejects replay continuation";
    else if (deferredSwitch && (!vkSkin || r4Skin || r4RigidControl))
        result.error = "deferred submission requires the Vulkan hands route (not the matched R4 control)";
    else if (deferredSwitch && !(game && result.live && result.world && result.textures && vkSurface))
        result.error = "deferred submission requires the Vulkan live reference route";
    else if (handsSwitch && duplicateHands)
        result.error = "duplicate hands diagnostic request";
    else if (handsSwitch && !(vkSkin || r4Skin))
        result.error = "hands diagnostics require -vk_skin or -r4_skin";
    else if (handsSwitch && vkSkin && r4Skin)
        result.error = "choose one skin diagnostic backend";
    else if (handsSwitch && actorRoute)
        result.error = "hands diagnostics reject -skin_actor_route";
    else if (handsSwitch && vkSkin && r4RigidControl)
        result.error = "matched rigid control is R4 only";
    else if (handsSwitch && r4Skin && !r4RigidControl)
        result.error = "R4 hands diagnostics require -r4_rigid_control";
    // Skin rides on its backend's rigid pairing (the multi-bone set is the
    // rigid producer's Multi branch). Checked first so a missing prerequisite
    // is named precisely; every rigid and control rule below stays unchanged.
    else if (duplicateSkin)
        result.error = "duplicate skin diagnostic request";
    else if (duplicateActorRoute)
        result.error = "duplicate skin actor route request";
    else if (vkSkin && r4Skin)
        result.error = "choose one skin diagnostic backend";
    else if (vkSkin && !vkRigid)
        result.error = "Vulkan skin diagnostics require -vk_rigid";
    else if (r4Skin && !r4Rigid)
        result.error = "R4 skin diagnostics require -r4_rigid";
    else if (actorRoute && !(vkSkin || r4Skin))
        result.error = "skin actor route requires -vk_skin or -r4_skin";
    else if (duplicateRigidControl)
        result.error = "duplicate matched rigid control request";
    else if (r4RigidControl && vkRigid)
        result.error = "matched rigid control is R4 only";
    else if (r4RigidControl && !r4Rigid)
        result.error = "matched rigid control requires -r4_rigid";
    else if (r4RigidControl && !hasReference)
        result.error = "matched rigid control requires -immersion_reference";
    else if (r4RigidControl && duplicateReference)
        result.error = "matched rigid control rejects a duplicate -immersion_reference";
    else if (vkRigid && r4Rigid)
        result.error = "choose one rigid diagnostic backend";
    else if (duplicateRigid)
        result.error = "duplicate rigid diagnostic request";
    else if (vkRigid && !vkAtmosphere)
        result.error = "Vulkan rigid diagnostics require -vk_atmosphere";
    else if (r4Rigid && !r4Atmosphere)
        result.error = "R4 rigid diagnostics require -r4_atmosphere";
    else if (vkAtmosphere && r4Atmosphere)
        result.error = "choose one atmosphere diagnostic backend";
    else if (vkFoliage && r4Foliage)
        result.error = "choose one foliage diagnostic backend";
    else if (duplicateAtmosphere || duplicateFoliage)
        result.error = "duplicate atmosphere/foliage diagnostic request";
    else if (vkAtmosphere && !vkFoliage)
        result.error = "Vulkan atmosphere diagnostics require -vk_foliage";
    else if (r4Atmosphere && !r4Foliage)
        result.error = "R4 atmosphere diagnostics require -r4_foliage";
    else if (vkFoliage && !vkSurface)
        result.error = "Vulkan foliage diagnostics require -vk_surface";
    else if (r4Foliage && !r4Surface)
        result.error = "R4 foliage diagnostics require -r4_surface";
    else if (vkSurface && r4Surface)
        result.error = "choose one surface diagnostic backend";
    else if (vkSurface && (!result.live || !result.world || !result.textures))
        result.error = "Vulkan surface diagnostics require -vk_live -vk_world -vk_textures";
    else if (r4Surface && !result.liveReference)
        result.error = "R4 surface diagnostics require -r4_live_world";
    else if (r4Surface && nonR4Renderer)
        result.error = "R4 surface diagnostics require the R4 renderer";
    else if (result.liveReference && (result.reference || game || yard || probe || probeDump || !autoStart || result.pose || result.world))
        result.error = "live R4 comparison requires its own normal level load";
    else if (result.reloadWorld && (!result.live || !result.controls))
        result.error = "world reload requires -vk_live and -vk_controls";
    else if (result.live && (!result.world || result.pose || result.omitDraw || result.shiftTransform))
        result.error = "live camera requires -vk_world without fixed-pose controls";
    else if (result.textures && !result.world)
        result.error = "texture diagnostics require -vk_world";
    else if ((result.omitDraw || result.shiftTransform) &&
        (!result.world || !result.controls || result.pose || (result.omitDraw && result.shiftTransform)))
        result.error = "choose one Vulkan outdoor fault with -vk_world -vk_controls";
    else if (result.reference && (game || yard || probe || probeDump || !autoStart))
        result.error = "R4 diagnostic requires its own level load";
    else if (result.pose && !result.reference && !result.world)
        result.error = "fixed cameras require a world diagnostic";
    else if (result.world && (!game || !autoStart || result.startupOnly || yard || probe || probeDump))
        result.error = "world diagnostic requires a Vulkan game save";
    else if ((game || yard || probe || probeDump) && otherRenderer)
        result.error = "conflicting renderer selections";
    else if ((probe || probeDump) && (game || yard || autoStart || result.startupOnly || result.controls))
        result.error = "level probe cannot be combined with renderer or game startup";
    else if (yard && (!game || autoStart || result.startupOnly || result.controls))
        result.error = "yard requires -renderer_r5_vk -r5_yard without game startup";
    else if (!game && (result.startupOnly || result.controls))
        result.error = "Vulkan game controls require -renderer_r5_vk";
    else if (result.walk && !result.live)
        result.error = "walk telemetry requires -vk_live";
    else if (result.walk && hasImmersion)
        result.error = "walk telemetry cannot be combined with immersion flags";

    if (result.error)
    {
        result.mode = Mode::invalid;
        result.surface = false;
        result.foliage = false;
        result.atmosphere = false;
        result.rigid = false;
        result.rigidControl = false;
        result.skin = false;
        result.skinActorRoute = false;
        result.hands = false;
        result.lightInputs = false;
        result.staticInputs = false;
        result.modelInputs = false; // [N71Armed]
        result.deferred = false; // [N71Submit]
        result.flat = false;
        result.flatExitMenu = false;
        result.flatInventory = false;
        result.replayNext.clear();
        result.walk = false;
    }
    else if (probe || probeDump)
        result.mode = Mode::probe;
    else if (yard)
        result.mode = Mode::yard;
    else if (game)
        result.mode = Mode::game;

    result.collect = collectSwitch && !result.error;
    result.interactive = interactive && !result.error;
    result.r4ReferencePose = referencePoseSwitch && !result.error;
    result.r4StillWind = stillWindSwitch && !result.error;
    result.r4NoGrass = noGrassSwitch && !result.error;
    result.r4NoEmissive = noEmissiveSwitch && !result.error;
    return result;
}
}
