#include "stdafx.h"
#include "ImmersionReplay.h"
#include "../Include/immersion_replay_script.h"
#include "pip_bench.h"

#include "Actor.h"
#include "Actor_Flags.h"
#include "../xr_3da/IGame_Persistent.h"
#include "../xr_3da/Environment.h"
#include "Inventory.h"
#include "script_game_object.h"
#include "ai_space.h"
#include "level_graph.h"
#include "Level.h"
#include "Weapon.h"
#include "GameObject.h"
#include "ActorEffector.h"
#include "player_hud.h"
#include "HUDManager.h"
#include "UI.h"
#include "ui/UIDialogWnd.h"
#include "UICursor.h"
#include "xr_level_controller.h"
#include "../xr_3da/CameraBase.h"
#include "../xr_3da/xr_input.h"
#include "../xr_3da/XR_IOConsole.h"
#include "../xr_3da/xr_ioc_cmd.h"

#include <shellapi.h>
#include <array>
#include <cmath>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>
#include <set>

extern bool editor_override_time;

#pragma comment(lib, "shell32.lib")

extern bool Is3dssZoomed;
extern float g_3dss_pip_fov;
extern int ps_r_3dss_pip;
extern int ps_r_3dss_pip_opt_combine_direct, ps_r_3dss_pip_opt_details_cull, ps_r_3dss_pip_opt_lens_bounds,
    ps_r_3dss_pip_opt_light_faces, ps_r_3dss_pip_opt_mrt_trim, ps_r_3dss_pip_opt_skip_dead, ps_r_3dss_pip_opt_sun_frustum;

