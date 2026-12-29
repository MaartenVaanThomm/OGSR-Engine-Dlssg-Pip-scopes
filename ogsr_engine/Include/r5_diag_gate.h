#pragma once
// M4 C1 (leads 389/390, review 2A findings 1-2): the one reader of R5 diagnostic switches and
// variables. The command line is parsed once with Windows quoting, the values of ordinary options
// are set aside before any switch is recognised, and without -r5_diag only the release set is
// seen. The process command line and environment are left as they are.
// Startup hands two parts of the line to the console as text: the whole rest of the line after
// "-load " (a save name) and the parenthesized "-start " payload. Neither holds switches.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6).

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "immersion_replay_script.h"

#include <windows.h>
#include <shellapi.h>

#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace r5_diag_gate
{
inline constexpr std::string_view kDiag = "-r5_diag";
// Lead 494: the rows written for every frame. A player runs without them: about 20 lines a frame, each
// flushed to disk on the main thread, which stopped the game for up to 0.8 s and filled 0.9 GB an hour.
inline constexpr std::string_view kFrameLog = "-r5_frame_log";

// release/flags.txt, plus the gate's own switch and the frame rows.
inline constexpr std::string_view kAllowed[] = {kDiag, kFrameLog, "-r5_native_only", "-r5_native", "-level_live",
    "-level_live_no_import", "-level_grade_present", "-level_materials", "-level_surface", "-level_foliage",
    "-level_atmosphere", "-level_rigid", "-level_skin", "-level_light_inputs", "-level_hands", "-level_deferred",
    "-level_sun", "-level_fx", "-level_ui", "-n7_interactive"};

// Ordinary options and how many following tokens are their values, whatever those look like.
inline constexpr std::pair<std::string_view, int> kValued[] = {{"-ltx", 1}, {"-fsltx", 1}, {"-renderer", 1},
    {"-demomode", 1}, {"-smem_disable_limit", 1}, {"-window_pos", 2}};

// Every other option that takes the following token as its value. That token is never searched.
// value() does not report these from here: a refused diagnostic keeps no value.
inline constexpr std::string_view kTaking[] = {"-load", "-start", "-immersion_replay", "-level_live_dir",
    "-level_live_frames", "-level_ui_dir", "-level_ui_frames", "-level_draw_dir", "-level_draw_fault",
    "-r4_attach_dump_dir", "-r4_attach_dump_frames", "-r4_attach_dump_max_mb", "-r5_somit", "-r5_vis_ids",
    "-r5_ui_drop", "-r5_debug_inject", "-r5_audit_inject", "-m2c_dump_id", "-m2c_level"};

// The startup commands of x_ray.cpp: found anywhere in the line, run as the text from their name on.
inline constexpr std::string_view kStart = "-start ";
inline constexpr std::string_view kLoad = "-load ";

inline const char* startupCommand(const char* params, std::string_view verb) { return std::strstr(params, verb.data()); }

inline std::string narrow(std::wstring_view text)
{
    std::string out;
    for (const wchar_t c : text)
        out.push_back(static_cast<unsigned>(c) < 128u ? static_cast<char>(c) : '?');
    return out;
}

inline std::wstring widen(std::string_view text) { return std::wstring(text.begin(), text.end()); }

// Renderer selection and the environment ignore case, so the gate does too.
inline std::string lower(std::string_view text)
{
    std::string out(text);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + 32);
    return out;
}

inline bool diagnosticSwitch(std::string_view spelled)
{
    const std::string folded = lower(spelled);
    const std::string_view token = folded;
    for (const std::string_view prefix : {"-r5_", "-level_", "-n7_", "-n8_", "-r4_", "-m2b_", "-m2c_", "-m3_"})
        if (token.starts_with(prefix))
            return true;
    // The diagnostics whose names carry no family prefix.
    for (const std::string_view name : {"-pbc", "-pbd", "-pbt", "-ptc", "-ptt", "-gwo", "-lwm", "-tpomit", "-vhomit",
             "-wmomit"})
        if (token == name)
            return true;
    // -s<number>omit
    if (token.size() > 6 && token.starts_with("-s") && token.ends_with("omit"))
    {
        for (const char c : token.substr(2, token.size() - 6))
            if (c < '0' || c > '9')
                return false;
        return true;
    }
    return false;
}

inline bool allowed(std::string_view token)
{
    const std::string folded = lower(token);
    for (const std::string_view name : kAllowed)
        if (folded == name)
            return true;
    return false;
}

struct Parsed
{
    bool unlocked{};
    std::vector<std::wstring> argv; // what readers may see; [0] is the program
    std::vector<std::pair<std::string, std::wstring>> values; // ordinary option -> its real value
    std::vector<std::string> ignored; // refused switches, one row each
};

