#pragma once
// level_pinned.h for the Vulkan collector: interactive play only; R4, DX12 and replays are
// unchanged. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include <cstring>

#include "../../Include/level_backend.h"
#include "../../Include/level_pinned.h"
#include "../../Include/vk_not_drawn.h"
#include "level_interactive.h"

namespace level_pin
{
inline bool allowed() { return level_interactive::enabled() && level_backend::collecting(); }

// True: the setting differs from what the route draws with, and this view draws the latter.
template <class T> bool use(level_pinned::Note& note, const char* setting, const T& value, bool differs)
{
    static_assert(sizeof(T) <= sizeof(std::uint64_t));
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(value));
    return note.pin(allowed(), differs, bits, [setting] { Msg("%s", vk_not_drawn::line(setting, nullptr).c_str()); });
}
} // namespace level_pin