namespace ImmersionReplay
{
namespace
{
using namespace immersion_replay;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

constexpr unsigned FlashFrames = 3;
constexpr std::array ChannelNames{
    "cam_roll", "cam_pitch_s", "cam_y", "cam_surge", "cam_lat",
    "wpn_yaw", "wpn_pitch", "wpn_roll", "wpn_x", "wpn_y", "wpn_z"};
static_assert(ChannelNames.size() == static_cast<size_t>(Channel::Count));

struct Sample
{
    float target{};
    float x{};
    float v{};
    float output{};
    bool stepped{};
    bool softClamped{};
    bool outputClamped{};
};

struct Frame
{
    std::array<Sample, ChannelNames.size()> samples{};
    std::int64_t dx{};
    std::int64_t dy{};
    float cameraDt{};
    float weaponDt{};
    float z{};
    std::string marker;
};

struct HeldAction
{
    EGameActions id;
    std::string name;
    bool stopSprintOnRelease{};
};

// Only enabled by a leading scope_fixture directive in an inventory benchmark.
// Never accept an item already present in the save, even for an identical section.
struct ScopeSetup
{
    std::string source, scope, target, weather;
    Fvector position{};
    float yaw{}, pitch{}, seconds{};
    std::set<u16> existing;
    bool attached{}, activated{}, ready{}, survey{};
    bool previousGod = psActorFlags.test(AF_GODMODE);
    bool previousOverride = editor_override_time;
    ~ScopeSetup()
    {
        psActorFlags.set(AF_GODMODE, previousGod);
        editor_override_time = previousOverride;
    }
};

struct Replay
{
    fs::path scriptPath;
    fs::path outputPath;
    Script script;
    std::vector<EGameActions> actionIds;
    std::vector<int> keyDiks;
    std::ofstream csv;
    std::vector<HeldAction> held;
    std::vector<int> heldKeys;
    CLevel* level{};
    CActor* actor{};
    Clock::time_point readySince{};
    Clock::time_point firstPresent{};
    Frame frame;
    size_t frames{};
    size_t nextCommand{};
    double elapsedMs{};
    u32 cameraFrame{u32(-1)};
    unsigned played{};   // non-flash frames started so far
    int playIndex{-1};   // index of the current frame among the non-flash frames, -1 for flash
    bool benchReplay{};  // a leading "cmd pip_bench replay" asked for the PiP bench
    bool exportInventory{};
    bool captureRoute{};
    std::unique_ptr<ScopeSetup> setup;
    bool pendingFrame{};
    bool finishAfterFrame{};
    bool quitAfterFrame{};
};

std::unique_ptr<Replay> replay;
bool leadingCommands = false;

std::string Utf8(const fs::path& path)
{
    const auto value = path.u8string();
    return {value.begin(), value.end()};
}

fs::path ConsolePath(std::string_view path)
{
    return fs::path(std::u8string(path.begin(), path.end()));
}

void Error(const std::string& message)
{
    Log("immersion_replay: error " + message);
}

bool Reduced(float before, float after)
{
    return std::fabs(after) < std::fabs(before) * 0.99f;
}

void Release(CActor& actor, const HeldAction& action)
{
    actor.IR_OnKeyboardRelease(action.id);
    // The engine exposes sprint as a toggle. The script's "sprint" alias holds it
    // momentarily, without canceling sprint that was already toggled on by the player.
    if (action.stopSprintOnRelease && (actor.get_state_wishful() & mcSprint))
        actor.IR_OnKeyboardPress(kSPRINT_TOGGLE);
}

void ReleaseKeys(Replay& run)
{
    if (pInput)
        pInput->ClearInjectedKeyStates();
    if (g_pGameLevel)
        for (const int dik : run.heldKeys)
            Level().IR_OnKeyboardRelease(dik);
    run.heldKeys.clear();
}

void Finish()
{
    // The bench CSV is closed here (or earlier, on the last frame) before the replay reports done.
    PipBench_ReplayAbort("replay_finished");
    auto finished = std::move(replay);
    if (!finished)
        return;
    ReleaseKeys(*finished);
    if (!finished->csv.is_open())
        return;

    if (finished->actor && Actor() == finished->actor)
    {
        for (const auto& action : finished->held)
            Release(*finished->actor, action);
    }

    finished->csv.close();
    if (!finished->csv)
        Error("could not write " + Utf8(finished->outputPath));
    Log("immersion_replay: done frames=" + std::to_string(finished->frames) + " csv=" + Utf8(finished->outputPath));
}

void Arm(fs::path scriptPath, fs::path outputPath = {})
{
    if (replay)
    {
        Error("a replay is already armed or running");
        return;
    }

    string_path root;
    FS.update_path(root, "$app_data_root$", "");
    const fs::path appData{root};

    auto next = std::make_unique<Replay>();
    next->scriptPath = scriptPath.is_absolute() ? scriptPath : appData / scriptPath;
    if (!outputPath.empty())
        next->outputPath = outputPath.is_absolute() ? outputPath : appData / outputPath;

    std::ifstream input(next->scriptPath, std::ios::binary);
    if (!input)
    {
        Error("could not open " + Utf8(next->scriptPath));
        return;
    }
    std::string error;
    if (!ParseScript(input, next->script, error))
    {
        Error(Utf8(next->scriptPath) + ": " + error);
        return;
    }

    next->actionIds.resize(next->script.commands.size(), kNOTBINDED);
    for (size_t i = 0; i < next->script.commands.size(); ++i)
    {
        const auto& command = next->script.commands[i];
        if (command.op != Op::Down && command.op != Op::Up)
            continue;

        const bool sprint = _stricmp(command.text.c_str(), "sprint") == 0;
        const char* name = sprint ? "sprint_toggle" : command.text.c_str();
        // Search the bounded binding table. Actor input receives the action ID after
        // physical-key dispatch, so the script works even when the action is unbound.
        const auto action = std::find_if(actions.begin(), actions.end(),
            [name](const _action& binding) { return _stricmp(binding.action_name, name) == 0; });
        if (action == actions.end())
        {
            Error(Utf8(next->scriptPath) + ": line " + std::to_string(command.line) + ": unknown action " + command.text);
            return;
        }
        next->actionIds[i] = action->id;
    }

    next->keyDiks.assign(next->script.commands.size(), -1);
    for (size_t i = 0; i < next->script.commands.size(); ++i)
    {
        const auto& command = next->script.commands[i];
        if (command.op != Op::KeyDown && command.op != Op::KeyUp)
            continue;
        const auto* key = keyname_to_ptr(command.text.c_str());
        if (!key || key->dik < 0 || key->dik > MOUSE_8)
        {
            Error(Utf8(next->scriptPath) + ": line " + std::to_string(command.line) + ": unknown key " + command.text);
            return;
        }
        next->keyDiks[i] = key->dik;
    }
    next->benchReplay = HasLeadingPipBenchReplay(next->script);
    replay = std::move(next);
}

void AppendInvSectionsHeaderBeforeEol(std::ofstream& out)
{
    out.flush();
    out.seekp(-1, std::ios_base::end);
    out << ",inv_sections" << '\n';
}

void AppendInvSectionsBeforeEol(std::ofstream& out, const Replay& run)
{
    std::map<std::string, int> sectionCounts;
    for (auto* item : run.actor->inventory().m_all)
        if (item)
            ++sectionCounts[item->object().cNameSect().c_str()];
    std::string invSections;
    for (const auto& [sect, count] : sectionCounts)
    {
        if (!invSections.empty())
            invSections += ';';
        invSections += sect + ':' + std::to_string(count);
    }
    out.flush();
    out.seekp(-1, std::ios_base::end);
    out << ',';
    out << invSections;
    out << '\n';
}

bool OpenCsv(Replay& run)
{
    std::error_code error;
    const bool defaultPath = run.outputPath.empty();
    if (defaultPath)
    {
        string_path root;
        FS.update_path(root, "$app_data_root$", "");
        const std::time_t now = std::time(nullptr);
        std::tm local{};
        localtime_s(&local, &now);
        char timestamp[32]{};
        std::strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M%S", &local);
        auto fileName = run.scriptPath.stem();
        fileName += std::string{"_"} + timestamp + ".csv";
        run.outputPath = fs::path(root) / "immersion_replay" / fileName;
    }

    const auto absolute = fs::absolute(run.outputPath, error);
    if (error)
    {
        Error("could not resolve CSV path " + Utf8(run.outputPath) + ": " + error.message());
        return false;
    }
    run.outputPath = absolute.lexically_normal();
    if (fs::exists(run.outputPath, error) &&
        (defaultPath || fs::equivalent(run.scriptPath, run.outputPath, error)))
    {
        Error("CSV would replace an existing file: " + Utf8(run.outputPath));
        return false;
    }
    fs::create_directories(run.outputPath.parent_path(), error);
    if (error)
    {
        Error("could not create CSV directory: " + error.message());
        return false;
    }

    run.csv.open(run.outputPath, std::ios::binary | std::ios::trunc);
    if (!run.csv)
    {
        Error("could not open CSV " + Utf8(run.outputPath));
        return false;
    }

    run.csv.imbue(std::locale::classic());
    run.csv << std::setprecision(std::numeric_limits<float>::max_digits10);
    run.csv << "frame,t_ms,dt,zoom,z,pip,in_dx,in_dy,cam_yaw,cam_pitch,actions,marker";
    for (const char* name : ChannelNames)
        for (const char* suffix : {".tgt", ".x", ".v", ".out", ".clamp"})
            run.csv << ',' << name << suffix;
    if (run.benchReplay)
        run.csv << ",level,weather,actor_x,actor_y,actor_z,god_mode,host_id,scope_id,dynamic_zoom,pip_fov,opt_mask,env_seconds,rain_density,zoomed,active_id";
    run.csv << ",ui_menu,cursor_x,cursor_y,hud_yaw,hud_pitch,hud_roll,hud_x,hud_y,hud_z,shot_yaw_err,shot_pitch_err,active_section,addon_flags,scope_section,inv_count,hud_state,ammo";
    run.csv << '\n';
    AppendInvSectionsHeaderBeforeEol(run.csv);
    Log("immersion_replay: start " + Utf8(run.scriptPath) + " csv=" + Utf8(run.outputPath));
    return true;
}

void WriteField(std::ostream& out, std::string_view text)
{
    if (text.find_first_of(",\"\r\n") == text.npos)
    {
        out << text;
        return;
    }
    out << '"';
    for (const auto ch : text)
    {
        if (ch == '"')
            out << '"';
        out << ch;
    }
    out << '"';
}

// Use the merged game configuration, including packed data and inherited entries.
bool ExportInventory(const Replay& run)
{
    auto path = run.outputPath;
    path.replace_extension(".inventory");
    if (fs::exists(path))
        return false;
    std::ofstream out(path, std::ios::binary);
    constexpr const char* keys[] = {"class", "scope_status", "scope_name", "scope_names", "3dss_enabled",
        "scope_dynamic_zoom", "scope_zoom_factor", "scope_texture"};
    out << "section";
    for (auto key : keys)
        out << ',' << key;
    out << ",respawns\n";
    for (const auto& [name, section] : pSettings->sections_ordered())
    {
        WriteField(out, name.c_str());
        for (auto key : keys)
        {
            out << ',';
            const auto item = section->Data.find(key);
            if (item != section->Data.end() && item->second.size())
                WriteField(out, item->second.c_str());
        }
        std::string respawns;
        for (const auto& [key, value] : section->Ordered_Data)
        {
            constexpr std::string_view prefix = "scope_respawn_";
            const std::string_view field{key.c_str() ? key.c_str() : ""};
            if (field.starts_with(prefix) && value.size())
            {
                if (!respawns.empty())
                    respawns += ',';
                respawns += field.substr(prefix.size());
                respawns += '=';
                respawns += value.c_str();
            }
        }
        out << ',';
        WriteField(out, respawns);
        out << '\n';
    }
    out.close();
    return out.good();
}

void SetAction(Replay& run, const Command& command, EGameActions id)
{
    auto found = std::find_if(run.held.begin(), run.held.end(),
        [id](const HeldAction& action) { return action.id == id; });
    if (command.op == Op::Up)
    {
        if (found != run.held.end())
        {
            Release(*run.actor, *found);
            run.held.erase(found);
        }
        return;
    }

    if (found != run.held.end())
        return;

    const bool sprint = _stricmp(command.text.c_str(), "sprint") == 0;
    const bool wasSprinting = (run.actor->get_state_wishful() & mcSprint) != 0;
    if (!sprint || !wasSprinting)
        run.actor->IR_OnKeyboardPress(id);
    run.held.push_back({id, command.text, sprint && !wasSprinting});
}

void Mouse(Replay& run, const Command& command, double elapsedMs)
{
    const bool smooth = command.op == Op::MouseSmooth;
    const int dx = MousePosition(command.dx, elapsedMs, command.ms, smooth) -
        (command.ms ? MousePosition(command.dx, run.elapsedMs, command.ms, smooth) : 0);
    const int dy = MousePosition(command.dy, elapsedMs, command.ms, smooth) -
        (command.ms ? MousePosition(command.dy, run.elapsedMs, command.ms, smooth) : 0);
    if (dx || dy)
        run.actor->IR_OnMouseMove(dx, dy);
    run.frame.dx += dx;
    run.frame.dy += dy;
}

void PlayFrame(Replay& run, bool firstPlayedFrame)
{
    // The first non-flash frame consumes no script time, whatever the flash length was (it lasts
    // at least FlashFrames frames and 100 ms, so a fast machine shows many more flash frames).
    double budgetMs = firstPlayedFrame ? 0.0 :
        1000.0 * (run.script.fixedDt > 0 ? run.script.fixedDt : Device.fTimeDeltaReal);
    for (const int dik : run.heldKeys)
        Level().IR_OnKeyboardHold(dik);
    while (run.nextCommand < run.script.commands.size())
    {
        const auto& command = run.script.commands[run.nextCommand];
        if (command.op == Op::Wait || command.op == Op::Mouse || command.op == Op::MouseSmooth)
        {
            const double advance = std::min(budgetMs, command.ms - run.elapsedMs);
            const double elapsed = run.elapsedMs + advance;
            if (command.op != Op::Wait)
                Mouse(run, command, elapsed);
            budgetMs -= advance;
            run.elapsedMs = elapsed;
            if (elapsed < command.ms)
                break;
            run.elapsedMs = 0;
            ++run.nextCommand;
            continue;
        }

        const size_t index = run.nextCommand++;
        switch (command.op)
        {
        case Op::Console: {
            // Console commands can stop this replay synchronously.
            const auto text = command.text;
            // GA handles dynamic magnification in the level wheel callback, before actor input.
            if (run.setup && (text == "scope_wheel up" || text == "scope_wheel down"))
                Level().IR_OnMouseWheel(text == "scope_wheel up" ? 120 : -120);
            else
                Console->Execute(text.c_str());
            if (replay.get() != &run || !replay->pendingFrame)
                return;
            break;
        }
        case Op::Marker:
            if (!run.frame.marker.empty())
                run.frame.marker += '+';
            run.frame.marker += command.text;
            PipBench_ReplayOnMarker(command.text);
            Log("immersion_replay: marker " + command.text + " frame=" + std::to_string(run.frames));
            break;
        case Op::Down:
        case Op::Up:
            SetAction(run, command, run.actionIds[index]);
            break;
        case Op::KeyDown: {
            const int dik = run.keyDiks[index];
            if (std::find(run.heldKeys.begin(), run.heldKeys.end(), dik) != run.heldKeys.end())
                break;
            run.heldKeys.push_back(dik);
            if (pInput)
                pInput->SetInjectedKeyState(dik, true);
            Level().IR_OnKeyboardPress(dik);
            break;
        }
        case Op::KeyUp: {
            const int dik = run.keyDiks[index];
            const auto it = std::find(run.heldKeys.begin(), run.heldKeys.end(), dik);
            if (it == run.heldKeys.end())
                break;
            run.heldKeys.erase(it);
            if (pInput)
                pInput->SetInjectedKeyState(dik, false);
            Level().IR_OnKeyboardRelease(dik);
            break;
        }
        case Op::Cursor: {
            Fvector2 pos;
            pos.set(std::clamp<float>(static_cast<float>(command.dx), 0.f, UI_BASE_WIDTH),
                std::clamp<float>(static_cast<float>(command.dy), 0.f, UI_BASE_HEIGHT));
            if (GetUICursor())
                GetUICursor()->SetUICursorPosition(pos);
            if (Has_HUD() && HUD().GetUI())
                if (auto* receiver = HUD().GetUI()->MainInputReceiver())
                    receiver->OnMouse(pos.x, pos.y, WINDOW_MOUSE_MOVE);
            break;
        }
        case Op::Give: {
            if (!pSettings->section_exist(command.text.c_str()))
            {
                Error("line " + std::to_string(command.line) + ": section does not exist: " + command.text);
                break;
            }
            Console->Execute(("g_spawn_to_inventory " + command.text).c_str());
            if (replay.get() != &run || !replay->pendingFrame)
                return;
            break;
        }
        case Op::Quit:
            run.quitAfterFrame = true;
            run.nextCommand = run.script.commands.size();
            break;
        default:
            break;
        }
    }

    for (const auto& action : run.held)
        run.actor->IR_OnKeyboardHold(action.id);
    run.finishAfterFrame = run.nextCommand == run.script.commands.size();
}

class CCC_Replay final : public IConsole_Command
{
public:
    explicit CCC_Replay(LPCSTR name) : IConsole_Command(name)
    {
        bLowerCaseArgs = FALSE;
        bEmptyArgsHandled = TRUE;
        SetCanSave(false);
    }

