#pragma once
// M4 1c (lead 395): one refused draw, stream or view must not black out interactive play.
// Pure logic (std only). Author: Claude Sonnet 5.6 (claude-sonnet-5-6).

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace level_recover
{
// How bad a refusal is (lead 403). content: something native cannot build. view: any other failed
// check before submission, the default. fatal: device or backend loss, submission, resources,
// unexpected exceptions, command line; only explicit calls pass it.
enum class Cause
{
    content,
    view,
    fatal
};

// What has happened to the live view.
struct Latch
{
    static constexpr std::uint32_t maxViews = 5; // view failures retried per level
    bool terminal{}; // fatal: never retried or cleared
    std::uint32_t views{};

    void fatal() noexcept { terminal = true; }
    // True when the view may be tried again.
    bool lose(Cause cause) noexcept
    {
        if (cause == Cause::fatal)
            fatal();
        if (cause == Cause::view && views <= maxViews)
            ++views;
        return !terminal && views <= maxViews;
    }
    void levelLoaded() noexcept { views = 0; }
};

inline Latch& latch() noexcept
{
    static Latch value;
    return value;
}

inline int& parseDepth() noexcept
{
    static int depth = 0;
    return depth;
}

// Held across a once-only command line parse: whatever it refuses can never be built again.
template <class Flag>
struct ParseGuard
{
    const Flag& failed;
    explicit ParseGuard(const Flag& flag) noexcept : failed(flag) { ++parseDepth(); }
    ParseGuard(const ParseGuard&) = delete;
    ~ParseGuard()
    {
        --parseDepth();
        if (failed)
            latch().fatal();
    }
};

// The engine's draw drop, installed by level_recover_bridge.h. Null (tests, no engine) keeps
// every refusal strict, so headers that the tests include need only this file.
using DropHook = bool (*)(const char* family, const char* reason);
inline DropHook& dropHook() noexcept
{
    static DropHook hook = nullptr;
    return hook;
}

inline bool drop(const char* family, const char* reason)
{
    return dropHook() && dropHook()(family, reason);
}

// A lost view is tried again after a pause that doubles up to a cap; a level load starts over.
struct Retry
{
    static constexpr std::uint32_t firstMs = 1000u, maxMs = 30000u;
    bool waiting{};
    std::uint32_t delayMs{firstMs};
    std::uint32_t lostAtMs{};
    std::uint32_t waitMs{};
    std::uint32_t losses{};

    void lose(std::uint32_t nowMs) noexcept
    {
        waiting = true;
        lostAtMs = nowMs;
        waitMs = delayMs;
        delayMs = std::min(delayMs * 2u, maxMs);
        ++losses;
    }
    // True once, when the pause is over.
    bool due(std::uint32_t nowMs) noexcept
    {
        if (!waiting || nowMs - lostAtMs < waitMs)
            return false;
        waiting = false;
        return true;
    }
    void clear() noexcept
    {
        waiting = false;
        delayMs = firstMs;
    }
};

// Diagnostic switch -n8_inject=<step>[,<step>...]: each named step refuses once per process.
enum class Step : unsigned
{
    draw,
    stream,
    view,
    terminal
};

struct Injection
{
    unsigned armed{};

    static Injection parse(std::string_view commandLine) noexcept
    {
        Injection result;
        constexpr std::string_view flag = "-n8_inject=";
        const auto at = commandLine.find(flag);
        if (at == std::string_view::npos)
            return result;
        std::string_view list = commandLine.substr(at + flag.size());
        list = list.substr(0, list.find(' '));
        constexpr std::string_view names[] = {"draw", "stream", "view", "terminal"};
        while (!list.empty())
        {
            const auto comma = list.find(',');
            const auto name = list.substr(0, comma);
            for (unsigned i = 0; i < 4; ++i)
                if (name == names[i])
                    result.armed |= 1u << i;
            list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        }
        return result;
    }

    bool take(Step step) noexcept
    {
        const unsigned bit = 1u << static_cast<unsigned>(step);
        if (!(armed & bit))
            return false;
        armed &= ~bit;
        return true;
    }
};
} // namespace level_recover
