#pragma once

// N6.4 one-shot replay continuation (-vk_replay_next <relative .imr>) pure logic, std only, no engine.
// Lets the original command-line flat reference replay hand its fixed 10 ms timeline to exactly one
// predeclared second replay during one synchronous console dispatch (immersion_replay_stop,
// disconnect, start, immersion_replay <same path>). The engine side is ImmersionReplay.cpp.
//
// Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026.
// AI-Model: Claude Sonnet 5.5 (claude-sonnet-5-5).

#include <cstddef>
#include <string_view>

namespace vk_replay_next
{
constexpr std::size_t MaxPathLength = 128;

// A safe relative path to an .imr script: exact, case-sensitive ".imr" suffix with a non-empty stem,
// only [A-Za-z0-9_.-] components separated by '\' or '/', no empty, "." or ".." component, no drive,
// no leading or trailing separator, no spaces or quotes (the console splits arguments on them).
inline bool SafeRelativeImr(std::string_view path)
{
    constexpr std::string_view suffix = ".imr";
    if (path.empty() || path.size() > MaxPathLength || path.size() <= suffix.size() ||
        path.substr(path.size() - suffix.size()) != suffix)
        return false;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= path.size(); ++i)
    {
        if (i < path.size() && path[i] != '\\' && path[i] != '/')
        {
            const char c = path[i];
            const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                c == '_' || c == '-' || c == '.';
            if (!ok)
                return false;
            continue;
        }
        const std::string_view part = path.substr(start, i - start);
        if (part.empty() || part == "." || part == "..")
            return false;
        start = i + 1;
    }
    return true;
}

// Command-line value check: present, not another switch, safe.
inline const char* ValueProblem(bool hasValue, std::string_view value)
{
    if (!hasValue || value.empty() || value.front() == '-')
        return "replay continuation needs a relative .imr path";
    if (!SafeRelativeImr(value))
        return "replay continuation path must be a safe relative .imr path";
    return nullptr;
}

// immersion_replay_stop inside the synchronous console dispatch of a replay frame.
struct StopState
{
    bool enabled{};         // -vk_replay_next was accepted by the startup selection (exact value stored)
    bool consumed{};        // the one-shot was already used
    bool reference{};       // ReferenceActive()
    bool replayArmed{};     // a replay exists
    bool launchReplay{};    // it is the replay given by -immersion_replay on the command line
    bool continuation{};    // it is itself a continuation (never chain)
    bool recording{};       // its CSV is open (it ran, it has a first CSV)
    bool inPlayDispatch{};  // we are inside Console->Execute called from its PlayFrame
    bool clockFixed{};      // the fixed reference timeline is running
    bool finalCommand{};    // the dispatching console command is the launch replay's LAST command (nextCommand == size)
};

inline const char* StopRefusal(const StopState& s)
{
    if (!s.enabled)
        return "not requested";
    if (s.consumed)
        return "already used";
    if (!s.reference)
        return "reference mode is not active";
    if (!s.replayArmed || !s.launchReplay || s.continuation)
        return "not the command-line replay";
    if (!s.recording)
        return "first replay has no CSV";
    if (!s.inPlayDispatch)
        return "not inside the replay's own console dispatch";
    if (!s.clockFixed)
        return "fixed clock is not running";
    if (!s.finalCommand)
        return "not the replay's final console command";
    return nullptr;
}

// immersion_replay <path> [out] while a handoff is latched.
struct ArmState
{
    bool latched{};            // a stop handoff is pending in this dispatch
    bool replayArmed{};        // a replay already exists
    bool inPlayDispatch{};
    bool clockFixed{};
    bool reference{};
    bool pathExact{};          // first argument equals the -vk_replay_next value exactly
    bool hasOutput{};          // a csv_out override was given
    bool disconnectPending{};  // Engine.Event.Peek("KERNEL:disconnect")
    bool startPending{};       // Engine.Event.Peek("KERNEL:start")
};

inline const char* ArmRefusal(const ArmState& s)
{
    if (!s.latched)
        return "no continuation handoff";
    if (s.replayArmed)
        return "a replay is already armed";
    if (!s.inPlayDispatch)
        return "outside the synchronous dispatch";
    if (!s.clockFixed || !s.reference)
        return "fixed reference timeline is not running";
    if (!s.pathExact)
        return "script is not the declared continuation";
    if (s.hasOutput)
        return "continuation rejects an output override";
    if (!s.disconnectPending || !s.startPending)
        return "disconnect and start are not both pending";
    return nullptr;
}

// Exact, case-sensitive, whole-string match of the console argument against the declared value.
inline bool ExactArgument(std::string_view declared, std::string_view argument)
{
    return !declared.empty() && declared == argument;
}
}