    void Execute(LPCSTR args) override
    {
        std::string_view rest{args};
        std::string_view scriptPath, outputPath;
        if (!TakeArgument(rest, scriptPath) || scriptPath.empty() ||
            (!rest.empty() && (!TakeArgument(rest, outputPath) || outputPath.empty())) || !rest.empty())
        {
            Error("usage: immersion_replay <file> [csv_out]");
            return;
        }
        Arm(ConsolePath(scriptPath), ConsolePath(outputPath));
        if (replay)
            Console->Hide();
    }
};

class CCC_ReplayStop final : public IConsole_Command
{
public:
    explicit CCC_ReplayStop(LPCSTR name) : IConsole_Command(name)
    {
        bEmptyArgsHandled = TRUE;
        SetCanSave(false);
    }

    void Execute(LPCSTR args) override
    {
        if (*args)
            Error("usage: immersion_replay_stop");
        else
            Finish();
    }
};

bool BeginSetup(Replay& run, const std::string& args)
{
    if (!run.exportInventory || !run.benchReplay || run.setup)
        return false;
    auto& f = *(run.setup = std::make_unique<ScopeSetup>());
    std::istringstream input(args);
    input.imbue(std::locale::classic());
    std::string level, extra;
    if (!(input >> f.source >> f.scope >> f.target >> level >> f.position.x >> f.position.y >> f.position.z
              >> f.yaw >> f.pitch >> f.weather >> f.seconds) || input >> extra ||
        level != Level().name().c_str() || f.seconds < 0 || f.seconds >= 86400 ||
        !pSettings->section_exist(f.source.c_str()) || !pSettings->section_exist(f.scope.c_str()) ||
        !pSettings->section_exist(f.target.c_str()))
        return false;
    auto& env = g_pGamePersistent->Environment();
    if (!env.WeatherCycles.count(f.weather.c_str()))
        return false;
    f.survey = run.scriptPath.stem() == L"scope_survey";
    if (f.survey)
    {
        const auto& graph = ai().level_graph();
        for (u32 id = 0; id < graph.header().vertex_count(); id += 11)
        {
            Fvector eye = graph.vertex_position(id);
            if (eye.distance_to(f.position) > 125.f)
                continue;
            eye.y += 1.6f;
            auto range = [&](float x, float y, float z) {
                collide::rq_result hit;
                Fvector direction;
                direction.set(x, y, z);
                return Level().ObjectSpace.RayPick(eye, direction, 150.f, collide::rqtStatic, hit, nullptr) ? hit.range : 150.f;
            };
            Msg("scope_fixture: vertex %u %.4f %.4f %.4f %.2f %.2f %.2f %.2f %.2f", id, eye.x, eye.y - 1.6f, eye.z,
                range(0,1,0), range(0,0,1), range(1,0,0), range(0,0,-1), range(-1,0,0));
        }
        for (const auto& [name, cycle] : env.WeatherCycles)
            for (auto* desc : cycle)
                if (desc->rain_density > 0.1f)
                    Msg("scope_fixture: rain %s %.0f %.3f", name.c_str(), desc->exec_time, desc->rain_density);
    }

    psActorFlags.set(AF_GODMODE, TRUE);
    editor_override_time = true;
    env.SetGameTime(f.seconds, 0.f);
    env.SetWeather(f.weather.c_str(), true);
    auto& inv = run.actor->inventory();
    for (auto* item : inv.m_all)
        f.existing.insert(item->object().ID());
    if (inv.ActiveItem())
        inv.Activate(NO_ACTIVE_SLOT);
    Console->Execute(("g_spawn_to_inventory " + f.source).c_str());
    if (f.survey && pSettings->section_exist("wpn_scope"))
    {
        if (pSettings->line_exist("wpn_scope", "visual") && pSettings->r_string("wpn_scope", "visual") && pSettings->r_string("wpn_scope", "visual")[0])
            Console->Execute("g_spawn_to_inventory wpn_scope");
        else
            Msg("scope_fixture: orphan wpn_scope lacks visual");
    }
    if (f.scope != f.source)
        Console->Execute(("g_spawn_to_inventory " + f.scope).c_str());
    return true;
}

bool PollSetup(Replay& run, Clock::time_point now)
{
    auto& f = *run.setup;
    auto& inv = run.actor->inventory();
    auto fresh = [&](const std::string& section) -> PIItem {
        for (auto* item : inv.m_all)
            if (!item->object().getDestroy() && !f.existing.count(item->object().ID()) &&
                section == item->object().cNameSect().c_str())
                return item;
        return nullptr;
    };
    if (!f.attached)
    {
        auto* host = fresh(f.source);
        auto* scope = fresh(f.scope);
        if (!host || !scope)
            return false;
        Msg("scope_fixture: spawned %s %u %s %u", f.source.c_str(), host->object().ID(), f.scope.c_str(), scope->object().ID());
        if (host != scope && (!host->CanAttach(scope) || !host->Attach(scope, true)))
        {
            Error("scope_fixture attachment rejected");
            return false;
        }
        f.attached = true;
        return false; // GA may destroy the original and spawn a replacement next frame.
    }
    auto* item = fresh(f.target);
    auto* weapon = item ? smart_cast<CWeapon*>(item) : nullptr;
    if (!weapon || !weapon->IsScopeAttached())
        return false;
    if (inv.ActiveItem() != item)
    {
        if (inv.ActiveItem() || f.activated)
            return false;
        if (!inv.InSlot(item))
        {
            const auto slot = item->BaseSlot();
            if (slot == NO_ACTIVE_SLOT)
                return false;
            item->SetSlot(slot);
            auto* old = inv.ItemFromSlot(slot);
            if ((old && !inv.Ruck(old)) || !inv.Slot(item, true))
                return false;
        }
        inv.Activate(item->GetSlot());
        f.activated = true;
        return false;
    }
    if (!f.ready)
    {
        // The normal collision search perturbs even a valid saved pose by up to half a metre.
        // Use surveyed walkable positions, reset velocity and let physics settle before counting.
        run.actor->lua_game_object()->SetActorPosition(f.position, true);
        run.actor->cam_Active()->Set(f.yaw, f.pitch, 0);
        if (f.survey)
            if (auto* orphan = fresh("wpn_scope"))
                Msg("scope_fixture: unpaired wpn_scope %u", orphan->object().ID());
        f.ready = true;
        run.readySince = now;
        Msg("scope_fixture: equipped %s %u", f.target.c_str(), item->object().ID());
    }
    return true;
}

void ArmFromCommandLine()
{
    int count{};
    auto argv = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!argv)
        return;

