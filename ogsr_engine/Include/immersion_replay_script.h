#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <istream>
#include <limits>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace immersion_replay
{
enum class Op { Console, Wait, Mouse, MouseSmooth, Down, Up, Marker, Quit };

struct Command
{
    Op op{};
    std::string text;
    std::uint32_t ms{};
    int dx{};
    int dy{};
    unsigned line{};
};

struct Script
{
    double fixedDt{};
    std::uint32_t settleMs{3000};
    std::vector<Command> commands;
};

inline std::string_view Trim(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == text.npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

inline std::string_view TakeWord(std::string_view& text)
{
    text = Trim(text);
    const auto end = text.find_first_of(" \t\r\n");
    const auto word = text.substr(0, end);
    text = end == text.npos ? std::string_view{} : Trim(text.substr(end));
    return word;
}

template <class T>
bool ReadNumber(std::string_view& text, T& value)
{
    auto word = TakeWord(text);
    if (!word.empty() && word.front() == '+')
    {
        word.remove_prefix(1);
        if (word.starts_with('-'))
            return false;
    }
    if (word.empty())
        return false;
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), value);
    return error == std::errc{} && end == word.data() + word.size();
}

inline bool ParseScript(std::istream& stream, Script& script, std::string& error)
{
    bool hasFixedDt = false;
    bool hasSettle = false;
    unsigned lineNumber = 0;
    for (std::string line; std::getline(stream, line);)
    {
        ++lineNumber;
        std::string_view remaining{line};
        if (lineNumber == 1 && remaining.starts_with("\xEF\xBB\xBF"))
            remaining.remove_prefix(3);
        remaining = remaining.substr(0, remaining.find('#'));
        const auto name = TakeWord(remaining);
        if (name.empty())
            continue;

        const auto fail = [&](const char* reason) {
            error = "line " + std::to_string(lineNumber) + ": " + reason;
            return false;
        };

        if (name == "fixed_dt")
        {
            if (hasFixedDt || !script.commands.empty() || !ReadNumber(remaining, script.fixedDt) ||
                !remaining.empty() || !std::isfinite(script.fixedDt) || script.fixedDt < 0 ||
                script.fixedDt > std::numeric_limits<float>::max() ||
                (script.fixedDt > 0 && static_cast<float>(script.fixedDt) == 0))
                return fail("expected one initial fixed_dt with a finite, nonnegative step");
            hasFixedDt = true;
            continue;
        }
        if (name == "settle")
        {
            if (hasSettle || !ReadNumber(remaining, script.settleMs) || !remaining.empty())
                return fail("expected one settle with an unsigned duration in milliseconds");
            hasSettle = true;
            continue;
        }

        Command command;
        command.line = lineNumber;
        if (name == "cmd" || name == "marker")
        {
            if (remaining.empty())
                return fail("missing command text or marker label");
            command.op = name == "cmd" ? Op::Console : Op::Marker;
            command.text = remaining;
        }
        else if (name == "wait")
        {
            command.op = Op::Wait;
            if (!ReadNumber(remaining, command.ms) || !remaining.empty())
                return fail("expected wait <ms>");
        }
        else if (name == "mouse" || name == "mouse_smooth")
        {
            command.op = name == "mouse" ? Op::Mouse : Op::MouseSmooth;
            if (!ReadNumber(remaining, command.dx) || !ReadNumber(remaining, command.dy) ||
                !ReadNumber(remaining, command.ms) || !remaining.empty())
                return fail("expected mouse or mouse_smooth <dx> <dy> <ms>");
        }
        else if (name == "action")
        {
            command.text = TakeWord(remaining);
            if (command.text.empty() || (remaining != "down" && remaining != "up"))
                return fail("expected action <name> down|up");
            command.op = remaining == "down" ? Op::Down : Op::Up;
        }
        else if (name == "quit" && remaining.empty())
        {
            command.op = Op::Quit;
        }
        else
        {
            return fail("unknown command or unexpected arguments");
        }
        script.commands.push_back(std::move(command));
    }

    if (!stream.eof())
    {
        error = "could not read script";
        return false;
    }
    return true;
}

// True for the console text "pip_bench replay" (the leading cmd line that switches the PiP bench
// into replay mode). Case-insensitive, no further arguments.
inline bool IsPipBenchReplayCommand(std::string_view text)
{
    const auto lower = [](std::string_view word) {
        std::string out{word};
        for (auto& ch : out)
            if (ch >= 'A' && ch <= 'Z')
                ch = static_cast<char>(ch - 'A' + 'a');
        return out;
    };
    const auto first = TakeWord(text);
    const auto second = TakeWord(text);
    return lower(first) == "pip_bench" && lower(second) == "replay" && text.empty();
}

// True when one of the script's leading cmd lines (before the first non-cmd command) is
// "pip_bench replay".
inline bool HasLeadingPipBenchReplay(const Script& script)
{
    for (const auto& command : script.commands)
    {
        if (command.op != Op::Console)
            return false;
        if (IsPipBenchReplayCommand(command.text))
            return true;
    }
    return false;
}

// Cumulative quantization carries fractional counts between frames, including negative deltas.
inline int MousePosition(int total, double elapsedMs, std::uint32_t durationMs, bool smooth)
{
    if (durationMs == 0 || elapsedMs >= durationMs)
        return total;

    double t = std::clamp(elapsedMs / durationMs, 0.0, 1.0);
    if (smooth)
        t = t * t * (3.0 - 2.0 * t);
    return static_cast<int>(std::lround(static_cast<double>(total) * t));
}

// Console paths use whitespace-separated words, with double quotes for embedded spaces.
inline bool TakeArgument(std::string_view& text, std::string_view& arg)
{
    text = Trim(text);
    arg = {};
    if (text.empty())
        return false;
    if (text.front() != '"')
    {
        arg = TakeWord(text);
        return true;
    }
    const auto end = text.find('"', 1);
    if (end == text.npos || (end + 1 < text.size() && text[end + 1] != ' ' && text[end + 1] != '\t'))
        return false;
    arg = text.substr(1, end - 1);
    text = Trim(text.substr(end + 1));
    return true;
}

// [from, to) of "-immersion_replay <file>" in the command line, to == command.size() when nothing
// follows; {npos, npos} when there is no replay option.
inline std::pair<std::size_t, std::size_t> ReplayOptionRange(std::string_view command)
{
    auto rest = command;
    std::string_view arg;
    while (!rest.empty())
    {
        const auto tail = rest;
        if (!TakeArgument(rest, arg))
            break;
        if (tail.front() != '"' && arg == "-immersion_replay")
        {
            if (!rest.starts_with('-'))
                TakeArgument(rest, arg);
            const std::size_t from = static_cast<std::size_t>(tail.data() - command.data());
            return {from, rest.empty() ? command.size() : static_cast<std::size_t>(rest.data() - command.data())};
        }
    }
    return {std::string_view::npos, std::string_view::npos};
}

inline std::string WithoutReplayOption(std::string_view command)
{
    // Legacy startup forwards the whole command-line suffix to the console. Remove only
    // the replay option and its file so it can appear on either side of -load or -start.
    const auto [from, to] = ReplayOptionRange(command);
    if (from == std::string_view::npos)
        return std::string{command};
    std::string result{Trim(command.substr(0, from))};
    if (to < command.size())
    {
        result += ' ';
        result += command.substr(to);
    }
    return result;
}
} // namespace immersion_replay
