// N6.3 -level_ui_inventory input routing and evidence logging by Gemini 4 Hydrogen (Medium), December 2026.
// N6.4 one-shot -vk_replay_next continuation handoff by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
#include "stdafx.h"
#include "ImmersionReplay.h"
#include "../Include/pip_dlssg_math.h"
#include "../Include/immersion_replay_script.h"
#include "../Include/immersion_sim_clock.h"
#include "../Include/vk_replay_next.h"
#include "pip_bench.h"

#include "Actor.h"
#include "HUDManager.h"
#include "Inventory.h"
#include "InventoryOwner.h"
#include "inventory_item.h"
#include "../Include/xrRender/Kinematics.h"
#include "../Include/xrRender/RenderVisual.h"
#include "Level.h"
#include "torch.h"
#include "PHWorld.h"
#include "UI.h"
#include "UIGameSP.h"
#include "ui/UIInventoryWnd.h"
#include "Weapon.h"
#include "xr_level_controller.h"
#include "GamePersistent.h"
#include "../xr_3da/Environment.h"
#include "../xr_3da/CameraBase.h"
#include "../xr_3da/XR_IOConsole.h"
#include "../xr_3da/xr_ioc_cmd.h"
#include "../xr_3da/vk_startup.h"
#include "../xr_3da/EventAPI.h"

#include <shellapi.h>
#include <array>
#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib, "shell32.lib")

extern bool Is3dssZoomed;
extern float g_3dss_pip_fov;
extern int ps_r_3dss_pip;

// Fixed sound timeline publisher owned by xrSound (SoundRender_Core.cpp), same library-boundary
// pattern as SoundRenderGetOcculution: a free function at global scope (the definition lives at
// global scope too, so the declaration must as well) so xrSound gains no game dependency and the
// game side needs no xrSound header. Null-safe on the callee side (-nosound included).
extern void Sound_SetReferenceSoundTime(bool active, u32 valueMs);