    for (int i = 1; i < count; ++i)
    {
        if (std::wstring_view{argv[i]} != L"-immersion_replay")
            continue;
        if (i + 1 == count || !*argv[i + 1] || *argv[i + 1] == L'-')
            Error("usage: -immersion_replay <file>");
        else
        {
            Arm(fs::path(argv[i + 1]));
            for (int j = 1; replay && j < count; ++j)
                if (std::wstring_view{argv[j]} == L"-scope_inventory")
                    replay->exportInventory = true;
                else if (std::wstring_view{argv[j]} == L"-scope_capture")
                    replay->captureRoute = true;
        }
        break;
    }
    LocalFree(argv);
}
} // namespace

void RegisterCommands()
{
    CMD1(CCC_Replay, "immersion_replay");
    CMD1(CCC_ReplayStop, "immersion_replay_stop");
    ArmFromCommandLine();
}

void OnFrame()
{
    if (!replay || !Device.b_is_Active)
        return;

    auto& run = *replay;
    PipBench_ReplayOnFrameStart();
    const auto now = Clock::now();
    auto* actor = Actor();
    const bool ready = g_pGameLevel && g_pGameLevel->bReady && actor && actor->g_Alive() &&
        Level().CurrentEntity() == actor;

    if (!run.csv.is_open())
    {
        if (run.setup && (run.actor != actor || run.level != g_pGameLevel))
        {
            Error("actor or level changed during fixture setup");
            Finish();
            return;
        }
        if (!ready || Device.Paused() || Device.dwPrecacheFrame)
        {
            if (run.setup)
                run.readySince = now;
            else
            {
                run.level = nullptr;
                run.actor = nullptr;
            }
            return;
        }
        if (run.level != &Level() || run.actor != actor)
        {
            run.level = &Level();
            run.actor = actor;
            run.readySince = now;
            struct LeadingGuard
            {
                LeadingGuard() { leadingCommands = true; }
                ~LeadingGuard() { leadingCommands = false; }
            } leading;
            while (run.nextCommand < run.script.commands.size() &&
                run.script.commands[run.nextCommand].op == Op::Console)
            {
                const auto text = run.script.commands[run.nextCommand++].text;
                if (text.starts_with("scope_fixture "))
                {
                    if (!BeginSetup(run, text.substr(14)))
                    {
                        Error("invalid scope_fixture");
                        Finish();
                        return;
                    }
                }
                else
                    Console->Execute(text.c_str());
                if (replay.get() != &run)
                    return;
            }
        }
        if (run.setup && !PollSetup(run, now))
        {
            if (now - run.readySince > std::chrono::seconds(15))
            {
                Error("scope_fixture readiness timeout");
                Finish();
            }
            return;
        }
        if (now - run.readySince < std::chrono::milliseconds(run.script.settleMs))
            return;
        if (!OpenCsv(run))
        {
            ReleaseKeys(run);
            PipBench_ReplayAbort("replay_csv_failed");
            replay.reset();
            return;
        }
        if (run.exportInventory && !ExportInventory(run))
        {
            Error("could not write scope inventory");
            ReleaseKeys(run);
            PipBench_ReplayAbort("inventory_failed");
            replay.reset();
            return;
        }
        if (run.benchReplay)
        {
            const PipBenchReplayInfo info{Utf8(run.scriptPath.stem()), Utf8(run.outputPath), run.script.fixedDt};
            if (!PipBench_ReplayStart(info))
            {
                // No bench, no replay: a replay recorded without its timings is useless.
                Error("pip_bench replay did not start");
                ReleaseKeys(run);
                run.csv.close();
                std::error_code removeError;
                fs::remove(run.outputPath, removeError);
                replay.reset();
                return;
            }
            // The benchmark normally uncaps after leading commands. Its cleanup restores the saved cap.
            if (run.captureRoute)
                Console->Execute("r_fps_lock fpslock60");
        }
    }
    else if (!ready || run.level != &Level() || run.actor != actor)
    {
        Error("replay actor or level changed");
        Finish();
        return;
    }

    if (Device.Paused())
        return;

    // A skipped Present does not consume any flash frames or replay commands.
    if (run.pendingFrame)
        return;
    run.frame = {};
    run.pendingFrame = true;
    run.playIndex = -1;
    if (run.frames < FlashFrames || now - run.firstPresent < std::chrono::milliseconds(100))
        run.frame.marker = "flash";
    else
    {
        const bool first = run.played == 0;
        run.playIndex = static_cast<int>(run.played++);
        PlayFrame(run, first);
    }
}

