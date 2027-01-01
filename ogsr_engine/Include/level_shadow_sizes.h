#pragma once
// OGSR interactive shadow sizes by GPT-6.3 Astra (Codex).
// The two near cascades share a console token. Reference captures retain
// their original dimensions and never consume preview-only readbacks.
#include <cstdint>

namespace level_shadow
{
struct SunSizes
{
    uint32_t nearEdge = 2048;
    uint32_t farEdge = 1024;

    static constexpr bool supported(uint32_t edge) noexcept
    {
        return edge == 1024 || edge == 1536 || edge == 2048 ||
            edge == 2560 || edge == 3072 || edge == 4096;
    }

    constexpr uint32_t edge(uint32_t index) const noexcept
    {
        return index < 2 ? nearEdge : index == 2 ? farEdge : 0;
    }

    constexpr bool valid() const noexcept { return supported(nearEdge) && supported(farEdge); }
    constexpr bool operator==(const SunSizes&) const noexcept = default;
};
}
