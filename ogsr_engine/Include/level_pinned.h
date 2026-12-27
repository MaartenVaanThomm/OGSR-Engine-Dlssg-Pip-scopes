#pragma once
// A console setting the Vulkan route has no drawing for: interactive play draws with the value
// it does have and names the setting once per change (pre-freeze review R01). A replay keeps
// the strict refusal. Std only; tests/test_level_pinned.cpp.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <cstdint>

namespace level_pinned
{
class Note
{
public:
    // True: draw with the pinned value. log() runs when the setting leaves it, and again
    // when it moves to another value.
    template <class Log> bool pin(bool interactive, bool differs, std::uint64_t value, Log&& log)
    {
        if (!interactive)
            return false;
        if (differs && (!differed_ || value != value_))
            log();
        differed_ = differs;
        value_ = value;
        return differs;
    }

private:
    std::uint64_t value_ = 0;
    bool differed_ = false;
};

// One line per value of a setting, however many things in however many views it affects:
// observe() the setting every view, report() answers true once until it changes.
class PerSetting
{
public:
    void observe(std::uint64_t value)
    {
        if (value != value_)
            reported_ = false;
        value_ = value;
    }
    bool report()
    {
        const bool first = !reported_;
        reported_ = true;
        return first;
    }

private:
    std::uint64_t value_ = 0;
    bool reported_ = false;
};
} // namespace level_pinned