void OnLevelUnload(CLevel& level)
{
    if (!replay || replay->level != &level)
        return;
    if (replay->csv.is_open() || replay->setup)
        Finish();
    else
    {
        ReleaseKeys(*replay);
        PipBench_ReplayAbort("level_unload"); // armed but not started: drop the bench with the level
        replay->level = nullptr;
        replay->actor = nullptr;
    }
}

bool FlashFrame()
{
    return Recording() && replay->frame.marker == "flash";
}

bool CaptureRoute()
{
    return Recording() && replay->captureRoute && replay->benchReplay && replay->playIndex >= 0;
}

void OnPresentedFrame()
{
    if (!Recording() || Device.Paused())
        return;

    auto& run = *replay;
    if (Actor() != run.actor)
    {
        Error("replay actor changed before present");
        Finish();
        return;
    }

    if (run.benchReplay && (!g_pGamePersistent || !g_pGamePersistent->Environment().CurrentEnv))
    {
        Error("replay environment unavailable before present");
        Finish();
        return;
    }

    const auto now = Clock::now();
    if (run.frames == 0)
        run.firstPresent = now;
    if (FlashFrame())
        Log("immersion_replay: flash frame=" + std::to_string(run.frames));

    const auto& frame = run.frame;
    const auto* camera = run.actor->cam_Active();
    const auto* weapon = smart_cast<const CWeapon*>(run.actor->inventory().ActiveItem());
    const float zoom = weapon ? weapon->GetZRotatingFactor() : 0.f;
    const bool pip = ps_r_3dss_pip && Is3dssZoomed && g_3dss_pip_fov > 1.f;
    const float dt = run.script.fixedDt > 0 ? FixedDt() : (frame.cameraDt > 0 ? frame.cameraDt : frame.weaponDt);
    run.csv << run.frames << ',' << std::chrono::duration<double, std::milli>(now - run.firstPresent).count() << ','
            << dt << ',' << zoom << ',' << frame.z << ',' << pip << ',' << frame.dx << ',' << frame.dy << ','
            << (camera ? camera->yaw : 0.f) << ',' << (camera ? camera->pitch : 0.f) << ',';

    std::string held;
    for (const auto& action : run.held)
    {
        if (!held.empty())
            held += '+';
        held += action.name;
    }
    WriteField(run.csv, held);
    run.csv << ',';
    WriteField(run.csv, frame.marker);
    for (const auto& sample : frame.samples)
    {
        if (sample.stepped)
            run.csv << ',' << sample.target << ',' << sample.x << ',' << sample.v << ',' << sample.output << ','
                    << (sample.softClamped || sample.outputClamped);
        else
            run.csv << ",,,,,";
    }
    if (run.benchReplay)
    {
        const auto& pos = run.actor->Position();
        const auto& weather = g_pGamePersistent->Environment().GetWeather();
        run.csv << ',';
        WriteField(run.csv, Level().name().c_str());
        run.csv << ',';
        if (weather.size())
            WriteField(run.csv, weather.c_str());
        run.csv << ',' << pos.x << ',' << pos.y << ',' << pos.z << ',' << !!GodMode() << ',';
        if (weapon)
            WriteField(run.csv, weapon->cNameSect().c_str());
        run.csv << ',';
        if (weapon && weapon->IsScopeAttached())
            WriteField(run.csv, weapon->GetScopeName().size() ? weapon->GetScopeName().c_str() : weapon->cNameSect().c_str());
        run.csv << ',' << (weapon && weapon->IsScopeDynamicZoom()) << ',' << g_3dss_pip_fov << ','
                << ps_r_3dss_pip_opt_combine_direct << ps_r_3dss_pip_opt_details_cull << ps_r_3dss_pip_opt_lens_bounds
                << ps_r_3dss_pip_opt_light_faces << ps_r_3dss_pip_opt_mrt_trim << ps_r_3dss_pip_opt_skip_dead
                << ps_r_3dss_pip_opt_sun_frustum;
        const auto& env = g_pGamePersistent->Environment();
        run.csv << ',' << env.GameTimeSeconds() << ',' << env.CurrentEnv->rain_density << ','
                << (weapon && weapon->IsZoomed()) << ',' << (weapon ? weapon->ID() : -1);
    }

    run.csv << ',' << (Has_HUD() && HUD().GetUI() && HUD().GetUI()->MainInputReceiver() ? 1 : 0) << ',';
    if (GetUICursor())
        run.csv << GetUICursor()->GetCursorPosition().x << ',' << GetUICursor()->GetCursorPosition().y;
    else
        run.csv << "0,0";

    const auto* attached = g_player_hud ? g_player_hud->attached_item(0) : nullptr;
    if (attached && camera)
    {
        Fmatrix camBasis, invBasis, rel;
        if (run.actor->cam_Active() == run.actor->cam_FirstEye())
            run.actor->Cameras().hud_camera_Matrix(camBasis);
        else
            run.actor->Cameras().camera_Matrix(camBasis);
        camBasis.c.set(0.f, 0.f, 0.f);
        invBasis.invert(camBasis);
        rel.mul(invBasis, attached->m_item_transform);
        float hudYaw{}, hudPitch{}, hudRoll{};
        rel.getHPB(hudYaw, hudPitch, hudRoll);
        run.csv << ',' << hudYaw << ',' << hudPitch << ',' << hudRoll << ',' << rel.c.x << ',' << rel.c.y << ',' << rel.c.z;
    }
    else
        run.csv << ",,,,,,";

    auto* activeHudItem = smart_cast<CHudItem*>(run.actor->inventory().ActiveItem());
    if (weapon && activeHudItem && camera)
    {
        Fvector firePos, fireDir;
        run.actor->g_fireParams(activeHudItem, firePos, fireDir);
        const auto yawOf = [](const Fvector& dir) { return std::atan2(-static_cast<double>(dir.x), static_cast<double>(dir.z)); };
        const auto pitchOf = [](const Fvector& dir) {
            return std::atan2(static_cast<double>(dir.y), std::sqrt(static_cast<double>(dir.x) * dir.x + static_cast<double>(dir.z) * dir.z));
        };
        constexpr double twoPi = 6.28318530717958647692;
        const double yawErr = std::remainder(yawOf(fireDir) - yawOf(camera->Direction()), twoPi);
        const double pitchErr = pitchOf(fireDir) - pitchOf(camera->Direction());
        run.csv << ',' << yawErr << ',' << pitchErr;
    }
    else
        run.csv << ",,";

    run.csv << ',';
    if (auto* activeObject = smart_cast<CGameObject*>(run.actor->inventory().ActiveItem()))
        WriteField(run.csv, activeObject->cNameSect().c_str());
    run.csv << ',' << (weapon ? static_cast<int>(weapon->GetAddonsState()) : 0) << ',';
    if (weapon && weapon->IsScopeAttached())
        WriteField(run.csv, weapon->GetScopeName().size() ? weapon->GetScopeName().c_str() : weapon->cNameSect().c_str());
    run.csv << ',' << static_cast<int>(run.actor->inventory().m_all.size())
            << ',' << (activeHudItem ? activeHudItem->GetState() : 0)
            << ',' << (weapon ? weapon->GetAmmoElapsed() : 0);
    run.csv << '\n';
    AppendInvSectionsBeforeEol(run.csv, run);

    ++run.frames;
    run.pendingFrame = false;
    const bool quit = run.quitAfterFrame;
    if (run.finishAfterFrame || !run.csv)
    {
        // The bench takes the final frame's sample and closes its CSV before the replay is done.
        PipBench_ReplayOnLastFrame(run.finishAfterFrame && run.csv);
        Finish();
    }
    if (quit)
        Console->Execute("quit");
}

