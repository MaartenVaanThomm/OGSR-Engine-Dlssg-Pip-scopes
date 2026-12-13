#pragma once

#include <cstdint>

#include "../../Include/level_view.h"

namespace r5
{

enum class LevelDrawFaultKind : std::uint8_t
{
    None = 0,
    Omit,
    Shift,
};

struct LevelDrawFault
{
    LevelDrawFaultKind kind = LevelDrawFaultKind::None;
    std::uint32_t omitOrdinal = 0;
};

struct LevelDrawOptions
{
    LevelDrawFault fault{};
};

bool enqueueLevelView(const level_view::View& view, const LevelDrawOptions& options = {});

} // namespace r5