// A value that could pass for a switch is shown to argument loops behind a space, so no exact or
// prefix comparison can take it for one. Numbers (-window_pos -1920 0) stay.
inline std::wstring shown(const std::wstring& value)
{
    const bool looksLikeSwitch = value.size() > 1 && value[0] == L'-' && !(value[1] >= L'0' && value[1] <= L'9');
    return looksLikeSwitch ? L" " + value : value;
}

// The line without the text the console gets: the save name after "-load " and the inside of the
// "-start " payload (and of its client() group). Commands are found as startup finds them, without
// the replay option; that option itself is kept wherever it stands.
inline std::wstring switchText(std::wstring_view line)
{
    std::string seen = narrow(line); // one character for one: positions hold for both
    const auto [from, to] = immersion_replay::ReplayOptionRange(seen);
    const auto replay = [=](std::size_t i) { return from != std::string::npos && i >= from && i < to; };
    for (std::size_t i = 0; i < seen.size(); ++i)
        if (replay(i))
            seen[i] = ' ';
    std::vector<bool> drop(seen.size());
    if (const auto start = seen.find(kStart); start != std::string::npos)
        for (std::size_t at = start + kStart.size(); at < seen.size();)
        {
            const auto open = seen.find('(', at);
            if (open == std::string::npos)
                break;
            const auto close = seen.find(')', open + 1);
            const auto end = close == std::string::npos ? seen.size() : close;
            for (std::size_t i = open + 1; i < end; ++i)
                drop[i] = true;
            if (end == open + 1) // "()" is not the payload: the console's pattern goes on
            {
                at = end;
                continue;
            }
            at = seen.find_first_not_of(' ', end + 1);
            if (at == std::string::npos || seen.compare(at, 7, "client(") != 0)
                break;
        }
    const auto load = seen.find(kLoad);
    if (load != std::string::npos)
        for (std::size_t i = load + kLoad.size(); i < seen.size(); ++i)
            drop[i] = true;
    std::wstring out;
    for (std::size_t i = 0; i < seen.size(); ++i)
    {
        // An empty argument stands for the dropped save name, so -load takes nothing that is kept.
        if (load != std::string::npos && i == load + kLoad.size())
            out += L"\"\" ";
        if (!drop[i] || replay(i))
            out.push_back(line[i]);
    }
    return out;
}

inline Parsed parse(const wchar_t* line)
{
    Parsed parsed;
    int count = 0;
    wchar_t** const raw = CommandLineToArgvW(switchText(line).c_str(), &count);
    if (!raw)
        return parsed;
    // reserved[i] holds the index of the option whose value token i is; 0 for none.
    std::vector<int> reserved(static_cast<std::size_t>(count), 0);
    for (int i = 1; i < count; ++i)
    {
        if (reserved[i])
            continue;
        const std::string name = lower(narrow(raw[i]));
        for (const auto& [option, arity] : kValued)
            if (name == option)
                for (int k = 1; k <= arity && i + k < count; ++k)
                {
                    reserved[i + k] = i;
                    if (k == 1)
                        parsed.values.emplace_back(name, raw[i + k]);
                }
        for (const std::string_view option : kTaking)
            if (name == option && i + 1 < count)
                reserved[i + 1] = i;
    }
    for (int i = 1; i < count; ++i)
        parsed.unlocked = parsed.unlocked || (!reserved[i] && narrow(raw[i]) == kDiag);
    if (count > 0)
        parsed.argv.emplace_back(raw[0]);
    for (int i = 1; i < count; ++i)
    {
        if (reserved[i])
        {
            parsed.argv.push_back(shown(raw[i]));
            continue;
        }
        const std::string token = narrow(raw[i]);
        if (parsed.unlocked || !diagnosticSwitch(token) || allowed(token))
        {
            parsed.argv.emplace_back(raw[i]);
            continue;
        }
        parsed.ignored.push_back(token);
        // Its value goes with it; "server(...)" and "client(...)" are never one.
        if (i + 1 < count && reserved[i + 1] == i)
            ++i;
        else if (i + 1 < count && !reserved[i + 1] && raw[i + 1][0] != L'-' && !std::wcschr(raw[i + 1], L'('))
            ++i;
    }
    LocalFree(raw);
    return parsed;
}

// The exact switch: never a part of a path, of a value or of a longer switch.
inline bool has(const Parsed& parsed, std::string_view name)
{
    const std::wstring wanted = widen(name);
    for (std::size_t i = 1; i < parsed.argv.size(); ++i)
        if (parsed.argv[i] == wanted)
            return true;
    return false;
}