bool Recording()
{
    return replay && replay->pendingFrame;
}

bool InLeadingCommands()
{
    return replay && leadingCommands;
}

unsigned FrameIndex()
{
    return replay ? static_cast<unsigned>(replay->frames) : 0u;
}

int PlayFrameIndex()
{
    return replay ? replay->playIndex : -1;
}

float FixedDt()
{
    return Recording() ? static_cast<float>(replay->script.fixedDt) : 0.f;
}

bool TakeFixedCameraStep()
{
    if (replay->cameraFrame == Device.dwFrame)
        return false;
    replay->cameraFrame = Device.dwFrame;
    return true;
}

void BeginCameraSample(float dt)
{
    if (!Recording())
        return;
    replay->frame.cameraDt = dt;
    std::fill_n(replay->frame.samples.begin(), static_cast<size_t>(Channel::WpnYaw), Sample{});
}

void BeginWeaponSample(float dt, float z)
{
    replay->frame.weaponDt = dt;
    replay->frame.z = z;
    std::fill(replay->frame.samples.begin() + static_cast<size_t>(Channel::WpnYaw), replay->frame.samples.end(), Sample{});
}

void LogSoftClamp(Channel channel, float before, float after)
{
    if (Recording() && Reduced(before, after))
        replay->frame.samples[static_cast<size_t>(channel)].softClamped = true;
}

void LogSpring(Channel channel, float target, float x, float v)
{
    if (!Recording())
        return;
    auto& sample = replay->frame.samples[static_cast<size_t>(channel)];
    sample.target = target;
    sample.x = x;
    sample.v = v;
    sample.stepped = true;
}

void LogOutput(Channel channel, float beforeLimit, float output)
{
    if (!Recording())
        return;
    auto& sample = replay->frame.samples[static_cast<size_t>(channel)];
    sample.output = output;
    sample.outputClamped = Reduced(beforeLimit, output);
}
} // namespace ImmersionReplay