namespace ImmersionReplay
{
// -level_hands + reference gate for the torch observation rows, defined below; Torch.cpp declares it too.
bool LevelHandsActive();

// Tracks whether the fixed sound clock was ever published: deactivation must only fire after an
// activation, otherwise the offset would be computed from an empty mirror and shift the wall
// timeline of plain-sim and default runs.
bool g_soundReferenceActive = false;
void PublishReferenceSoundTime(u32 valueMs)
{
    Sound_SetReferenceSoundTime(true, valueMs);
    g_soundReferenceActive = true;
}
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

struct RouteState
{
    bool valid{};
    bool pip{};
    bool zoomed{};
    long long sector{-1};
    Fvector cam{};
    std::string weather;
};

struct Replay
{
    fs::path scriptPath;
    fs::path outputPath;
    Script script;
    std::vector<EGameActions> actionIds;
    std::ofstream csv;
    std::ofstream route;      // <csv>.route.csv, only with immersion_route_capture 1
    RouteState routePrev;
    std::vector<HeldAction> held;
    bool inventoryHeld{};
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
    bool sim{};          // -immersion_sim: fixed simulation clock, frame-count settle and flash
    bool reference{};    // -immersion_reference: the clock runs from the first frame at a constant base
    unsigned flashFrames{}; // sim only
    unsigned settleFrames{}; // sim only
    std::uint64_t readyTick{}; // sim only: clock tick when the level became playable
    std::uint32_t firstSimMs{}; // sim only: clock value at the first presented frame
    bool benchReplay{};  // a leading "cmd pip_bench replay" asked for the PiP bench
    bool launchReplay{};  // armed from -immersion_replay on the command line
    bool continuation{};  // armed by the one-shot -vk_replay_next handoff
    bool pendingFrame{};
    bool finishAfterFrame{};
    bool quitAfterFrame{};
};

std::unique_ptr<Replay> replay;
bool leadingCommands = false;

// Opt-in route capture (docs/DX12_NATIVE_PLAN.md N0 milestone 2). Not saved to the config; 0 = off.
int g_route_capture = 0;

// Opt-in fixed simulation clock (launch flag -immersion_sim). Process-wide, not per replay, so the
// continuation after a replay ends stays monotonic for the rest of the process.
bool g_sim_requested = false;
std::atomic<bool> g_reference_refused{false}; // -immersion_reference was given but the launch is not valid
std::atomic<unsigned> g_reference_starts{0};
CRandom g_camera_random;                      // reference mode: camera effects draw from their own stream
bool g_camera_seeded = false;
immersion_sim::Clock g_clock;      // dwTimeGlobal / fTimeGlobal / TimerAsync timeline
immersion_sim::Clock g_continual;  // dwTimeContinual timeline
std::uint32_t g_rawGlobal{};       // latest raw (real) dwTimeGlobal / dwTimeContinual seen in OnFrame
std::uint32_t g_rawContinual{};
std::uint32_t g_lastGlobal{};      // values last written, to rebuild the deltas while continuing
std::uint32_t g_lastContinual{};

// N6.4 one-shot -vk_replay_next handoff (vk_replay_next.h). latched only inside the synchronous console
// dispatch of the command-line replay's frame; consumed never resets. Process-wide like the clock.
struct Handoff
{
    bool latched{};
    bool consumed{};
};
Handoff g_handoff;
bool g_inPlayDispatch = false;       // inside Console->Execute called from PlayFrame
std::uint64_t g_replayGeneration = 0; // bumped when a replay is destroyed: a reused address is never the same run

// Test only, reference replay: OGSR_VK_RELOAD_AT=<play> loads the save "test" once from inside
// the level after that play frame, then quits after ReloadFrames ready frames with no replay
// running. An in-level load keeps the CLevel, so no unload is awaited: the replay itself ends on
// the actor change. OGSR_VK_REPLAY_AFTER_LOAD=1 then runs the launch replay once more.
struct Reload
{
    bool issued{}, rearmed{};
    int frames{};
    fs::path script;
} g_reload;
constexpr int ReloadFrames = 300;

int ReloadAt()
{
    static const int play = [] {
        char value[16]{};
        const DWORD length = GetEnvironmentVariableA("OGSR_VK_RELOAD_AT", value, sizeof(value));
        return length > 0 && length < sizeof(value) ? atoi(value) : -1;
    }();
    return play;
}

class CCC_RouteCapture final : public CCC_Integer
{
public:
    explicit CCC_RouteCapture(LPCSTR name) : CCC_Integer(name, &g_route_capture, 0, 1) { SetCanSave(false); }
};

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

// What the command line asked for, parsed once (the script engine and the scheduler ask before any replay is armed).
const immersion_sim::Launch& LaunchFlags()
{
    static const immersion_sim::Launch launch = [] {
        immersion_sim::Launch result;
        int count{};
        if (auto argv = CommandLineToArgvW(GetCommandLineW(), &count))
        {
            std::vector<std::string> storage;
            for (int i = 1; i < count; ++i)
            {
                std::string narrow;
                for (const wchar_t* c = argv[i]; *c; ++c)
                    narrow += *c < 128 ? static_cast<char>(*c) : '?'; // the flags are ASCII
                storage.push_back(std::move(narrow));
            }
            LocalFree(argv);
            const std::vector<std::string_view> views(storage.begin(), storage.end());
            result = immersion_sim::ParseLaunch(views);
        }
        return result;
    }();
    return launch;
}

// Opt-in torch observation rows (launch flag -level_hands, exact and case-sensitive like the engine
// flags), only on top of reference replay. Parsed once from the command line like LaunchFlags.
bool LevelHandsRequested()
{
    static const bool requested = [] {
        int count{};
        bool found = false;
        if (auto argv = CommandLineToArgvW(GetCommandLineW(), &count))
        {
            for (int i = 1; i < count; ++i)
                if (std::wstring_view{argv[i]} == L"-level_hands")
                    found = true;
            LocalFree(argv);
        }
        return found;
    }();
    return requested;
}

// Opt-in inventory UI interaction rows (launch flags -level_ui_inventory -level_ui -level_hands,
// exact and case-sensitive, plus vk_startup::options.flatInventory) on top of reference replay.
bool LevelUiInventoryRequested()
{
    static const bool requested = [] {
        int count{};
        bool hasUi = false;
        bool hasInv = false;
        if (auto argv = CommandLineToArgvW(GetCommandLineW(), &count))
        {
            for (int i = 1; i < count; ++i)
            {
                const std::wstring_view arg{argv[i]};
                if (arg == L"-level_ui")
                    hasUi = true;
                else if (arg == L"-level_ui_inventory")
                    hasInv = true;
            }
            LocalFree(argv);
        }
        return hasUi && hasInv;
    }();
    return requested;
}

bool LevelInventoryActive()
{
    return vk_startup::options.flatInventory && LevelUiInventoryRequested() && LevelHandsActive();
}

// The torch the actor owns in its torch slot, by slot and owner, never by name or test actor.
CTorch* ActorTorch(CActor* actor)
{
    return actor ? smart_cast<CTorch*>(actor->inventory().ItemFromSlot(TORCH_SLOT)) : nullptr;
}

std::string LevelNum(unsigned value) { return std::to_string(value); }
std::string LevelBool(bool value) { return std::to_string(value ? 1u : 0u); }

// LEVELTORCH error <dev> <play> <actorID> absent: an absent or invalid torch is never silently skipped.
void LogTorchError(unsigned dev, int play, u16 actorID)
{
    Log("LEVELTORCH error " + LevelNum(dev) + ' ' + LevelNum(static_cast<unsigned>(play)) + ' ' +
        LevelNum(actorID) + " absent");
}

// LEVELACTION <dev> <play> <down|up> <actorID> <torchID> <onBefore>, called from SetAction only on an
// actual delivered press/release (duplicates and no-op releases were already filtered out there).
void LogTorchAction(const Replay& run, bool down)
{
    if (!LevelHandsActive())
        return;
    const unsigned dev = Device.dwFrame;
    const unsigned play = static_cast<unsigned>(run.playIndex);
    const unsigned actorID = run.actor->ID();
    auto* torch = ActorTorch(run.actor);
    if (!torch)
    {
        LogTorchError(dev, run.playIndex, actorID);
        return;
    }
    Log("LEVELACTION " + LevelNum(dev) + ' ' + LevelNum(play) + ' ' + (down ? "down" : "up") + ' ' +
        LevelNum(actorID) + ' ' + LevelNum(torch->ID()) + ' ' + LevelBool(torch->torch_active()));
}

// LEVELTORCH <dev> <play> <actorID> <torchID> <on>, one row per route sample after live input.
void LogTorchSample(const Replay& run)
{
    if (!LevelHandsActive())
        return;
    const unsigned dev = Device.dwFrame;
    const unsigned play = static_cast<unsigned>(run.playIndex);
    const unsigned actorID = run.actor->ID();
    auto* torch = ActorTorch(run.actor);
    if (!torch)
    {
        LogTorchError(dev, run.playIndex, actorID);
        return;
    }
    Log("LEVELTORCH " + LevelNum(dev) + ' ' + LevelNum(play) + ' ' + LevelNum(actorID) + ' ' +
        LevelNum(torch->ID()) + ' ' + LevelBool(torch->torch_active()));
}

struct InventoryState
{
    bool valid{};
    const char* error{};
    CUI* ui{};
    CUIGameSP* gameSp{};
    bool visible{};
    const char* receiver{"none"};
};

const char* ReceiverLabel(CUI* ui, const CUIGameSP* gameSp)
{
    auto* mir = ui->MainInputReceiver();
    if (!mir)
        return "none";
    if (gameSp && mir == gameSp->InventoryMenu)
        return "inventory";
    return "other";
}

InventoryState QueryInventoryState()
{
    InventoryState state;
    if (!Has_HUD())
    {
        state.error = "no_hud";
        return state;
    }
    state.ui = HUD().GetUI();
    if (!state.ui)
    {
        state.error = "no_ui";
        return state;
    }
    state.gameSp = smart_cast<CUIGameSP*>(state.ui->UIGame());
    if (!state.gameSp || !state.gameSp->InventoryMenu)
    {
        state.error = "no_inventory_menu";
        return state;
    }
    state.visible = state.gameSp->InventoryMenu->IsShown();
    state.receiver = ReceiverLabel(state.ui, state.gameSp);
    state.valid = true;
    return state;
}

// Route kINVENTORY press/release through the actual bound DIK and HUD().GetUI()->IR_OnKeyboardPress/Release,
// never global keys, never direct toggling, and never Actor holds. Failures are logged recognizably without fatal exits.
void RouteInventoryAction(Replay& run, bool down)
{
    const unsigned dev = Device.dwFrame;
    const unsigned play = static_cast<unsigned>(run.playIndex);
    const char* dir = down ? "down" : "up";
    const auto before = QueryInventoryState();
    if (!before.valid)
    {
        Log("LEVELINVKEY error " + LevelNum(dev) + ' ' + LevelNum(play) + ' ' + dir + ' ' + before.error);
        return;
    }
    const int dik = get_action_dik(kINVENTORY);
    if (dik <= 0)
    {
        Log("LEVELINVKEY error " + LevelNum(dev) + ' ' + LevelNum(play) + ' ' + dir + " unbound");
        return;
    }
    const bool handled = down ? before.ui->IR_OnKeyboardPress(dik) : before.ui->IR_OnKeyboardRelease(dik);
    const auto after = QueryInventoryState();
    if (!after.valid)
    {
        Log("LEVELINVKEY error " + LevelNum(dev) + ' ' + LevelNum(play) + ' ' + dir + ' ' + after.error);
        return;
    }
    Log("LEVELINVKEY " + LevelNum(dev) + ' ' + LevelNum(play) + ' ' + dir + ' ' + std::to_string(dik) + ' ' +
        LevelBool(handled) + ' ' + LevelBool(before.visible) + ' ' + before.receiver + ' ' +
        LevelBool(after.visible) + ' ' + after.receiver);
}

// LEVELINVENTORY <dev> <play> <visible> <receiver>, one row per non-flash route sample after live input.
void LogInventorySample(const Replay& run)
{
    if (!LevelInventoryActive())
        return;
    const unsigned dev = Device.dwFrame;
    const unsigned play = static_cast<unsigned>(run.playIndex);
    const auto state = QueryInventoryState();
    if (!state.valid)
    {
        Log("LEVELINVENTORY error " + LevelNum(dev) + ' ' + LevelNum(play) + ' ' + state.error);
        return;
    }
    Log("LEVELINVENTORY " + LevelNum(dev) + ' ' + LevelNum(play) + ' ' +
        LevelBool(state.visible) + ' ' + state.receiver);
}

void WriteDeviceClock(const immersion_sim::Sample& global, const immersion_sim::Sample& continual, float fTimeDelta)
{
    Device.dwTimeGlobal = global.valueMs;
    Device.dwTimeDelta = global.deltaMs;
    Device.fTimeGlobal = global.valueSec;
    Device.fTimeDelta = fTimeDelta;
    Device.dwTimeContinual = continual.valueMs;
    Device.dwTimeDeltaContinual = continual.deltaMs;
    g_lastGlobal = global.valueMs;
    g_lastContinual = continual.valueMs;
}

// Not fixed: after a finished fixed run the raw clock continues from where the fixed clock ended.
// FrameMove already replaced the device clock with the raw reading this frame, so the deltas are
// rebuilt from the values written last frame (FrameMove's own deltas would see the old offset).
void ApplyContinued()
{
    g_rawGlobal = Device.dwTimeGlobal;
    g_rawContinual = Device.dwTimeContinual;
    if (g_clock.mode() != immersion_sim::Clock::Mode::Continued)
        return;
    const u32 global = g_clock.Adjust(g_rawGlobal);
    const u32 continual = g_continual.Adjust(g_rawContinual);
    Device.dwTimeDelta = global - g_lastGlobal;
    Device.dwTimeDeltaContinual = continual - g_lastContinual;
    Device.dwTimeGlobal = global;
    Device.dwTimeContinual = continual;
    Device.fTimeGlobal = static_cast<float>(static_cast<double>(global) / 1000.0);
    Device.dwSimAsyncAdjust.store(g_clock.offsetMs(), std::memory_order_relaxed);
    g_lastGlobal = global;
    g_lastContinual = continual;
}

void StartSimClock(const Replay& run)
{
    if (run.reference)
    {
        // Reference: a constant base, so no wall time (not even the load time before the first frame) is in the timeline.
        g_clock.StartAt(immersion_sim::ReferenceBaseMs, run.script.fixedDt);
        g_continual.StartAt(immersion_sim::ReferenceBaseMs, run.script.fixedDt);
        g_lastGlobal = immersion_sim::ReferenceBaseMs;
        g_lastContinual = immersion_sim::ReferenceBaseMs;
        g_camera_random.seed(immersion_sim::ReferenceCameraSeed);
        g_camera_seeded = true;
        // Deterministic QuickStep SOR constraint order from the first fixed tick (the shuffle
        // otherwise draws from OS entropy per run and the actor drifts within ~750 steps).
        dQuickStepSetFixedShuffleSeed(immersion_sim::ReferenceQuickStepSeed);
    }
    else
    {
        // Continuity: the fixed timeline starts at the value the engine shows now.
        g_clock.Start(g_rawGlobal, run.script.fixedDt);
        g_continual.Start(g_rawContinual, run.script.fixedDt);
        g_lastGlobal = g_clock.Adjust(g_rawGlobal);
        g_lastContinual = g_continual.Adjust(g_rawContinual);
    }
    Random.seed(immersion_sim::Seed); // this thread's generator only
    Log("immersion_sim: clock start base_ms=" + std::to_string(g_lastGlobal) + " dt=" + std::to_string(run.script.fixedDt) +
        " settle_frames=" + std::to_string(run.settleFrames) + " flash_frames=" + std::to_string(run.flashFrames) +
        " seed=" + std::to_string(immersion_sim::Seed) + (run.reference ? " reference=1 dev_frame=" + std::to_string(Device.dwFrame) : ""));
}

// Reference mode, the first recorded frame: the same RNG streams and the same physics sub-step phase in every run,
// whatever the frames before it drew or stepped. The actor and the level are left alone.
void AlignReferenceStart()
{
    ++g_reference_starts;
    Random.seed(immersion_sim::Seed);
    g_camera_random.seed(immersion_sim::ReferenceCameraSeed);
    g_camera_seeded = true;
    const bool physics = ph_world && ph_world->Exist();
    if (physics)
    {
        ph_world->m_frame_time = 0.f;
        ph_world->m_previous_frame_time = 0.f;
    }
    Log(std::string{"immersion_sim: reference start tick="} + std::to_string(g_clock.ticks()) + " dev_frame=" + std::to_string(Device.dwFrame) +
        " ms=" + std::to_string(Device.dwTimeGlobal) + " rng_reseeded=1 physics_remainder_reset=" + (physics ? "1" : "0"));
}

void StopSimClock(const char* reason)
{
    if (!g_clock.Fixed())
        return;
    const auto ticks = g_clock.ticks();
    const u32 last = g_lastGlobal;
    g_clock.Stop(g_rawGlobal);
    g_continual.Stop(g_rawContinual);
    // Adjust first, then release the fixed flag, so a concurrent TimerAsync() never sees the raw clock without it.
    Device.dwSimAsyncAdjust.store(g_clock.offsetMs(), std::memory_order_relaxed);
    Device.bSimAsyncFixed.store(false, std::memory_order_release);
    dQuickStepSetFixedShuffleSeed(0); // back to the entropy shuffle for post-run gameplay
    if (g_soundReferenceActive)
    {
        // The sound timeline continues from its fixed value through a frozen offset, never backwards.
        Sound_SetReferenceSoundTime(false, 0);
        g_soundReferenceActive = false;
    }
    Log("immersion_sim: clock stop reason=" + std::string(reason) + " ticks=" + std::to_string(ticks) +
        " last_ms=" + std::to_string(last) + " continue_offset_ms=" + std::to_string(static_cast<s32>(g_clock.offsetMs())));
}

// Called every FrameMove (after the engine clock was computed) while a -immersion_sim replay is armed.
void DriveSimClock(const Replay& run, bool ready)
{
    g_rawGlobal = Device.dwTimeGlobal;
    g_rawContinual = Device.dwTimeContinual;
    // Reference: before a level exists the clock holds its value (a varying count of menu frames cannot move it).
    const bool hold = Device.Paused() || !Device.b_is_Active || (run.reference && !g_pGameLevel);
    // A fixed clock that outlived its level (unload, actor gone, loading) must not tick through the load:
    // stop it, the run restarts it when the level is playable again. The reference clock never stops before the
    // run ends: it has no real-time phase to fall back to.
    if (!run.reference && g_clock.Fixed() && !run.csv.is_open() && (!ready || Device.dwPrecacheFrame))
        StopSimClock("level_not_ready");
    if (!g_clock.Fixed())
    {
        if (run.reference)
        {
            if (g_clock.mode() == immersion_sim::Clock::Mode::Continued)
            {
                ApplyContinued(); // the reference run is over: never restart the constant base
                return;
            }
        }
        // Real clock until the level is playable: loading time never enters the fixed timeline.
        else if (!ready || hold || Device.dwPrecacheFrame)
        {
            ApplyContinued();
            return;
        }
        StartSimClock(run);
    }
    if (hold)
    {
        const auto held = g_clock.Hold();
        WriteDeviceClock(held, g_continual.Hold(), 0.f);
        Device.dwSimAsyncValue.store(g_lastGlobal, std::memory_order_relaxed);
        Device.bSimAsyncFixed.store(true, std::memory_order_release);
        // Reference only: the emitter FSM, start/stop and event pulse timing follow the same
        // frozen value, so pause/menu/loading freeze sound exactly like the device clock.
        if (run.reference)
            PublishReferenceSoundTime(held.valueMs);
        return;
    }
    const auto global = g_clock.Tick();
    const auto continual = g_continual.Tick();
    WriteDeviceClock(global, continual, global.deltaSec);
    Device.dwSimAsyncValue.store(global.valueMs, std::memory_order_relaxed);
    Device.bSimAsyncFixed.store(true, std::memory_order_release);
    // Reference only: plain -immersion_sim and default runs keep the wall sound clock.
    if (run.reference)
        PublishReferenceSoundTime(global.valueMs);
}

// keepClock (N6.4 handoff only): leave the fixed timeline running for the continuation replay.
// Returns true when a recorded CSV was closed cleanly.
bool Finish(bool keepClock = false)
{
    // The bench CSV is closed here (or earlier, on the last frame) before the replay reports done.
    PipBench_ReplayAbort("replay_finished");
    if (!keepClock)
        StopSimClock("replay_finished");
    auto finished = std::move(replay);
    ++g_replayGeneration;
    if (!finished || !finished->csv.is_open())
        return false;

    if (finished->actor && Actor() == finished->actor)
    {
        for (const auto& action : finished->held)
            Release(*finished->actor, action);
    }

    if (finished->route.is_open())
    {
        finished->route.close();
        if (!finished->route)
            Error("could not write route CSV for " + Utf8(finished->outputPath));
    }
    finished->csv.close();
    if (!finished->csv)
        Error("could not write " + Utf8(finished->outputPath));
    Log("immersion_replay: done frames=" + std::to_string(finished->frames) + " csv=" + Utf8(finished->outputPath));
    return finished->frames > 0 && !finished->csv.fail() && !finished->csv.bad();
}

// A handoff that did not complete in its dispatch fails closed: the old end-of-replay behaviour.
void FailHandoff(const char* why)
{
    g_handoff.latched = false;
    Error(std::string{"-vk_replay_next continuation refused: "} + why);
    StopSimClock("continuation_refused");
}

// immersion_replay_stop: the command-line replay may hand its timeline over exactly once.
void StopOrHandoff()
{
    vk_replay_next::StopState state;
    state.enabled = !vk_startup::options.replayNext.empty() && vk_startup::options.flat &&
        vk_startup::options.mode == vk_startup::Mode::game && vk_startup::options.live;
    state.consumed = g_handoff.consumed;
    state.reference = ReferenceActive();
    state.replayArmed = static_cast<bool>(replay);
    state.launchReplay = replay && replay->launchReplay;
    state.continuation = replay && replay->continuation;
    state.recording = replay && replay->csv.is_open() && replay->reference && replay->sim;
    state.inPlayDispatch = g_inPlayDispatch && replay && replay->pendingFrame;
    state.clockFixed = g_clock.Fixed();
    // PlayFrame advances nextCommand before Execute, so the dispatching command is the last one iff the cursor is at the end.
    state.finalCommand = replay && replay->nextCommand == replay->script.commands.size();
    if (vk_replay_next::StopRefusal(state))
    {
        Finish();
        return;
    }
    g_handoff.consumed = true;
    if (Finish(true))
        g_handoff.latched = true;
    else
        FailHandoff("first replay CSV did not finish cleanly");
}

void Arm(fs::path scriptPath, fs::path outputPath = {}, bool fromCommandLine = false, bool continuation = false)
{
    if (replay)
    {
        Error("a replay is already armed or running");
        return;
    }
    if (ReferenceActive() && !fromCommandLine && !continuation)
    {
        // The reference clock is one timeline from the first frame to the end of the launch replay.
        Error("-immersion_reference only runs the replay given by -immersion_replay on the command line");
        return;
    }

    string_path root;
    FS.update_path(root, "$app_data_root$", "");
    const fs::path appData{root};

    auto next = std::make_unique<Replay>();
    next->launchReplay = fromCommandLine;
    next->continuation = continuation;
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
    next->benchReplay = HasLeadingPipBenchReplay(next->script);
    if (g_sim_requested)
    {
        // Fail visibly: a replay that was asked to be simulated must not silently run on the real clock.
        if (!(next->script.fixedDt > 0))
        {
            Error(Utf8(next->scriptPath) + ": -immersion_sim needs a positive fixed_dt in the script");
            return;
        }
        if (ReferenceActive() && !immersion_sim::IsReferenceStep(next->script.fixedDt))
        {
            Error(Utf8(next->scriptPath) + ": -immersion_reference needs fixed_dt 0.01 in the script");
            if (!continuation)
                g_reference_refused = true; // a refused continuation only ends the run, it never changes the launch mode
            return;
        }
        next->reference = ReferenceActive();
        next->sim = true;
        next->flashFrames = immersion_sim::FlashFramesFor(next->script.fixedDt);
        next->settleFrames = immersion_sim::SettleFrames(next->script.settleMs, next->script.fixedDt);
    }
    replay = std::move(next);
}

void CountReloadedFrames()
{
    if (!g_reload.issued || !g_pGameLevel || !g_pGameLevel->bReady || Device.dwPrecacheFrame || !Actor())
        return;
    if (!g_reload.rearmed && !g_reload.script.empty() && GetEnvironmentVariableA("OGSR_VK_REPLAY_AFTER_LOAD", nullptr, 0))
    {
        g_reload.rearmed = true;
        g_reload.frames = 0;
        Msg("TEST reload: replay after the load");
        Arm(g_reload.script, {}, true);
        return;
    }
    if (++g_reload.frames == ReloadFrames)
    {
        Msg("TEST reload: %d frames after the reload, quit", ReloadFrames);
        Console->Execute("quit");
    }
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
    run.csv << '\n';
    if (g_route_capture)
    {
        auto routePath = run.outputPath;
        routePath += ".route.csv";
        run.route.open(routePath, std::ios::binary | std::ios::trunc);
        if (!run.route)
        {
            Error("could not open route CSV " + Utf8(routePath));
            run.csv.close();
            return false;
        }
        run.route.imbue(std::locale::classic());
        run.route << std::setprecision(std::numeric_limits<float>::max_digits10);
        run.route << "route_idx,replay_frame,play_frame,flash,marker,events,script_t_ms,dev_frame,dev_time_global_s,dev_time_ms,"
                     "game_h,game_m,game_s,level,sector,weather,env,"
                     "pip,pip_cvar,zoomed,pip_fov,zoom_factor,state,"
                     "actor_x,actor_y,actor_z,actor_dir_x,actor_dir_y,actor_dir_z,cam_x,cam_y,cam_z,cam_jump,"
                     "ray_fwd,ray_right,ray_back,ray_left,ray_up,ray_down";
        for (const char* m : {"view", "proj"})
            for (int i = 0; i < 16; ++i)
                run.route << ',' << m << i;
        run.route << '\n';
        Log("immersion_replay: route capture csv=" + Utf8(routePath));
    }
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

void SetAction(Replay& run, const Command& command, EGameActions id)
{
    if (id == kINVENTORY && LevelInventoryActive())
    {
        if (command.op == Op::Up)
        {
            if (run.inventoryHeld)
            {
                RouteInventoryAction(run, false);
                run.inventoryHeld = false;
            }
            return;
        }
        if (run.inventoryHeld)
            return;
        RouteInventoryAction(run, true);
        run.inventoryHeld = true;
        return;
    }

    auto found = std::find_if(run.held.begin(), run.held.end(),
        [id](const HeldAction& action) { return action.id == id; });
    if (command.op == Op::Up)
    {
        if (found != run.held.end())
        {
            if (id == kTORCH)
                LogTorchAction(run, false);
            Release(*run.actor, *found);
            run.held.erase(found);
        }
        return;
    }

    if (found != run.held.end())
        return;

    if (id == kTORCH)
        LogTorchAction(run, true);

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
            const auto generation = g_replayGeneration;
            g_inPlayDispatch = true;
            Console->Execute(text.c_str());
            g_inPlayDispatch = false;
            if (g_handoff.latched)
                FailHandoff("no continuation replay was armed"); // stop ran but immersion_replay did not
            // A destroyed replay's address can be reused by the next one: compare the generation first.
            if (g_replayGeneration != generation || replay.get() != &run || !replay->pendingFrame)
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

// One row per presented frame (flash frames included, flagged). Static-geometry ray ranges give
// doorway/wall proximity evidence; they are computed only while route capture is on. Matrices are
// Device's, i.e. the main view used for the frame just presented.
void WriteRouteSample(Replay& run, const Frame& frame, bool pip, bool zoomed, float zoomFactor)
{
    auto& out = run.route;
    auto& prev = run.routePrev;
    const bool flash = frame.marker == "flash";
    const Fvector pos = run.actor->Position();
    const Fvector dir = run.actor->XFORM().k;
    const Fvector right = run.actor->XFORM().i;
    const Fvector cam = Device.vCameraPosition;
    // Renderer main-camera sector (R4 last_sector_id), -1 = the renderer has none. Never the actor's spatial sector.
    const auto rawSector = Render ? Render->get_camera_sector_id() : IRender_Sector::INVALID_SECTOR_ID;
    const long long sector = rawSector == IRender_Sector::INVALID_SECTOR_ID ? -1LL : static_cast<long long>(rawSector);
    auto& env = g_pGamePersistent->Environment();
    const std::string weather = env.GetWeather().c_str() ? env.GetWeather().c_str() : "";
    const std::string envId = env.CurrentEnv ? std::string{env.CurrentEnv->m_identifier.c_str() ? env.CurrentEnv->m_identifier.c_str() : ""} : "";
    u32 gh{}, gm{}, gs{}, gms{};
    Level().GetGameTimeForShaders(gh, gm, gs, gms);

    const float jump = prev.valid ? cam.distance_to(prev.cam) : 0.f;
    std::string events;
    const auto add = [&events](const char* name) { if (!events.empty()) events += '+'; events += name; };
    if (prev.valid)
    {
        if (pip != prev.pip) add(pip ? "pip_on" : "pip_off");
        if (zoomed != prev.zoomed) add(zoomed ? "zoom_on" : "zoom_off");
        if (sector != prev.sector) add("sector");
        if (weather != prev.weather) add("weather");
        if (jump > 2.f) add("cut"); // > 2 m in one frame: teleport or camera cut, not walking
    }
    prev = {true, pip, zoomed, sector, cam, weather};

    // Horizontal rays at 0.9 m above the actor origin plus up/down; empty field = no static hit within the cap.
    constexpr float cap = 3.f;
    Fvector origin, back, left, up, down;
    origin.set(pos.x, pos.y + 0.9f, pos.z);
    back.set(-dir.x, -dir.y, -dir.z);
    left.set(-right.x, -right.y, -right.z);
    up.set(0.f, 1.f, 0.f);
    down.set(0.f, -1.f, 0.f);
    float ranges[6];
    const Fvector* dirs[6]{&dir, &right, &back, &left, &up, &down};
    for (int i = 0; i < 6; ++i)
    {
        collide::rq_result hit;
        ranges[i] = Level().ObjectSpace.RayPick(origin, *dirs[i], cap, collide::rqtStatic, hit, run.actor) ? hit.range : -1.f;
    }

    out << run.frames << ',' << run.frames << ',' << (flash ? -1 : run.playIndex) << ',' << flash << ',';
    WriteField(out, frame.marker);
    out << ',' << events << ',' << (flash ? -1.0 : run.playIndex * run.script.fixedDt * 1000.0) << ','
        << Device.dwFrame << ',' << Device.fTimeGlobal << ',' << Device.dwTimeGlobal << ','
        << gh << ',' << gm << ',' << gs << ',';
    const char* levelName = Level().name().c_str();
    WriteField(out, levelName ? levelName : "");
    out << ',' << sector << ',';
    WriteField(out, weather);
    out << ',';
    WriteField(out, envId);
    out << ',' << pip << ',' << ps_r_3dss_pip << ',' << zoomed << ',' << g_3dss_pip_fov << ',' << zoomFactor << ','
        << run.actor->get_state() << ',' << pos.x << ',' << pos.y << ',' << pos.z << ',' << dir.x << ',' << dir.y << ',' << dir.z
        << ',' << cam.x << ',' << cam.y << ',' << cam.z << ',' << jump;
    for (const float r : ranges)
    {
        out << ',';
        if (r >= 0.f)
            out << r;
    }
    for (const Fmatrix* m : {&Device.mView, &Device.mProject})
        for (int i = 0; i < 16; ++i)
            out << ',' << (&m->_11)[i];
    out << '\n';

    // After-dispatch sampling: the row reflects the live input of this frame, flash frames excluded.
    if (!flash)
    {
        LogTorchSample(run);
        LogInventorySample(run);
    }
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
        if (g_handoff.latched)
        {
            // Only the one declared continuation, in the dispatch that stopped the first replay.
            vk_replay_next::ArmState state;
            state.latched = true;
            state.replayArmed = static_cast<bool>(replay);
            state.inPlayDispatch = g_inPlayDispatch;
            state.clockFixed = g_clock.Fixed();
            state.reference = ReferenceActive();
            state.pathExact = vk_replay_next::ExactArgument(vk_startup::options.replayNext, scriptPath);
            state.hasOutput = !outputPath.empty();
            state.disconnectPending = Engine.Event.Peek("KERNEL:disconnect") != FALSE;
            state.startPending = Engine.Event.Peek("KERNEL:start") != FALSE;
            if (const char* why = vk_replay_next::ArmRefusal(state))
            {
                FailHandoff(why);
                return;
            }
            Arm(ConsolePath(scriptPath), {}, false, true);
            if (!replay || !replay->continuation || !replay->reference || !replay->sim || replay->pendingFrame ||
                replay->csv.is_open() || replay->actor || replay->level)
            {
                replay.reset();
                ++g_replayGeneration;
                FailHandoff("continuation script did not arm with the reference prerequisites");
                return;
            }
            g_handoff.latched = false;
            Log("VKREPLAY continuation dev=" + std::to_string(Device.dwFrame));
            Console->Hide();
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
            StopOrHandoff();
    }
};

void ArmFromCommandLine()
{
    int count{};
    auto argv = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!argv)
        return;

    for (int i = 1; i < count; ++i)
    {
        if (std::wstring_view{argv[i]} == L"-immersion_sim")
            g_sim_requested = true;
    }
    for (int i = 1; i < count; ++i)
    {
        if (std::wstring_view{argv[i]} != L"-immersion_replay")
            continue;
        if (i + 1 == count || !*argv[i + 1] || *argv[i + 1] == L'-')
            Error("usage: -immersion_replay <file>");
        else
        {
            g_reload.script = fs::path(argv[i + 1]);
            Arm(g_reload.script, {}, true);
        }
        break;
    }
    LocalFree(argv);
    if (g_sim_requested)
        Log(std::string{"immersion_sim: requested (fixed simulation clock for replays with fixed_dt)"} +
            (replay ? "" : "; no replay armed from the command line"));
    if (LaunchFlags().reference)
    {
        if (const char* problem = LaunchFlags().referenceProblem())
        {
            Error(problem);
            g_reference_refused = true;
        }
        Log(std::string{"immersion_sim: reference "} + (ReferenceActive() && replay && replay->reference ? "armed" : "refused"));
    }
}
} // namespace

bool ReferenceActive() { return LaunchFlags().referenceReady() && !g_reference_refused.load(std::memory_order_relaxed); }
bool ReloadIssued() { return g_reload.issued; }
unsigned int ReferenceStartCount() { return g_reference_starts.load(std::memory_order_relaxed); }
unsigned int ReferenceTick() { return pipdlssg::ReferenceTick(Device.dwFrame, Device.dwTimeGlobal); }

// Exact -level_hands plus reference replay only; no rows in any older mode.
bool LevelHandsActive() { return LevelHandsRequested() && ReferenceActive(); }

CRandom& CameraRandom()
{
    if (!ReferenceActive())
        return Random;
    if (!g_camera_seeded)
    {
        g_camera_random.seed(immersion_sim::ReferenceCameraSeed);
        g_camera_seeded = true;
    }
    return g_camera_random;
}

u32 ReferenceAlifeObjectBudget() { return immersion_sim::ReferenceAlifeObjectBudget; }

void RegisterCommands()
{
    CMD1(CCC_Replay, "immersion_replay");
    CMD1(CCC_ReplayStop, "immersion_replay_stop");
    CMD1(CCC_RouteCapture, "immersion_route_capture");
    ArmFromCommandLine();
}

void OnFrame()
{
    if (!replay)
    {
        ApplyContinued(); // no-op unless a finished -immersion_sim run left an offset
        CountReloadedFrames();
        return;
    }

    auto& run = *replay;
    auto* actor = Actor();
    const bool ready = g_pGameLevel && g_pGameLevel->bReady && actor && actor->g_Alive() &&
        Level().CurrentEntity() == actor;
    if (run.sim)
        DriveSimClock(run, ready);
    else
        ApplyContinued();

    if (!Device.b_is_Active)
        return;

    PipBench_ReplayOnFrameStart();
    const auto now = Clock::now();

    if (!run.csv.is_open())
    {
        if (!ready || Device.Paused() || Device.dwPrecacheFrame)
        {
            run.level = nullptr;
            run.actor = nullptr;
            return;
        }
        if (run.level != &Level() || run.actor != actor)
        {
            run.level = &Level();
            run.actor = actor;
            run.readySince = now;
            run.readyTick = g_clock.ticks();
            struct LeadingGuard
            {
                LeadingGuard() { leadingCommands = true; }
                ~LeadingGuard() { leadingCommands = false; }
            } leading;
            while (run.nextCommand < run.script.commands.size() &&
                run.script.commands[run.nextCommand].op == Op::Console)
            {
                const auto text = run.script.commands[run.nextCommand++].text;
                Console->Execute(text.c_str());
                if (replay.get() != &run)
                    return;
            }
        }
        if (run.sim ? g_clock.ticks() - run.readyTick < run.settleFrames
                    : now - run.readySince < std::chrono::milliseconds(run.script.settleMs))
            return;
        if (!OpenCsv(run))
        {
            PipBench_ReplayAbort("replay_csv_failed");
            StopSimClock("replay_csv_failed");
            replay.reset();
            return;
        }
        if (run.reference)
            AlignReferenceStart();
        if (run.benchReplay)
        {
            const PipBenchReplayInfo info{Utf8(run.scriptPath.stem()), Utf8(run.outputPath), run.script.fixedDt};
            if (!PipBench_ReplayStart(info))
            {
                // No bench, no replay: a replay recorded without its timings is useless.
                Error("pip_bench replay did not start");
                run.csv.close();
                std::error_code removeError;
                fs::remove(run.outputPath, removeError);
                StopSimClock("bench_failed");
                replay.reset();
                return;
            }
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
    // Simulated runs count flash frames, never wall time: max(3, ceil(100 ms / fixed_dt)).
    if (run.sim ? run.frames < run.flashFrames
                : (run.frames < FlashFrames || now - run.firstPresent < std::chrono::milliseconds(100)))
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
    if (replay->csv.is_open())
        Finish();
    else
    {
        PipBench_ReplayAbort("level_unload"); // armed but not started: drop the bench with the level
        if (!replay->reference)
            StopSimClock("level_unload"); // the load time must never enter the fixed timeline
        replay->level = nullptr;
        replay->actor = nullptr;
    }
}

bool SimClockActive() { return g_clock.Fixed(); }

bool FlashFrame()
{
    return Recording() && replay->frame.marker == "flash";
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

    const auto now = Clock::now();
    if (run.frames == 0)
    {
        run.firstPresent = now;
        run.firstSimMs = Device.dwTimeGlobal;
    }
    if (FlashFrame())
        Log("immersion_replay: flash frame=" + std::to_string(run.frames));

    const auto& frame = run.frame;
    const auto* camera = run.actor->cam_Active();
    const auto* weapon = smart_cast<const CWeapon*>(run.actor->inventory().ActiveItem());
    const float zoom = weapon ? weapon->GetZRotatingFactor() : 0.f;
    const bool pip = ps_r_3dss_pip && Is3dssZoomed && g_3dss_pip_fov > 1.f;
    const float dt = run.script.fixedDt > 0 ? FixedDt() : (frame.cameraDt > 0 ? frame.cameraDt : frame.weaponDt);
    run.csv << run.frames << ',' << (run.sim ? static_cast<double>(Device.dwTimeGlobal - run.firstSimMs)
                        : std::chrono::duration<double, std::milli>(now - run.firstPresent).count()) << ','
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
    if (run.route.is_open())
        WriteRouteSample(run, frame, pip, Is3dssZoomed, zoom);
    for (const auto& sample : frame.samples)
    {
        if (sample.stepped)
            run.csv << ',' << sample.target << ',' << sample.x << ',' << sample.v << ',' << sample.output << ','
                    << (sample.softClamped || sample.outputClamped);
        else
            run.csv << ",,,,,";
    }
    run.csv << '\n';

    ++run.frames;
    run.pendingFrame = false;
    const bool quit = run.quitAfterFrame;
    const bool reload = run.reference && !g_reload.issued && ReloadAt() >= 0 && run.playIndex == ReloadAt();
    if (run.finishAfterFrame || !run.csv || (run.route.is_open() && !run.route))
    {
        // The bench takes the final frame's sample and closes its CSV before the replay is done.
        PipBench_ReplayOnLastFrame(run.finishAfterFrame && run.csv);
        Finish();
    }
    if (quit)
        Console->Execute("quit");
    else if (reload)
    {
        g_reload.issued = true;
        Msg("TEST reload at play=%d: load test", ReloadAt());
        Console->Execute("load test");
    }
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

void ImmersionReplay::StepReferenceSkeletons()
{
    if (!ReferenceActive() || !g_pGameLevel || !g_pGameLevel->bReady)
        return;
    static u32 tick = u32(-1);
    if (tick == Device.dwTimeGlobal) // frames without a clock tick keep the pose
        return;
    tick = Device.dwTimeGlobal;
    static xr_vector<std::pair<u16, CObject*>> order;
    order.clear();
    for (u32 it = 0; it < g_pGameLevel->Objects.o_count(); ++it)
    {
        CObject* object = g_pGameLevel->Objects.o_get_by_iterator(it);
        if (object && !object->getDestroy() && object->Visual() && object->Visual()->dcast_PKinematics())
            order.emplace_back(object->ID(), object);
    }
    std::sort(order.begin(), order.end());
    for (const auto& [id, object] : order)
        object->Visual()->dcast_PKinematics()->CalculateBones(TRUE);
    // The item in hand follows its owner's new pose. UpdateXForm places a weapon once per frame, so every later
    // caller of this frame sees this transform.
    for (const auto& [id, object] : order)
        if (auto* owner = smart_cast<CInventoryOwner*>(object))
            if (CInventoryItem* item = owner->inventory().ActiveItem())
                item->ReferenceUpdateXForm();
}

bool ImmersionReplay::ReferenceUpdatesAll() { return ReferenceActive(); }