// The value of an ordinary option, or the token after a switch. Empty when there is none.
inline std::string value(const Parsed& parsed, std::string_view name)
{
    for (const auto& [option, text] : parsed.values)
        if (option == name)
        {
            const int size = WideCharToMultiByte(CP_ACP, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
            std::string out(size > 0 ? size - 1 : 0, '\0');
            if (size > 1)
                WideCharToMultiByte(CP_ACP, 0, text.c_str(), -1, out.data(), size, nullptr, nullptr);
            return out;
        }
    const std::wstring wanted = widen(name);
    for (std::size_t i = 1; i + 1 < parsed.argv.size(); ++i)
        if (parsed.argv[i] == wanted && !parsed.argv[i + 1].empty() && parsed.argv[i + 1][0] != L'-')
            return narrow(parsed.argv[i + 1]);
    return {};
}

// The rest of a "-name=" switch.
inline std::string after(const Parsed& parsed, std::string_view prefix)
{
    const std::wstring wanted = widen(prefix);
    for (std::size_t i = 1; i < parsed.argv.size(); ++i)
        if (parsed.argv[i].starts_with(wanted))
            return narrow(std::wstring_view(parsed.argv[i]).substr(wanted.size()));
    return {};
}

// The one named exception (N8 coordinator): it only places the window, and release rows need it
// to stay on the test monitor.
inline bool windowVariable(std::string_view name) { return lower(name) == "r5_window_pos"; }

inline bool diagnosticVariable(std::string_view name)
{
    if (windowVariable(name))
        return false;
    const std::string folded = lower(name);
    for (const std::string_view prefix : {"r5_", "ogsr_"})
        if (folded.starts_with(prefix))
            return true;
    return false;
}

// The diagnostic names of an environment block: NAME=VALUE entries, each ended by a zero, then
// one more zero. Entries starting with '=' are the shell's own.
inline std::vector<std::wstring> diagnosticVariables(const wchar_t* block, bool* window = nullptr)
{
    std::vector<std::wstring> names;
    for (const wchar_t* entry = block; *entry;)
    {
        const std::wstring_view text(entry);
        entry += text.size() + 1;
        const auto equals = text.find(L'=', 1);
        if (text.front() == L'=' || equals == std::wstring_view::npos)
            continue;
        const std::wstring name(text.substr(0, equals));
        if (window && windowVariable(narrow(name)))
            *window = true;
        if (diagnosticVariable(narrow(name)))
            names.push_back(name);
    }
    return names;
}

inline constexpr const char* kWindowRow = "R5DIAG allowed=R5_WINDOW_POS window placement only";

// One log row per ignored switch or variable.
inline std::string row(std::string_view name) { return "R5DIAG ignored=" + std::string(name) + " needs=-r5_diag"; }

// The process's own command line, parsed once.
inline const Parsed& process()
{
    static const Parsed parsed = parse(GetCommandLineW());
    return parsed;
}

inline bool has(std::string_view name) { return has(process(), name); }
inline std::string value(std::string_view name) { return value(process(), name); }
inline std::string after(std::string_view prefix) { return after(process(), prefix); }

// Error, omission and refusal rows never ask this.
inline bool frameLog(const Parsed& parsed) { return parsed.unlocked || has(parsed, kFrameLog); }
inline bool frameLog()
{
    static const bool on = frameLog(process());
    return on;
}

// Replaces CommandLineToArgvW in argument loops; free with LocalFree as before.
inline wchar_t** argv(const Parsed& parsed, int* count)
{
    std::size_t bytes = (parsed.argv.size() + 1) * sizeof(wchar_t*);
    for (const std::wstring& item : parsed.argv)
        bytes += (item.size() + 1) * sizeof(wchar_t);
    wchar_t** const out = static_cast<wchar_t**>(LocalAlloc(LMEM_FIXED, bytes));
    if (!out)
        return nullptr;
    wchar_t* text = reinterpret_cast<wchar_t*>(out + parsed.argv.size() + 1);
    for (std::size_t i = 0; i < parsed.argv.size(); ++i)
    {
        out[i] = text;
        std::memcpy(text, parsed.argv[i].c_str(), (parsed.argv[i].size() + 1) * sizeof(wchar_t));
        text += parsed.argv[i].size() + 1;
    }
    out[parsed.argv.size()] = nullptr;
    *count = static_cast<int>(parsed.argv.size());
    return out;
}

inline wchar_t** argv(int* count) { return argv(process(), count); }

// Environment reads: a diagnostic variable looks unset without -r5_diag.
inline DWORD envW(const wchar_t* name, wchar_t* out, DWORD size)
{
    if (!process().unlocked && diagnosticVariable(narrow(name)))
    {
        if (out && size)
            out[0] = L'\0';
        return 0;
    }
    return GetEnvironmentVariableW(name, out, size);
}

inline DWORD envA(const char* name, char* out, DWORD size)
{
    if (!process().unlocked && diagnosticVariable(name))
    {
        if (out && size)
            out[0] = '\0';
        return 0;
    }
    return GetEnvironmentVariableA(name, out, size);
}
} // namespace r5_diag_gate

#pragma comment(lib, "shell32.lib")
