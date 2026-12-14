#pragma once

// Portable UI frame-slot serial claim predicate for Vulkan N5.2.
//
// Author: Gemini 4 Hydrogen (Medium), December 2026.

#include <cstdint>
#include <optional>

namespace vk_ui_slot
{
// Returns true iff a frame slot that last saw `lastSerial` may be claimed for
// `nextSerial` given `slotCount` rotating slots.
//
// Invariants:
// - `slotCount` must be non-zero.
// - First claim on an unused slot (`!lastSerial`) accepts any `nextSerial`.
// - Subsequent claims must be strictly increasing (`nextSerial > *lastSerial`,
//   rejecting duplicates, regressions, and 64-bit wraparound) and advance by a
//   positive multiple of `slotCount` so skipped presenter passes (e.g., world
//   frames between UI passes) remain valid while wrong-slot parity is rejected.
inline constexpr bool canClaimSlot(std::optional<uint64_t> lastSerial, uint64_t nextSerial, uint32_t slotCount) noexcept
{
    if (slotCount == 0)
        return false;
    if (!lastSerial.has_value())
        return true;
    if (nextSerial <= *lastSerial)
        return false;
    return (nextSerial - *lastSerial) % slotCount == 0;
}
} // namespace vk_ui_slot
